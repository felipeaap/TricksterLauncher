#include "Preflight.h"

#include <chrono>
#include <cstdio>
#include <cstring>
#include <future>
#include <mutex>
#include <vector>

#include "Config.h"
#include "FileVerifier.h"
#include "Integrity.h"
#include "ManifestManager.h"
#include "UpdateTypes.h"
#include "VersionManager.h"

namespace
{
using Clock = std::chrono::steady_clock;

double MsSince(Clock::time_point start)
{
    return std::chrono::duration<double, std::milli>(Clock::now() - start).count();
}

std::string Trim(std::string text)
{
    const auto last = text.find_last_not_of(" \n\r\t");
    if (last == std::string::npos)
        return {};
    text.erase(last + 1);
    text.erase(0, text.find_first_not_of(" \n\r\t"));
    return text;
}

// The last manifest that parsed and verified. A byte-identical manifest under the
// same key and policy gives the same result, so the RSA check and the JSON parse
// of ~1.8 MB are skipped (the common case: nothing was published since).
struct ParsedManifest
{
    std::string body;
    std::string publicKey;
    bool requireSignature = true;
    int version = 0;
    std::vector<Arquivo> files;
    LauncherEntry launcher;
};
std::mutex g_parsedMutex;
ParsedManifest g_parsed;

int ParseManifest(const std::string& manifest, std::vector<Arquivo>& files, LauncherEntry& launcher)
{
    {
        std::lock_guard<std::mutex> lock(g_parsedMutex);
        if (!g_parsed.files.empty() && g_parsed.body == manifest &&
            g_parsed.publicKey == config::ManifestPublicKeyPem &&
            g_parsed.requireSignature == config::ManifestRequireSignature)
        {
            files = g_parsed.files;
            launcher = g_parsed.launcher;
            return g_parsed.version;
        }
    }

    int localVersion = VersionManager::Load();
    const int version = ManifestManager::Parse(manifest, files, false, localVersion, &launcher);
    if (!files.empty())
    {
        std::lock_guard<std::mutex> lock(g_parsedMutex);
        g_parsed = { manifest, config::ManifestPublicKeyPem, config::ManifestRequireSignature,
                     version, files, launcher };
    }
    return version;
}
}

namespace preflight
{
Outcome Run(const FetchFunction& fetch, const std::filesystem::path& launcherExe)
{
    Outcome out;
    const auto start = Clock::now();
    auto finish = [&](Result result)
    {
        out.result = result;
        out.timings.totalMs = MsSince(start);
        return out;
    };

    // 1. Newest manifest and the maintenance flag, fetched together.
    auto phase = Clock::now();
    auto maintenance = std::async(std::launch::async, [&fetch]()
    {
        std::string body;
        fetch("/maintenance.txt", body);
        return body;
    });
    std::string manifest;
    const bool fetched = fetch("/manifest.json", manifest);
    const std::string maint = Trim(maintenance.get());
    out.timings.fetchMs = MsSince(phase);

    if (maint == "true")
        return finish(Result::Maintenance);
    if (!fetched || manifest.empty())
        return finish(Result::Unreachable);

    // 2. One parse: signature, file list and launcher entry.
    phase = Clock::now();
    std::vector<Arquivo> files;
    LauncherEntry launcher;
    out.latestVersion = ParseManifest(manifest, files, launcher);
    out.timings.parseMs = MsSince(phase);
    out.fileCount = files.size();
    if (files.empty())
        return finish(Result::Unreachable); // invalid or unsigned manifest: cannot vouch for anything

    // 3. The launcher itself must be the published one.
    phase = Clock::now();
    if (!launcher.Hash.empty() && !launcherExe.empty())
    {
        const std::string ownHash = integrity::createHashFromFile(launcherExe.string(), launcher.Hash);
        out.launcherOutdated = !ownHash.empty() && _stricmp(ownHash.c_str(), launcher.Hash.c_str()) != 0;
    }
    out.timings.launcherMs = MsSince(phase);

    // 4. Every client file present, with the published size and hash.
    phase = Clock::now();
    FileVerifier verifier;
    out.outdatedFiles = verifier.CountUpdates(files, false);
    out.timings.filesMs = MsSince(phase);

    if (out.launcherOutdated || out.outdatedFiles > 0)
        return finish(Result::NeedsUpdate);
    return finish(Result::UpToDate);
}

std::string Describe(const Outcome& o)
{
    static const char* names[] = { "up-to-date", "needs-update", "maintenance", "unreachable" };
    char buffer[256];
    std::snprintf(buffer, sizeof(buffer),
        "Preflight %s: v%d, %zu files, %d outdated%s | total %.0f ms (fetch %.0f, parse %.0f, launcher %.0f, files %.0f)",
        names[static_cast<int>(o.result)], o.latestVersion, o.fileCount, o.outdatedFiles,
        o.launcherOutdated ? ", launcher outdated" : "",
        o.timings.totalMs, o.timings.fetchMs, o.timings.parseMs, o.timings.launcherMs, o.timings.filesMs);
    return buffer;
}
}
