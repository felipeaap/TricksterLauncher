#pragma once

#include <atomic>
#include <mutex>
#include <string>
#include <vector>

enum class ServerStatus
{
    Unknown = 0,
    Online = 1,
    Maintenance = 2,
    Offline = 3
};

/// Saved account as shown in the UI (never carries the password).
struct SavedAccountInfo
{
    std::string id;
    std::string nickname;
    bool hasPassword = false;
    bool isRunning = false;   ///< A game client opened by this launcher is running with this account.
};

/// Snapshot of the state passed directly to the view for rendering.
struct LauncherViewState
{
    float fileProgress = 0.0f;
    float totalProgress = 0.0f;
    std::string fileString;
    std::string statusHint;       ///< What the player can check after a failure (empty = none).
    std::string statusDetail;     ///< Technical cause of that failure (tooltip / support).
    bool canRetryNow = false;     ///< Show "Retry now": the update check failed and will retry.
    std::string speedString;
    bool isGameEnabled = false;
    bool isCheckEnabled = false;
    bool isOptionEnabled = false;
    bool isMaintenance = false;
    ServerStatus serverStatus = ServerStatus::Unknown;
    std::string authErrorText;
    bool isAuthenticating = false;

    // Detailed download progress (byte based, all workers combined)
    long long bytesDone = 0;
    long long bytesTotal = 0;
    int filesDone = 0;
    int filesTotal = 0;
    double bytesPerSecond = 0.0;
    double etaSeconds = -1.0;
    bool isDownloading = false;
    bool isPaused = false;
    bool progressIndeterminate = false;
    int retryCountdown = 0;       ///< Seconds until automatic retry after a network error (0 = none).
    int runningClients = 0;       ///< Game clients started by this launcher still running.
    int verifiedVersion = 0;      ///< Manifest version the client was last verified against (0 = not verified).
    int verifiedFiles = 0;

    std::vector<SavedAccountInfo> accounts;
    int accountsRevision = 0;     ///< Bumps whenever the account list changes.
};

/// Shared launcher state written by worker/presenter threads and read by the render thread.
namespace LauncherState
{
    /// Per-file verification/download progress [0.0, 1.0].
    extern std::atomic<float> fileProgress;

    /// Overall update progress [0.0, 1.0].
    extern std::atomic<float> totalProgress;

    /// Protects fileString.
    extern std::mutex fileStringMutex;

    /// Human-readable current file name displayed on the splash screen.
    extern std::string fileString;

    /// Hint and technical detail shown under the status after a failure (fileStringMutex).
    extern std::string statusHint;
    extern std::string statusDetail;
    extern std::atomic<bool> canRetryNow;

    /// Protects speedString.
    extern std::mutex speedStringMutex;

    /// Human-readable download speed string, e.g. "1.2 MB/s".
    extern std::string speedString;

    /// Button enabled states
    extern std::atomic<bool> isGameEnabled;
    extern std::atomic<bool> isCheckEnabled;
    extern std::atomic<bool> isOptionEnabled;
    extern std::atomic<bool> isMaintenance;
    extern std::atomic<ServerStatus> serverStatus;

    /// Protects authErrorText.
    extern std::mutex authErrorMutex;
    extern std::string authErrorText;
    extern std::atomic<bool> isAuthenticating;

    extern std::atomic<long long> bytesDone;
    extern std::atomic<long long> bytesTotal;
    extern std::atomic<int> filesDone;
    extern std::atomic<int> filesTotal;
    extern std::atomic<double> bytesPerSecond;
    extern std::atomic<double> etaSeconds;
    extern std::atomic<bool> isDownloading;
    extern std::atomic<bool> isPaused;
    extern std::atomic<bool> progressIndeterminate;
    extern std::atomic<int> retryCountdown;
    extern std::atomic<int> runningClients;
    extern std::atomic<int> verifiedVersion;
    extern std::atomic<int> verifiedFiles;

    extern std::mutex accountsMutex;
    extern std::vector<SavedAccountInfo> accounts;
    extern std::atomic<int> accountsRevision;
    void SetAccounts(std::vector<SavedAccountInfo> list);

    /// Resets every progress field (call on each phase change).
    void ResetProgress();

    /// Obtains a consistent snapshot for the view layer.
    LauncherViewState GetSnapshot();

    /// Convenience helpers
    void SetProgress(float fileProg, float totalProg);
    void SetStatus(const std::string& status);
    /// Sets (or, with empty strings, clears) the failure hint and its technical detail.
    void SetStatusHint(const std::string& hint, const std::string& detail);
    void SetSpeed(const std::string& speed);
    void SetButtons(bool game, bool check, bool option);
    void SetMaintenance(bool maintenance);
    void SetServerStatus(ServerStatus status);
    void SetAuthError(const std::string& error);
    void SetAuthenticating(bool authenticating);
}
