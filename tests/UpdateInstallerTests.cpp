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
