#include "VersionManager.h"

#include <filesystem>
#include <fstream>
#define NOMINMAX
#include <windows.h>

int VersionManager::Load(const char* path, int defaultVersion)
{
    std::filesystem::path targetPath(path);
    std::error_code ec;

    if (!std::filesystem::exists(targetPath, ec))
    {
        return defaultVersion;
    }

    std::ifstream file(targetPath);
    if (!file)
        return defaultVersion;

    int version = defaultVersion;
    file >> version;

    return file.fail() ? defaultVersion : version;
}

bool VersionManager::Save(int version, const char* path)
{
    std::filesystem::path targetPath(path);
    std::error_code ec;

    const auto parent = targetPath.parent_path();
    if (!parent.empty())
    {
        std::filesystem::create_directories(parent, ec);
    }

    // Write to a temp file and atomically swap it in, so a crash or power loss
    // never leaves an empty/corrupt version.dat behind.
    const std::filesystem::path tempPath = targetPath.string() + ".tmp";
    {
        std::ofstream file(tempPath, std::ios::trunc);
        if (!file)
            return false;

        file << version;
        file.flush();
        if (!file.good())
            return false;
    }

    if (!MoveFileExW(tempPath.wstring().c_str(), targetPath.wstring().c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        std::filesystem::remove(tempPath, ec);
        return false;
    }
    return true;
}
