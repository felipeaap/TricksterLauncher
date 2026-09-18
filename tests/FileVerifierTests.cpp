#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "../Source/NewLauncher/FileVerifier.h"
#include "../Source/NewLauncher/Integrity.h"

void RunFileVerifierTests()
{
    std::cout << "[TEST] Running FileVerifier & Cache tests..." << std::endl;

    const std::filesystem::path tmpDir =
        std::filesystem::temp_directory_path() / "TricksterVerifierTests";
    std::filesystem::create_directories(tmpDir);

    const std::filesystem::path origCurrent = std::filesystem::current_path();
    std::filesystem::current_path(tmpDir);

    try
    {
        // Setup test files
        const std::string file1Path = "data/file1.dat";
        const std::string file2Path = "data/file2.dat";
        const std::string file3Path = "data/file3.dat";

        std::filesystem::create_directories("data");

        // file1: Valid matching content
        {
            std::ofstream f(file1Path, std::ios::binary);
            f << "Original content for file 1";
        }
        const std::string file1Hash = integrity::createSHA256FromFile(file1Path);
        const long long file1Size = static_cast<long long>(std::filesystem::file_size(file1Path));

        // file2: Corrupted content (same size, wrong hash)
        {
            std::ofstream f(file2Path, std::ios::binary);
            f << "Original content for file 2";
        }
        const std::string wrongFile2Hash(64, 'a');
        const long long file2Size = static_cast<long long>(std::filesystem::file_size(file2Path));

        // file3: Does not exist locally
        const std::string file3Hash(64, 'b');
        const long long file3Size = 100;

        std::vector<Arquivo> files = {
            { 1, file1Hash, file1Path, false, file1Size },
            { 2, wrongFile2Hash, file2Path, false, file2Size },
            { 3, file3Hash, file3Path, false, file3Size }
        };

        size_t progressCallCount = 0;
        FileVerifier verifier([&](size_t current, size_t total, const Arquivo&)
        {
            assert(current <= total);
            assert(total == 3);
            progressCallCount++;
        });

        // ── Test 1: Initial verification ──
        int updates = verifier.CountUpdates(files);
        assert(updates == 2); // file2 (corrupted) + file3 (missing)
        assert(files[0].ToUpdate == false);
        assert(files[1].ToUpdate == true);
        assert(files[2].ToUpdate == true);
        assert(progressCallCount == 3);

        // ── Test 2: Cache hit verification ──
        // Verifying again without changes should use cache for file1
        progressCallCount = 0;
        updates = verifier.CountUpdates(files);
        assert(updates == 2);
        assert(files[0].ToUpdate == false);

        // ── Test 3: Fast-path size mismatch ──
        // Modify manifest size for file1 without changing file
        files[0].FileSize = file1Size + 999;
        updates = verifier.CountUpdates(files);
        assert(files[0].ToUpdate == true); // Caught by size mismatch fast-path

        // Restore file1 manifest size
        files[0].FileSize = file1Size;

        // ── Test 4: File modification invalidates cache ──
        {
            // Append data to file1
            std::ofstream f(file1Path, std::ios::binary | std::ios::app);
            f << " extra appended content";
        }
        files[0].FileSize = static_cast<long long>(std::filesystem::file_size(file1Path));
        // Manifest still expects original hash -> should detect modification
        updates = verifier.CountUpdates(files);
        assert(files[0].ToUpdate == true);

        // ── Test 5: Empty files list ──
        std::vector<Arquivo> emptyFiles;
        FileVerifier emptyVerifier;
        assert(emptyVerifier.CountUpdates(emptyFiles) == 0);

        // ── Test 6: Corrupted cache recovery ──
        // Write invalid JSON to cache file and verify it doesn't crash
        const std::filesystem::path cachePath = "LauncherData/.hash_cache.json";
        std::filesystem::create_directories(cachePath.parent_path());
        {
            std::ofstream f(cachePath);
            f << "{ corrupt garbage JSON !@#$%^&*() }";
        }
        updates = verifier.CountUpdates(files);
        assert(updates >= 0);

        // ── Test 7: RecordInCacheBatch functionality ──
        std::vector<std::pair<std::string, std::string>> batch = {
            { file1Path, integrity::createSHA256FromFile(file1Path) },
            { file2Path, integrity::createSHA256FromFile(file2Path) }
        };
        FileVerifier::RecordInCacheBatch(batch);

        std::vector<Arquivo> batchCheckFiles = {
            { 1, batch[0].second, file1Path, false, static_cast<long long>(std::filesystem::file_size(file1Path)) },
            { 2, batch[1].second, file2Path, false, static_cast<long long>(std::filesystem::file_size(file2Path)) }
        };
        int batchUpdates = verifier.CountUpdates(batchCheckFiles);
        assert(batchUpdates == 0); // Both files verified from updated cache
    }
    catch (...)
    {
        std::filesystem::current_path(origCurrent);
        std::filesystem::remove_all(tmpDir);
        throw;
    }

    std::filesystem::current_path(origCurrent);
    std::filesystem::remove_all(tmpDir);

    std::cout << "[PASS] FileVerifier & Cache tests passed!" << std::endl;
}
