#include "EndpointManager.h"

#include <chrono>
#include <filesystem>
#include <iostream>
#include <utility>

#include "DownloadTelemetry.h"
#include "Logger.h"


EndpointManager::EndpointManager(std::vector<std::string> hosts,
                                 bool useSsl,
                                 DownloadManager::Options options)
    : hosts_(std::move(hosts)), useSsl_(useSsl), options_(options)
{
}

bool EndpointManager::Fetch(const std::string& path, std::string& outBody) const
{
    const auto rankedHosts = download_telemetry::GetRankedHosts(hosts_);
    for (const auto& host : rankedHosts)
    {
        if (host.empty())
            continue;

        DownloadManager manager(host, useSsl_, options_);
        if (manager.Fetch(path, outBody))
            return true;
    }

    outBody.clear();
    return false;
}

bool EndpointManager::FetchCached(const std::string& path, CachedBody& cache, std::string& outBody) const
{
    const auto rankedHosts = download_telemetry::GetRankedHosts(hosts_);
    for (const auto& host : rankedHosts)
    {
        if (host.empty())
            continue;

        // Validators only mean something to the host that issued them.
        DownloadManager::Validators validators;
        if (host == cache.host && !cache.body.empty())
            validators = cache.validators;

        DownloadManager manager(host, useSsl_, options_);
        switch (manager.FetchIfChanged(path, validators, outBody))
        {
        case DownloadManager::FetchStatus::NotModified:
            outBody = cache.body;
            return true;
        case DownloadManager::FetchStatus::Fetched:
            cache.host = host;
            cache.validators = validators;
            cache.body = outBody;
            return true;
        case DownloadManager::FetchStatus::Failed:
            break;
        }
    }

    outBody.clear();
    return false;
}

std::string EndpointManager::Get(const std::string& path) const
{
    std::string result;
    Fetch(path, result);
    return result;
}

bool EndpointManager::Download(const std::string& remotePath,
                               const std::string& localPath,
                               DownloadManager::ProgressCallback progress,
                               DownloadManager::SpeedCallback speed,
                               const std::string& expectedHash,
                               long long knownSize,
                               DownloadManager::CancelCallback cancelCheck,
                               const std::string& unpackedHash) const
{
    const auto rankedHosts = download_telemetry::GetRankedHosts(hosts_);
    for (const auto& host : rankedHosts)
    {
        if (host.empty())
            continue;

        if (cancelCheck && cancelCheck())
            return false;

        DownloadManager manager(host, useSsl_, options_);
        const bool success = manager.Download(
            remotePath,
            localPath,
            progress,
            speed,
            [host](const std::string& err)
            {
                Logger::LogError("[" + host + "] " + err);
                std::cerr << "EndpointManager Error: [" << host << "] " << err << std::endl;
            },
            expectedHash,
            knownSize,
            cancelCheck,
            unpackedHash);

        if (success)
            return true;

        if (cancelCheck && cancelCheck())
            return false;
    }

    // Do NOT delete .part on network disconnection or mirror timeout —
    // preserve partial bytes to allow seamless resumption later.
    return false;
}

