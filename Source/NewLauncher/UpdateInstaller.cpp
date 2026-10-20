#include "UpdateInstaller.h"

#include <algorithm>
#include <atomic>
#include <filesystem>
#include <iostream>
#include <mutex>
#include <thread>
#include <utility>

#include "DownloadPolicy.h"
#include "EndpointManager.h"
#include "FileVerifier.h"

UpdateInstaller::UpdateInstaller(std::vector<std::string> hosts,
                                 bool useSsl,
                                 DownloadManager::Options options)
    : hosts_(std::move(hosts))
    , useSsl_(useSsl)
    , options_(options)
{
}

#include "ManifestManager.h"

bool UpdateInstaller::Install(const std::vector<Arquivo>& files,
                              int updateCount,
                              ProgressCallback progress,
                              MessageCallback message,
                              SpeedCallback speed,
                              CancelCallback cancelCheck) const
{
    if (cancelCheck && cancelCheck())
        return false;

    if (updateCount <= 0)
    {
        if (progress)
            progress(1.0f, 1.0f);
        return true;
    }

    std::vector<const Arquivo*> filesToUpdate;
    filesToUpdate.reserve(updateCount);
    for (const auto& file : files)
    {
        if (file.ToUpdate)
            filesToUpdate.push_back(&file);
    }

    if (filesToUpdate.empty())
    {
        if (progress)
            progress(1.0f, 1.0f);
        return true;
    }

    // Strict path validation & pre-create all required destination directories safely
    for (const auto* file : filesToUpdate)
    {
        if (cancelCheck && cancelCheck())
            return false;

        if (!ManifestManager::IsSafeRelativePath(file->FilePath))
            return false;

        if (!EnsureDirectory(DirectoryFromPath(file->FilePath)))
            return false;
    }

    const int totalFiles = static_cast<int>(filesToUpdate.size());
    const int numWorkers = std::max(1, std::min({ totalFiles, options_.maxConnections, 4 }));

    std::vector<std::pair<std::string, std::string>> successfulDownloads;
    successfulDownloads.reserve(filesToUpdate.size());

    if (numWorkers <= 1 || totalFiles <= 1)
    {
        for (int i = 0; i < totalFiles; ++i)
        {
            if (cancelCheck && cancelCheck())
                return false;

            const auto* file = filesToUpdate[i];
            std::string remotePath = file->FilePath;
            std::replace(remotePath.begin(), remotePath.end(), '\\', '/');

            if (message)
            {
                const std::string::size_type separator = file->FilePath.find_last_of("/\\");
                message(separator == std::string::npos
                    ? file->FilePath
                    : file->FilePath.substr(separator + 1));
            }

            if (!DownloadOne(remotePath, file->FilePath, file->FileSize, file->FileHash,
                             i + 1, totalFiles, progress, speed, 1, cancelCheck))
                return false;

            successfulDownloads.emplace_back(file->FilePath, file->FileHash);
        }

        FileVerifier::RecordInCacheBatch(successfulDownloads);

        if (progress)
            progress(1.0f, 1.0f);
        return true;
    }

    // Concurrent multi-file download pool
    std::atomic<size_t> nextFileIndex{ 0 };
    std::atomic<size_t> completedFiles{ 0 };
    std::atomic<bool> failed{ false };
    std::mutex callbackMutex;
    std::mutex cacheMutex;
    std::vector<float> workerProgress(numWorkers, 0.0f);

    std::vector<std::thread> workers;
    workers.reserve(numWorkers);

    for (int w = 0; w < numWorkers; ++w)
    {
        workers.emplace_back([&, workerId = w]()
        {
            while (!failed.load(std::memory_order_relaxed))
            {
                if (cancelCheck && cancelCheck())
                {
                    failed.store(true, std::memory_order_relaxed);
                    break;
                }

                const size_t index = nextFileIndex.fetch_add(1, std::memory_order_relaxed);
                if (index >= filesToUpdate.size())
                    break;

                const auto* file = filesToUpdate[index];
                std::string remotePath = file->FilePath;
                std::replace(remotePath.begin(), remotePath.end(), '\\', '/');

                if (message)
                {
                    const std::string::size_type separator = file->FilePath.find_last_of("/\\");
                    const std::string fileName = (separator == std::string::npos)
                        ? file->FilePath
                        : file->FilePath.substr(separator + 1);
                    std::lock_guard<std::mutex> lock(callbackMutex);
                    message(fileName);
                }

                auto fileProgressCallback = [&](float fileProgress, float)
                {
                    std::lock_guard<std::mutex> lock(callbackMutex);
                    workerProgress[workerId] = fileProgress;
                    if (progress)
                    {
                        const float maxWorkerProg = *std::max_element(workerProgress.begin(), workerProgress.end());
                        const float overall = std::min(
                            (static_cast<float>(completedFiles.load(std::memory_order_relaxed)) + fileProgress) /
                            static_cast<float>(totalFiles), 1.0f);
                        progress(maxWorkerProg, overall);
                    }
                };

                auto fileSpeedCallback = [&](double bytesPerSecond)
                {
                    std::lock_guard<std::mutex> lock(callbackMutex);
                    if (speed)
                        speed(bytesPerSecond);
                };

                const bool ok = DownloadOne(
                    remotePath,
                    file->FilePath,
                    file->FileSize,
                    file->FileHash,
                    static_cast<int>(index + 1),
                    totalFiles,
                    fileProgressCallback,
                    fileSpeedCallback,
                    numWorkers,
                    cancelCheck);

                if (!ok)
                {
                    failed.store(true, std::memory_order_relaxed);
                    break;
                }

                {
                    std::lock_guard<std::mutex> lock(cacheMutex);
                    successfulDownloads.emplace_back(file->FilePath, file->FileHash);
                }

                completedFiles.fetch_add(1, std::memory_order_relaxed);

                {
                    std::lock_guard<std::mutex> lock(callbackMutex);
                    workerProgress[workerId] = 0.0f;
                    if (progress)
                    {
                        const float overall = std::min(
                            static_cast<float>(completedFiles.load(std::memory_order_relaxed)) /
                            static_cast<float>(totalFiles), 1.0f);
                        progress(1.0f, overall);
                    }
                }
            }
        });
    }

    for (auto& worker : workers)
    {
        if (worker.joinable())
            worker.join();
    }

    if (!successfulDownloads.empty())
    {
        FileVerifier::RecordInCacheBatch(successfulDownloads);
    }

    if (failed.load(std::memory_order_relaxed) || (cancelCheck && cancelCheck()))
        return false;

    if (progress)
        progress(1.0f, 1.0f);
    return true;
}

bool UpdateInstaller::DownloadOne(const std::string& remotePath,
                                  const std::string& localPath,
                                  long long fileSize,
                                  const std::string& expectedHash,
                                  int fileIndex,
                                  int totalFiles,
                                  const ProgressCallback& progress,
                                  const SpeedCallback& speed,
                                  int numWorkers,
                                  CancelCallback cancelCheck) const
{
    DownloadManager::Options effective = options_;
    const auto policy = download_policy::ForSize(
        fileSize,
        1,
        options_.maxConnections);

    if (fileSize > 0)
    {
        effective.maxConnections = (numWorkers > 1) ? 1 : policy.connections;
        effective.segmentSizeBytes = policy.segmentSizeBytes;
        effective.multiConnectionThresholdBytes =
            std::min(options_.multiConnectionThresholdBytes,
                     std::max(1LL, fileSize));
    }

    EndpointManager endpoints(hosts_, useSsl_, effective);
    return endpoints.Download(
        remotePath,
        localPath,
        [&](long long downloaded, long long contentLength)
        {
            const float fileProgress = contentLength > 0
                ? std::min(static_cast<float>(downloaded) / static_cast<float>(contentLength), 1.0f)
                : 1.0f;
            const float totalProgress = totalFiles > 0
                ? std::min((static_cast<float>(fileIndex - 1) + fileProgress) /
                           static_cast<float>(totalFiles), 1.0f)
                : 1.0f;

            if (progress)
                progress(fileProgress, totalProgress);
        },
        speed,
        expectedHash,
        fileSize,
        cancelCheck);
}

bool UpdateInstaller::EnsureDirectory(const std::string& directory)
{
    if (directory.empty())
        return true;

    std::error_code error;
    std::filesystem::create_directories(directory, error);
    return !error && std::filesystem::is_directory(directory, error) && !error;
}

std::string UpdateInstaller::DirectoryFromPath(const std::string& path)
{
    const std::string::size_type separator = path.find_last_of("/\\");
    return separator == std::string::npos ? std::string{} : path.substr(0, separator);
}
