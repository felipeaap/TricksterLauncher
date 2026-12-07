#include "LauncherUpdater.h"

#include <utility>
#include <windows.h>

#include "EndpointManager.h"
#include "Integrity.h"
#include "Logger.h"

LauncherUpdater::LauncherUpdater(std::vector<std::string> hosts,
                                 bool useSsl,
                                 DownloadManager::Options options)
    : hosts_(std::move(hosts)), useSsl_(useSsl), options_(options)
{
}

bool LauncherUpdater::Update(const std::filesystem::path& launcherPath,
                             const std::string& remoteHash,
                             const std::string& remotePath,
                             const std::string& currentExecutable) const
{
    if (remoteHash.empty() || currentExecutable.empty())
        return false;

    // Fast-path: Check if local executable matches cached timestamp & size
    static std::string s_cachedPath;
    static std::string s_cachedHash;
    static unsigned long long s_cachedMtime = 0;
    static long long s_cachedSize = 0;

    std::string localHash;
    WIN32_FILE_ATTRIBUTE_DATA attrData{};
    if (GetFileAttributesExW(launcherPath.c_str(), GetFileExInfoStandard, &attrData))
    {
        ULARGE_INTEGER ft{ attrData.ftLastWriteTime.dwLowDateTime, attrData.ftLastWriteTime.dwHighDateTime };
        ULARGE_INTEGER sz{ attrData.nFileSizeLow, attrData.nFileSizeHigh };
        if (s_cachedPath == launcherPath.string() &&
            s_cachedMtime == ft.QuadPart &&
            s_cachedSize == static_cast<long long>(sz.QuadPart) &&
            !s_cachedHash.empty())
        {
            localHash = s_cachedHash;
        }
        else
        {
            localHash = integrity::createHashFromFile(launcherPath.string(), remoteHash);
            if (!localHash.empty())
            {
                s_cachedPath = launcherPath.string();
                s_cachedMtime = ft.QuadPart;
                s_cachedSize = static_cast<long long>(sz.QuadPart);
                s_cachedHash = localHash;
            }
        }
    }
    else
    {
        localHash = integrity::createHashFromFile(launcherPath.string(), remoteHash);
    }

    if (localHash.empty() || localHash == remoteHash)
        return true;

    const std::filesystem::path downloadsDir = launcherPath.parent_path() / "LauncherData" / "downloads";
    std::error_code error;
    std::filesystem::create_directories(downloadsDir, error);

    const std::filesystem::path stagedPath = downloadsDir / (launcherPath.filename().string() + ".new");

    std::filesystem::remove(stagedPath, error);
    std::filesystem::remove(stagedPath.string() + ".part", error);
    std::filesystem::remove(stagedPath.string() + ".part.meta", error);

    EndpointManager endpoints(hosts_, useSsl_, options_);
    // The hash also busts the CDN cache: Splash.exe keeps its URL across releases.
    if (!endpoints.Download(remotePath, stagedPath.string(), {}, {}, remoteHash))
        return false;

    const std::string downloadedHash = integrity::createHashFromFile(stagedPath.string(), remoteHash);
    if (downloadedHash.empty() || downloadedHash != remoteHash)
    {
        Logger::LogError("Self-update: downloaded launcher hash mismatch");
        std::filesystem::remove(stagedPath, error);
        return false;
    }

    // Swap in place. Windows lets a running exe be renamed (not overwritten), so the
    // current file moves aside to <name>.old and the verified one takes its name.
    // The next start deletes the .old file (see CleanupAfterSelfUpdate).
    const std::filesystem::path oldPath = OldLauncherPath(launcherPath);
    DeleteFileW(oldPath.c_str());
    if (!MoveFileExW(launcherPath.c_str(), oldPath.c_str(), MOVEFILE_REPLACE_EXISTING))
    {
        Logger::LogError("Self-update: cannot rename running launcher (error " + std::to_string(GetLastError()) + ")");
        std::filesystem::remove(stagedPath, error);
        return false;
    }
    if (!MoveFileExW(stagedPath.c_str(), launcherPath.c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH))
    {
        Logger::LogError("Self-update: cannot move new launcher into place (error " + std::to_string(GetLastError()) + ")");
        MoveFileExW(oldPath.c_str(), launcherPath.c_str(), 0);
        std::filesystem::remove(stagedPath, error);
        return false;
    }

    STARTUPINFOW startupInfo{};
    startupInfo.cb = sizeof(startupInfo);
    PROCESS_INFORMATION processInfo{};
    std::wstring command = L"\"" + launcherPath.wstring() + L"\" --updated-from " +
                           std::to_wstring(GetCurrentProcessId());
    std::vector<wchar_t> mutableCommand(command.begin(), command.end());
    mutableCommand.push_back(L'\0');

    if (!CreateProcessW(launcherPath.c_str(), mutableCommand.data(), nullptr, nullptr, FALSE, 0,
                        nullptr, launcherPath.parent_path().wstring().c_str(), &startupInfo, &processInfo))
    {
        // The new exe is in place; it will be used on the next start.
        Logger::LogError("Self-update: relaunch failed (error " + std::to_string(GetLastError()) + ")");
        return false;
    }

    CloseHandle(processInfo.hThread);
    CloseHandle(processInfo.hProcess);
    Logger::Shutdown();
    ExitProcess(0);
    return true;
}

std::filesystem::path LauncherUpdater::OldLauncherPath(const std::filesystem::path& launcherPath)
{
    return launcherPath.parent_path() / (launcherPath.filename().wstring() + L".old");
}

void LauncherUpdater::CleanupAfterSelfUpdate(const std::filesystem::path& launcherPath,
                                             unsigned long previousPid)
{
    if (previousPid != 0)
    {
        if (HANDLE previous = OpenProcess(SYNCHRONIZE, FALSE, previousPid))
        {
            WaitForSingleObject(previous, 10000);
            CloseHandle(previous);
        }
    }

    const std::filesystem::path oldPath = OldLauncherPath(launcherPath);
    for (int attempt = 0; attempt < 10; ++attempt)
    {
        if (DeleteFileW(oldPath.c_str()) || GetLastError() == ERROR_FILE_NOT_FOUND)
            return;
        Sleep(200);
    }
}
