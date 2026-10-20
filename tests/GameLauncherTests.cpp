#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <string>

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

            // Expected format: "<path>" testuser,testuser,mypassword,Trickster,22,thailand,|
            assert(cmd.find("\"" + (tmpDir / "Trickster/trickster.bin").string() + "\"") == 0);
            assert(cmd.find("testuser,testuser,mypassword,Trickster,22,thailand,|") != std::string::npos);
        }

        // ── Test 5: BuildCommandLine with custom region ──
        {
            GameLauncher::Options opt;
            opt.account = "player_jp";
            opt.password = "secret_jp";
            opt.region = "japan";

            GameLauncher launcher(opt);
            const std::string cmd = launcher.BuildCommandLine(tmpDir);

            assert(cmd.find("player_jp,player_jp,secret_jp,Trickster,22,japan,|") != std::string::npos);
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

        // ── Test 7: BuildCommandLine quotes sanitization with age 22 ──
        {
            GameLauncher::Options opt;
            opt.account = "user\"name";
            opt.password = "p@ss\"word";
            opt.region = "thailand";

            GameLauncher launcher(opt);
            const std::string cmd = launcher.BuildCommandLine(tmpDir);

            assert(cmd.find("username,username,p@ssword,Trickster,22,thailand,|") != std::string::npos);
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
            assert(cmd.find("userinjection,userinjection,password,Trickster,22,thailand,|") != std::string::npos);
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

            assert(cmd1.find("account_primary,account_primary,pass123,Trickster,22,thailand,|") != std::string::npos);
            assert(cmd2.find("account_secondary,account_secondary,pass456,Trickster,22,thailand,|") != std::string::npos);
            assert(cmd3.find("account_tertiary,account_tertiary,pass789,Trickster,22,thailand,|") != std::string::npos);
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
            assert(cmd.find("custom_user,custom_user,custom_pass,Trickster,22,thailand,|") != std::string::npos);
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
