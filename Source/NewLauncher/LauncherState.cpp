#include "LauncherState.h"

namespace LauncherState
{
    std::atomic<float> fileProgress{ 0.0f };
    std::atomic<float> totalProgress{ 0.0f };
    std::mutex fileStringMutex;
    std::string fileString;
    std::string statusHint;
    std::string statusDetail;
    std::atomic<bool> canRetryNow{ false };
    std::mutex speedStringMutex;
    std::string speedString;

    std::atomic<bool> isGameEnabled{ false };
    std::atomic<bool> isCheckEnabled{ false };
    std::atomic<bool> isOptionEnabled{ false };
    std::atomic<bool> isMaintenance{ false };
    std::atomic<ServerStatus> serverStatus{ ServerStatus::Unknown };
    std::mutex authErrorMutex;
    std::string authErrorText;
    std::atomic<bool> isAuthenticating{ false };

    std::atomic<long long> bytesDone{ 0 };
    std::atomic<long long> bytesTotal{ 0 };
    std::atomic<int> filesDone{ 0 };
    std::atomic<int> filesTotal{ 0 };
    std::atomic<double> bytesPerSecond{ 0.0 };
    std::atomic<double> etaSeconds{ -1.0 };
    std::atomic<bool> isDownloading{ false };
    std::atomic<bool> isPaused{ false };
    std::atomic<bool> progressIndeterminate{ false };
    std::atomic<int> retryCountdown{ 0 };
    std::atomic<int> runningClients{ 0 };
    std::atomic<int> verifiedVersion{ 0 };
    std::atomic<int> verifiedFiles{ 0 };
    std::mutex accountsMutex;
    std::vector<SavedAccountInfo> accounts;
    std::atomic<int> accountsRevision{ 0 };

    void SetAccounts(std::vector<SavedAccountInfo> list)
    {
        {
            std::lock_guard<std::mutex> lock(accountsMutex);
            accounts = std::move(list);
        }
        accountsRevision.fetch_add(1, std::memory_order_release);
    }

    void ResetProgress()
    {
        fileProgress.store(0.0f, std::memory_order_relaxed);
        totalProgress.store(0.0f, std::memory_order_relaxed);
        bytesDone.store(0, std::memory_order_relaxed);
        bytesTotal.store(0, std::memory_order_relaxed);
        filesDone.store(0, std::memory_order_relaxed);
        filesTotal.store(0, std::memory_order_relaxed);
        bytesPerSecond.store(0.0, std::memory_order_relaxed);
        etaSeconds.store(-1.0, std::memory_order_relaxed);
        progressIndeterminate.store(false, std::memory_order_relaxed);
        retryCountdown.store(0, std::memory_order_relaxed);
        std::lock_guard<std::mutex> lock(speedStringMutex);
        speedString.clear();
    }

    LauncherViewState GetSnapshot()
    {
        LauncherViewState state;
        state.fileProgress = fileProgress.load(std::memory_order_relaxed);
        state.totalProgress = totalProgress.load(std::memory_order_relaxed);

        {
            std::lock_guard<std::mutex> lock(fileStringMutex);
            state.fileString = fileString;
            state.statusHint = statusHint;
            state.statusDetail = statusDetail;
        }
        state.canRetryNow = canRetryNow.load(std::memory_order_relaxed);

        {
            std::lock_guard<std::mutex> lock(speedStringMutex);
            state.speedString = speedString;
        }

        state.isGameEnabled = isGameEnabled.load(std::memory_order_relaxed);
        state.isCheckEnabled = isCheckEnabled.load(std::memory_order_relaxed);
        state.isOptionEnabled = isOptionEnabled.load(std::memory_order_relaxed);
        state.isMaintenance = isMaintenance.load(std::memory_order_relaxed);
        state.serverStatus = serverStatus.load(std::memory_order_relaxed);
        state.isAuthenticating = isAuthenticating.load(std::memory_order_relaxed);

        {
            std::lock_guard<std::mutex> lock(authErrorMutex);
            state.authErrorText = authErrorText;
        }

        state.bytesDone = bytesDone.load(std::memory_order_relaxed);
        state.bytesTotal = bytesTotal.load(std::memory_order_relaxed);
        state.filesDone = filesDone.load(std::memory_order_relaxed);
        state.filesTotal = filesTotal.load(std::memory_order_relaxed);
        state.bytesPerSecond = bytesPerSecond.load(std::memory_order_relaxed);
        state.etaSeconds = etaSeconds.load(std::memory_order_relaxed);
        state.isDownloading = isDownloading.load(std::memory_order_relaxed);
        state.isPaused = isPaused.load(std::memory_order_relaxed);
        state.progressIndeterminate = progressIndeterminate.load(std::memory_order_relaxed);
        state.retryCountdown = retryCountdown.load(std::memory_order_relaxed);
        state.runningClients = runningClients.load(std::memory_order_relaxed);
        state.verifiedVersion = verifiedVersion.load(std::memory_order_relaxed);
        state.verifiedFiles = verifiedFiles.load(std::memory_order_relaxed);
        state.accountsRevision = accountsRevision.load(std::memory_order_acquire);
        {
            std::lock_guard<std::mutex> lock(accountsMutex);
            state.accounts = accounts;
        }

        return state;
    }

    void SetProgress(float fileProg, float totalProg)
    {
        fileProgress.store(fileProg, std::memory_order_relaxed);
        totalProgress.store(totalProg, std::memory_order_relaxed);
    }

    void SetStatus(const std::string& status)
    {
        std::lock_guard<std::mutex> lock(fileStringMutex);
        fileString = status;
    }

    void SetStatusHint(const std::string& hint, const std::string& detail)
    {
        std::lock_guard<std::mutex> lock(fileStringMutex);
        statusHint = hint;
        statusDetail = detail;
    }

    void SetSpeed(const std::string& speed)
    {
        std::lock_guard<std::mutex> lock(speedStringMutex);
        speedString = speed;
    }

    void SetButtons(bool game, bool check, bool option)
    {
        isGameEnabled.store(game, std::memory_order_relaxed);
        isCheckEnabled.store(check, std::memory_order_relaxed);
        isOptionEnabled.store(option, std::memory_order_relaxed);
    }

    void SetMaintenance(bool maintenance)
    {
        isMaintenance.store(maintenance, std::memory_order_relaxed);
    }

    void SetServerStatus(ServerStatus status)
    {
        serverStatus.store(status, std::memory_order_relaxed);
    }

    void SetAuthError(const std::string& error)
    {
        std::lock_guard<std::mutex> lock(authErrorMutex);
        authErrorText = error;
    }

    void SetAuthenticating(bool authenticating)
    {
        isAuthenticating.store(authenticating, std::memory_order_relaxed);
    }
}
