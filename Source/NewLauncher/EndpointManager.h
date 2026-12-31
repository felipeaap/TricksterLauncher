#pragma once

#include <string>
#include <vector>

#include "DownloadManager.h"

class EndpointManager
{
public:
    EndpointManager(std::vector<std::string> hosts,
                    bool useSsl,
                    DownloadManager::Options options = {});

    bool Fetch(const std::string& path, std::string& outBody) const;

    /// A body fetched before, with the host that served it and its validators.
    struct CachedBody
    {
        std::string host;
        DownloadManager::Validators validators;
        std::string body;
    };
    /// Like Fetch, but asks the host that served `cache` whether it changed:
    /// on 304 the cached body is returned without downloading it again.
    /// `cache` is updated whenever a new body arrives.
    bool FetchCached(const std::string& path, CachedBody& cache, std::string& outBody) const;
    std::string Get(const std::string& path) const;
    bool Download(const std::string& remotePath,
                  const std::string& localPath,
                  DownloadManager::ProgressCallback progress = {},
                  DownloadManager::SpeedCallback speed = {},
                  const std::string& expectedHash = {},
                  long long knownSize = -1,
                  DownloadManager::CancelCallback cancelCheck = {},
                  const std::string& unpackedHash = {}) const;

private:
    std::vector<std::string> hosts_;
    bool useSsl_;
    DownloadManager::Options options_;
};
