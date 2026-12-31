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

    /// HTTP validators of a body fetched before (ETag / Last-Modified).
    struct Validators
    {
        std::string etag;
        std::string lastModified;
        bool Empty() const { return etag.empty() && lastModified.empty(); }
    };
    enum class FetchStatus { Failed, Fetched, NotModified };

    DownloadManager(std::string host, bool useSsl, Options options = {});

    bool Fetch(const std::string& path, std::string& outBody) const;
    /// Conditional GET: NotModified (304, no body) when the validators still
    /// match; Fetched (200) fills outBody and replaces the validators.
    FetchStatus FetchIfChanged(const std::string& path, Validators& validators, std::string& outBody) const;
    std::string Get(const std::string& path) const;
    /// With unpackedHash, the remote file is a zstd copy (expectedHash and knownSize are
    /// of the copy) and localPath receives what is inside it, once it has that hash.
    bool Download(const std::string& remotePath,
                  const std::string& localPath,
                  ProgressCallback progress = {},
                  SpeedCallback speed = {},
                  ErrorCallback errorCallback = {},
                  const std::string& expectedHash = {},
                  long long knownSize = -1,
                  CancelCallback cancelCheck = {},
                  const std::string& unpackedHash = {}) const;

    static void CleanTemporaryFiles(const std::string& localPath);

    /// "?h=<first 16 hex chars of the hash>" so each published version of a file has
    /// its own CDN cache key; empty when there is no usable hash.
    static std::string CacheBustingQuery(const std::string& expectedHash);

private:
    std::string CombinePath(const std::string& path) const;

    std::string host_;
    std::string cleanHost_;
    int port_ = 80;
    std::string basePath_;
    bool useSsl_;
    Options options_;
};
