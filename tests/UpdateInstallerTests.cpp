#include <atomic>
#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#define CPPHTTPLIB_OPENSSL_SUPPORT
#include "httplib.h"
#include "../Source/NewLauncher/Integrity.h"
#include "../Source/NewLauncher/FileVerifier.h"
#include "../Source/NewLauncher/UpdateInstaller.h"

void RunUpdateInstallerTests()
{
    std::cout << "[TEST] Running UpdateInstaller tests..." << std::endl;

    const std::filesystem::path tmpDir =
        std::filesystem::temp_directory_path() / "TricksterInstallerTests";
    std::filesystem::create_directories(tmpDir);

    const std::filesystem::path origCurrent = std::filesystem::current_path();
    std::filesystem::current_path(tmpDir);

    httplib::Server svr;

    const std::string fileContent = "This is a test file content for update installer verification.";
    const std::string fileHash = "e3f1e948c26dd44669866166113b28b76c8c1ee127b38feec4a572c676dff066"; // Calculated below

    auto handleFile = [&](const httplib::Request&, httplib::Response& res)
    {
        res.set_header("Accept-Ranges", "bytes");
        res.set_content_provider(
            fileContent.size(),
            "application/octet-stream",
            [&](size_t offset, size_t length, httplib::DataSink& sink)
            {
                sink.write(fileContent.data() + offset, length);
                return true;
            }
        );
    };
    svr.Get("/nested/path/downloaded_file.dat", handleFile);

    // Multi-file payloads of different sizes (deterministic content per name)
    auto makeContent = [](size_t size, char seed)
    {
        std::string data(size, '\0');
        for (size_t i = 0; i < size; ++i)
            data[i] = static_cast<char>(seed + (i * 31) % 97);
        return data;
    };
    const std::vector<std::pair<std::string, std::string>> multiFiles = {
        { "multi/a.dat", makeContent(150 * 1024, 'a') },
        { "multi/b.dat", makeContent(900 * 1024, 'b') },
        { "multi/c.dat", makeContent(40 * 1024, 'c') },
        { "multi/d.dat", makeContent(2 * 1024 * 1024, 'd') },
        { "multi/e.dat", makeContent(300 * 1024, 'e') },
        { "multi/f.dat", makeContent(10 * 1024, 'f') },
    };
    for (const auto& [path, content] : multiFiles)
    {
        const std::string* body = &content;
        svr.Get("/" + path, [body](const httplib::Request&, httplib::Response& res)
        {
            res.set_header("Accept-Ranges", "bytes");
            res.set_content(*body, "application/octet-stream");
        });
    }
    svr.Get("/retry/a_ok.dat", [&](const httplib::Request&, httplib::Response& res)
    { res.set_content(multiFiles[0].second, "application/octet-stream"); });
    svr.Get("/retry/c_ok.dat", [&](const httplib::Request&, httplib::Response& res)
    { res.set_content(multiFiles[2].second, "application/octet-stream"); });

    const int port = 18092;
    std::thread serverThread([&]()
    {
        svr.listen("127.0.0.1", port);
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    try
    {
        // ── Test 1: 0 updates returns true immediately ──
        {
            UpdateInstaller installer({ "127.0.0.1:18092" }, false);
            bool progressCalled = false;
            bool result = installer.Install({}, 0, [&](float f, float t)
            {
                assert(f == 1.0f);
                assert(t == 1.0f);
                progressCalled = true;
            });
            assert(result == true);
            assert(progressCalled == true);
        }

        // ── Test 2: Skip non-update files ──
        {
            UpdateInstaller installer({ "127.0.0.1:18092" }, false);
            std::vector<Arquivo> files = {
                { 1, "somehash", "skip_me.dat", false, 100 }
            };
            bool result = installer.Install(files, 0);
            assert(result == true);
            assert(!std::filesystem::exists("skip_me.dat"));
        }

        // Compute real sha of fileContent
        std::string realHash;
        {
            std::ofstream f("temp_calc.dat");
            f << fileContent;
        }
        realHash = integrity::createSHA256FromFile("temp_calc.dat");
        std::filesystem::remove("temp_calc.dat");

        // ── Test 3: Download and install single file with nested directory creation ──
        {
            UpdateInstaller installer({ "127.0.0.1:18092" }, false);
            std::vector<Arquivo> files = {
                { 1, realHash, "nested/path/downloaded_file.dat", true, static_cast<long long>(fileContent.size()) }
            };

            std::string lastMessage;
            float lastProgress = 0.0f;
            bool result = installer.Install(
                files,
                1,
                [&](float f, float t) { lastProgress = t; },
                [&](const std::string& msg) { lastMessage = msg; });

            assert(result == true);
            assert(std::filesystem::exists("nested/path/downloaded_file.dat"));
            assert(lastProgress == 1.0f);
            assert(lastMessage == "downloaded_file.dat");

            // Verify content
            std::ifstream readIn("nested/path/downloaded_file.dat");
            std::string readContent((std::istreambuf_iterator<char>(readIn)), std::istreambuf_iterator<char>());
            assert(readContent == fileContent);
        }

        // ── Test 4: Verify installed file was recorded in .hash_cache.json ──
        {
            assert(std::filesystem::exists("LauncherData/.hash_cache.json"));
            std::vector<Arquivo> verifyFiles = {
                { 1, realHash, "nested/path/downloaded_file.dat", false, static_cast<long long>(fileContent.size()) }
            };
            FileVerifier verifier;
            int updatesNeeded = verifier.CountUpdates(verifyFiles);
            assert(updatesNeeded == 0);
            assert(verifyFiles[0].ToUpdate == false);
        }

        auto hashOf = [](const std::string& content)
        {
            {
                std::ofstream f("temp_hash.dat", std::ios::binary);
                f << content;
            }
            const std::string h = integrity::createSHA256FromFile("temp_hash.dat");
            std::filesystem::remove("temp_hash.dat");
            return h;
        };

        DownloadManager::Options fastOptions;
        fastOptions.maxRetries = 0;
        fastOptions.retryDelayMilliseconds = 0;

        // ── Test 5: Parallel multi-file install reports monotonic, byte-based progress ──
        {
            std::vector<Arquivo> files;
            long long totalBytes = 0;
            int id = 1;
            for (const auto& [path, content] : multiFiles)
            {
                files.push_back({ id++, hashOf(content), path, true, static_cast<long long>(content.size()) });
                totalBytes += static_cast<long long>(content.size());
            }

            UpdateInstaller installer({ "127.0.0.1:18092" }, false, fastOptions);
            std::mutex m;
            std::vector<float> fractions;
            InstallProgress last;
            std::vector<std::string> completed;

            const bool result = installer.Install(
                files, static_cast<int>(files.size()), {}, {}, {}, {},
                [&](const InstallProgress& p)
                {
                    std::lock_guard<std::mutex> lock(m);
                    fractions.push_back(p.fraction);
                    last = p;
                },
                &completed);

            assert(result == true);
            assert(completed.size() == files.size());
            assert(!fractions.empty());
            for (size_t i = 1; i < fractions.size(); ++i)
                assert(fractions[i] >= fractions[i - 1] && "progress must never go backwards");
            assert(last.fraction == 1.0f);
            assert(last.bytesTotal == totalBytes);
            assert(last.bytesDone == totalBytes);
            assert(last.filesDone == static_cast<int>(files.size()));
            assert(last.filesTotal == static_cast<int>(files.size()));
            assert(!last.sizeUnknown);
        }

        // ── Test 6: One failing file does not abort the others ──
        {
            std::vector<Arquivo> files = {
                { 1, hashOf(multiFiles[0].second), "retry/a_ok.dat", true, static_cast<long long>(multiFiles[0].second.size()) },
                { 2, "deadbeef", "retry/missing.dat", true, 1234 },
                { 3, hashOf(multiFiles[2].second), "retry/c_ok.dat", true, static_cast<long long>(multiFiles[2].second.size()) },
            };
            UpdateInstaller installer({ "127.0.0.1:18092" }, false, fastOptions);
            std::vector<std::string> completed;
            const bool result = installer.Install(files, 3, {}, {}, {}, {}, {}, &completed);

            assert(result == false);
            assert(completed.size() == 2);
            assert(std::filesystem::exists("retry/a_ok.dat"));
            assert(std::filesystem::exists("retry/c_ok.dat"));
            assert(!std::filesystem::exists("retry/missing.dat"));
        }

        // ── Test 7: Cancellation (pause) stops immediately ──
        {
            std::vector<Arquivo> files = {
                { 1, hashOf(multiFiles[3].second), "cancel/d.dat", true, static_cast<long long>(multiFiles[3].second.size()) },
            };
            UpdateInstaller installer({ "127.0.0.1:18092" }, false, fastOptions);
            const bool result = installer.Install(files, 1, {}, {}, {}, []() { return true; });
            assert(result == false);
            assert(!std::filesystem::exists("cancel/d.dat"));
        }

        // ── Test 8: Compressed copies: used when good, the whole file otherwise ──
        {
            std::string plain(600000, '\0');
            for (size_t i = 0; i < plain.size(); ++i)
                plain[i] = static_cast<char>(97 + i * 7 % 23);
            // zstd -9 of `plain`, and of "another file".
            const unsigned char good[] = {0x28,0xb5,0x2f,0xfd,0xa0,0xc0,0x27,0x09,0x00,0xfc,0x00,0x00,0xb8,0x61,0x68,0x6f,0x76,0x66,0x6d,0x74,0x64,0x6b,0x72,0x62,0x69,0x70,0x77,0x67,0x6e,0x75,0x65,0x6c,0x73,0x63,0x6a,0x71,0x01,0x00,0xcd,0xff,0x35,0x9f,0x4d,0x44,0x00,0x00,0x00,0x01,0x00,0xfd,0xff,0x9a,0x4f,0x20,0x44,0x00,0x00,0x00,0x01,0x00,0xfd,0xff,0x9a,0x4f,0x20,0x44,0x00,0x00,0x00,0x01,0x00,0xfd,0xff,0x9a,0x4f,0x20,0x45,0x00,0x00,0x00,0x01,0x00,0xbd,0x27,0x9a,0x4f,0x20};
            const unsigned char other[] = {0x28,0xb5,0x2f,0xfd,0x20,0x0c,0x61,0x00,0x00,0x61,0x6e,0x6f,0x74,0x68,0x65,0x72,0x20,0x66,0x69,0x6c,0x65};
            const std::string packedGood(reinterpret_cast<const char*>(good), sizeof(good));
            const std::string packedOther(reinterpret_cast<const char*>(other), sizeof(other));
            const std::string packedCut = packedGood.substr(0, packedGood.size() - 5);
            const std::string hash = hashOf(plain);

            struct Case { const char* name; const std::string* packed; bool wholeServed; bool expected; bool wantsWhole; };
            const Case cases[] = {
                { "good",    &packedGood,  false, true,  false }, // the whole file is never asked for
                { "missing", nullptr,      true,  true,  true  },
                { "other",   &packedOther, true,  true,  true  },
                { "cut",     &packedCut,   true,  true,  true  },
                { "none",    &packedCut,   false, false, true  }, // nothing good anywhere: nothing installed
            };
            int port8 = 18193;
            for (const Case& test : cases)
            {
                std::atomic<int> whole{ 0 };
                httplib::Server cdn;
                if (test.packed)
                    cdn.Get("/packed/" + hash + ".zst", [&](const httplib::Request&, httplib::Response& res)
                    { res.set_content(*test.packed, "application/octet-stream"); });
                cdn.Get("/packed8/file.dat", [&](const httplib::Request&, httplib::Response& res)
                {
                    ++whole;
                    if (test.wholeServed) res.set_content(plain, "application/octet-stream");
                    else res.status = 404;
                });
                std::thread serving([&]() { cdn.listen("127.0.0.1", port8); });
                cdn.wait_until_ready();

                std::vector<Arquivo> files = {
                    { 1, hash, "packed8/file.dat", true, static_cast<long long>(plain.size()) },
                };
                files[0].PackedSize = test.packed ? static_cast<long long>(test.packed->size()) : 87;
                files[0].PackedHash = hashOf(test.packed ? *test.packed : packedGood);
                long long total = 0;
                UpdateInstaller installer({ "127.0.0.1:" + std::to_string(port8) }, false, fastOptions);
                const bool result = installer.Install(files, 1, {}, {}, {}, {},
                    [&](const InstallProgress& p) { total = p.bytesTotal; });
                cdn.stop();
                serving.join();

                std::cout << "   packed copy: " << test.name << std::endl;
                assert(result == test.expected);
                assert((whole.load() > 0) == test.wantsWhole);
                assert(total == files[0].PackedSize);
                assert(std::filesystem::exists("packed8/file.dat") == test.expected);
                if (test.expected)
                    assert(integrity::createSHA256FromFile("packed8/file.dat") == hash);
                // Nothing of the copy is left behind.
                for (const auto& entry : std::filesystem::recursive_directory_iterator("LauncherData"))
                    assert(entry.is_directory() || entry.path().string().find("packed8") == std::string::npos);
                std::filesystem::remove_all("packed8");
                ++port8;
            }
        }
    }
    catch (...)
    {
        svr.stop();
        if (serverThread.joinable())
            serverThread.join();
        std::filesystem::current_path(origCurrent);
        std::filesystem::remove_all(tmpDir);
        throw;
    }

    svr.stop();
    if (serverThread.joinable())
        serverThread.join();

    std::filesystem::current_path(origCurrent);
    std::filesystem::remove_all(tmpDir);

    std::cout << "[PASS] UpdateInstaller tests passed!" << std::endl;
}
