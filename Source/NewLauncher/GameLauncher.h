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
    bool Launch(const std::filesystem::path& launcherDirectory) const;
    static bool IsGameRunning() noexcept;

private:
    Options options_;
};
