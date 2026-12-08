#include <algorithm>
#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>
#include <vector>

#include "../Source/NewLauncher/GameLauncher.h"

void RunGameLauncherTests()
{
    std::cout << "[TEST] Running GameLauncher tests..." << std::endl;

    const std::filesystem::path tmpDir =
        std::filesystem::temp_directory_path() / "TricksterGameLauncherTests";
    std::filesystem::create_directories(tmpDir);

    try
    {
        // ── Test 1: Resolve explicit existing file ──
        {
            std::filesystem::create_directories(tmpDir / "Bin");
            const std::filesystem::path customBin = tmpDir / "Bin" / "custom_trickster.bin";
            {
                std::ofstream f(customBin);
                f << "dummy";
            }

            const auto resolved = GameLauncher::ResolveGamePath(tmpDir, "Bin/custom_trickster.bin");
            assert(resolved == customBin);
        }

        // ── Test 2: Fallback candidate search order ──
        {
            // Case A: Trickster/trickster.bin exists
            std::filesystem::create_directories(tmpDir / "Trickster");
            const std::filesystem::path tricksterBin = tmpDir / "Trickster" / "trickster.bin";
            {
                std::ofstream f(tricksterBin);
                f << "dummy";
            }

            auto resolved = GameLauncher::ResolveGamePath(tmpDir, "");
            assert(resolved == tricksterBin);

            // Case B: Game.exe at root
            std::filesystem::remove(tricksterBin);
            const std::filesystem::path rootGameExe = tmpDir / "Game.exe";
            {
                std::ofstream f(rootGameExe);
                f << "dummy";
            }

            resolved = GameLauncher::ResolveGamePath(tmpDir, "");
            assert(resolved == rootGameExe);
            std::filesystem::remove(rootGameExe);
        }

        // ── Test 3: Default path when no candidate exists ──
        {
            const auto resolved = GameLauncher::ResolveGamePath(tmpDir, "");
            assert(resolved == tmpDir / "Trickster/trickster.bin");
        }

        // ── Test 4: BuildCommandLine formatting with account, password, default region ──
        {
            GameLauncher::Options opt;
            opt.account = "testuser";
            opt.password = "mypassword";
            opt.region = ""; // should default to "thailand"

            GameLauncher launcher(opt);
            const std::string cmd = launcher.BuildCommandLine(tmpDir);

            // Expected format: "<path>" login,testuser,mypassword,Trickster,25,thailand,|
            assert(cmd.find("\"" + (tmpDir / "Trickster/trickster.bin").string() + "\"") == 0);
            assert(cmd.find("login,testuser,mypassword,Trickster,25,thailand,|") != std::string::npos);
        }

        // ── Test 4b: environment carries the same credentials as the legacy launcher ──
        {
            GameLauncher::Options opt;
            opt.account = "env,user";
            opt.password = "env\"pass";
            opt.region = "";

            const std::vector<wchar_t> env = GameLauncher(opt).BuildEnvironment();
            assert(env.size() >= 2 && env[env.size() - 1] == L'\0' && env[env.size() - 2] == L'\0');

            std::vector<std::wstring> entries;
            for (const wchar_t* e = env.data(); *e; e += wcslen(e) + 1)
                entries.emplace_back(e);
            auto has = [&](const std::wstring& v) { return std::find(entries.begin(), entries.end(), v) != entries.end(); };
            assert(has(L"TRICKSTER_AUTH_USER=envuser"));
            assert(has(L"TRICKSTER_AUTH_PASS=envpass"));
            assert(has(L"TRICKSTER_REGION=thailand"));
            assert(entries.size() > 3); // inherited environment is kept

            GameLauncher::Options custom;
            custom.account = "user";
            custom.commandLineArgs = "-debug";
            assert(GameLauncher(custom).BuildEnvironment().empty());
        }

        // ── Test 5: region setting is mapped to a token trickster.bin accepts ──
        {
            // The English UI stores region "english"; the client only knows "gsp".
            // Passing "english" left the client on the Korean default and it crashed.
            GameLauncher::Options opt;
            opt.account = "player_us";
            opt.password = "secret_us";
            opt.region = "english";

            GameLauncher launcher(opt);
            const std::string cmd = launcher.BuildCommandLine(tmpDir);
            assert(cmd.find("login,player_us,secret_us,Trickster,25,gsp,|") != std::string::npos);
            assert(cmd.find("english") == std::string::npos);

            assert(GameLauncher::ToClientRegionToken("english") == "gsp");
            assert(GameLauncher::ToClientRegionToken("English") == "gsp");
            assert(GameLauncher::ToClientRegionToken("gsp") == "gsp");
            assert(GameLauncher::ToClientRegionToken("thailand") == "thailand");
            assert(GameLauncher::ToClientRegionToken("") == "thailand");
            assert(GameLauncher::ToClientRegionToken("japan") == "thailand");
        }

        // ── Test 6: BuildCommandLine with custom commandLineArgs overriding credentials ──
        {
            GameLauncher::Options opt;
            opt.account = "user";
            opt.password = "pass";
            opt.commandLineArgs = "-debug -windowed -nosound";

            GameLauncher launcher(opt);
            const std::string cmd = launcher.BuildCommandLine(tmpDir);

            assert(cmd.find("-debug -windowed -nosound") != std::string::npos);
            assert(cmd.find("user,user") == std::string::npos);
        }

        // ── Test 7: BuildCommandLine quotes sanitization (legacy format) ──
        {
            GameLauncher::Options opt;
            opt.account = "user\"name";
            opt.password = "p@ss\"word";
            opt.region = "thailand";

            GameLauncher launcher(opt);
            const std::string cmd = launcher.BuildCommandLine(tmpDir);

            assert(cmd.find("login,username,p@ssword,Trickster,25,thailand,|") != std::string::npos);
        }

        // ── Test 8: BuildCommandLine comma sanitization (prevent CSV injection) ──
        {
            GameLauncher::Options opt;
            opt.account = "user,injection";
            opt.password = "pass,word";
            opt.region = "thailand";

            GameLauncher launcher(opt);
            const std::string cmd = launcher.BuildCommandLine(tmpDir);

            // Commas should be stripped from credentials
            assert(cmd.find("login,userinjection,password,Trickster,25,thailand,|") != std::string::npos);
            assert(cmd.find("user,injection") == std::string::npos);
        }

        // ── Test 9: Multi-client support (Multiple consecutive independent client launches) ──
        {
            // First client instance (Account 1)
            GameLauncher::Options opt1;
            opt1.account = "account_primary";
            opt1.password = "pass123";
            opt1.region = "thailand";
            GameLauncher launcher1(opt1);
            const std::string cmd1 = launcher1.BuildCommandLine(tmpDir);

            // Second client instance (Account 2 - Shop / Stall or Alt)
            GameLauncher::Options opt2;
            opt2.account = "account_secondary";
            opt2.password = "pass456";
            opt2.region = "thailand";
            GameLauncher launcher2(opt2);
            const std::string cmd2 = launcher2.BuildCommandLine(tmpDir);

            // Third client instance (Account 3 - Party member)
            GameLauncher::Options opt3;
            opt3.account = "account_tertiary";
            opt3.password = "pass789";
            opt3.region = "thailand";
            GameLauncher launcher3(opt3);
            const std::string cmd3 = launcher3.BuildCommandLine(tmpDir);

            assert(cmd1.find("login,account_primary,pass123,Trickster,25,thailand,|") != std::string::npos);
            assert(cmd2.find("login,account_secondary,pass456,Trickster,25,thailand,|") != std::string::npos);
            assert(cmd3.find("login,account_tertiary,pass789,Trickster,25,thailand,|") != std::string::npos);
            assert(cmd1 != cmd2);
            assert(cmd2 != cmd3);
        }

        // ── Test 10: Dynamic custom executable name support in Config ──
        {
            std::filesystem::create_directories(tmpDir / "CustomClient");
            const std::filesystem::path customBin = tmpDir / "CustomClient" / "my_custom_client.bin";
            {
                std::ofstream f(customBin);
                f << "dummy";
            }

            GameLauncher::Options opt;
            opt.account = "custom_user";
            opt.password = "custom_pass";
            opt.gameExecPath = "CustomClient/my_custom_client.bin";

            GameLauncher launcher(opt);
            const std::string cmd = launcher.BuildCommandLine(tmpDir);

            assert(cmd.find("my_custom_client.bin") != std::string::npos);
            assert(cmd.find("login,custom_user,custom_pass,Trickster,25,thailand,|") != std::string::npos);
        }
    }
    catch (...)
    {
        std::filesystem::remove_all(tmpDir);
        throw;
    }

    std::filesystem::remove_all(tmpDir);
    std::cout << "[PASS] GameLauncher tests passed!" << std::endl;
}
