#pragma once

#include <cstddef>
#include <functional>
#include <string>

class DownloadManager
{
public:
    using ProgressCallback = std::function<void(long long, long long)>;
    using SpeedCallback = std::function<void(double)>;
    using ErrorCallback = std::function<void(const std::string&)>;
    using CancelCallback = std::function<bool()>;

    struct Options
    {
        int maxRetries = 8;                ///< Tolerant of flaky connections.
        int connectionTimeoutSeconds = 10;
        int readTimeoutSeconds = 30;       ///< Stall detection: no bytes for this long -> reconnect.
        int retryDelayMilliseconds = 1000; ///< Exponential backoff base (capped at ~32x).
        int maxConnections = 4;            ///< Range connections for one large file.
        int parallelFiles = 12;            ///< Files downloaded at the same time.
        long long multiConnectionThresholdBytes = 8LL * 1024 * 1024;
        long long segmentSizeBytes = 4LL * 1024 * 1024;
    };

    DownloadManager(std::string host, bool useSsl, Options options = {});

    bool Fetch(const std::string& path, std::string& outBody) const;
    std::string Get(const std::string& path) const;
    bool Download(const std::string& remotePath,
                  const std::string& localPath,
                  ProgressCallback progress = {},
                  SpeedCallback speed = {},
                  ErrorCallback errorCallback = {},
                  const std::string& expectedHash = {},
                  long long knownSize = -1,
                  CancelCallback cancelCheck = {}) const;

    static void CleanTemporaryFiles(const std::string& localPath);

private:
    std::string CombinePath(const std::string& path) const;

    std::string host_;
    std::string cleanHost_;
    int port_ = 80;
    std::string basePath_;
    bool useSsl_;
    Options options_;
};
