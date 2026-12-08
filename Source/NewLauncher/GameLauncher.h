#pragma once

#include <filesystem>
#include <string>
#include <vector>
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

    // Maps the launcher region setting to a startup token trickster.bin accepts.
    static std::string ToClientRegionToken(const std::string& region);
    static std::filesystem::path ResolveGamePath(const std::filesystem::path& launcherDirectory, const std::string& gameExecPath = {});
    std::string BuildCommandLine(const std::filesystem::path& launcherDirectory) const;
    /// Environment block for the client (current environment plus TRICKSTER_AUTH_USER,
    /// TRICKSTER_AUTH_PASS and TRICKSTER_REGION, as the legacy launcher sets them).
    /// Empty when there are no credentials to pass. Double-NUL terminated.
    std::vector<wchar_t> BuildEnvironment() const;
    /// outProcess (optional) receives the game process handle; the caller must CloseHandle it.
    bool Launch(const std::filesystem::path& launcherDirectory, HANDLE* outProcess = nullptr) const;
    static bool IsGameRunning() noexcept;

private:
    Options options_;
};
