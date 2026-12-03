#include "GameLauncher.h"

#include <chrono>
#include <thread>
#include <utility>
#include <tlhelp32.h>
#include "Config.h"
#include "Logger.h"

namespace
{
constexpr const char* kGameExecutable = "Trickster.exe";
}

GameLauncher::GameLauncher(Options options)
    : options_(std::move(options))
{
}

std::filesystem::path GameLauncher::ResolveGamePath(
    const std::filesystem::path& launcherDirectory,
    const std::string& gameExecPath)
{
    std::error_code ec;
    if (!gameExecPath.empty())
    {
        const auto direct = launcherDirectory / gameExecPath;
        if (std::filesystem::exists(direct, ec))
            return direct;
    }

    const std::vector<std::string> candidates = {
        "Trickster/trickster.bin",
        "Trickster/Trickster.bin",
        "Trickster/Game.exe",
        "Trickster/game.exe",
        "Trickster/Trickster.exe",
        "trickster.bin",
        "Game.exe",
        "Trickster.exe"
    };

    for (const auto& candidate : candidates)
    {
        const auto path = launcherDirectory / candidate;
        if (std::filesystem::exists(path, ec))
            return path;
    }

    return launcherDirectory / (gameExecPath.empty() ? "Trickster/trickster.bin" : gameExecPath);
}

std::string GameLauncher::BuildCommandLine(const std::filesystem::path& launcherDirectory) const
{
    const std::filesystem::path gamePath = ResolveGamePath(launcherDirectory, options_.gameExecPath);
    const std::string executable = gamePath.string();

    std::string cmdLine = "\"" + executable + "\"";
    if (!options_.commandLineArgs.empty())
    {
        cmdLine += " " + options_.commandLineArgs;
    }
    else if (!options_.account.empty())
    {
        std::string safeAccount = options_.account;
        std::string safePassword = options_.password;
        safeAccount.erase(std::remove(safeAccount.begin(), safeAccount.end(), '"'), safeAccount.end());
        safePassword.erase(std::remove(safePassword.begin(), safePassword.end(), '"'), safePassword.end());
        // Remove commas to prevent breaking CSV parameter format expected by client
        safeAccount.erase(std::remove(safeAccount.begin(), safeAccount.end(), ','), safeAccount.end());
        safePassword.erase(std::remove(safePassword.begin(), safePassword.end(), ','), safePassword.end());
        const std::string region = options_.region.empty() ? "thailand" : options_.region;
        cmdLine += " " + safeAccount + "," + safeAccount + "," + safePassword + ",Trickster,22," + region + ",|";
    }
    return cmdLine;
}

bool GameLauncher::Launch(const std::filesystem::path& launcherDirectory, HANDLE* outProcess) const
{
    const std::filesystem::path gamePath = ResolveGamePath(launcherDirectory, options_.gameExecPath);
    std::error_code ec;
    if (!std::filesystem::exists(gamePath, ec))
    {
        Logger::LogError("GameLauncher::Launch: Executable not found at " + gamePath.string());
        return false;
    }

    const std::filesystem::path workingDirectory = gamePath.has_parent_path() ? gamePath.parent_path() : launcherDirectory;

    std::string cmdLine = BuildCommandLine(launcherDirectory);
    const int sizeNeeded = MultiByteToWideChar(CP_UTF8, 0, cmdLine.c_str(), -1, nullptr, 0);
    if (sizeNeeded <= 0)
    {
        Logger::LogError("GameLauncher::Launch: MultiByteToWideChar failed for command line");
        return false;
    }

    std::vector<wchar_t> cmdBuffer(sizeNeeded);
    MultiByteToWideChar(CP_UTF8, 0, cmdLine.c_str(), -1, cmdBuffer.data(), sizeNeeded);

    STARTUPINFOW startupInfo{};
    startupInfo.cb = sizeof(startupInfo);
    PROCESS_INFORMATION processInfo{};

    const BOOL created = CreateProcessW(
            nullptr,
            cmdBuffer.data(),
            nullptr,
            nullptr,
            FALSE,
            0,
            nullptr,
            workingDirectory.wstring().c_str(),
            &startupInfo,
            &processInfo);
    const DWORD createError = created ? 0 : GetLastError();

    // The client requires credentials on its command line; at least do not keep
    // extra copies of them in launcher memory.
    SecureZeroMemory(cmdBuffer.data(), cmdBuffer.size() * sizeof(wchar_t));
    SecureZeroMemory(cmdLine.data(), cmdLine.size());

    if (!created)
    {
        Logger::LogError("GameLauncher::Launch: CreateProcessW failed with error " + std::to_string(createError));
        return false;
    }

    CloseHandle(processInfo.hThread);
    if (outProcess)
        *outProcess = processInfo.hProcess;
    else
        CloseHandle(processInfo.hProcess);
    Logger::Log("GameLauncher::Launch: Game started successfully from " + gamePath.string());
    return true;
}

bool GameLauncher::IsGameRunning() noexcept
{
    std::wstring configuredExeLower;
    try
    {
        if (config::GameExecName.empty())
            return false;

        std::filesystem::path cfgPath(config::GameExecName);
        std::wstring fname = cfgPath.filename().wstring();
        configuredExeLower.reserve(fname.size());
        for (wchar_t c : fname)
            configuredExeLower.push_back(towlower(c));
    }
    catch (...)
    {
        return false;
    }

    if (configuredExeLower.empty())
        return false;

    // Process snapshot check
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE)
        return false;

    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);

    const DWORD currentPid = GetCurrentProcessId();
    bool running = false;
    if (Process32FirstW(snapshot, &entry))
    {
        do
        {
            if (entry.th32ProcessID == currentPid)
                continue;

            const std::wstring exeName = entry.szExeFile;
            std::wstring lower;
            lower.reserve(exeName.size());
            for (wchar_t c : exeName)
                lower.push_back(towlower(c));

            if (lower == configuredExeLower)
            {
                running = true;
                break;
            }
        } while (Process32NextW(snapshot, &entry));
    }

    CloseHandle(snapshot);
    return running;
}
