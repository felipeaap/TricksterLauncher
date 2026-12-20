#include <algorithm>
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
#include "../Source/NewLauncher/DownloadManager.h"
#include "../Source/NewLauncher/EndpointManager.h"
#include "../Source/NewLauncher/Integrity.h"

void RunDownloadManagerTests()
{
    std::cout << "[TEST] Running DownloadManager mock HTTP tests..." << std::endl;

    httplib::Server svr;

    // Generate 1 MB test payload
    std::string testData(1024 * 1024, 'X');
    for (size_t i = 0; i < testData.size(); i += 1024)
        testData[i] = static_cast<char>('A' + (i / 1024) % 26);

    // Every request for testfile.bin records its cache-busting "h" query value.
    std::mutex seenMutex;
    std::vector<std::string> seenHashParams;
    svr.Get("/testfile.bin", [&](const httplib::Request& req, httplib::Response& res)
    {
        {
            std::lock_guard<std::mutex> lock(seenMutex);
            seenHashParams.push_back(req.has_param("h") ? req.get_param_value("h") : std::string("<none>"));
        }
        res.set_header("Accept-Ranges", "bytes");
        res.set_content_provider(
            testData.size(),
            "application/octet-stream",
            [&](size_t offset, size_t length, httplib::DataSink& sink)
            {
                sink.write(testData.data() + offset, length);
                return true;
            }
        );
    });

    auto handleSmallText = [&](const httplib::Request&, httplib::Response& res)
    {
        res.status = 200;
        res.set_content("Hello from mock server!", "text/plain");
    };
    svr.Get("/test_small.txt", handleSmallText);

    auto handleNoRange = [&](const httplib::Request&, httplib::Response& res)
    {
        // Explicitly ignores Range requests and always returns HTTP 200
        res.status = 200;
        res.set_header("Content-Length", std::to_string(testData.size()));
        res.set_content(testData, "application/octet-stream");
    };
    svr.Get("/no_range.bin", handleNoRange);

    // Like Cloudflare with a compressible type (text/plain, text/xml): Range is
    // ignored and the body comes back chunked, without Content-Length.
    std::atomic<int> chunkedRequests{ 0 };
    std::atomic<int> chunkedRangeRequests{ 0 };
    svr.Get("/chunked_text.txt", [&](const httplib::Request& req, httplib::Response& res)
    {
        ++chunkedRequests;
        if (req.has_header("Range"))
            ++chunkedRangeRequests;
        // httplib would answer 416 to a range on a body of unknown length; the
        // CDN does not look at the range at all.
        const_cast<httplib::Request&>(req).ranges.clear();
        res.status = 200;
        res.set_chunked_content_provider("text/plain",
            [&](size_t offset, httplib::DataSink& sink)
            {
                if (offset >= testData.size())
                {
                    sink.done();
                    return true;
                }
                const size_t length = (std::min)(static_cast<size_t>(64 * 1024), testData.size() - offset);
                sink.write(testData.data() + offset, length);
                return true;
            });
    });

    // manifest.json with validators, like nginx: 304 when the client's copy is current.
    std::string manifestBody = "{\"version\":1}";
    std::string manifestEtag = "W/\"v1\"";
    int manifestBodiesSent = 0;
    svr.Get("/manifest.json", [&](const httplib::Request& req, httplib::Response& res)
    {
        res.set_header("ETag", manifestEtag);
        res.set_header("Last-Modified", "Sun, 06 Dec 2026 14:30:35 GMT");
        if (req.get_header_value("If-None-Match") == manifestEtag)
        {
            res.status = 304;
            return;
        }
        ++manifestBodiesSent;
        res.set_content(manifestBody, "application/json");
    });

    const int port = 18088;
    std::thread serverThread([&]()
    {
        svr.listen("127.0.0.1", port);
    });

    // Wait for server startup
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    try
    {
        DownloadManager::Options options;
        options.maxRetries = 2;
        options.connectionTimeoutSeconds = 3;
        options.maxConnections = 2;
        options.multiConnectionThresholdBytes = 100 * 1024; // Lower threshold to test multi-connection
        options.segmentSizeBytes = 256 * 1024; // 256 KB segments

        DownloadManager dm("127.0.0.1:" + std::to_string(port), false, options);

        // 1. Test Get()
        std::string smallResponse = dm.Get("/test_small.txt");
        assert(smallResponse == "Hello from mock server!");

        // 1b. Conditional manifest fetch: unchanged -> 304 + cached body; changed -> new body.
        {
            EndpointManager endpoints({ "127.0.0.1:" + std::to_string(port) }, false);
            EndpointManager::CachedBody cache;
            std::string body;
            assert(endpoints.FetchCached("/manifest.json", cache, body));
            assert(body == "{\"version\":1}" && manifestBodiesSent == 1 && cache.validators.etag == "W/\"v1\"");
            body.clear();
            assert(endpoints.FetchCached("/manifest.json", cache, body));
            assert(body == "{\"version\":1}" && manifestBodiesSent == 1); // 304: nothing re-downloaded
            manifestBody = "{\"version\":2}";
            manifestEtag = "W/\"v2\"";
            assert(endpoints.FetchCached("/manifest.json", cache, body));
            assert(body == "{\"version\":2}" && manifestBodiesSent == 2 && cache.body == body);
            // A 304 to a request without validators is not a body: treated as a failure.
            DownloadManager plain("127.0.0.1:" + std::to_string(port), false);
            DownloadManager::Validators none;
            assert(plain.FetchIfChanged("/manifest.json", none, body) == DownloadManager::FetchStatus::Fetched);
        }

        // 2. Test Download() with multi-connection segments
        const std::filesystem::path tempDir = std::filesystem::temp_directory_path() / "TricksterLauncherTest";
        std::filesystem::create_directories(tempDir);
        const std::filesystem::path localOut = tempDir / "downloaded_test.bin";

        std::error_code ec;
        std::filesystem::remove(localOut, ec);

        long long totalProgressReceived = 0;
        bool errorTriggered = false;

        bool ok = dm.Download(
            "testfile.bin",
            localOut.string(),
            [&](long long curr, long long total) { totalProgressReceived = curr; },
            [](double) {},
            [&](const std::string& err) { std::cout << "DownloadManagerTest Error: " << err << std::endl; errorTriggered = true; }
        );

        assert(ok);
        assert(!errorTriggered);
        assert(std::filesystem::exists(localOut));
        assert(std::filesystem::file_size(localOut) == testData.size());

        // Verify content integrity
        std::ifstream inFile(localOut, std::ios::binary);
        std::string downloadedContent((std::istreambuf_iterator<char>(inFile)),
                                      std::istreambuf_iterator<char>());
        assert(downloadedContent == testData);
        inFile.close();

        // 3. Test Download() with hash matching
        const std::string testHash = "dummy_hash_12345";
        bool okWithHash = dm.Download(
            "testfile.bin",
            localOut.string(),
            [](long long, long long) {},
            [](double) {},
            [](const std::string&) {},
            testHash
        );
        assert(okWithHash);
        assert(std::filesystem::exists(localOut));
        assert(std::filesystem::file_size(localOut) == testData.size());

        // 4. Test Download() with knownSize bypass
        std::filesystem::remove(localOut, ec);
        bool okKnownSize = dm.Download(
            "testfile.bin",
            localOut.string(),
            [](long long, long long) {},
            [](double) {},
            [](const std::string&) {},
            {},
            static_cast<long long>(testData.size())
        );
        assert(okKnownSize);
        assert(std::filesystem::exists(localOut));
        assert(std::filesystem::file_size(localOut) == testData.size());

        // 5. Test Download() with strict SHA-256 validation
        const std::string realSha256 = integrity::createSHA256FromFile(localOut.string());
        assert(!realSha256.empty());

        // 5a. Matching SHA-256 succeeds, and every request (probe + each segment)
        //     carries the cache-busting "?h=" with the first 16 hex chars of the hash.
        std::filesystem::remove(localOut, ec);
        {
            std::lock_guard<std::mutex> lock(seenMutex);
            seenHashParams.clear();
        }
        bool okRealHash = dm.Download(
            "testfile.bin",
            localOut.string(),
            [](long long, long long) {},
            [](double) {},
            [](const std::string&) {},
            realSha256
        );
        assert(okRealHash);
        assert(std::filesystem::exists(localOut));
        {
            std::lock_guard<std::mutex> lock(seenMutex);
            assert(seenHashParams.size() >= 2); // segmented: several range requests
            for (const auto& h : seenHashParams)
                assert(h == realSha256.substr(0, 16));
        }

        // 5a'. The query itself: lowercase hex, 16 chars; nothing for short or non-hex hashes.
        assert(DownloadManager::CacheBustingQuery("ABCDEF0123456789FFFF") == "?h=abcdef0123456789");
        assert(DownloadManager::CacheBustingQuery("abc").empty());
        assert(DownloadManager::CacheBustingQuery("").empty());
        assert(DownloadManager::CacheBustingQuery("zzzzzzzzzzzzzzzzzzzz").empty());
        assert(DownloadManager::CacheBustingQuery("0123456789abcdef&x=1").size() == 19);

        // 5b. Mismatched 64-character SHA-256 fails and cleans up
        std::filesystem::remove(localOut, ec);
        const std::string badSha256(64, '0');
        bool failBadHash = dm.Download(
            "testfile.bin",
            localOut.string(),
            [](long long, long long) {},
            [](double) {},
            [](const std::string&) {},
            badSha256
        );
        assert(!failBadHash);
        assert(!std::filesystem::exists(localOut));

        // 6. Test Download() fallback when server ignores Range and returns HTTP 200
        std::filesystem::remove(localOut, ec);
        bool okFallback = dm.Download(
            "no_range.bin",
            localOut.string(),
            [](long long, long long) {},
            [](double) {},
            [](const std::string&) {},
            {},
            static_cast<long long>(testData.size()) // knownSize triggers multi-download attempt
        );
        assert(okFallback);
        assert(std::filesystem::exists(localOut));
        assert(std::filesystem::file_size(localOut) == testData.size());

        // 6b. A CDN that ignores Range on a file big enough to be segmented: one
        //     range request per connection at most, no per-segment retries, then a
        //     single plain stream (players saw the update "stuck" for minutes on
        //     data/lang/*.txt while every segment was retried with backoff).
        std::filesystem::remove(localOut, ec);
        {
            DownloadManager::Options slow = options;
            slow.maxRetries = 8;
            slow.retryDelayMilliseconds = 1000;
            DownloadManager cdn("127.0.0.1:" + std::to_string(port), false, slow);
            const auto started = std::chrono::steady_clock::now();
            const bool okChunked = cdn.Download(
                "chunked_text.txt",
                localOut.string(),
                [](long long, long long) {},
                [](double) {},
                [](const std::string&) {},
                {},
                static_cast<long long>(testData.size()));
            const auto elapsed = std::chrono::steady_clock::now() - started;
            assert(okChunked);
            assert(std::filesystem::file_size(localOut) == testData.size());
            assert(chunkedRangeRequests.load() <= slow.maxConnections);
            assert(chunkedRequests.load() - chunkedRangeRequests.load() == 1);
            assert(elapsed < std::chrono::seconds(3));
        }

        // 7. Test Download() with CancelCallback immediately aborting
        std::filesystem::remove(localOut, ec);
        std::atomic<bool> cancelNow{ true };
        bool cancelledOk = dm.Download(
            "testfile.bin",
            localOut.string(),
            [](long long, long long) {},
            [](double) {},
            [](const std::string&) {},
            {},
            static_cast<long long>(testData.size()),
            [&]() { return cancelNow.load(); }
        );
        assert(!cancelledOk);
        assert(!std::filesystem::exists(localOut));

        // 8. Test Download() mid-transfer cancellation via CancelCallback
        std::filesystem::remove(localOut, ec);
        cancelNow.store(false);
        int chunkCalls = 0;
        bool cancelledMidway = dm.Download(
            "testfile.bin",
            localOut.string(),
            [&](long long curr, long long total)
            {
                if (++chunkCalls >= 1)
                    cancelNow.store(true);
            },
            [](double) {},
            [](const std::string&) {},
            {},
            static_cast<long long>(testData.size()),
            [&]() { return cancelNow.load(); }
        );
        assert(!cancelledMidway);
        assert(!std::filesystem::exists(localOut));

        // Cleanup
        inFile.close();
        std::filesystem::remove(localOut, ec);
        std::filesystem::remove_all(tempDir, ec);

        std::cout << "[PASS] DownloadManager mock HTTP tests passed!" << std::endl;
    }
    catch (...)
    {
        svr.stop();
        if (serverThread.joinable())
            serverThread.join();
        throw;
    }

    svr.stop();
    if (serverThread.joinable())
        serverThread.join();
}
