#include <cassert>
#include <iostream>
#include <string>
#include <thread>

#define CPPHTTPLIB_OPENSSL_SUPPORT
#include "httplib.h"
#include "../Source/NewLauncher/AuthClient.h"
#include "../Source/NewLauncher/Config.h"

void RunAuthClientTests()
{
    std::cout << "[TEST] Running AuthClient tests..." << std::endl;

    httplib::Server svr;

    // 1. Setup mock endpoint routing
    svr.Post("/api/auth_success.php", [](const httplib::Request& req, httplib::Response& res)
    {
        assert(req.has_header("Content-Type"));
        assert(req.body.find("username=") != std::string::npos);
        assert(req.body.find("password=") != std::string::npos);
        res.status = 200;
        res.set_content(R"({"status":"success","message":"Login success"})", "application/json");
    });

    svr.Post("/api/auth_banned.php", [](const httplib::Request&, httplib::Response& res)
    {
        res.status = 200;
        res.set_content(R"({
            "status": "error",
            "message": "Account is banned.",
            "release_date": "2026-12-31 23:59:59",
            "reason": "Suspicious activity detected"
        })", "application/json");
    });

    svr.Post("/api/auth_online.php", [](const httplib::Request&, httplib::Response& res)
    {
        res.status = 200;
        res.set_content(R"({"status":"error","message":"Player is already online."})", "application/json");
    });

    svr.Post("/api/auth_ratelimit.php", [](const httplib::Request&, httplib::Response& res)
    {
        res.status = 200;
        res.set_content(R"({"status":"error","message":"Too many login attempts."})", "application/json");
    });

    svr.Post("/api/auth_bad_credentials.php", [](const httplib::Request&, httplib::Response& res)
    {
        res.status = 200;
        res.set_content(R"({"status":"error","message":"Incorrect username/password."})", "application/json");
    });

    svr.Post("/api/auth_server_error.php", [](const httplib::Request&, httplib::Response& res)
    {
        res.status = 500;
        res.set_content("Internal Server Error", "text/plain");
    });

    svr.Post("/api/auth_invalid_json.php", [](const httplib::Request&, httplib::Response& res)
    {
        res.status = 200;
        res.set_content("<html><body><h1>502 Bad Gateway</h1></body></html>", "text/html");
    });

    svr.Post("/api/auth_token_verify.php", [](const httplib::Request& req, httplib::Response& res)
    {
        assert((req.has_param("auth_token") && req.get_param_value("auth_token") == "super_secret_token") ||
               req.body.find("auth_token=super_secret_token") != std::string::npos);
        res.status = 200;
        res.set_content(R"({"status":"success","message":"Token authorized"})", "application/json");
    });

    const int port = 18090;
    std::thread serverThread([&]()
    {
        svr.listen("127.0.0.1", port);
    });

    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    const std::string originalAuthUrl = config::AuthEndpointURL;
    const std::string originalToken = config::AuthToken;

    try
    {
        // ── Test 1: Unconfigured endpoint ──
        {
            config::AuthEndpointURL = "";
            config::LauncherCDN = "";
            const auto resp = AuthClient::Authenticate("user", "pass");
            assert(resp.result == AuthClient::AuthResult::NotConfigured);
        }

        // ── Test 2: Successful authentication ──
        {
            config::AuthEndpointURL = "http://127.0.0.1:18090/api/auth_success.php";
            config::AuthToken = "";
            const auto resp = AuthClient::Authenticate("player1", "secret123");
            assert(resp.result == AuthClient::AuthResult::Success);
            assert(resp.message == "Login success");
        }

        // ── Test 3: Account banned with details ──
        {
            config::AuthEndpointURL = "http://127.0.0.1:18090/api/auth_banned.php";
            const auto resp = AuthClient::Authenticate("banned_user", "pass");
            assert(resp.result == AuthClient::AuthResult::Banned);
            assert(resp.releaseDate == "2026-12-31 23:59:59");
            assert(resp.reason == "Suspicious activity detected");
        }

        // ── Test 4: Player already online ──
        {
            config::AuthEndpointURL = "http://127.0.0.1:18090/api/auth_online.php";
            const auto resp = AuthClient::Authenticate("online_user", "pass");
            assert(resp.result == AuthClient::AuthResult::AlreadyOnline);
            assert(resp.message == "Player is already online.");
        }

        // ── Test 5: Rate limit (429) ──
        {
            config::AuthEndpointURL = "http://127.0.0.1:18090/api/auth_ratelimit.php";
            const auto resp = AuthClient::Authenticate("spam_user", "pass");
            assert(resp.result == AuthClient::AuthResult::RateLimit);
        }

        // ── Test 6: Invalid credentials ──
        {
            config::AuthEndpointURL = "http://127.0.0.1:18090/api/auth_bad_credentials.php";
            const auto resp = AuthClient::Authenticate("wrong_user", "wrong_pass");
            assert(resp.result == AuthClient::AuthResult::InvalidCredentials);
            assert(resp.message == "Incorrect username/password.");
        }

        // ── Test 7: Server 500 error / unavailable ──
        {
            config::AuthEndpointURL = "http://127.0.0.1:18090/api/auth_server_error.php";
            const auto resp = AuthClient::Authenticate("user", "pass");
            assert(resp.result == AuthClient::AuthResult::ServiceUnavailable);
        }

        // ── Test 8: Non-JSON / Corrupt response ──
        {
            config::AuthEndpointURL = "http://127.0.0.1:18090/api/auth_invalid_json.php";
            const auto resp = AuthClient::Authenticate("user", "pass");
            assert(resp.result == AuthClient::AuthResult::ServiceUnavailable);
        }

        // ── Test 9: AuthToken forwarded in request body ──
        {
            config::AuthEndpointURL = "http://127.0.0.1:18090/api/auth_token_verify.php";
            config::AuthToken = "super_secret_token";
            const auto resp = AuthClient::Authenticate("admin", "pass");
            assert(resp.result == AuthClient::AuthResult::Success);
            assert(resp.message == "Token authorized");
        }

        // ── Test 10: Connection timeout / invalid host ──
        {
            config::AuthEndpointURL = "http://127.0.0.1:19999/non_existent.php";
            config::AuthToken = "";
            const auto resp = AuthClient::Authenticate("user", "pass");
            assert(resp.result == AuthClient::AuthResult::ServiceUnavailable);
        }

        // ── Test 11: Special characters / URL encoding in credentials ──
        {
            config::AuthEndpointURL = "http://127.0.0.1:18090/api/auth_success.php";
            const std::string specialUser = "user+with spaces & symbols %20 = ? ! < > / \\";
            const std::string specialPass = "p@$$w0rd#&?+=/\\~_-.";
            const auto resp = AuthClient::Authenticate(specialUser, specialPass);
            assert(resp.result != AuthClient::AuthResult::NotConfigured);
        }
    }
    catch (...)
    {
        svr.stop();
        if (serverThread.joinable())
            serverThread.join();
        config::AuthEndpointURL = originalAuthUrl;
        config::AuthToken = originalToken;
        throw;
    }

    svr.stop();
    if (serverThread.joinable())
        serverThread.join();

    config::AuthEndpointURL = originalAuthUrl;
    config::AuthToken = originalToken;

    std::cout << "[PASS] AuthClient tests passed!" << std::endl;
}
