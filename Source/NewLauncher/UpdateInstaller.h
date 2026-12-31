#pragma once

#include <functional>
#include <string>
#include <vector>

#include "DownloadManager.h"
#include "UpdateTypes.h"

/// Aggregated, byte-based progress of an install run (all workers combined).
struct InstallProgress
{
    long long bytesDone = 0;     ///< Bytes already on disk for this run (incl. resumed .part data).
    long long bytesTotal = 0;    ///< Sum of manifest sizes; 0 when sizes are unknown.
    int filesDone = 0;
    int filesTotal = 0;
    float fraction = 0.0f;       ///< Monotonic overall progress [0,1].
    double bytesPerSecond = 0.0; ///< Smoothed network throughput across all workers.
    double etaSeconds = -1.0;    ///< -1 when unknown.
    bool sizeUnknown = false;    ///< True when no file in the run has a known size.
};

class UpdateInstaller
{
public:
    /// Legacy callback: (files fraction, overall byte fraction).
    using ProgressCallback = std::function<void(float fileProgress, float totalProgress)>;
    using MessageCallback = std::function<void(const std::string& fileName)>;
    using SpeedCallback = std::function<void(double bytesPerSecond)>;
    using CancelCallback = std::function<bool()>;
    using DetailedProgressCallback = std::function<void(const InstallProgress&)>;

    UpdateInstaller(std::vector<std::string> hosts,
                    bool useSsl,
                    DownloadManager::Options options = {});

    /// Downloads every file with ToUpdate == true.
    /// A failing file does not abort the others: failed files are retried in
    /// extra rounds at the end. Paths that completed are appended to
    /// completedPaths (if given), so a paused/cancelled run can resume later.
    bool Install(const std::vector<Arquivo>& files,
                 int updateCount,
                 ProgressCallback progress = {},
                 MessageCallback message = {},
                 SpeedCallback speed = {},
                 CancelCallback cancelCheck = {},
                 DetailedProgressCallback detailed = {},
                 std::vector<std::string>* completedPaths = nullptr) const;

    static constexpr int kRetryRounds = 2;

private:
    static bool EnsureDirectory(const std::string& path);
    static std::string DirectoryFromPath(const std::string& path);

    /// packed: ask for the compressed copy. Only the first round does; a file that
    /// failed that way comes whole, as if the copy did not exist.
    bool DownloadOne(const Arquivo& file,
                     bool packed,
                     int numWorkers,
                     const DownloadManager::ProgressCallback& progress,
                     const CancelCallback& cancelCheck) const;

    std::vector<std::string> hosts_;
    bool useSsl_;
    DownloadManager::Options options_;
};
