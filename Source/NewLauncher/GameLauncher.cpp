#include "GameLauncher.h"

#include <chrono>
#include <thread>
#include <utility>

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
        const std::string region = options_.region.empty() ? "thailand" : options_.region;
        cmdLine += " " + safeAccount + "," + safeAccount + "," + safePassword + ",Trickster,0," + region + ",|";
    }
    return cmdLine;
}

bool GameLauncher::Launch(const std::filesystem::path& launcherDirectory) const
{
    const std::filesystem::path gamePath = ResolveGamePath(launcherDirectory, options_.gameExecPath);
    const std::filesystem::path workingDirectory = gamePath.has_parent_path() ? gamePath.parent_path() : launcherDirectory;

    std::string cmdLine = BuildCommandLine(launcherDirectory);
    const int sizeNeeded = MultiByteToWideChar(CP_UTF8, 0, cmdLine.c_str(), -1, nullptr, 0);
    if (sizeNeeded <= 0)
        return false;

    std::vector<wchar_t> cmdBuffer(sizeNeeded);
    MultiByteToWideChar(CP_UTF8, 0, cmdLine.c_str(), -1, cmdBuffer.data(), sizeNeeded);

    STARTUPINFOW startupInfo{};
    startupInfo.cb = sizeof(startupInfo);
    PROCESS_INFORMATION processInfo{};

    if (!CreateProcessW(
            nullptr,
            cmdBuffer.data(),
            nullptr,
            nullptr,
            FALSE,
            0,
            nullptr,
            workingDirectory.wstring().c_str(),
            &startupInfo,
            &processInfo))
    {
        return false;
    }

    CloseHandle(processInfo.hThread);
    CloseHandle(processInfo.hProcess);
    return true;
}
