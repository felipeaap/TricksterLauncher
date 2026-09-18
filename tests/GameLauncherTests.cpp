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

            // Expected format: "<path>" testuser,testuser,mypassword,Trickster,0,thailand,|
            assert(cmd.find("\"" + (tmpDir / "Trickster/trickster.bin").string() + "\"") == 0);
            assert(cmd.find("testuser,testuser,mypassword,Trickster,0,thailand,|") != std::string::npos);
        }

        // ── Test 5: BuildCommandLine with custom region ──
        {
            GameLauncher::Options opt;
            opt.account = "player_jp";
            opt.password = "secret_jp";
            opt.region = "japan";

            GameLauncher launcher(opt);
            const std::string cmd = launcher.BuildCommandLine(tmpDir);

            assert(cmd.find("player_jp,player_jp,secret_jp,Trickster,0,japan,|") != std::string::npos);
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

        // ── Test 7: BuildCommandLine quotes sanitization ──
        {
            GameLauncher::Options opt;
            opt.account = "user\"name";
            opt.password = "p@ss\"word";
            opt.region = "thailand";

            GameLauncher launcher(opt);
            const std::string cmd = launcher.BuildCommandLine(tmpDir);

            assert(cmd.find("username,username,p@ssword,Trickster,0,thailand,|") != std::string::npos);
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
