#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <filesystem>
#include <future>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#include <windows.h>

#include "AccountStore.h"
#include "EndpointManager.h"
#include "LauncherState.h"
#include "LauncherView.h"
#include "UpdateTypes.h"

class LauncherPresenter
{
public:
    LauncherPresenter();
    ~LauncherPresenter();

    LauncherPresenter(const LauncherPresenter&) = delete;
    LauncherPresenter& operator=(const LauncherPresenter&) = delete;

    void Initialize() noexcept;
    void Update() noexcept;
    void Shutdown() noexcept;

    LauncherViewEvents CreateViewEvents() noexcept;

    bool ShouldClose() const noexcept { return shouldClose_.load(std::memory_order_relaxed); }
    void RequestClose() noexcept { shouldClose_.store(true, std::memory_order_release); }

    void OnPlay() noexcept;
    void OnConnect(const std::string& account, const std::string& password, bool saveAccount, bool savePassword, bool multiClient = false) noexcept;
    void OnQuickLogin(const std::string& account) noexcept;
    void OnRemoveAccount(const std::string& account) noexcept;
    void OnForgetPassword(const std::string& account) noexcept;
    void OnCheckFiles() noexcept;
    void OnOption() noexcept;
    void OnExit() noexcept;
    void OnOpenLink(const std::string& url) noexcept;
    void OnPause() noexcept;
    void OnResume() noexcept;
    void OnCancelDownload() noexcept;
    void OnRetryNow() noexcept;

private:
    std::vector<std::string> GetEndpoints() const;
    bool FetchFromCDN(const std::string& path, std::string& outBody) const;
    std::string FetchFromCDN(const std::string& path) const;
    void CheckUpdatesAsync(bool isFullCheck);
    bool RunInstaller(std::vector<Arquivo>& files, int pendingUpdateCount);
    bool WaitWhilePaused();
    bool WaitBeforeRetry(int seconds);
    bool LaunchGame(const std::string& account = "", const std::string& password = "");
    void PublishAccounts();
    void PollClientProcesses();
    void RunSelfUpdate(const std::string& manifestBody, bool legacyFetched, std::string legacyHash);
    std::filesystem::path GetGamePath() const;

    /// Result of the check that runs right before every launch.
    enum class Preflight { UpToDate, NeedsUpdate, NeedsRepair, Maintenance, Unreachable };
    /// Fetches the newest signed manifest and confirms the local client (files and
    /// launcher) matches it. Cheap: size + cached hash, rehashing only changed files.
    Preflight CheckLatestBeforeLaunch();
    /// Background poll (every few minutes while idle) for a newly published manifest.
    void PollForNewVersion();
    /// The update check could not load a valid manifest: explain why and retry later.
    void ScheduleCheckRetry();
    /// Counts down a scheduled retry on the UI thread and starts it when due.
    void TickCheckRetry();

    std::thread workerThread_;
    std::atomic<bool> isWorkerDone_{ false };
    std::atomic<bool> isRunning_{ false };
    std::atomic<bool> isMaintenance_{ false };
    std::atomic<bool> cancelRequested_{ false };
    std::atomic<bool> pauseRequested_{ false };
    std::atomic<bool> downloadCancelled_{ false };
    std::mutex pauseMutex_;
    // Last manifest.json and its HTTP validators: unchanged manifests come back as a 304.
    mutable std::mutex manifestCacheMutex_;
    mutable EndpointManager::CachedBody manifestCache_;
    std::condition_variable pauseCv_;
    bool isVerifying_ = false;
    std::atomic<bool> shouldClose_{ false };

    std::atomic<bool> pendingAutoUpdate_{ false };   ///< Start an update on the next UI tick.
    std::atomic<size_t> installedManifestDigest_{ 0 }; ///< std::hash of the manifest last installed.
    std::future<size_t> versionPoll_;
    std::chrono::steady_clock::time_point nextVersionPoll_{};

    std::atomic<long long> checkRetryAtMs_{ 0 };  ///< steady_clock ms of the next automatic retry (0 = none).
    std::atomic<int> checkFailures_{ 0 };         ///< Failed update checks in a row (backoff).
    std::atomic<bool> checkRetryUnreachable_{ false }; ///< The scheduled retry follows a network failure.

    int localVersion_ = 0;
    int currentVersion_ = 0;
    int updateCount_ = 0;
    std::vector<Arquivo> fileList_;

    std::unique_ptr<AccountStore> accounts_;
    std::mutex clientsMutex_;
    struct ClientProcess
    {
        HANDLE handle = nullptr;
        std::string account;
    };
    std::vector<ClientProcess> clientProcesses_;
};
