#include "GameLauncher.h"

#include <chrono>
#include <thread>
#include <algorithm>
#include <cctype>
#include <utility>
#include <tlhelp32.h>
#include "Config.h"
#include "Logger.h"

namespace
{
constexpr const char* kGameExecutable = "Trickster.exe";

// Same client-type/version token the legacy launcher passes; the client
// fails to open its data tables (CharacterInfo) with the old value 22.
constexpr const char* kClientToken = "Trickster,25";

std::string StripSeparators(std::string value)
{
    value.erase(std::remove(value.begin(), value.end(), '"'), value.end());
    // Commas would break the CSV parameter format expected by the client
    value.erase(std::remove(value.begin(), value.end(), ','), value.end());
    return value;
}

std::wstring Widen(const std::string& value)
{
    if (value.empty())
        return {};
    const int size = MultiByteToWideChar(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), nullptr, 0);
    if (size <= 0)
        return {};
    std::wstring wide(static_cast<size_t>(size), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, value.c_str(), static_cast<int>(value.size()), wide.data(), size);
    return wide;
}

bool IsAuthVariable(const wchar_t* entry)
{
    for (const wchar_t* name : { L"TRICKSTER_AUTH_USER=", L"TRICKSTER_AUTH_PASS=", L"TRICKSTER_REGION=" })
    {
        if (_wcsnicmp(entry, name, wcslen(name)) == 0)
            return true;
    }
    return false;
}
}

GameLauncher::GameLauncher(Options options)
    : options_(std::move(options))
{
}

std::string GameLauncher::ToClientRegionToken(const std::string& region)
{
    // trickster.bin only knows these startup tokens (Engine__MainInitialization):
    // "gsp" -> USA data (libconfig_eng), "thailand" -> Thai data (libconfig_thai).
    // Anything else leaves the client on its Korean default, which needs a
    // libconfig.dat this server does not ship, and it crashes loading CharacterInfo.
    std::string lower = region;
    std::transform(lower.begin(), lower.end(), lower.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    if (lower == "gsp" || lower == "english" || lower == "usa")
        return "gsp";
    return "thailand";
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
        // Same format as the legacy launcher: login,<id>,<password>,Trickster,25,<region>,|
        std::string safeAccount = StripSeparators(options_.account);
        std::string safePassword = StripSeparators(options_.password);
        const std::string region = ToClientRegionToken(options_.region);
        cmdLine += " login," + safeAccount + "," + safePassword + "," + kClientToken + "," + region + ",|";
        SecureZeroMemory(safePassword.data(), safePassword.size());
    }
    return cmdLine;
}

std::vector<wchar_t> GameLauncher::BuildEnvironment() const
{
    if (!options_.commandLineArgs.empty() || options_.account.empty())
        return {};

    std::vector<wchar_t> block;
    if (wchar_t* current = GetEnvironmentStringsW())
    {
        for (const wchar_t* entry = current; *entry; entry += wcslen(entry) + 1)
        {
            if (IsAuthVariable(entry))
                continue;
            block.insert(block.end(), entry, entry + wcslen(entry) + 1);
        }
        FreeEnvironmentStringsW(current);
    }

    const std::string region = ToClientRegionToken(options_.region);
    for (const auto& [name, value] : {
             std::pair<std::wstring, std::wstring>{ L"TRICKSTER_AUTH_USER", Widen(StripSeparators(options_.account)) },
             std::pair<std::wstring, std::wstring>{ L"TRICKSTER_AUTH_PASS", Widen(StripSeparators(options_.password)) },
             std::pair<std::wstring, std::wstring>{ L"TRICKSTER_REGION", Widen(region) } })
    {
        const std::wstring entry = name + L"=" + value;
        block.insert(block.end(), entry.begin(), entry.end());
        block.push_back(L'\0');
        SecureZeroMemory(const_cast<wchar_t*>(entry.data()), entry.size() * sizeof(wchar_t));
    }
    block.push_back(L'\0');
    return block;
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

    std::vector<wchar_t> environment = BuildEnvironment();

    STARTUPINFOW startupInfo{};
    startupInfo.cb = sizeof(startupInfo);
    PROCESS_INFORMATION processInfo{};

    const BOOL created = CreateProcessW(
            nullptr,
            cmdBuffer.data(),
            nullptr,
            nullptr,
            FALSE,
            environment.empty() ? 0 : CREATE_UNICODE_ENVIRONMENT,
            environment.empty() ? nullptr : environment.data(),
            workingDirectory.wstring().c_str(),
            &startupInfo,
            &processInfo);
    const DWORD createError = created ? 0 : GetLastError();

    // The client requires credentials on its command line and environment; at
    // least do not keep extra copies of them in launcher memory.
    SecureZeroMemory(cmdBuffer.data(), cmdBuffer.size() * sizeof(wchar_t));
    SecureZeroMemory(cmdLine.data(), cmdLine.size());
    if (!environment.empty())
        SecureZeroMemory(environment.data(), environment.size() * sizeof(wchar_t));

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
