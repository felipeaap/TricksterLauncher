#include "ManifestManager.h"

#include <algorithm>
#include <cctype>
#include <unordered_map>
#include <utility>

#include "Config.h"
#include "ManifestSecurity.h"
#include "json.hpp"

#include <filesystem>

namespace
{
std::string CanonicalManifestPayload(const nlohmann::json& document)
{
    nlohmann::json payload = document;
    payload.erase("signature");
    return payload.dump();
}

bool ValidateConsolidatedManifest(const nlohmann::json& document)
{
    const auto signature = document.find("signature");
    if (signature == document.end() || !signature->is_object())
        return !config::ManifestRequireSignature;

    const std::string value = signature->value("value", "");
    if (value.empty() || config::ManifestPublicKeyPem.empty())
        return false;

    return manifest_security::Verify(
        CanonicalManifestPayload(document),
        value,
        config::ManifestPublicKeyPem);
}

bool SamePathIgnoreCase(const std::string& left, const std::string& right)
{
    if (left.size() != right.size())
        return false;

    for (size_t i = 0; i < left.size(); ++i)
    {
        if (std::tolower(static_cast<unsigned char>(left[i])) !=
            std::tolower(static_cast<unsigned char>(right[i])))
            return false;
    }

    return true;
}

std::string NormalizePathLower(const std::string& path)
{
    std::string norm = path;
    for (char& c : norm)
    {
        if (c == '\\') c = '/';
        else c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    }
    return norm;
}

bool ReadLauncherEntry(const nlohmann::json& document, LauncherEntry& out)
{
    out = {};
    const auto launcher = document.find("launcher");
    if (launcher == document.end() || !launcher->is_object())
        return false;

    std::string safePath;
    if (!ManifestManager::IsSafeRelativePath(launcher->value("path", ""), &safePath))
        return false;

    LauncherEntry entry;
    entry.Path = std::move(safePath);
    entry.Hash = launcher->value("hash", "");
    entry.Size = launcher->value("size", 0LL);
    if (entry.Hash.empty())
        return false;
    out = std::move(entry);
    return true;
}

void LoadFilesFromArray(const nlohmann::json& array, ManifestManager::FileList& files)
{
    if (!array.is_array())
        return;

    files.reserve(array.size());
    std::unordered_map<std::string, size_t> pathIndexMap;
    pathIndexMap.reserve(array.size());

    for (const auto& item : array)
    {
        Arquivo file;
        file.FileID = item.value("FileID", 0);
        file.FileHash = item.value("FileHash", "");
        const std::string rawPath = item.value("FilePath", "");
        std::string safePath;
        if (!ManifestManager::IsSafeRelativePath(rawPath, &safePath))
        {
            continue;
        }
        file.FilePath = std::move(safePath);
        file.ToUpdate = item.value("ToUpdate", false);
        file.FileSize = item.value("FileSize", 0LL);
        file.PackedSize = item.value("PackedSize", 0LL);
        if (file.PackedSize > 0)
            file.PackedHash = item.value("PackedHash", "");

        const std::string key = NormalizePathLower(file.FilePath);
        auto it = pathIndexMap.find(key);
        if (it != pathIndexMap.end())
        {
            files[it->second] = std::move(file);
        }
        else
        {
            pathIndexMap.emplace(key, files.size());
            files.push_back(std::move(file));
        }
    }
}
}

bool ManifestManager::IsSafeRelativePath(const std::string& path, std::string* outClean) noexcept
{
    if (path.empty() || path[0] == '/' || path[0] == '\\')
        return false;

    // Check for drive letters (e.g. C:) or UNC network paths (\\ or //)
    if (path.size() >= 2 && path[1] == ':')
        return false;
    if (path.rfind("\\\\", 0) == 0 || path.rfind("//", 0) == 0)
        return false;

    try
    {
        std::filesystem::path p(path);
        if (p.is_absolute() || p.has_root_path() || p.has_root_name() || p.has_root_directory())
            return false;

        std::filesystem::path clean;
        for (const auto& part : p)
        {
            const auto s = part.string();
            if (s == "." || s.empty())
                continue;
            if (s == "..")
                return false;
            clean /= part;
        }

        if (clean.empty())
            return false;

        if (outClean)
            *outClean = clean.generic_string();

        return true;
    }
    catch (...)
    {
        return false;
    }
}

ManifestManager::ManifestManager(FetchFunction fetch)
    : fetch_(std::move(fetch))
{
}

int ManifestManager::Load(FileList& files, bool isFullCheck, int& localVersion)
{
    const std::string consolidated = fetch_ ? fetch_("/manifest.json") : std::string();
    return Parse(consolidated, files, isFullCheck, localVersion);
}

int ManifestManager::Parse(const std::string& consolidated, FileList& files, bool isFullCheck, int& localVersion,
                           LauncherEntry* launcher)
{
    localVersion = isFullCheck ? 1 : localVersion;
    files.clear();
    if (launcher)
        *launcher = {};

    if (consolidated.empty())
        return localVersion;

    try
    {
        const nlohmann::json document = nlohmann::json::parse(consolidated);
        if (ValidateConsolidatedManifest(document))
        {
            const int manifestVersion = document.value("version", localVersion);

            // Always load the full file list: integrity is checked against the
            // latest manifest on every start, even when version.dat is current.
            LoadFilesFromArray(document.value("files", nlohmann::json::array()), files);
            if (launcher)
                ReadLauncherEntry(document, *launcher);
            return manifestVersion;
        }
        else
        {
            files.clear();
            return localVersion;
        }
    }
    catch (const nlohmann::json::exception&)
    {
        files.clear();
        return localVersion;
    }
}

bool ManifestManager::ParseLauncherEntry(const std::string& consolidated, LauncherEntry& out)
{
    out = {};
    if (consolidated.empty())
        return false;

    try
    {
        const nlohmann::json document = nlohmann::json::parse(consolidated);
        if (!ValidateConsolidatedManifest(document))
            return false;

        return ReadLauncherEntry(document, out);
    }
    catch (const nlohmann::json::exception&)
    {
        return false;
    }
}

bool ManifestManager::IsSamePath(const std::string& left, const std::string& right)
{
    return SamePathIgnoreCase(left, right);
}

void ManifestManager::MergeFile(FileList& files, const Arquivo& file)
{
    const auto it = std::find_if(files.begin(), files.end(),
        [&](const Arquivo& current) { return IsSamePath(current.FilePath, file.FilePath); });

    if (it != files.end())
        *it = file;
    else
        files.push_back(file);
}
