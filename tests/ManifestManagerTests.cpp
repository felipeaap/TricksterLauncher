#include <cassert>
#include <iostream>
#include <string>
#include <vector>

#include "../Source/NewLauncher/Config.h"
#include "../Source/NewLauncher/ManifestManager.h"
#include "../Source/NewLauncher/ManifestSecurity.h"

void RunManifestManagerTests()
{
    std::cout << "[TEST] Running ManifestManager tests..." << std::endl;

    const bool origRequireSig = config::ManifestRequireSignature;
    config::ManifestRequireSignature = false;

    try
    {
        // ── Test 1: Parse valid JSON manifest ──
        {
            const char* json = R"({
                "version": 42,
                "files": [
                    {
                        "FileID": 1,
                        "FileHash": "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855",
                        "FilePath": "data/map01.dat",
                        "FileSize": 1024,
                        "PackedHash": "a1b2c3d4e5f60000000000000000000000000000000000000000000000000000",
                        "PackedSize": 300,
                        "ToUpdate": false
                    },
                    {
                        "FileID": 2,
                        "FileHash": "a1b2c3d4e5f60000000000000000000000000000000000000000000000000000",
                        "FilePath": "bgm/theme.mp3",
                        "FileSize": 2048576,
                        "ToUpdate": false
                    }
                ]
            })";

            std::vector<Arquivo> files;
            int localVer = 10;
            int parsedVer = ManifestManager::Parse(json, files, true, localVer);

            assert(parsedVer == 42);
            assert(files.size() == 2);
            assert(files[0].FileID == 1);
            assert(files[0].FilePath == "data/map01.dat");
            assert(files[0].FileSize == 1024);
            assert(files[0].DownloadSize() == 300);
            assert(files[1].PackedHash.empty() && files[1].DownloadSize() == 2048576);
            assert(files[1].FileID == 2);
            assert(files[1].FilePath == "bgm/theme.mp3");
            assert(files[1].FileSize == 2048576);
        }

        // ── Test 2: Case-insensitive duplicate merging ──
        {
            const char* json = R"({
                "version": 10,
                "files": [
                    { "FileID": 1, "FileHash": "hash1", "FilePath": "data/item.dat", "FileSize": 100 },
                    { "FileID": 2, "FileHash": "hash2", "FilePath": "DATA/ITEM.DAT", "FileSize": 200 }
                ]
            })";

            std::vector<Arquivo> files;
            int localVer = 0;
            ManifestManager::Parse(json, files, true, localVer);

            assert(files.size() == 1);
            assert(files[0].FileID == 2);
            assert(files[0].FileHash == "hash2");
            assert(files[0].FileSize == 200);
        }

        // ── Test 3: File list is always loaded, even when version is up-to-date ──
        {
            const char* json = R"({
                "version": 5,
                "files": [
                    { "FileID": 1, "FileHash": "hash1", "FilePath": "data/item.dat", "FileSize": 100 }
                ]
            })";

            std::vector<Arquivo> files;
            int localVer = 5; // already on version 5
            int parsedVer = ManifestManager::Parse(json, files, false, localVer);

            assert(parsedVer == 5);
            // Integrity is always checked against the latest manifest
            assert(files.size() == 1);

            // Full check also parses files
            parsedVer = ManifestManager::Parse(json, files, true, localVer);
            assert(parsedVer == 5);
            assert(files.size() == 1);
        }

        // ── Test 4: Corrupt JSON / garbage data ──
        {
            std::vector<Arquivo> files;
            int localVer = 7;
            int parsedVer = ManifestManager::Parse("NOT A JSON STRING", files, true, localVer);
            assert(parsedVer == 1); // reset to 1 by isFullCheck or localVer
            assert(files.empty());
        }

        // ── Test 5: Empty input ──
        {
            std::vector<Arquivo> files;
            int localVer = 9;
            int parsedVer = ManifestManager::Parse("", files, false, localVer);
            assert(parsedVer == 9);
            assert(files.empty());
        }

        // ── Test 6: Fetch callback integration with ManifestManager instance ──
        {
            ManifestManager manager([](const std::string& path) -> std::string
            {
                if (path == "/manifest.json")
                {
                    return R"({"version": 99, "files": [{"FileID": 1, "FilePath": "a.txt", "FileHash": "h", "FileSize": 10}]})";
                }
                return "";
            });

            std::vector<Arquivo> files;
            int localVer = 1;
            int resVer = manager.Load(files, true, localVer);
            assert(resVer == 99);
            assert(files.size() == 1);
            assert(files[0].FilePath == "a.txt");
        }

        // ── Test 7: Path Traversal security filtering ──
        {
            std::string clean;
            assert(!ManifestManager::IsSafeRelativePath("../../Windows/System32/evil.dll", &clean));
            assert(!ManifestManager::IsSafeRelativePath("../evil.exe", &clean));
            assert(!ManifestManager::IsSafeRelativePath("data/../../evil.exe", &clean));
            assert(!ManifestManager::IsSafeRelativePath("C:\\Windows\\System32\\cmd.exe", &clean));
            assert(!ManifestManager::IsSafeRelativePath("/etc/passwd", &clean));
            assert(!ManifestManager::IsSafeRelativePath("\\\\network_share\\evil.exe", &clean));
            assert(!ManifestManager::IsSafeRelativePath("", &clean));

            assert(ManifestManager::IsSafeRelativePath("data/item.dat", &clean));
            assert(clean == "data/item.dat");
            assert(ManifestManager::IsSafeRelativePath("data\\sub\\file.bin", &clean));
            assert(clean == "data/sub/file.bin");

            // Verify that Parse discards malicious path traversal entries from manifest
            const char* maliciousJson = R"({
                "version": 100,
                "files": [
                    { "FileID": 1, "FilePath": "../../System32/evil.dll", "FileHash": "h1", "FileSize": 50 },
                    { "FileID": 2, "FilePath": "C:\\Windows\\cmd.exe", "FileHash": "h2", "FileSize": 50 },
                    { "FileID": 3, "FilePath": "safe_folder/game.dat", "FileHash": "h3", "FileSize": 100 }
                ]
            })";

            std::vector<Arquivo> files;
            int localVer = 0;
            ManifestManager::Parse(maliciousJson, files, true, localVer);

            assert(files.size() == 1);
            assert(files[0].FileID == 3);
            assert(files[0].FilePath == "safe_folder/game.dat");
        }
    }
    catch (...)
    {
        config::ManifestRequireSignature = origRequireSig;
        throw;
    }

    config::ManifestRequireSignature = origRequireSig;
    std::cout << "[PASS] ManifestManager tests passed!" << std::endl;
}
