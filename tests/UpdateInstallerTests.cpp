#include <cassert>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <iostream>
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
