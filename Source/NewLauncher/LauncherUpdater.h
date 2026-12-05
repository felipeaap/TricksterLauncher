#pragma once

#include <filesystem>
#include <string>
#include <vector>

#include "DownloadManager.h"

class LauncherUpdater
{
public:
    LauncherUpdater(std::vector<std::string> hosts,
                    bool useSsl,
                    DownloadManager::Options options = {});

    bool Update(const std::filesystem::path& launcherPath,
                const std::string& remoteHash,
                const std::string& remotePath,
                const std::string& currentExecutable) const;

    /// <exe>.old: where a running launcher is moved during a self-update.
    static std::filesystem::path OldLauncherPath(const std::filesystem::path& launcherPath);

    /// Called at startup: waits for the replaced process (if any) and deletes <exe>.old.
    static void CleanupAfterSelfUpdate(const std::filesystem::path& launcherPath,
                                       unsigned long previousPid);

private:
    std::vector<std::string> hosts_;
    bool useSsl_;
    DownloadManager::Options options_;
};
