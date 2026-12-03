#include "LauncherPresenter.h"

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
#include "GameLauncher.h"
#include "Language.h"
#include "LauncherState.h"
#include "LauncherUpdater.h"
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
    return endpoints.Fetch(path, outBody);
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
    isRunning_.store(false, std::memory_order_release);
    if (workerThread_.joinable())
    {
        workerThread_.join();
    }
}

LauncherViewEvents LauncherPresenter::CreateViewEvents() noexcept
{
    LauncherViewEvents events;
    events.onPlayClicked = [this]() { OnPlay(); };
    events.onConnectClicked = [this](const std::string& account, const std::string& password, bool saveAccount, bool multiClient)
    {
        OnConnect(account, password, saveAccount, multiClient);
    };
    events.onAccountRemoved = [](const std::string& account)
    {
        config::RemoveSavedAccount(account);
        config::Save(L"");
    };
    events.onMultiClientToggled = [](bool multiClient)
    {
        config::MultiClient = multiClient;
        config::Save(L"");
    };
    events.onCheckClicked = [this]() { OnCheckFiles(); };
    events.onOptionClicked = [this]() { OnOption(); };
    events.onExitClicked = [this]() { OnExit(); };
    events.onLinkClicked = [this](const std::string& url) { OnOpenLink(url); };
    return events;
}

void LauncherPresenter::OnPlay() noexcept
{
    // Game start clicked - View will transition to login form
}

void LauncherPresenter::OnConnect(
    const std::string& account,
    const std::string& password,
    bool saveAccount,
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

    workerThread_ = std::thread([this, account, password, saveAccount, multiClient]() mutable
    {
        try
        {
            const auto authResponse = AuthClient::Authenticate(account, password);

            if (authResponse.result == AuthClient::AuthResult::Success)
            {
                // Save or clear Remember ID preference
                config::RememberAccount = saveAccount;
                config::MultiClient = multiClient;
                if (saveAccount)
                {
                    config::AddSavedAccount(account);
                }
                else
                {
                    config::SavedAccount = "";
                }
                config::Save(L"");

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

void LauncherPresenter::OnCheckFiles() noexcept
{
    if (isRunning_.load(std::memory_order_acquire))
    {
        return;
    }
    LauncherState::SetButtons(false, false, false);
    CheckUpdatesAsync(true);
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
    options.region = config::Region;

    GameLauncher launcher(options);
    const auto gamePath = GetGamePath();
    const auto resolved = GameLauncher::ResolveGamePath(gamePath, options.gameExecPath);

    std::error_code ec;
    if (!std::filesystem::exists(resolved, ec))
    {
        Logger::LogError("LaunchGame: Executable does not exist at " + resolved.string());
        return false;
    }

    if (launcher.Launch(gamePath))
    {
        Logger::Log("LaunchGame: Game process created successfully for " + resolved.string());
        return true;
    }

    Logger::LogError("LaunchGame: Failed to launch game executable at " + resolved.string());
    return false;
}

void LauncherPresenter::CheckSelfUpdate()
{
    const std::string launcherName = "Splash.exe";

    wchar_t exePath[MAX_PATH]{};
    GetModuleFileNameW(nullptr, exePath, MAX_PATH);
    const std::filesystem::path launcherPath(exePath);
    const std::string currentExe = launcherPath.string();

    // Clean leftover backup/temp files from previous updater runs
    std::error_code ec;
    const std::filesystem::path downloadsDir = launcherPath.parent_path() / "LauncherData" / "downloads";
    if (std::filesystem::exists(downloadsDir, ec))
    {
        std::filesystem::remove(downloadsDir / (launcherName + ".new"), ec); ec.clear();
        std::filesystem::remove(downloadsDir / (launcherName + ".new.part"), ec); ec.clear();
        std::filesystem::remove(downloadsDir / (launcherName + ".new.part.meta"), ec); ec.clear();
        std::filesystem::remove(downloadsDir / (launcherName + ".backup"), ec); ec.clear();
        std::filesystem::remove(downloadsDir / (launcherName + ".bak"), ec); ec.clear();
    }
    std::filesystem::remove(launcherPath.string() + ".backup", ec); ec.clear();
    std::filesystem::remove(launcherPath.string() + ".bak", ec);    ec.clear();
    std::filesystem::remove(launcherPath.string() + ".new.part", ec); ec.clear();
    std::filesystem::remove(launcherPath.string() + ".new.part.meta", ec); ec.clear();

    LauncherUpdater updater(GetEndpoints(), config::IsCDNUsingSSL);
    std::string remoteLauncherHash;
    if (FetchFromCDN("/launcher.txt", remoteLauncherHash))
    {
        if (LauncherState::serverStatus.load(std::memory_order_relaxed) == ServerStatus::Unknown &&
            !isMaintenance_.load(std::memory_order_acquire))
        {
            LauncherState::SetServerStatus(ServerStatus::Online);
            std::lock_guard<std::mutex> lock(LauncherState::fileStringMutex);
            LauncherState::fileString = lang::GetString("launcher_checking");
        }

        if (!remoteLauncherHash.empty())
        {
            updater.Update(
                launcherPath,
                remoteLauncherHash,
                launcherName,
                currentExe);
        }
    }
}

void LauncherPresenter::CheckUpdatesAsync(bool isFullCheck)
{
    if (isRunning_.load(std::memory_order_acquire))
        return;

    if (!fileList_.empty() && !isWorkerDone_.load(std::memory_order_acquire))
        return;

    if (workerThread_.joinable())
        workerThread_.join();

    isWorkerDone_.store(false, std::memory_order_release);
    isRunning_.store(true, std::memory_order_release);
    cancelRequested_.store(false, std::memory_order_release);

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
                const bool fetched = FetchFromCDN("/launcher.txt", body);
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

            // 2. Process self-update check
            auto [launcherFetched, remoteLauncherHash] = futureLauncher.get();
            if (maintenanceFetched || launcherFetched)
            {
                LauncherState::SetServerStatus(ServerStatus::Online);
                std::lock_guard<std::mutex> lock(LauncherState::fileStringMutex);
                LauncherState::fileString = lang::GetString("launcher_checking");
            }

            if (launcherFetched && !remoteLauncherHash.empty())
            {
                remoteLauncherHash.erase(remoteLauncherHash.find_last_not_of(" \n\r\t") + 1);
                remoteLauncherHash.erase(0, remoteLauncherHash.find_first_not_of(" \n\r\t"));

                const std::string launcherName = "Splash.exe";
                wchar_t exePath[MAX_PATH]{};
                GetModuleFileNameW(nullptr, exePath, MAX_PATH);
                const std::filesystem::path launcherPath(exePath);
                const std::string currentExe = launcherPath.string();

                LauncherUpdater updater(GetEndpoints(), config::IsCDNUsingSSL);
                updater.Update(
                    launcherPath,
                    remoteLauncherHash,
                    launcherName,
                    currentExe);
            }

            // 3. Process manifest & coordinator check
            auto [manifestFetched, manifestBody] = futureManifest.get();
            if (manifestFetched)
            {
                LauncherState::SetServerStatus(ServerStatus::Online);
            }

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

            // If no endpoint response was ever received, server status remains Unknown
            if (LauncherState::serverStatus.load(std::memory_order_relaxed) == ServerStatus::Unknown)
            {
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
            isWorkerDone_.store(success, std::memory_order_release);
            isRunning_.store(false, std::memory_order_release);
            if (success)
            {
                VersionManager::Save(currentVersion_);
            }
            else
            {
                std::lock_guard<std::mutex> lock(LauncherState::fileStringMutex);
                if (LauncherState::fileString.find("complete") == std::string::npos &&
                    LauncherState::fileString.find("Complete") == std::string::npos)
                {
                    LauncherState::fileString = lang::GetString("launcher_update_download_fail");
                }
            }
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

bool LauncherPresenter::RunInstaller(const std::vector<Arquivo>& files, int pendingUpdateCount)
{
    LauncherState::totalProgress.store(0.0f, std::memory_order_relaxed);

    UpdateInstaller installer(GetEndpoints(), config::IsCDNUsingSSL);
    const bool result = installer.Install(
        files,
        pendingUpdateCount,
        [](float fileProgress, float totalProgress)
        {
            LauncherState::fileProgress.store(fileProgress, std::memory_order_relaxed);
            LauncherState::totalProgress.store(totalProgress, std::memory_order_relaxed);
        },
        [](const std::string& fileName)
        {
            std::lock_guard<std::mutex> lock(LauncherState::fileStringMutex);
            LauncherState::fileString = lang::GetString("launcher_worker_downloading") + ": " + fileName;
        },
        [](double bytesPerSecond)
        {
            double speed = bytesPerSecond;
            const char* units[] = { "B/s", "KB/s", "MB/s", "GB/s", "TB/s" };
            int unit = 0;
            while (speed >= 1024.0 && unit < 4)
            {
                speed /= 1024.0;
                ++unit;
            }

            char buffer[64]{};
            std::snprintf(buffer, sizeof(buffer), "%.2f %s", speed, units[unit]);
            std::lock_guard<std::mutex> lock(LauncherState::speedStringMutex);
            LauncherState::speedString = buffer;
        },
        [this]() { return cancelRequested_.load(std::memory_order_acquire); });

    {
        std::lock_guard<std::mutex> lock(LauncherState::speedStringMutex);
        LauncherState::speedString.clear();
    }

    if (!result)
        return false;

    LauncherState::fileProgress.store(1.0f, std::memory_order_relaxed);
    LauncherState::totalProgress.store(1.0f, std::memory_order_relaxed);
    {
        std::lock_guard<std::mutex> lock(LauncherState::fileStringMutex);
        LauncherState::fileString = isMaintenance_
            ? lang::GetString("launcher_worker_maintenance")
            : lang::GetString("launcher_worker_complete");
    }

    return true;
}
