#include "UpdateInstaller.h"

#include <algorithm>
#include <atomic>
#include <chrono>
#include <filesystem>
#include <mutex>
#include <thread>
#include <utility>

#include "DownloadPolicy.h"
#include "EndpointManager.h"
#include "FileVerifier.h"
#include "Logger.h"
#include "ManifestManager.h"

namespace
{
std::string FileNameOf(const std::string& path)
{
    const std::string::size_type separator = path.find_last_of("/\\");
    return separator == std::string::npos ? path : path.substr(separator + 1);
}

/// Thread-safe aggregation of progress from all download workers.
class ProgressTracker
{
public:
    ProgressTracker(const std::vector<const Arquivo*>& files,
                    UpdateInstaller::ProgressCallback legacy,
                    UpdateInstaller::SpeedCallback speed,
                    UpdateInstaller::DetailedProgressCallback detailed)
        : files_(files)
        , legacy_(std::move(legacy))
        , speed_(std::move(speed))
        , detailed_(std::move(detailed))
        , current_(files.size(), 0)
        , lastSeen_(files.size(), -1)
    {
        for (const auto* file : files_)
            bytesTotal_ += (std::max)(0LL, file->DownloadSize());
        sampleTime_ = std::chrono::steady_clock::now();
    }

    void OnBytes(size_t index, long long downloaded)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        if (lastSeen_[index] < 0)
        {
            // First report may include bytes resumed from a .part file:
            // they count as done but not as network throughput.
            lastSeen_[index] = downloaded;
        }
        else if (downloaded > lastSeen_[index])
        {
            networkBytes_ += downloaded - lastSeen_[index];
            lastSeen_[index] = downloaded;
        }
        else
        {
            lastSeen_[index] = downloaded; // segment restarted
        }

        const long long size = files_[index]->DownloadSize();
        current_[index] = size > 0 ? (std::min)(downloaded, size) : 0;
        EmitLocked(false);
    }

    void OnFileDone(size_t index)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        completedBytes_ += (std::max)(0LL, files_[index]->DownloadSize());
        current_[index] = 0;
        lastSeen_[index] = -1;
        ++filesDone_;
        EmitLocked(true);
    }

    void OnFileFailed(size_t index)
    {
        std::lock_guard<std::mutex> lock(mutex_);
        current_[index] = 0;
        lastSeen_[index] = -1;
        EmitLocked(true);
    }

    void Finish()
    {
        std::lock_guard<std::mutex> lock(mutex_);
        filesDone_ = static_cast<int>(files_.size());
        completedBytes_ = bytesTotal_;
        std::fill(current_.begin(), current_.end(), 0);
        maxFraction_ = 1.0f;
        EmitLocked(true);
    }

private:
    void EmitLocked(bool force)
    {
        const auto now = std::chrono::steady_clock::now();

        // Throughput: exponential moving average sampled every 500 ms.
        const double dt = std::chrono::duration<double>(now - sampleTime_).count();
        if (dt >= 0.5)
        {
            const double instant = static_cast<double>(networkBytes_ - sampleBytes_) / dt;
            emaSpeed_ = hasSpeed_ ? (0.3 * instant + 0.7 * emaSpeed_) : instant;
            hasSpeed_ = true;
            sampleBytes_ = networkBytes_;
            sampleTime_ = now;
        }

        if (!force && now - lastEmit_ < std::chrono::milliseconds(33))
            return;
        lastEmit_ = now;

        InstallProgress p;
        p.filesTotal = static_cast<int>(files_.size());
        p.filesDone = filesDone_;
        p.bytesTotal = bytesTotal_;
        p.bytesDone = completedBytes_;
        for (long long c : current_)
            p.bytesDone += c;
        p.bytesDone = (std::min)(p.bytesDone, bytesTotal_);
        p.sizeUnknown = (bytesTotal_ <= 0);

        float fraction = p.sizeUnknown
            ? (p.filesTotal > 0 ? static_cast<float>(p.filesDone) / static_cast<float>(p.filesTotal) : 1.0f)
            : static_cast<float>(static_cast<double>(p.bytesDone) / static_cast<double>(bytesTotal_));
        fraction = (std::clamp)(fraction, 0.0f, 1.0f);
        maxFraction_ = (std::max)(maxFraction_, fraction); // never goes backwards
        p.fraction = maxFraction_;

        p.bytesPerSecond = emaSpeed_;
        if (!p.sizeUnknown && emaSpeed_ > 1.0)
            p.etaSeconds = static_cast<double>(bytesTotal_ - p.bytesDone) / emaSpeed_;

        const float filesFraction = p.filesTotal > 0
            ? static_cast<float>(p.filesDone) / static_cast<float>(p.filesTotal)
            : 1.0f;

        if (legacy_)
            legacy_(filesFraction, p.fraction);
        if (speed_ && hasSpeed_)
            speed_(emaSpeed_);
        if (detailed_)
            detailed_(p);
    }

    const std::vector<const Arquivo*>& files_;
    UpdateInstaller::ProgressCallback legacy_;
    UpdateInstaller::SpeedCallback speed_;
    UpdateInstaller::DetailedProgressCallback detailed_;

    std::mutex mutex_;
    std::vector<long long> current_;
    std::vector<long long> lastSeen_;
    long long bytesTotal_ = 0;
    long long completedBytes_ = 0;
    long long networkBytes_ = 0;
    long long sampleBytes_ = 0;
    int filesDone_ = 0;
    float maxFraction_ = 0.0f;
    double emaSpeed_ = 0.0;
    bool hasSpeed_ = false;
    std::chrono::steady_clock::time_point sampleTime_;
    std::chrono::steady_clock::time_point lastEmit_{};
};
}

UpdateInstaller::UpdateInstaller(std::vector<std::string> hosts,
                                 bool useSsl,
                                 DownloadManager::Options options)
    : hosts_(std::move(hosts))
    , useSsl_(useSsl)
    , options_(options)
{
}

bool UpdateInstaller::Install(const std::vector<Arquivo>& files,
                              int updateCount,
                              ProgressCallback progress,
                              MessageCallback message,
                              SpeedCallback speed,
                              CancelCallback cancelCheck,
                              DetailedProgressCallback detailed,
                              std::vector<std::string>* completedPaths) const
{
    if (cancelCheck && cancelCheck())
        return false;

    std::vector<const Arquivo*> filesToUpdate;
    if (updateCount > 0)
    {
        filesToUpdate.reserve(static_cast<size_t>(updateCount));
        for (const auto& file : files)
        {
            if (file.ToUpdate)
                filesToUpdate.push_back(&file);
        }
    }

    if (filesToUpdate.empty())
    {
        if (progress)
            progress(1.0f, 1.0f);
        if (detailed)
        {
            InstallProgress done;
            done.fraction = 1.0f;
            detailed(done);
        }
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

    ProgressTracker tracker(filesToUpdate, progress, speed, detailed);

    std::mutex resultMutex;
    std::vector<std::pair<std::string, std::string>> successfulDownloads;
    successfulDownloads.reserve(filesToUpdate.size());

    // Largest files first: they start on several connections right away and the
    // many small files fill the remaining workers, so nothing big is left for the end.
    std::vector<size_t> pending(filesToUpdate.size());
    for (size_t i = 0; i < pending.size(); ++i)
        pending[i] = i;
    std::stable_sort(pending.begin(), pending.end(), [&](size_t a, size_t b)
    {
        return filesToUpdate[a]->DownloadSize() > filesToUpdate[b]->DownloadSize();
    });

    for (int round = 0; round <= kRetryRounds && !pending.empty(); ++round)
    {
        if (cancelCheck && cancelCheck())
            break;

        if (round > 0)
        {
            Logger::LogError("UpdateInstaller: retrying " + std::to_string(pending.size()) +
                             " failed file(s), round " + std::to_string(round));
            // Give a flaky connection a moment to recover before retrying
            // (5 s, 10 s with the default 1 s retry base).
            const auto waitUntil = std::chrono::steady_clock::now() +
                std::chrono::milliseconds(static_cast<long long>(options_.retryDelayMilliseconds) * 5 * round);
            while (std::chrono::steady_clock::now() < waitUntil)
            {
                if (cancelCheck && cancelCheck())
                    break;
                std::this_thread::sleep_for(std::chrono::milliseconds(100));
            }
        }

        // Retry rounds use fewer workers to go easy on a struggling connection.
        const int maxWorkers = round == 0 ? options_.parallelFiles : std::max(1, options_.parallelFiles / 4);
        const int numWorkers = std::max(1, std::min(static_cast<int>(pending.size()), maxWorkers));

        std::atomic<size_t> nextIndex{ 0 };
        std::vector<size_t> failedThisRound;

        auto workerFn = [&]()
        {
            while (true)
            {
                if (cancelCheck && cancelCheck())
                    return;

                const size_t slot = nextIndex.fetch_add(1, std::memory_order_relaxed);
                if (slot >= pending.size())
                    return;

                const size_t index = pending[slot];
                const Arquivo* file = filesToUpdate[index];

                if (message)
                {
                    std::lock_guard<std::mutex> lock(resultMutex);
                    message(FileNameOf(file->FilePath));
                }

                const bool ok = DownloadOne(
                    *file,
                    round == 0 && !file->PackedHash.empty(),
                    numWorkers,
                    [&tracker, index](long long downloaded, long long)
                    {
                        tracker.OnBytes(index, downloaded);
                    },
                    cancelCheck);

                if (ok)
                {
                    tracker.OnFileDone(index);
                    std::lock_guard<std::mutex> lock(resultMutex);
                    successfulDownloads.emplace_back(file->FilePath, file->FileHash);
                    if (completedPaths)
                        completedPaths->push_back(file->FilePath);
                }
                else
                {
                    tracker.OnFileFailed(index);
                    std::lock_guard<std::mutex> lock(resultMutex);
                    failedThisRound.push_back(index);
                }
            }
        };

        if (numWorkers <= 1)
        {
            workerFn();
        }
        else
        {
            std::vector<std::thread> workers;
            workers.reserve(static_cast<size_t>(numWorkers));
            for (int w = 0; w < numWorkers; ++w)
                workers.emplace_back(workerFn);
            for (auto& worker : workers)
                worker.join();
        }

        // Files never started (cancelled mid-round) stay pending too.
        std::vector<size_t> stillPending = failedThisRound;
        for (size_t slot = nextIndex.load(); slot < pending.size(); ++slot)
            stillPending.push_back(pending[slot]);
        pending = std::move(stillPending);
    }

    if (!successfulDownloads.empty())
        FileVerifier::RecordInCacheBatch(successfulDownloads);

    if (!pending.empty() || (cancelCheck && cancelCheck()))
        return false;

    tracker.Finish();
    return true;
}

namespace
{
constexpr long long kSegmentedFileBytes = 16LL * 1024 * 1024;
}

bool UpdateInstaller::DownloadOne(const Arquivo& file,
                                  bool packed,
                                  int numWorkers,
                                  const DownloadManager::ProgressCallback& progress,
                                  const CancelCallback& cancelCheck) const
{
    std::string remotePath = file.FilePath;
    std::replace(remotePath.begin(), remotePath.end(), '\\', '/');

    DownloadManager::Options effective = options_;
    const long long size = packed ? file.PackedSize : file.FileSize;
    const auto policy = download_policy::ForSize(size, 1, options_.maxConnections);

    if (size > 0)
    {
        // Small files: one connection each (the parallelism comes from the workers).
        // Large files: split into ranges over several connections even while other
        // workers run, otherwise one big file on a single stream sets the finish time.
        const bool large = size >= kSegmentedFileBytes;
        effective.maxConnections = (large || numWorkers <= 1) ? policy.connections : 1;
        effective.segmentSizeBytes = policy.segmentSizeBytes;
        effective.multiConnectionThresholdBytes =
            std::min(options_.multiConnectionThresholdBytes, std::max(1LL, size));
    }

    EndpointManager endpoints(hosts_, useSsl_, effective);
    if (packed)
        return endpoints.Download("packed/" + file.FileHash + ".zst", file.FilePath, progress, {},
                                  file.PackedHash, file.PackedSize, cancelCheck, file.FileHash);

    return endpoints.Download(
        remotePath,
        file.FilePath,
        progress,
        {},
        file.FileHash,
        file.FileSize,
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
