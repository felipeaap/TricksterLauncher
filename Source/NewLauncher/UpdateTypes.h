#pragma once

#include <string>

struct Arquivo
{
    int FileID = 0;
    std::string FileHash;
    std::string FilePath;
    bool ToUpdate = false;
    long long FileSize = 0;
};

/// Launcher self-update entry, taken from the (signed) manifest.json.
struct LauncherEntry
{
    std::string Path;      ///< Remote file name, e.g. "Splash.exe".
    std::string Hash;      ///< SHA-256 (hex) of the published launcher.
    long long   Size = 0;
};
