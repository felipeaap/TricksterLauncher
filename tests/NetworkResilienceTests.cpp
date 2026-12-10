#include <atomic>
#include <cassert>
#include <chrono>
#include <cstdlib>
#include <iostream>
#include <string>
#include <thread>

#define CPPHTTPLIB_OPENSSL_SUPPORT
#include "httplib.h"
#include "../Source/NewLauncher/DownloadManager.h"
#include "../Source/NewLauncher/EndpointManager.h"
#include "../Source/NewLauncher/NetDiagnostics.h"
#include "../Source/NewLauncher/SslUtils.h"

namespace
{
void TestDiagnosticsBasics()
{
    net_diag::Reset();
    assert(net_diag::Last().kind == net_diag::Failure::None);

    net_diag::Record(net_diag::Failure::Http, "cdn.example", "/v2/manifest.json", "HTTP 403", 403);
    const auto report = net_diag::Last();
    assert(report.kind == net_diag::Failure::Http && report.httpStatus == 403);
    assert(std::string(net_diag::HintKey(report)) == "launcher_net_hint_blocked");
    assert(net_diag::Describe(report).find("cdn.example/v2/manifest.json") != std::string::npos);

    assert(net_diag::IsTransient(net_diag::Failure::Network, 0));
    assert(net_diag::IsTransient(net_diag::Failure::Http, 503));
    assert(net_diag::IsTransient(net_diag::Failure::Http, 429));
    assert(!net_diag::IsTransient(net_diag::Failure::Http, 404));
    assert(!net_diag::IsTransient(net_diag::Failure::Certificate, 0));

    net_diag::Report cert;
    cert.kind = net_diag::Failure::Certificate;
    assert(std::string(net_diag::HintKey(cert)) == "launcher_net_hint_certificate");
    net_diag::Report net;
    net.kind = net_diag::Failure::Network;
    assert(std::string(net_diag::HintKey(net)) == "launcher_net_hint_network");

    net_diag::Reset();
    assert(net_diag::Last().kind == net_diag::Failure::None);
    std::cout << "  [OK] net_diag record / classify / hints" << std::endl;
}

void TestMetadataRetries()
{
    httplib::Server svr;
    std::atomic<int> flakyHits{ 0 };
    std::atomic<int> flakyCondHits{ 0 };
    std::atomic<int> missingHits{ 0 };
    std::atomic<int> forbiddenHits{ 0 };

    // Fails twice with 503, then serves: a metadata fetch must ride it out.
    svr.Get("/v2/flaky.txt", [&](const httplib::Request&, httplib::Response& res)
    {
        if (++flakyHits <= 2) { res.status = 503; return; }
        res.set_content("ok", "text/plain");
    });
    svr.Get("/v2/flaky-manifest.json", [&](const httplib::Request&, httplib::Response& res)
    {
        if (++flakyCondHits == 1) { res.status = 502; return; }
        res.set_header("ETag", "\"m1\"");
        res.set_content("{\"version\":1}", "application/json");
    });
    svr.Get("/v2/missing.txt", [&](const httplib::Request&, httplib::Response& res)
    {
        ++missingHits;
        res.status = 404;
    });
    svr.Get("/v2/forbidden.txt", [&](const httplib::Request&, httplib::Response& res)
    {
        ++forbiddenHits;
        res.status = 403;
    });

    const int port = svr.bind_to_any_port("127.0.0.1");
    std::thread serverThread([&]() { svr.listen_after_bind(); });
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    try
    {
        DownloadManager::Options options;
        options.connectionTimeoutSeconds = 2;
        options.retryDelayMilliseconds = 100;
        const std::string host = "127.0.0.1:" + std::to_string(port) + "/v2";
        DownloadManager dm(host, false, options);

        std::string body;
        net_diag::Reset();
        assert(dm.Fetch("/flaky.txt", body) && body == "ok");
        assert(flakyHits == 3);

        DownloadManager::Validators validators;
        assert(dm.FetchIfChanged("/flaky-manifest.json", validators, body) == DownloadManager::FetchStatus::Fetched);
        assert(body == "{\"version\":1}" && validators.etag == "\"m1\"" && flakyCondHits == 2);

        // A 404 is final: one request, recorded with its status and path.
        net_diag::Reset();
        assert(!dm.Fetch("/missing.txt", body) && body.empty());
        assert(missingHits == 1);
        auto report = net_diag::Last();
        assert(report.kind == net_diag::Failure::Http && report.httpStatus == 404);
        assert(report.host == "127.0.0.1" && report.path == "/v2/missing.txt");

        // A 403 (blocked) is not retried either, and maps to the "blocked" hint.
        net_diag::Reset();
        assert(!dm.Fetch("/forbidden.txt", body));
        assert(forbiddenHits == 1);
        assert(std::string(net_diag::HintKey(net_diag::Last())) == "launcher_net_hint_blocked");

        // Nothing listening: a network failure, retried, with the cause spelled out.
        {
            httplib::Server probe;
            const int deadPort = probe.bind_to_any_port("127.0.0.1");
            probe.stop(); // port released: connections are refused
            DownloadManager dead("127.0.0.1:" + std::to_string(deadPort), false, options);
            net_diag::Reset();
            const auto t0 = std::chrono::steady_clock::now();
            assert(!dead.Fetch("/maintenance.txt", body));
            const auto elapsed = std::chrono::steady_clock::now() - t0;
            report = net_diag::Last();
            assert(report.kind == net_diag::Failure::Network);
            // Windows retries SYNs to a closed port, so this ends as "refused" or "timed out".
            assert(report.detail.find("connection") != std::string::npos ||
                   report.detail.find("timed out") != std::string::npos);
            // Two backoff pauses (250 ms + 500 ms) prove the three attempts happened.
            assert(elapsed >= std::chrono::milliseconds(700));
        }

        // A name that cannot resolve is reported as a DNS failure.
        {
            DownloadManager::Options quick = options;
            quick.retryDelayMilliseconds = 0;
            DownloadManager nowhere("launcher-test.invalid", false, quick);
            net_diag::Reset();
            assert(!nowhere.Fetch("/maintenance.txt", body));
            report = net_diag::Last();
            assert(report.kind == net_diag::Failure::Network);
            assert(report.detail.find("DNS lookup failed") != std::string::npos);
        }

        // EndpointManager falls through to the next host when the first is down.
        {
            httplib::Server probe;
            const int deadPort = probe.bind_to_any_port("127.0.0.1");
            probe.stop();
            EndpointManager endpoints({ "127.0.0.1:" + std::to_string(deadPort) + "/v2", host }, false, options);
            flakyHits = 2; // next request succeeds
            assert(endpoints.Fetch("/flaky.txt", body) && body == "ok");
        }
        std::cout << "  [OK] metadata retries, final statuses, connect failures, backup host" << std::endl;
    }
    catch (...)
    {
        svr.stop();
        serverThread.join();
        throw;
    }
    svr.stop();
    serverThread.join();
}

void TestWindowsChainFallback()
{
    DWORD error = 0;
    assert(!ssl_utils::VerifyChainWithWindows({}, "example.com", &error) && error != 0);
    assert(!ssl_utils::VerifyChainWithWindows({ std::string("not a certificate") }, "example.com", &error));
    assert(ssl_utils::DescribeWindowsCertError(static_cast<DWORD>(CERT_E_EXPIRED)).find("date and time") != std::string::npos);

    // Live check (opt-in, needs internet): with an EMPTY OpenSSL trust store the
    // request must still succeed, because Windows vouches for the chain.
    char* live = nullptr;
    size_t liveLen = 0;
    const bool runLive = _dupenv_s(&live, &liveLen, "TRICKSTER_NET_TESTS") == 0 && live && std::string(live) == "1";
    free(live);
    if (runLive)
    {
        httplib::SSLClient client("l.tricksterclassic.com", 443);
        ssl_utils::ConfigureSslClient(client, {});
        client.set_ca_cert_store(X509_STORE_new());
        client.set_connection_timeout(10, 0);
        const auto response = client.Get("/v2/maintenance.txt");
        assert(response && response->status == 200);

        // ...and Windows only vouches for the names the certificate covers.
        bool rightName = false;
        bool wrongName = true;
        httplib::SSLClient capture("l.tricksterclassic.com", 443);
        capture.set_connection_timeout(10, 0);
        capture.set_server_certificate_verifier([&](SSL* ssl)
        {
            std::vector<std::string> ders;
            STACK_OF(X509)* chain = SSL_get_peer_cert_chain(ssl);
            for (int i = 0; chain && i < sk_X509_num(chain); ++i)
            {
                X509* cert = sk_X509_value(chain, i);
                const int len = i2d_X509(cert, nullptr);
                std::string der(static_cast<size_t>(len), '\0');
                unsigned char* out = reinterpret_cast<unsigned char*>(der.data());
                i2d_X509(cert, &out);
                ders.push_back(std::move(der));
            }
            rightName = ssl_utils::VerifyChainWithWindows(ders, "l.tricksterclassic.com");
            wrongName = ssl_utils::VerifyChainWithWindows(ders, "wrong-name.invalid");
            return httplib::SSLVerifierResponse::CertificateAccepted;
        });
        assert(capture.Get("/v2/maintenance.txt"));
        assert(rightName && !wrongName);
        std::cout << "  [OK] live: empty OpenSSL store, chain trusted via Windows" << std::endl;
    }
    std::cout << "  [OK] Windows chain fallback rejects bad input" << std::endl;
}
}

void RunNetworkResilienceTests()
{
    std::cout << "[TEST] Running network resilience tests..." << std::endl;
    TestDiagnosticsBasics();
    TestMetadataRetries();
    TestWindowsChainFallback();
    std::cout << "[PASS] Network resilience tests passed!" << std::endl;
}
