#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <filesystem>
#include <string>
#include <vector>

#include "../NewLauncher/Integrity.h"

namespace
{
constexpr DWORD kLaunchHealthTimeoutMs = 5000;

std::string GetArg(int argc, char** argv, const char* name)
{
    for (int i = 1; i + 1 < argc; ++i)
        if (std::string(argv[i]) == name)
            return argv[i + 1];
    return {};
}

bool WaitForProcess(DWORD pid)
{
    if (!pid)
        return true;
    HANDLE process = OpenProcess(SYNCHRONIZE, FALSE, pid);
    if (!process)
        return GetLastError() == ERROR_INVALID_PARAMETER;
    const DWORD result = WaitForSingleObject(process, 30000);
    CloseHandle(process);
    return result == WAIT_OBJECT_0;
}

bool LaunchAndVerify(const std::filesystem::path& path)
{
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    const std::wstring command = L"\"" + path.wstring() + L"\"";
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(L'\0');

    const std::wstring workDir = path.parent_path().wstring();

    if (!CreateProcessW(nullptr, mutableCommand.data(), nullptr, nullptr, FALSE, 0,
                        nullptr, workDir.c_str(), &si, &pi))
        return false;

    const DWORD result = WaitForSingleObject(pi.hProcess, kLaunchHealthTimeoutMs);
    bool healthy = false;

    if (result == WAIT_TIMEOUT)
    {
        // Process is still running smoothly after health check timeout
        healthy = true;
    }
    else if (result == WAIT_OBJECT_0)
    {
        // Process exited within 5 seconds - accept only a clean EXIT_SUCCESS (0)
        DWORD exitCode = 1;
        if (GetExitCodeProcess(pi.hProcess, &exitCode) && exitCode == 0)
        {
            healthy = true;
        }
    }

    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return healthy;
}

bool MoveFileWithRetry(const std::filesystem::path& from, const std::filesystem::path& to, DWORD flags, int retries = 10, int delayMs = 50)
{
    for (int i = 0; i < retries; ++i)
    {
        if (MoveFileExW(from.wstring().c_str(), to.wstring().c_str(), flags))
            return true;

        const DWORD err = GetLastError();
        if (err == ERROR_SHARING_VIOLATION || err == ERROR_ACCESS_DENIED)
        {
            Sleep(delayMs);
            continue;
        }
        break;
    }
    return false;
}
}

int main(int argc, char** argv)
{
    const std::string targetArg = GetArg(argc, argv, "--target");
    const std::string newArg = GetArg(argc, argv, "--new");
    const std::string backupArg = GetArg(argc, argv, "--backup");
    const std::string hashArg = GetArg(argc, argv, "--hash");
    const std::string pidArg = GetArg(argc, argv, "--pid");
    if (targetArg.empty() || newArg.empty() || backupArg.empty() || hashArg.empty())
        return 2;

    if (!pidArg.empty())
    {
        DWORD pid = 0;
        try
        {
            pid = static_cast<DWORD>(std::stoul(pidArg));
        }
        catch (...)
        {
            return 2;
        }

        // Never touch the target while the old launcher is still running.
        if (!WaitForProcess(pid))
            return 7;
    }

    const std::filesystem::path target(targetArg);
    const std::filesystem::path replacement(newArg);
    const std::filesystem::path backup(backupArg);
    const std::string calculatedHash = integrity::createHashFromFile(replacement.string(), hashArg);
    if (_stricmp(calculatedHash.c_str(), hashArg.c_str()) != 0)
        return 3;

    std::error_code error;
    if (std::filesystem::exists(backup, error))
        std::filesystem::remove(backup, error);
    error.clear();

    if (std::filesystem::exists(target, error) &&
        !MoveFileWithRetry(target, backup, MOVEFILE_WRITE_THROUGH))
        return 4;

    error.clear();
    if (!MoveFileWithRetry(replacement, target, MOVEFILE_WRITE_THROUGH))
    {
        MoveFileWithRetry(backup, target, MOVEFILE_WRITE_THROUGH);
        return 5;
    }

    if (!LaunchAndVerify(target))
    {
        MoveFileWithRetry(target, replacement, MOVEFILE_WRITE_THROUGH);
        MoveFileWithRetry(backup, target, MOVEFILE_WRITE_THROUGH);
        return 6;
    }

    std::filesystem::remove(backup, error);
    return 0;
}
