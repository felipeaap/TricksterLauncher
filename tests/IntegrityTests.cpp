#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "../Source/NewLauncher/Integrity.h"

void RunIntegrityTests()
{
    std::cout << "[TEST] Running Integrity & Hashing tests..." << std::endl;

    const std::filesystem::path tmpDir =
        std::filesystem::temp_directory_path() / "TricksterIntegrityTests";
    std::filesystem::create_directories(tmpDir);

    try
    {
        // ── Test 1: Non-existent file returns empty string gracefully ──
        {
            const std::string badPath = (tmpDir / "does_not_exist.bin").string();
            assert(integrity::createSHA256FromFile(badPath).empty());
            assert(integrity::createMD5FromFile(badPath).empty());
            assert(integrity::createHashFromFile(badPath, "anyhash").empty());
        }

        // ── Test 2: Empty (0-byte) file produces standard SHA-256 & MD5 ──
        {
            const std::filesystem::path emptyFile = tmpDir / "empty.dat";
            {
                std::ofstream f(emptyFile, std::ios::binary);
            }
            const std::string sha = integrity::createSHA256FromFile(emptyFile.string());
            const std::string md5 = integrity::createMD5FromFile(emptyFile.string());

            assert(sha == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
            assert(md5 == "d41d8cd98f00b204e9800998ecf8427e");
        }

        // ── Test 3: Known content hashing ──
        {
            const std::filesystem::path sampleFile = tmpDir / "sample.txt";
            {
                std::ofstream f(sampleFile, std::ios::binary);
                f << "The quick brown fox jumps over the lazy dog";
            }
            // Known SHA-256 for "The quick brown fox jumps over the lazy dog"
            const std::string expectedSha = "d7a8fbb307d7809469ca9ab4b008203e90d4f1ec3e3e68cb4e5eef1e2dd73a4b";
            // Known MD5 for "The quick brown fox jumps over the lazy dog"
            const std::string expectedMd5 = "9e107d9d372bb6826bd81d3542a419d6";

            const std::string actualSha = integrity::createSHA256FromFile(sampleFile.string());
            const std::string actualMd5 = integrity::createMD5FromFile(sampleFile.string());

            assert(actualSha == expectedSha);
            assert(actualMd5 == expectedMd5);
        }

        // ── Test 4: Dispatch via createHashFromFile (64 vs 32 chars) ──
        {
            const std::filesystem::path sampleFile = tmpDir / "sample.txt";
            const std::string dummySha64(64, '0');
            const std::string dummyMd5_32(32, '0');

            const std::string shaResult = integrity::createHashFromFile(sampleFile.string(), dummySha64);
            const std::string md5Result = integrity::createHashFromFile(sampleFile.string(), dummyMd5_32);

            assert(shaResult.length() == 64);
            assert(md5Result.length() == 32);
        }

        // ── Test 5: Multi-chunk large file (>16MB boundary for MapViewOfFile) ──
        {
            const std::filesystem::path largeFile = tmpDir / "large_payload.bin";
            const size_t largeSize = 17 * 1024 * 1024; // 17 MB
            {
                std::ofstream f(largeFile, std::ios::binary);
                std::vector<char> block(64 * 1024, 'Z');
                size_t written = 0;
                while (written < largeSize)
                {
                    f.write(block.data(), block.size());
                    written += block.size();
                }
            }

            const std::string largeHash = integrity::createSHA256FromFile(largeFile.string());
            assert(!largeHash.empty());
            assert(largeHash.length() == 64);

            // Re-hash to verify determinism across chunks
            const std::string largeHash2 = integrity::createSHA256FromFile(largeFile.string());
            assert(largeHash == largeHash2);
        }

        // ── Test 6: Directory path passed instead of file ──
        {
            assert(integrity::createSHA256FromFile(tmpDir.string()).empty());
            assert(integrity::createMD5FromFile(tmpDir.string()).empty());
        }
    }
    catch (...)
    {
        std::filesystem::remove_all(tmpDir);
        throw;
    }

    std::filesystem::remove_all(tmpDir);
    std::cout << "[PASS] Integrity & Hashing tests passed!" << std::endl;
}
