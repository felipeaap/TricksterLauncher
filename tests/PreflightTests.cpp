// Preflight: the gate in front of every game start. Each scenario below must
// either let the client start (UpToDate) or block it, and the check must be fast.
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

#include "../Source/NewLauncher/Config.h"
#include "../Source/NewLauncher/EndpointManager.h"
#include "../Source/NewLauncher/FileVerifier.h"
#include "../Source/NewLauncher/Integrity.h"
#include "../Source/NewLauncher/ManifestManager.h"
#include "../Source/NewLauncher/ManifestSecurity.h"
#include "../Source/NewLauncher/Preflight.h"
#include "json.hpp"

namespace fs = std::filesystem;
using preflight::Result;

namespace
{
void WriteFile(const fs::path& path, const std::string& content)
{
    if (path.has_parent_path())
        fs::create_directories(path.parent_path());
    std::ofstream f(path, std::ios::binary | std::ios::trunc);
    f << content;
}

std::string Sha256(const std::string& path)
{
    return integrity::createSHA256FromFile(path);
}

/// A CDN in memory: signed manifest built from the files on disk at publish time.
struct FakeCdn
{
    std::string privateKey;
    std::string manifest;
    std::string maintenance = "false";
    bool online = true;

    preflight::FetchFunction Fetch()
    {
        return [this](const std::string& path, std::string& body)
        {
            body.clear();
            if (!online)
                return false;
            if (path == "/manifest.json") { body = manifest; return true; }
            if (path == "/maintenance.txt") { body = maintenance; return true; }
            return false;
        };
    }

    void Publish(const std::vector<std::string>& paths, int version,
                 const std::string& launcherHash = {}, const std::string& signWith = {})
    {
        nlohmann::json doc;
        doc["version"] = version;
        doc["files"] = nlohmann::json::array();
        int id = 1;
        for (const auto& p : paths)
        {
            doc["files"].push_back({
                { "FileID", id++ }, { "FilePath", p },
                { "FileHash", Sha256(p) },
                { "FileSize", static_cast<long long>(fs::file_size(p)) } });
        }
        if (!launcherHash.empty())
            doc["launcher"] = { { "path", "Splash.exe" }, { "hash", launcherHash }, { "size", 1 } };
        SignAndStore(doc, signWith.empty() ? privateKey : signWith);
    }

    void SignAndStore(nlohmann::json doc, const std::string& key)
    {
        doc.erase("signature");
        const std::string sig = manifest_security::Sign(doc.dump(), key);
        assert(!sig.empty());
        doc["signature"] = { { "value", sig } };
        manifest = doc.dump();
    }
};

// Bumps mtime so a cached hash cannot hide a change made within the same tick.
// Each call moves further ahead: two rewrites within one clock tick (~15 ms, common
// on fast CI machines) would otherwise end with the same mtime and look unchanged.
void TouchLater(const fs::path& p)
{
    static int step = 0;
    step += 5;
    fs::last_write_time(p, fs::last_write_time(p) + std::chrono::seconds(step));
}
}

void RunPreflightTests()
{
    std::cout << "[TEST] Running Preflight (start gate) tests..." << std::endl;

    const bool origRequire = config::ManifestRequireSignature;
    const std::string origKey = config::ManifestPublicKeyPem;
    const fs::path origCwd = fs::current_path();
    const fs::path root = fs::temp_directory_path() / "TricksterPreflightTests";
    fs::remove_all(root);
    fs::create_directories(root);
    fs::current_path(root);

    try
    {
        FakeCdn cdn;
        std::string publicKey;
        assert(manifest_security::GenerateKeyPair(cdn.privateKey, publicKey));
        config::ManifestRequireSignature = true;
        config::ManifestPublicKeyPem = publicKey;

        const std::vector<std::string> files = {
            "Trickster/trickster.bin", "Trickster/data/map01.dat", "Trickster/data/sub/ui.pak" };
        WriteFile(files[0], std::string(4096, 'E'));
        WriteFile(files[1], "map data v1");
        WriteFile(files[2], std::string(10000, 'U'));
        WriteFile("Splash.exe", "launcher build A");
        const std::string launcherHash = Sha256("Splash.exe");
        cdn.Publish(files, 7, launcherHash);

        auto run = [&]() { return preflight::Run(cdn.Fetch(), "Splash.exe"); };

        // 1. Everything matches: the only case that lets the game start.
        auto o = run();
        assert(o.result == Result::UpToDate);
        assert(o.latestVersion == 7 && o.fileCount == 3 && o.outdatedFiles == 0 && !o.launcherOutdated);

        // 2. A file is missing.
        fs::rename(files[1], "moved.tmp");
        o = run();
        assert(o.result == Result::NeedsUpdate && o.outdatedFiles == 1);
        fs::rename("moved.tmp", files[1]);
        assert(run().result == Result::UpToDate);

        // 3. A file was truncated (size differs).
        const std::string fullUi(10000, 'U');
        WriteFile(files[2], fullUi.substr(0, 5000));
        assert(run().result == Result::NeedsUpdate);
        WriteFile(files[2], fullUi);
        assert(run().result == Result::UpToDate);

        // 4. Same size, different content: the warm hash cache must not hide it.
        WriteFile(files[1], "map data v2");
        TouchLater(files[1]);
        o = run();
        assert(o.result == Result::NeedsUpdate && o.outdatedFiles == 1);
        WriteFile(files[1], "map data v1");
        TouchLater(files[1]);
        assert(run().result == Result::UpToDate);

        // 5. A directory where a file should be.
        fs::rename(files[0], "exe.tmp");
        fs::create_directories(files[0]);
        assert(run().result == Result::NeedsUpdate);
        fs::remove(files[0]);
        fs::rename("exe.tmp", files[0]);

        // 6. A new version adds a file the player does not have yet.
        WriteFile("Trickster/data/new.dat", "new content");
        std::vector<std::string> v8 = files;
        v8.push_back("Trickster/data/new.dat");
        cdn.Publish(v8, 8, launcherHash);
        fs::remove("Trickster/data/new.dat");
        o = run();
        assert(o.result == Result::NeedsUpdate && o.latestVersion == 8 && o.outdatedFiles == 1);
        cdn.Publish(files, 7, launcherHash);

        // 7. A new launcher was published.
        cdn.Publish(files, 7, std::string(64, 'f'));
        o = run();
        assert(o.result == Result::NeedsUpdate && o.launcherOutdated && o.outdatedFiles == 0);
        cdn.Publish(files, 7, launcherHash);

        // 8. Maintenance blocks even with a perfect client.
        cdn.maintenance = "true\r\n";
        assert(run().result == Result::Maintenance);
        cdn.maintenance = "false";

        // 9. CDN unreachable.
        cdn.online = false;
        assert(run().result == Result::Unreachable);
        cdn.online = true;

        // 10. Manifest edited after signing (e.g. hash swapped to match a modified file).
        {
            auto doc = nlohmann::json::parse(cdn.manifest);
            doc["files"][1]["FileHash"] = std::string(64, '0');
            cdn.manifest = doc.dump();
            assert(run().result == Result::Unreachable);
        }

        // 11. Unsigned manifest.
        {
            cdn.Publish(files, 7, launcherHash);
            auto doc = nlohmann::json::parse(cdn.manifest);
            doc.erase("signature");
            cdn.manifest = doc.dump();
            assert(run().result == Result::Unreachable);
        }

        // 12. Signed with someone else's key.
        {
            std::string otherPriv, otherPub;
            assert(manifest_security::GenerateKeyPair(otherPriv, otherPub));
            cdn.Publish(files, 7, launcherHash, otherPriv);
            assert(run().result == Result::Unreachable);
        }

        // 13. Garbage, empty list, or only unsafe paths: nothing to vouch for.
        cdn.manifest = "<html>502 Bad Gateway</html>";
        assert(run().result == Result::Unreachable);
        cdn.SignAndStore({ { "version", 9 }, { "files", nlohmann::json::array() } }, cdn.privateKey);
        assert(run().result == Result::Unreachable);
        cdn.SignAndStore({ { "version", 9 }, { "files", { { { "FileID", 1 }, { "FilePath", "../evil.dll" },
            { "FileHash", std::string(64, 'a') }, { "FileSize", 1 } } } } }, cdn.privateKey);
        assert(run().result == Result::Unreachable);
        assert(!fs::exists(root.parent_path() / "evil.dll"));

        // 14. Back to normal.
        cdn.Publish(files, 7, launcherHash);
        assert(run().result == Result::UpToDate);

        // 14b. The parse shortcut for an unchanged manifest never outlives a key change.
        {
            std::string otherPriv, otherPub;
            assert(manifest_security::GenerateKeyPair(otherPriv, otherPub));
            config::ManifestPublicKeyPem = otherPub;
            assert(run().result == Result::Unreachable);
            config::ManifestPublicKeyPem = publicKey;
            assert(run().result == Result::UpToDate);
        }

        // 15. Same size, content changed AND mtime restored: the quick check trusts
        //     the cache (documented limit); "Check Files" (full rehash) catches it.
        {
            const auto stamp = fs::last_write_time(files[1]);
            WriteFile(files[1], "map data XX");
            fs::last_write_time(files[1], stamp);
            std::vector<Arquivo> list;
            int localVersion = 1;
            ManifestManager::Parse(cdn.manifest, list, true, localVersion);
            FileVerifier verifier;
            assert(verifier.CountUpdates(list, true) == 1);
            WriteFile(files[1], "map data v1");
            TouchLater(files[1]);
            assert(run().result == Result::UpToDate);
        }

        // 16. Speed: a client the size of the real one (6,542 files) with a warm cache.
        {
            const int kFiles = 6542;
            std::vector<std::string> many;
            many.reserve(kFiles);
            for (int i = 0; i < kFiles; ++i)
            {
                const std::string p = "Big/dir" + std::to_string(i % 64) + "/f" + std::to_string(i) + ".dat";
                WriteFile(p, std::string(512 + (i % 7) * 100, static_cast<char>('a' + i % 26)));
                many.push_back(p);
            }
            cdn.Publish(many, 10, launcherHash);

            fs::remove("LauncherData/.hash_cache.json");
            auto cold = run();
            assert(cold.result == Result::UpToDate && cold.fileCount == kFiles);

            double worst = 0;
            for (int i = 0; i < 5; ++i)
            {
                auto warm = run();
                assert(warm.result == Result::UpToDate);
                worst = std::max(worst, warm.timings.totalMs);
            }
            std::cout << "       cold (no cache): " << preflight::Describe(cold) << std::endl;
            std::cout << "       warm, worst of 5: " << worst << " ms" << std::endl;
            assert(worst < 1000.0);

            // Deleting one file among 6,542 is still caught.
            fs::remove(many[4321]);
            auto o16 = run();
            assert(o16.result == Result::NeedsUpdate && o16.outdatedFiles == 1);
        }
    }
    catch (...)
    {
        fs::current_path(origCwd);
        config::ManifestRequireSignature = origRequire;
        config::ManifestPublicKeyPem = origKey;
        throw;
    }

    fs::current_path(origCwd);
    fs::remove_all(root);
    config::ManifestRequireSignature = origRequire;
    config::ManifestPublicKeyPem = origKey;
    std::cout << "[PASS] Preflight tests passed!" << std::endl;
}

/// Times the real preflight against an installed client and its live CDN:
///   TricksterLauncherTests.exe --preflight-bench <client dir> [runs]
int RunPreflightBench(const std::wstring& clientDir, int runs)
{
    config::Load(clientDir);
    fs::current_path(clientDir);
    EndpointManager endpoints({ config::LauncherCDN }, config::IsCDNUsingSSL);
    EndpointManager::CachedBody manifestCache; // same conditional GET as the launcher
    auto fetch = [&](const std::string& path, std::string& body)
    {
        return path == "/manifest.json" ? endpoints.FetchCached(path, manifestCache, body)
                                        : endpoints.Fetch(path, body);
    };

    std::cout << "CDN: " << config::LauncherCDN << (config::IsCDNUsingSSL ? " (https)" : " (http)") << std::endl;
    int failures = 0;
    for (int i = 0; i < runs; ++i)
    {
        const auto o = preflight::Run(fetch, fs::path(clientDir) / "Splash.exe");
        std::cout << "run " << (i + 1) << ": " << preflight::Describe(o) << std::endl;
        if (o.result != Result::UpToDate)
            ++failures;
    }
    return failures == 0 ? 0 : 2;
}
