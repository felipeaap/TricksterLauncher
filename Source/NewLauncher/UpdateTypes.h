#pragma once

#include <string>

struct Arquivo
{
    int FileID = 0;
    std::string FileHash;
    std::string FilePath;
    bool ToUpdate = false;
    long long FileSize = 0;
    std::string PackedHash;     ///< SHA-256 of packed/<FileHash>.zst; empty when there is no compressed copy.
    long long PackedSize = 0;

    /// What a download of this file is expected to transfer.
    long long DownloadSize() const { return PackedHash.empty() ? FileSize : PackedSize; }
};

/// Launcher self-update entry, taken from the (signed) manifest.json.
struct LauncherEntry
{
    std::string Path;      ///< Remote file name, e.g. "Splash.exe".
    std::string Hash;      ///< SHA-256 (hex) of the published launcher.
    long long   Size = 0;
};
