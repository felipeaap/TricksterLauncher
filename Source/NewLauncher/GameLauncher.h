#pragma once

#include <filesystem>
#include <string>
#include <windows.h>

class GameLauncher
{
public:
    struct Options
    {
        std::string commandLineArgs;
        std::string account;
        std::string password;
        std::string gameExecPath;
        std::string region;
    };

    explicit GameLauncher(Options options = {});

    static std::filesystem::path ResolveGamePath(const std::filesystem::path& launcherDirectory, const std::string& gameExecPath = {});
    std::string BuildCommandLine(const std::filesystem::path& launcherDirectory) const;
    /// outProcess (optional) receives the game process handle; the caller must CloseHandle it.
    bool Launch(const std::filesystem::path& launcherDirectory, HANDLE* outProcess = nullptr) const;
    static bool IsGameRunning() noexcept;

private:
    Options options_;
};
