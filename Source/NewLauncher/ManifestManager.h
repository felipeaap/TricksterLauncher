#pragma once

#include <functional>
#include <string>
#include <vector>

#include "UpdateTypes.h"

class ManifestManager
{
public:
    using FileList = std::vector<Arquivo>;
    using FetchFunction = std::function<std::string(const std::string&)>;

    explicit ManifestManager(FetchFunction fetch);

    int Load(FileList& files, bool isFullCheck, int& localVersion);
    /// launcher (optional) receives the signed "launcher" entry from the same parse;
    /// it is left empty when the manifest has none.
    static int Parse(const std::string& consolidated, FileList& files, bool isFullCheck, int& localVersion,
                     LauncherEntry* launcher = nullptr);
    /// Extracts the "launcher" entry. Returns false when the manifest is
    /// missing, invalid, fails signature validation or has no launcher entry.
    static bool ParseLauncherEntry(const std::string& consolidated, LauncherEntry& out);
    static bool IsSafeRelativePath(const std::string& path, std::string* outClean = nullptr) noexcept;

private:
    FetchFunction fetch_;

    static bool IsSamePath(const std::string& left, const std::string& right);
    static void MergeFile(FileList& files, const Arquivo& file);
};
