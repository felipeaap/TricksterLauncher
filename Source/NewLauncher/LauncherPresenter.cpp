#include "LauncherPresenter.h"
#include "NetDiagnostics.h"

#include <algorithm>
#include <chrono>
#include <cstdio>
#include <future>
#define NOMINMAX
#include <windows.h>
#include <shellapi.h>

#include "AuthClient.h"
#include "Config.h"
#include "EndpointManager.h"
#include "FileVerifier.h"
#include "Integrity.h"
#include "GameLauncher.h"
#include "Language.h"
#include "LauncherState.h"
#include "LauncherUpdater.h"
#include "ManifestManager.h"
#include "Preflight.h"
#include "Logger.h"
#include "UpdateCoordinator.h"
#include "UpdateInstaller.h"
#include "VersionManager.h"

LauncherPresenter::LauncherPresenter() = default;

LauncherPresenter::~LauncherPresenter()
{
    Shutdown();
}

std::vector<std::string> LauncherPresenter::GetEndpoints() const
{
    std::vector<std::string> endpoints;
    if (!config::LauncherCDN.empty())
        endpoints.push_back(config::LauncherCDN);

    for (const auto& backup : config::LauncherCDNBackups)
    {
        if (!backup.empty() && std::find(endpoints.begin(), endpoints.end(), backup) == endpoints.end())
            endpoints.push_back(backup);
    }
    return endpoints;
}

bool LauncherPresenter::FetchFromCDN(const std::string& path, std::string& outBody) const
{
    EndpointManager endpoints(GetEndpoints(), config::IsCDNUsingSSL);
    if (path != "/manifest.json")
        return endpoints.Fetch(path, outBody);

    // The manifest is ~1.8 MB for the real client; ask first whether it changed.
    // A 304 hands back bytes that are still signature-checked by every parse.
    EndpointManager::CachedBody cache;
    {
        std::lock_guard<std::mutex> lock(manifestCacheMutex_);
        cache = manifestCache_;
    }
    if (!endpoints.FetchCached(path, cache, outBody))
        return false;
    std::lock_guard<std::mutex> lock(manifestCacheMutex_);
    manifestCache_ = std::move(cache);
    return true;
}

std::string LauncherPresenter::FetchFromCDN(const std::string& path) const
{
    std::string body;
    FetchFromCDN(path, body);
    return body;
}

std::filesystem::path LauncherPresenter::GetGamePath() const
{
    wchar_t buffer[MAX_PATH]{};
    GetModuleFileNameW(nullptr, buffer, MAX_PATH);
    return std::filesystem::path(buffer).parent_path();
}

void LauncherPresenter::Initialize() noexcept
{
    try
    {
        accounts_ = std::make_unique<AccountStore>(GetGamePath() / "LauncherData" / "accounts.json");
        accounts_->Load();
        if (accounts_->List().empty() && !config::SavedAccounts.empty())
        {
            // One-time migration of the legacy ID-only list from config.json
            accounts_->ImportIds(config::SavedAccounts);
            accounts_->Save();
        }
        PublishAccounts();
    }
    catch (...)
    {
        Logger::LogError("LauncherPresenter: failed to initialise account store");
    }

    LauncherState::SetServerStatus(ServerStatus::Unknown);
    LauncherState::SetStatus(lang::GetString("launcher_waiting_server"));
    LauncherState::SetSpeed("");
    LauncherState::SetProgress(0.0f, 0.0f);
    LauncherState::SetButtons(false, false, false);

    if (!isVerifying_)
    {
        CheckUpdatesAsync(false);
        isVerifying_ = true;
    }
}

void LauncherPresenter::Update() noexcept
{
    PollClientProcesses();

    // A newer version was found (before a launch or by the background poll):
    // update now. Play stays locked until the client matches the new manifest.
    if (pendingAutoUpdate_.load(std::memory_order_acquire) && !isRunning_.load(std::memory_order_acquire))
    {
        pendingAutoUpdate_.store(false, std::memory_order_release);
        isWorkerDone_.store(false, std::memory_order_release);
        CheckUpdatesAsync(false);
    }
    PollForNewVersion();
    TickCheckRetry();

    if (isWorkerDone_.load(std::memory_order_acquire))
    {
        const bool canPlay = !isMaintenance_;
        LauncherState::SetButtons(canPlay, true, true);
    }
    else if (!isRunning_.load(std::memory_order_acquire))
    {
        LauncherState::SetButtons(false, true, true);
    }
    else
    {
        LauncherState::SetButtons(false, false, false);
    }
}

void LauncherPresenter::Shutdown() noexcept
{
    cancelRequested_.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(pauseMutex_);
        pauseRequested_.store(false, std::memory_order_release);
    }
    pauseCv_.notify_all();
    if (workerThread_.joinable())
    {
        workerThread_.join();
    }

    std::lock_guard<std::mutex> lock(clientsMutex_);
    for (auto& client : clientProcesses_)
        CloseHandle(client.handle);
    clientProcesses_.clear();
}

void LauncherPresenter::PublishAccounts()
{
    if (!accounts_)
        return;
    std::vector<std::string> running;
    {
        std::lock_guard<std::mutex> lock(clientsMutex_);
        for (const auto& client : clientProcesses_)
            running.push_back(client.account);
    }
    std::vector<SavedAccountInfo> list;
    for (const auto& a : accounts_->List())
    {
        const bool isRunning = std::find(running.begin(), running.end(), a.id) != running.end();
        list.push_back({ a.id, a.nickname, a.HasPassword(), isRunning });
    }
    LauncherState::SetAccounts(std::move(list));
}

void LauncherPresenter::PollClientProcesses()
{
    bool changed = false;
    {
        std::lock_guard<std::mutex> lock(clientsMutex_);
        for (auto it = clientProcesses_.begin(); it != clientProcesses_.end();)
        {
            if (WaitForSingleObject(it->handle, 0) == WAIT_OBJECT_0)
            {
                CloseHandle(it->handle);
                it = clientProcesses_.erase(it);
                changed = true;
            }
            else
            {
                ++it;
            }
        }
        LauncherState::runningClients.store(static_cast<int>(clientProcesses_.size()), std::memory_order_relaxed);
    }
    if (changed)
        PublishAccounts();
}

LauncherViewEvents LauncherPresenter::CreateViewEvents() noexcept
{
    LauncherViewEvents events;
    events.onPlayClicked = [this]() { OnPlay(); };
    events.onConnectClicked = [this](const std::string& account, const std::string& password,
                                     bool saveAccount, bool savePassword, bool multiClient)
    {
        OnConnect(account, password, saveAccount, savePassword, multiClient);
    };
    events.onQuickLogin = [this](const std::string& account) { OnQuickLogin(account); };
    events.onAccountRemoved = [this](const std::string& account) { OnRemoveAccount(account); };
    events.onForgetPassword = [this](const std::string& account) { OnForgetPassword(account); };
    events.onMultiClientToggled = [](bool multiClient)
    {
        config::MultiClient = multiClient;
        config::Save(L"");
    };
    events.onCheckClicked = [this]() { OnCheckFiles(); };
    events.onOptionClicked = [this]() { OnOption(); };
    events.onExitClicked = [this]() { OnExit(); };
    events.onLinkClicked = [this](const std::string& url) { OnOpenLink(url); };
    events.onPauseClicked = [this]() { OnPause(); };
    events.onResumeClicked = [this]() { OnResume(); };
    events.onCancelClicked = [this]() { OnCancelDownload(); };
    events.onRetryClicked = [this]() { OnRetryNow(); };
    return events;
}

void LauncherPresenter::OnPlay() noexcept
{
    // Game start clicked - View will transition to login form
}

void LauncherPresenter::OnQuickLogin(const std::string& account) noexcept
{
    if (!accounts_)
        return;

    auto password = accounts_->GetPassword(account);
    if (!password.has_value() || password->empty())
    {
        // Blob from another Windows user/PC, or corrupted: ask for the password again.
        accounts_->ForgetPassword(account);
        accounts_->Save();
        PublishAccounts();
        LauncherState::SetAuthError(lang::GetString("launcher_saved_password_invalid"));
        return;
    }

    OnConnect(account, *password, true, true, config::MultiClient);
    SecureZeroMemory(password->data(), password->size());
}

void LauncherPresenter::OnRemoveAccount(const std::string& account) noexcept
{
    if (accounts_)
    {
        accounts_->Remove(account);
        accounts_->Save();
        PublishAccounts();
    }
    config::RemoveSavedAccount(account);
    config::Save(L"");
}

void LauncherPresenter::OnForgetPassword(const std::string& account) noexcept
{
    if (!accounts_)
        return;
    accounts_->ForgetPassword(account);
    accounts_->Save();
    PublishAccounts();
}

void LauncherPresenter::OnConnect(
    const std::string& account,
    const std::string& password,
    bool saveAccount,
    bool savePassword,
    bool multiClient) noexcept
{
    if (!isWorkerDone_.load(std::memory_order_acquire) || isMaintenance_)
    {
        return;
    }

    if (isRunning_.load(std::memory_order_acquire))
    {
        return;
    }

    if (account.empty() || password.empty())
    {
        LauncherState::SetAuthError("Please enter your account ID and password.");
        return;
    }

    if (account.find(',') != std::string::npos || password.find(',') != std::string::npos)
    {
        LauncherState::SetAuthError("Account ID and password cannot contain commas (,).");
        return;
    }

    if (workerThread_.joinable())
    {
        workerThread_.join();
    }

    isRunning_.store(true, std::memory_order_release);
    LauncherState::SetAuthenticating(true);
    LauncherState::SetAuthError("");
    LauncherState::SetStatusHint("", "");

    workerThread_ = std::thread([this, account, password, saveAccount, savePassword, multiClient]() mutable
    {
        try
        {
            // Never start a client that is not on the newest published version.
            LauncherState::SetStatus(lang::GetString("launcher_preflight_checking"));
            const Preflight preflight = CheckLatestBeforeLaunch();
            if (preflight != Preflight::UpToDate)
            {
                SecureZeroMemory(const_cast<char*>(password.data()), password.size());
                std::string message;
                switch (preflight)
                {
                case Preflight::NeedsUpdate:
                case Preflight::NeedsRepair:
                    message = lang::GetString(preflight == Preflight::NeedsRepair
                                                  ? "launcher_preflight_repair"
                                                  : "launcher_preflight_update");
                    isWorkerDone_.store(false, std::memory_order_release);
                    pendingAutoUpdate_.store(true, std::memory_order_release);
                    break;
                case Preflight::Maintenance:
                    message = lang::GetString("launcher_worker_maintenance");
                    isMaintenance_.store(true, std::memory_order_release);
                    LauncherState::SetMaintenance(true);
                    LauncherState::SetServerStatus(ServerStatus::Maintenance);
                    break;
                default:
                    // Nothing about the latest version is known: say so, and drop the seal.
                    message = lang::GetString("launcher_preflight_offline");
                    LauncherState::SetServerStatus(ServerStatus::Offline);
                    if (const auto report = net_diag::Last(); report.kind != net_diag::Failure::None)
                        LauncherState::SetStatusHint(lang::GetString(net_diag::HintKey(report)), net_diag::Describe(report));
                    LauncherState::verifiedVersion.store(0, std::memory_order_relaxed);
                    break;
                }
                Logger::LogError("Launch blocked by preflight: " + message);
                LauncherState::SetAuthError(message);
                LauncherState::SetStatus(message);
                LauncherState::SetAuthenticating(false);
                isRunning_.store(false, std::memory_order_release);
                return;
            }

            const auto authResponse = AuthClient::Authenticate(account, password);

            if (authResponse.result == AuthClient::AuthResult::Success)
            {
                // Save or clear Remember ID preference
                config::RememberAccount = saveAccount;
                config::MultiClient = multiClient;
                config::SavedAccount = saveAccount ? account : "";
                config::Save(L"");

                if (accounts_ && saveAccount)
                {
                    // Password is stored DPAPI-encrypted; unticking "save password" forgets it.
                    accounts_->Upsert(account, savePassword ? std::optional<std::string>(password)
                                                            : std::optional<std::string>(std::string()));
                    accounts_->Save();
                    PublishAccounts();
                }

                LauncherState::SetStatus("Launching game...");
                LauncherState::SetAuthenticating(false);
                isRunning_.store(false, std::memory_order_release);

                const bool launched = LaunchGame(account, password);
                SecureZeroMemory(const_cast<char*>(password.data()), password.size());

                if (launched)
                {
                    if (multiClient)
                    {
                        shouldClose_.store(false, std::memory_order_release);
                        LauncherState::SetStatus(lang::GetString("launcher_game_launched_multi"));
                        LauncherState::SetAuthError("");
                        LauncherState::SetButtons(true, true, true);
                    }
                    else
                    {
                        shouldClose_.store(true, std::memory_order_release);
                    }
                }
                else
                {
                    const std::string err = "Failed to launch game executable. Please check your antivirus or run Check Files.";
                    Logger::LogError("OnConnect: " + err);
                    LauncherState::SetAuthError(err);
                    LauncherState::SetStatus(err);
                    shouldClose_.store(false, std::memory_order_release);
                }
                return;
            }

            SecureZeroMemory(const_cast<char*>(password.data()), password.size());
            Logger::LogError("Authentication failed: " + authResponse.message);
            LauncherState::SetAuthError(authResponse.message);
            LauncherState::SetStatus(authResponse.message);
        }
        catch (const std::exception& ex)
        {
            SecureZeroMemory(const_cast<char*>(password.data()), password.size());
            Logger::LogError(std::string("Auth thread exception: ") + ex.what());
            LauncherState::SetAuthError("Failed to connect to authentication server.");
            LauncherState::SetStatus("Authentication error");
        }
        catch (...)
        {
            SecureZeroMemory(const_cast<char*>(password.data()), password.size());
            Logger::LogError("Auth thread unknown exception");
            LauncherState::SetAuthError("Unknown authentication error.");
            LauncherState::SetStatus("Authentication error");
        }

        LauncherState::SetAuthenticating(false);
        isRunning_.store(false, std::memory_order_release);
    });
}

LauncherPresenter::Preflight LauncherPresenter::CheckLatestBeforeLaunch()
{
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);

    net_diag::Reset();
    const preflight::Outcome outcome = preflight::Run(
        [this](const std::string& path, std::string& body) { return FetchFromCDN(path, body); },
        std::filesystem::path(exePath));
    // Always logged: it is the gate in front of every game start.
    Logger::LogError(preflight::Describe(outcome));

    switch (outcome.result)
    {
    case preflight::Result::Maintenance:
        return Preflight::Maintenance;
    case preflight::Result::Unreachable:
        return Preflight::Unreachable;
    case preflight::Result::NeedsUpdate:
        LauncherState::SetServerStatus(ServerStatus::Online);
        // Same version as installed and the same launcher: local files went missing or changed.
        return (!outcome.launcherOutdated && outcome.latestVersion == VersionManager::Load())
            ? Preflight::NeedsRepair
            : Preflight::NeedsUpdate;
    case preflight::Result::UpToDate:
        break;
    }

    // Confirmed against the newest manifest (restores the seal after an offline attempt).
    LauncherState::SetServerStatus(ServerStatus::Online);
    LauncherState::verifiedVersion.store(outcome.latestVersion, std::memory_order_relaxed);
    LauncherState::verifiedFiles.store(static_cast<int>(outcome.fileCount), std::memory_order_relaxed);
    return Preflight::UpToDate;
}

void LauncherPresenter::PollForNewVersion()
{
    using clock = std::chrono::steady_clock;

    if (versionPoll_.valid())
    {
        if (versionPoll_.wait_for(std::chrono::seconds(0)) != std::future_status::ready)
            return;
        const size_t digest = versionPoll_.get();
        const size_t installed = installedManifestDigest_.load(std::memory_order_acquire);
        if (digest != 0 && installed != 0 && digest != installed &&
            isWorkerDone_.load(std::memory_order_acquire) && !isRunning_.load(std::memory_order_acquire))
        {
            Logger::Log("A new version was published; updating.");
            LauncherState::SetStatus(lang::GetString("launcher_preflight_update"));
            pendingAutoUpdate_.store(true, std::memory_order_release);
        }
        return;
    }

    if (installedManifestDigest_.load(std::memory_order_acquire) == 0 ||
        !isWorkerDone_.load(std::memory_order_acquire) || isRunning_.load(std::memory_order_acquire) ||
        clock::now() < nextVersionPoll_)
        return;

    nextVersionPoll_ = clock::now() + std::chrono::minutes(5);
    versionPoll_ = std::async(std::launch::async, [this]() -> size_t
    {
        std::string body;
        if (!FetchFromCDN("/manifest.json", body) || body.empty())
            return 0;
        return std::hash<std::string>{}(body);
    });
}

void LauncherPresenter::OnCheckFiles() noexcept
{
    if (isRunning_.load(std::memory_order_acquire))
    {
        return;
    }
    checkRetryAtMs_.store(0, std::memory_order_release);
    LauncherState::SetButtons(false, false, false);
    CheckUpdatesAsync(true);
}

void LauncherPresenter::OnRetryNow() noexcept
{
    if (isRunning_.load(std::memory_order_acquire))
        return;
    checkRetryAtMs_.store(0, std::memory_order_release);
    LauncherState::SetButtons(false, false, false);
    CheckUpdatesAsync(false);
}

namespace
{
long long SteadyNowMs()
{
    return std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::steady_clock::now().time_since_epoch()).count();
}

std::string WithSeconds(std::string text, int seconds)
{
    const auto pos = text.find("{s}");
    if (pos != std::string::npos)
        text.replace(pos, 3, std::to_string(seconds));
    return text;
}
}

void LauncherPresenter::ScheduleCheckRetry()
{
    const net_diag::Report report = net_diag::Last();
    const bool unreachable = report.kind != net_diag::Failure::None;
    const int failures = checkFailures_.fetch_add(1, std::memory_order_acq_rel) + 1;
    // 10s, 20s, 40s, then every 60s: quick recovery from a blip, no hammering when offline.
    const int delaySeconds = (std::min)(60, 10 << (std::min)(failures - 1, 3));
    // Offline for hours must not fill the log: the first few failures, then every 10th.
    const bool logIt = failures <= 3 || failures % 10 == 0;

    if (unreachable)
    {
        LauncherState::SetStatusHint(lang::GetString(net_diag::HintKey(report)), net_diag::Describe(report));
        if (logIt)
            Logger::LogError("Update check failed (" + std::to_string(failures) + " in a row): " +
                         net_diag::Describe(report) + "; retrying in " + std::to_string(delaySeconds) + "s.");
    }
    else
    {
        // A manifest arrived but was rejected (signature, format): usually a publish in progress.
        LauncherState::SetStatusHint(lang::GetString("launcher_net_hint_server"), "manifest missing or invalid");
        if (logIt)
            Logger::LogError("Update check failed: manifest missing or invalid; retrying in " +
                         std::to_string(delaySeconds) + "s.");
    }
    checkRetryUnreachable_.store(unreachable, std::memory_order_release);
    LauncherState::canRetryNow.store(true, std::memory_order_relaxed);
    checkRetryAtMs_.store(SteadyNowMs() + delaySeconds * 1000LL, std::memory_order_release);
    LauncherState::SetStatus(WithSeconds(lang::GetString(unreachable ? "launcher_net_retry_in" : "launcher_check_retry_in"),
                                         delaySeconds));
}

void LauncherPresenter::TickCheckRetry()
{
    const long long due = checkRetryAtMs_.load(std::memory_order_acquire);
    if (due == 0 || isRunning_.load(std::memory_order_acquire))
        return;

    const long long remainingMs = due - SteadyNowMs();
    if (remainingMs > 0)
    {
        const int seconds = static_cast<int>((remainingMs + 999) / 1000);
        LauncherState::SetStatus(WithSeconds(
            lang::GetString(checkRetryUnreachable_.load(std::memory_order_acquire) ? "launcher_net_retry_in"
                                                                                   : "launcher_check_retry_in"),
            seconds));
        return;
    }

    checkRetryAtMs_.store(0, std::memory_order_release);
    CheckUpdatesAsync(false);
}

void LauncherPresenter::OnPause() noexcept
{
    if (!LauncherState::isDownloading.load(std::memory_order_acquire))
        return;
    pauseRequested_.store(true, std::memory_order_release);
}

void LauncherPresenter::OnResume() noexcept
{
    {
        std::lock_guard<std::mutex> lock(pauseMutex_);
        pauseRequested_.store(false, std::memory_order_release);
    }
    pauseCv_.notify_all();
}

void LauncherPresenter::OnCancelDownload() noexcept
{
    if (!LauncherState::isDownloading.load(std::memory_order_acquire))
        return;
    // Stops the current run; partial .part files are kept so the next
    // "Check Files" (or the next start) resumes where it stopped.
    downloadCancelled_.store(true, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(pauseMutex_);
        pauseRequested_.store(false, std::memory_order_release);
    }
    pauseCv_.notify_all();
}

void LauncherPresenter::OnOption() noexcept
{
    Logger::Log("LauncherPresenter: Options clicked -> Native GameSettings modal opened.");
}

void LauncherPresenter::OnExit() noexcept
{
    shouldClose_.store(true, std::memory_order_release);
}

void LauncherPresenter::OnOpenLink(const std::string& url) noexcept
{
    if (url.empty())
        return;

    std::string lowerUrl;
    lowerUrl.reserve(url.size());
    for (char c : url)
    {
        if (static_cast<unsigned char>(c) < 32 || c == 127)
        {
            Logger::LogError("Security: Blocked link containing control characters.");
            return;
        }
        lowerUrl.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));
    }

    if (lowerUrl.rfind("http://", 0) != 0 && lowerUrl.rfind("https://", 0) != 0)
    {
        Logger::LogError("Security: Blocked non-http(s) link: " + url);
        return;
    }

    const int len = MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, nullptr, 0);
    if (len > 0)
    {
        std::wstring wideUrl(len, L'\0');
        MultiByteToWideChar(CP_UTF8, 0, url.c_str(), -1, wideUrl.data(), len);
        ShellExecuteW(nullptr, L"open", wideUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL);
    }
}

bool LauncherPresenter::LaunchGame(const std::string& account, const std::string& password)
{
    GameLauncher::Options options;
    options.account = account;
    options.password = password;
    options.gameExecPath = config::GameExecName;

    GameLauncher launcher(options);
    const auto gamePath = GetGamePath();
    const auto resolved = GameLauncher::ResolveGamePath(gamePath, options.gameExecPath);

    std::error_code ec;
    if (!std::filesystem::exists(resolved, ec))
    {
        Logger::LogError("LaunchGame: Executable does not exist at " + resolved.string());
        return false;
    }

    HANDLE process = nullptr;
    const bool launched = launcher.Launch(gamePath, &process);
    SecureZeroMemory(options.password.data(), options.password.size());
    if (launched)
    {
        if (process)
        {
            {
                std::lock_guard<std::mutex> lock(clientsMutex_);
                clientProcesses_.push_back({ process, account });
                LauncherState::runningClients.store(static_cast<int>(clientProcesses_.size()), std::memory_order_relaxed);
            }
            PublishAccounts();
        }
        Logger::Log("LaunchGame: Game process created successfully for " + resolved.string());
        return true;
    }

    Logger::LogError("LaunchGame: Failed to launch game executable at " + resolved.string());
    return false;
}

void LauncherPresenter::RunSelfUpdate(const std::string& manifestBody,
                                      bool legacyFetched,
                                      std::string legacyHash)
{
    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    const std::filesystem::path launcherPath(exePath);

    // Clean leftover backup/temp files from previous updater runs
    std::error_code ec;
    const std::string exeName = launcherPath.filename().string();
    const std::filesystem::path downloadsDir = launcherPath.parent_path() / "LauncherData" / "downloads";
    for (const char* suffix : { ".new", ".new.part", ".new.part.meta", ".backup", ".bak" })
    {
        std::filesystem::remove(downloadsDir / (exeName + suffix), ec);
        ec.clear();
    }

    // Preferred: launcher hash comes from the signed manifest.
    std::string remoteHash;
    std::string remotePath;
    LauncherEntry entry;
    if (ManifestManager::ParseLauncherEntry(manifestBody, entry))
    {
        remoteHash = entry.Hash;
        remotePath = "/" + entry.Path;
    }
    else if (!config::ManifestRequireSignature && legacyFetched)
    {
        // Legacy fallback (unsigned launcher.txt) only when signatures are not enforced.
        legacyHash.erase(legacyHash.find_last_not_of(" \n\r\t") + 1);
        legacyHash.erase(0, legacyHash.find_first_not_of(" \n\r\t"));
        remoteHash = legacyHash;
        remotePath = "Splash.exe";
    }

    if (remoteHash.empty())
        return;

    LauncherUpdater updater(GetEndpoints(), config::IsCDNUsingSSL);
    updater.Update(launcherPath, remoteHash, remotePath, launcherPath.string());
}

void LauncherPresenter::CheckUpdatesAsync(bool isFullCheck)
{
    // isRunning_ is the only re-entry guard: a check must be able to start again after
    // a failed one (Verify button) or when a new version is published (auto-update).
    if (isRunning_.load(std::memory_order_acquire))
        return;

    if (workerThread_.joinable())
        workerThread_.join();

    isWorkerDone_.store(false, std::memory_order_release);
    isRunning_.store(true, std::memory_order_release);
    LauncherState::verifiedVersion.store(0, std::memory_order_relaxed); // badge only after this check passes
    checkRetryAtMs_.store(0, std::memory_order_release);
    LauncherState::canRetryNow.store(false, std::memory_order_relaxed);
    LauncherState::SetStatusHint("", "");
    net_diag::Reset();
    cancelRequested_.store(false, std::memory_order_release);
    pauseRequested_.store(false, std::memory_order_release);
    downloadCancelled_.store(false, std::memory_order_release);
    LauncherState::ResetProgress();

    workerThread_ = std::thread([this, isFullCheck]()
    {
        try
        {
            // Initial state: waiting for server response
            {
                std::lock_guard<std::mutex> lock(LauncherState::fileStringMutex);
                LauncherState::fileString = lang::GetString("launcher_waiting_server");
            }
            LauncherState::SetServerStatus(ServerStatus::Unknown);

            // Parallel Prefetch: Query maintenance status, launcher hash, and manifest concurrently
            auto futureMaint = std::async(std::launch::async, [this]() {
                std::string body;
                const bool fetched = FetchFromCDN("/maintenance.txt", body);
                return std::make_pair(fetched, std::move(body));
            });

            auto futureLauncher = std::async(std::launch::async, [this]() {
                std::string body;
                // launcher.txt is the unsigned legacy hash: only read when signatures are off.
                const bool fetched = !config::ManifestRequireSignature && FetchFromCDN("/launcher.txt", body);
                return std::make_pair(fetched, std::move(body));
            });

            auto futureManifest = std::async(std::launch::async, [this]() {
                std::string body;
                const bool fetched = FetchFromCDN("/manifest.json", body);
                return std::make_pair(fetched, std::move(body));
            });

            // 1. Process maintenance
            auto [maintenanceFetched, maintenanceResponse] = futureMaint.get();
            maintenanceResponse.erase(maintenanceResponse.find_last_not_of(" \n\r\t") + 1);
            maintenanceResponse.erase(0, maintenanceResponse.find_first_not_of(" \n\r\t"));

            const bool maint = (maintenanceResponse == "true");
            isMaintenance_.store(maint, std::memory_order_release);
            LauncherState::SetMaintenance(maint);

            if (maint)
            {
                LauncherState::SetServerStatus(ServerStatus::Maintenance);
                std::lock_guard<std::mutex> lock(LauncherState::fileStringMutex);
                LauncherState::fileString = lang::GetString("launcher_worker_maintenance");
                isWorkerDone_.store(true, std::memory_order_release);
                isRunning_.store(false, std::memory_order_release);
                return;
            }

            // 2. Self-update (hash taken from the signed manifest)
            auto [launcherFetched, remoteLauncherHash] = futureLauncher.get();
            auto [manifestFetched, manifestBody] = futureManifest.get();
            if (maintenanceFetched || launcherFetched || manifestFetched)
            {
                LauncherState::SetServerStatus(ServerStatus::Online);
                std::lock_guard<std::mutex> lock(LauncherState::fileStringMutex);
                LauncherState::fileString = lang::GetString("launcher_checking");
            }

            RunSelfUpdate(manifestBody, launcherFetched, remoteLauncherHash);

            // 3. Manifest & coordinator check
            {
                std::lock_guard<std::mutex> lock(LauncherState::fileStringMutex);
                LauncherState::fileString = lang::GetString("launcher_filelist_building");
            }

            UpdateCoordinator coordinator(
                [this, cachedManifest = manifestBody](const std::string& path)
                {
                    if (path == "/manifest.json" && !cachedManifest.empty())
                    {
                        return cachedManifest;
                    }
                    std::string body;
                    if (FetchFromCDN(path, body))
                    {
                        if (LauncherState::serverStatus.load(std::memory_order_relaxed) == ServerStatus::Unknown &&
                            !isMaintenance_.load(std::memory_order_acquire))
                        {
                            LauncherState::SetServerStatus(ServerStatus::Online);
                        }
                        return body;
                    }
                    return std::string();
                },
                [](const std::string& fileName)
                {
                    std::lock_guard<std::mutex> lock(LauncherState::fileStringMutex);
                    LauncherState::fileString = lang::GetString("splash_check") + fileName;
                },
                [](float fileProgress, float totalProgress)
                {
                    LauncherState::fileProgress.store(fileProgress, std::memory_order_relaxed);
                    LauncherState::totalProgress.store(totalProgress, std::memory_order_relaxed);
                });

            LauncherState::ResetProgress();
            localVersion_ = VersionManager::Load();

            coordinator.Check(
                fileList_,
                isFullCheck,
                localVersion_,
                currentVersion_,
                updateCount_);

            if (cancelRequested_.load(std::memory_order_acquire))
            {
                isWorkerDone_.store(false, std::memory_order_release);
                isRunning_.store(false, std::memory_order_release);
                return;
            }

            // No valid signed manifest means nothing was verified: never unlock Play.
            if (fileList_.empty())
            {
                ScheduleCheckRetry(); // logs why; Play stays locked
                isWorkerDone_.store(false, std::memory_order_release);
                isRunning_.store(false, std::memory_order_release);
                return;
            }

            // If no endpoint response was ever received, server status remains Unknown
            if (LauncherState::serverStatus.load(std::memory_order_relaxed) == ServerStatus::Unknown)
            {
                LauncherState::SetServerStatus(ServerStatus::Offline);
                std::lock_guard<std::mutex> lock(LauncherState::fileStringMutex);
                LauncherState::fileString = lang::GetString("launcher_update_check_fail");
                isWorkerDone_.store(false, std::memory_order_release);
                isRunning_.store(false, std::memory_order_release);
                return;
            }

            if (updateCount_ > 0 && GameLauncher::IsGameRunning())
            {
                std::lock_guard<std::mutex> lock(LauncherState::fileStringMutex);
                LauncherState::fileString = lang::GetString("launcher_game_running");
                Logger::LogError("CheckUpdatesAsync: Cannot apply updates because game is currently running.");
                isWorkerDone_.store(false, std::memory_order_release);
                isRunning_.store(false, std::memory_order_release);
                return;
            }

            const bool success = RunInstaller(fileList_, updateCount_);
            if (success)
            {
                VersionManager::Save(currentVersion_);
                installedManifestDigest_.store(std::hash<std::string>{}(manifestBody), std::memory_order_release);
                LauncherState::verifiedVersion.store(currentVersion_, std::memory_order_relaxed);
                LauncherState::verifiedFiles.store(static_cast<int>(fileList_.size()), std::memory_order_relaxed);
                nextVersionPoll_ = std::chrono::steady_clock::now() + std::chrono::minutes(5);
                LauncherState::SetAuthError(""); // drop a "new version, updating..." notice
            }
            checkFailures_.store(0, std::memory_order_release);
            isWorkerDone_.store(success, std::memory_order_release);
            isRunning_.store(false, std::memory_order_release);
        }
        catch (const std::exception& ex)
        {
            Logger::LogError(std::string("Worker thread exception: ") + ex.what());
            isWorkerDone_.store(false, std::memory_order_release);
            isRunning_.store(false, std::memory_order_release);
        }
        catch (...)
        {
            Logger::LogError("Worker thread unknown exception");
            isWorkerDone_.store(false, std::memory_order_release);
            isRunning_.store(false, std::memory_order_release);
        }
    });
}

namespace
{
std::string FormatBytes(double bytes)
{
    const char* units[] = { "B", "KB", "MB", "GB", "TB" };
    int unit = 0;
    while (bytes >= 1024.0 && unit < 4)
    {
        bytes /= 1024.0;
        ++unit;
    }
    char buffer[32]{};
    std::snprintf(buffer, sizeof(buffer), unit == 0 ? "%.0f %s" : "%.1f %s", bytes, units[unit]);
    return buffer;
}

std::string FormatEta(double seconds)
{
    if (seconds < 0.0)
        return {};
    const long long s = static_cast<long long>(seconds + 0.5);
    char buffer[32]{};
    if (s >= 3600)
        std::snprintf(buffer, sizeof(buffer), "%lldh %02lldm", s / 3600, (s % 3600) / 60);
    else if (s >= 60)
        std::snprintf(buffer, sizeof(buffer), "%lldm %02llds", s / 60, s % 60);
    else
        std::snprintf(buffer, sizeof(buffer), "%llds", s);
    return buffer;
}
}

bool LauncherPresenter::WaitWhilePaused()
{
    if (!pauseRequested_.load(std::memory_order_acquire))
        return true;

    LauncherState::isPaused.store(true, std::memory_order_release);
    LauncherState::SetStatus(lang::GetString("launcher_download_paused"));
    LauncherState::bytesPerSecond.store(0.0, std::memory_order_relaxed);
    LauncherState::etaSeconds.store(-1.0, std::memory_order_relaxed);

    std::unique_lock<std::mutex> lock(pauseMutex_);
    pauseCv_.wait(lock, [this]()
    {
        return !pauseRequested_.load(std::memory_order_acquire) ||
               cancelRequested_.load(std::memory_order_acquire) ||
               downloadCancelled_.load(std::memory_order_acquire);
    });
    lock.unlock();

    LauncherState::isPaused.store(false, std::memory_order_release);
    return !cancelRequested_.load(std::memory_order_acquire) &&
           !downloadCancelled_.load(std::memory_order_acquire);
}

bool LauncherPresenter::WaitBeforeRetry(int seconds)
{
    for (int remaining = seconds; remaining > 0; --remaining)
    {
        LauncherState::retryCountdown.store(remaining, std::memory_order_relaxed);
        {
            // Translations use a "{s}" placeholder (never a printf format string).
            std::string text = lang::GetString("launcher_retry_in");
            const auto pos = text.find("{s}");
            if (pos != std::string::npos)
                text.replace(pos, 3, std::to_string(remaining));
            else
                text += " (" + std::to_string(remaining) + "s)";
            LauncherState::SetStatus(text);
        }

        std::unique_lock<std::mutex> lock(pauseMutex_);
        pauseCv_.wait_for(lock, std::chrono::seconds(1), [this]()
        {
            return cancelRequested_.load(std::memory_order_acquire) ||
                   downloadCancelled_.load(std::memory_order_acquire);
        });
        lock.unlock();

        if (cancelRequested_.load(std::memory_order_acquire) ||
            downloadCancelled_.load(std::memory_order_acquire))
        {
            LauncherState::retryCountdown.store(0, std::memory_order_relaxed);
            return false;
        }

        if (pauseRequested_.load(std::memory_order_acquire))
        {
            LauncherState::retryCountdown.store(0, std::memory_order_relaxed);
            return WaitWhilePaused();
        }
    }
    LauncherState::retryCountdown.store(0, std::memory_order_relaxed);
    return true;
}

bool LauncherPresenter::RunInstaller(std::vector<Arquivo>& files, int pendingUpdateCount)
{
    LauncherState::ResetProgress();
    if (pendingUpdateCount <= 0)
    {
        LauncherState::SetProgress(1.0f, 1.0f);
        LauncherState::SetStatus(isMaintenance_
            ? lang::GetString("launcher_worker_maintenance")
            : lang::GetString("launcher_worker_complete"));
        return true;
    }

    // Totals for the whole run (stay fixed across pause / retry rounds).
    long long runBytesTotal = 0;
    int runFilesTotal = 0;
    for (const auto& f : files)
    {
        if (f.ToUpdate)
        {
            runBytesTotal += (std::max)(0LL, f.DownloadSize());
            ++runFilesTotal;
        }
    }

    LauncherState::isDownloading.store(true, std::memory_order_release);
    LauncherState::bytesTotal.store(runBytesTotal, std::memory_order_relaxed);
    LauncherState::filesTotal.store(runFilesTotal, std::memory_order_relaxed);
    LauncherState::progressIndeterminate.store(runBytesTotal <= 0, std::memory_order_relaxed);

    constexpr int kMaxNetworkRetries = 10;
    int networkRetries = 0;
    long long carriedBytes = 0;   // bytes of files finished in previous rounds
    int carriedFiles = 0;
    float lastFraction = 0.0f;
    bool success = false;

    UpdateInstaller installer(GetEndpoints(), config::IsCDNUsingSSL);

    while (true)
    {
        int remaining = 0;
        for (const auto& f : files)
            remaining += f.ToUpdate ? 1 : 0;
        if (remaining == 0)
        {
            success = true;
            break;
        }

        std::vector<std::string> completed;
        const bool ok = installer.Install(
            files,
            remaining,
            {},
            [](const std::string& fileName)
            {
                LauncherState::SetStatus(lang::GetString("launcher_worker_downloading") + ": " + fileName);
            },
            {},
            [this]()
            {
                return cancelRequested_.load(std::memory_order_acquire) ||
                       pauseRequested_.load(std::memory_order_acquire) ||
                       downloadCancelled_.load(std::memory_order_acquire);
            },
            [&](const InstallProgress& p)
            {
                const long long bytesDone = carriedBytes + p.bytesDone;
                const int filesDone = carriedFiles + p.filesDone;
                float fraction = runBytesTotal > 0
                    ? static_cast<float>(static_cast<double>(bytesDone) / static_cast<double>(runBytesTotal))
                    : (runFilesTotal > 0 ? static_cast<float>(filesDone) / static_cast<float>(runFilesTotal) : 1.0f);
                fraction = (std::clamp)(fraction, 0.0f, 1.0f);
                lastFraction = (std::max)(lastFraction, fraction);

                LauncherState::bytesDone.store(bytesDone, std::memory_order_relaxed);
                LauncherState::filesDone.store(filesDone, std::memory_order_relaxed);
                LauncherState::bytesPerSecond.store(p.bytesPerSecond, std::memory_order_relaxed);
                const double eta = (runBytesTotal > 0 && p.bytesPerSecond > 1.0)
                    ? static_cast<double>(runBytesTotal - bytesDone) / p.bytesPerSecond
                    : -1.0;
                LauncherState::etaSeconds.store(eta, std::memory_order_relaxed);
                LauncherState::fileProgress.store(
                    runFilesTotal > 0 ? static_cast<float>(filesDone) / static_cast<float>(runFilesTotal) : 1.0f,
                    std::memory_order_relaxed);
                LauncherState::totalProgress.store(lastFraction, std::memory_order_relaxed);

                std::string text = runBytesTotal > 0
                    ? FormatBytes(static_cast<double>(bytesDone)) + " / " + FormatBytes(static_cast<double>(runBytesTotal))
                    : std::to_string(filesDone) + " / " + std::to_string(runFilesTotal);
                if (p.bytesPerSecond > 0.0)
                    text += "  |  " + FormatBytes(p.bytesPerSecond) + "/s";
                if (eta >= 0.0)
                    text += "  |  " + FormatEta(eta);
                LauncherState::SetSpeed(text);
            },
            &completed);

        // Remember finished files so the next round only downloads the rest.
        for (const auto& path : completed)
        {
            for (auto& f : files)
            {
                if (f.ToUpdate && f.FilePath == path)
                {
                    f.ToUpdate = false;
                    carriedBytes += (std::max)(0LL, f.DownloadSize());
                    ++carriedFiles;
                    break;
                }
            }
        }

        if (ok)
        {
            success = true;
            break;
        }

        if (cancelRequested_.load(std::memory_order_acquire) ||
            downloadCancelled_.load(std::memory_order_acquire))
            break;

        if (pauseRequested_.load(std::memory_order_acquire))
        {
            if (!WaitWhilePaused())
                break;
            networkRetries = 0;
            continue;
        }

        if (!completed.empty())
            networkRetries = 0; // still making progress on a flaky link

        if (++networkRetries > kMaxNetworkRetries)
            break;

        Logger::LogError("RunInstaller: install round failed, automatic retry " + std::to_string(networkRetries));
        if (!WaitBeforeRetry((std::min)(5 * networkRetries, 30)))
            break;
    }

    LauncherState::isDownloading.store(false, std::memory_order_release);
    LauncherState::isPaused.store(false, std::memory_order_release);
    LauncherState::retryCountdown.store(0, std::memory_order_relaxed);

    if (!success)
    {
        LauncherState::bytesPerSecond.store(0.0, std::memory_order_relaxed);
        LauncherState::etaSeconds.store(-1.0, std::memory_order_relaxed);
        LauncherState::SetSpeed("");
        LauncherState::SetStatus(downloadCancelled_.load(std::memory_order_acquire)
            ? lang::GetString("launcher_download_cancelled")
            : lang::GetString("launcher_update_download_fail"));
        return false;
    }

    LauncherState::SetProgress(1.0f, 1.0f);
    LauncherState::bytesDone.store(runBytesTotal, std::memory_order_relaxed);
    LauncherState::filesDone.store(runFilesTotal, std::memory_order_relaxed);
    LauncherState::SetSpeed("");
    LauncherState::SetStatus(isMaintenance_
        ? lang::GetString("launcher_worker_maintenance")
        : lang::GetString("launcher_worker_complete"));
    return true;
}
