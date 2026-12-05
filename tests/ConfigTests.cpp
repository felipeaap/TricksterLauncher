#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>

#include "Config.h"
#include "Language.h"
#include "../Source/NewLauncher/GameSettings.h"

namespace
{
    // Write a temporary config.json to the system temp directory and return its directory.
    std::wstring WriteTempConfig(const char* json)
    {
        const std::filesystem::path tmpDir =
            std::filesystem::temp_directory_path() / "TricksterLauncherTests";
        std::filesystem::create_directories(tmpDir);

        const std::filesystem::path configPath = tmpDir / "config.json";
        std::ofstream f(configPath);
        f << json;
        return tmpDir.wstring();
    }

    void RemoveTempConfig()
    {
        const std::filesystem::path tmpDir =
            std::filesystem::temp_directory_path() / "TricksterLauncherTests";
        std::filesystem::remove_all(tmpDir);
    }
}

void RunConfigTests()
{
    std::cout << "[TEST] Running Config tests..." << std::endl;

    // ── Test 1: Fallback to defaults when config.json does not exist ─────────
    {
        const std::wstring noSuchDir = L"C:\\DoesNotExist_TricksterTest\\";
        const std::string origCDN = config::LauncherCDN;
        config::Load(noSuchDir);
        assert(config::LauncherCDN == origCDN && "Config::Load should keep defaults when file missing");
    }

    // ── Test 2: Values are overridden from a valid JSON file ─────────────────
    {
        const char* json = R"({
            "cdn": "myserver.example.com:8080",
            "subtitle": "Test Subtitle",
            "use_ssl": true,
            "cdn_backups": ["backup1.com", "backup2.com"]
        })";
        const std::wstring dir = WriteTempConfig(json);
        config::Load(dir);

        assert(config::LauncherCDN == "myserver.example.com:8080");
        assert(config::SubTitle == "Test Subtitle");
        assert(config::IsCDNUsingSSL == true);
        assert(config::LauncherCDNBackups.size() == 2);
        assert(config::LauncherCDNBackups[0] == "backup1.com");
        assert(config::LauncherCDNBackups[1] == "backup2.com");

        RemoveTempConfig();
    }

    // ── Test 3: Malformed JSON does not crash and keeps current values ────────
    {
        const char* brokenJson = "{ invalid json !!!! }";
        const std::wstring dir = WriteTempConfig(brokenJson);
        const std::string cdnBefore = config::LauncherCDN;
        config::Load(dir);
        assert(config::LauncherCDN == cdnBefore && "Malformed JSON must not change existing config");
        RemoveTempConfig();
    }

    // ── Test 4: Partial JSON only updates specified fields ───────────────────
    {
        const char* json = R"({ "region": "japan", "game_exec": "Bin/game.bin" })";
        const std::wstring dir = WriteTempConfig(json);
        const std::string cdnBefore = config::LauncherCDN;
        config::Load(dir);
        assert(config::Region == "japan");
        assert(config::GameExecName == "Bin/game.bin");
        assert(config::LauncherCDN == cdnBefore && "Other fields must remain unchanged");
        RemoveTempConfig();
    }

    // ── Test 5: Pinned cert hashes parsing ─────────────────────────────────
    {
        const char* json = R"({
            "pinned_cert_hashes": ["a1b2c3d4e5f6", "112233445566"]
        })";
        const std::wstring dir = WriteTempConfig(json);
        config::Load(dir);
        assert(config::PinnedCertificateHashes.size() == 2);
        assert(config::PinnedCertificateHashes[0] == "a1b2c3d4e5f6");
        assert(config::PinnedCertificateHashes[1] == "112233445566");
        RemoveTempConfig();
    }

    // ── Test 6: LauncherData/config.json subfolder loading ─────────────────
    {
        const std::filesystem::path tmpDir =
            std::filesystem::temp_directory_path() / "TricksterLauncherTests_Subfolder";
        const std::filesystem::path dataDir = tmpDir / "LauncherData";
        std::filesystem::create_directories(dataDir);

        const std::filesystem::path configPath = dataDir / "config.json";
        std::ofstream f(configPath);
        f << R"({ "cdn": "subfolder.cdn.com" })";
        f.close();

        config::Load(tmpDir.wstring());
        assert(config::LauncherCDN == "subfolder.cdn.com");

        std::filesystem::remove_all(tmpDir);
    }

    // ── Test 6b: files are layered (root overrides + user settings) ────────
    {
        const std::filesystem::path tmpDir =
            std::filesystem::temp_directory_path() / "TricksterLauncherTests_Layered";
        std::filesystem::create_directories(tmpDir / "LauncherData");
        {
            std::ofstream root(tmpDir / "config.json");
            root << R"({ "cdn": "test.cdn.local/v2", "use_ssl": false, "multi_client": false })";
            std::ofstream user(tmpDir / "LauncherData" / "config.json");
            user << R"({ "language": "pt-br", "multi_client": true })";
        }

        config::Load(tmpDir.wstring());
        assert(config::LauncherCDN == "test.cdn.local/v2" && "root config.json must survive user settings file");
        assert(config::IsCDNUsingSSL == false);
        assert(config::MultiClient == true && "LauncherData/config.json has the last word");
        assert(config::Language == "pt-br");
        assert(!config::ManifestPublicKeyPem.empty() && "embedded production key must be present");

        std::filesystem::remove_all(tmpDir);
    }

    // ── Test 7: Language (i18n) loading & fallback ─────────────────────────
    {
        const std::filesystem::path tmpDir =
            std::filesystem::temp_directory_path() / "TricksterLauncherTests_Lang";
        const std::filesystem::path langDir = tmpDir / "LauncherData" / "lang";
        std::filesystem::create_directories(langDir);

        const std::filesystem::path ptFile = langDir / "pt-br.json";
        std::ofstream f(ptFile);
        f << R"({ "launcher_game_start": "INICIAR JOGO", "launcher_options": "OPÇÕES" })";
        f.close();

        // Default before custom load
        lang::Load(tmpDir.wstring(), "en-us");
        assert(lang::GetString("launcher_game_start") == "GAME START");

        // Load custom pt-br
        bool loaded = lang::Load(tmpDir.wstring(), "pt-br");
        assert(loaded == true);
        assert(lang::GetString("launcher_game_start") == "INICIAR JOGO");
        assert(lang::GetString("launcher_options") == "OPÇÕES");
        // Key missing from the JSON falls back to the built-in pt-br table
        assert(lang::GetString("launcher_exit") == "SAIR");

        // Reset back to en-us
        lang::Load(tmpDir.wstring(), "en-us");
        assert(lang::GetString("launcher_game_start") == "GAME START");

        // Test discovery of languages
        auto available = lang::GetAvailableLanguages(tmpDir.wstring());
        bool foundPt = false;
        bool foundEn = false;
        for (const auto& item : available) {
            if (item.code == "pt-br") foundPt = true;
            if (item.code == "en-us") foundEn = true;
        }
        assert(foundPt);
        assert(foundEn);

        // Test pt-br language switching and region synchronization
        lang::SetLanguage("pt-br", tmpDir.wstring());
        assert(lang::GetCurrentLanguage() == "pt-br");
        assert(lang::IsThai() == false);
        assert(config::Region == "english");
        assert(lang::GetString("launcher_game_start") == "INICIAR JOGO");

        // Test Thai language switching and region synchronization
        lang::SetLanguage("th", tmpDir.wstring());
        assert(lang::IsThai() == true);
        assert(config::Region == "thailand");
        assert(lang::GetString("launcher_game_start") == "เริ่มเกม");
        assert(lang::GetString("launcher_options") == "ตั้งค่า");
        assert(lang::GetString("launcher_exit") == "ออก");

        // Test English language switching and region synchronization
        lang::SetLanguage("en", tmpDir.wstring());
        assert(lang::IsThai() == false);
        assert(config::Region == "english");
        assert(lang::GetString("launcher_game_start") == "GAME START");
        assert(lang::GetString("launcher_options") == "OPTION");
        assert(lang::GetString("launcher_exit") == "EXIT");

        std::filesystem::remove_all(tmpDir);
    }

    // ── Test 8: GameSettings Read/Write (In-Memory Mock Mode - No Registry Writes) ─
    {
        GameSettings::EnableMockMode(true);
        assert(GameSettings::IsMockModeEnabled() == true);

        GameConfig customCfg;
        customCfg.widthPixel = 1280;
        customCfg.heightPixel = 720;
        customCfg.fullScreen = true;
        customCfg.useSound = true;
        customCfg.soundFrequency = 44100;
        customCfg.soundBit = 16;
        customCfg.soundStereo = true;
        customCfg.sample2D = 8;
        customCfg.sample3D = 8;
        customCfg.streamSample = 2;
        customCfg.use3dEffect = false;
        customCfg.useMapEffect = true;
        customCfg.captureFormat = "JPG";
        customCfg.captureQuality = "Very High";

        bool saved = GameSettings::Save(customCfg);
        assert(saved == true);

        GameConfig loadedCfg = GameSettings::Load();
        assert(loadedCfg.widthPixel == 1280);
        assert(loadedCfg.heightPixel == 720);
        assert(loadedCfg.fullScreen == true);
        assert(loadedCfg.useSound == true);
        assert(loadedCfg.soundFrequency == 44100);
        assert(loadedCfg.soundBit == 16);
        assert(loadedCfg.soundStereo == true);
        assert(loadedCfg.sample2D == 8);
        assert(loadedCfg.sample3D == 8);
        assert(loadedCfg.streamSample == 2);
        assert(loadedCfg.use3dEffect == false);
        assert(loadedCfg.useMapEffect == true);
        assert(loadedCfg.captureFormat == "JPG");
        assert(loadedCfg.captureQuality == "Very High");

        // Verify default fallback structure
        GameConfig defaults = GameSettings::GetDefaults();
        assert(defaults.widthPixel == 1024);
        assert(defaults.heightPixel == 768);
        assert(defaults.fullScreen == false);
        assert(defaults.sample2D == 8);
        assert(defaults.sample3D == 8);
        assert(defaults.streamSample == 2);

        // Verify resolution helpers
        const auto& resList = GameSettings::GetSupportedResolutions();
        assert(!resList.empty());
        const auto sug = GameSettings::GetSuggestedResolution();
        assert(sug.width > 0 && sug.height > 0);

        // Reset mock mode
        GameSettings::EnableMockMode(false);
        assert(GameSettings::IsMockModeEnabled() == false);
    }

    // ── Test 9: Multi-Account & Multi-Client persistence ────────────────────
    {
        const char* json = R"({
            "saved_account": "PrimaryAcc",
            "saved_accounts": ["PrimaryAcc", "AltAcc", "TraderShop"],
            "remember_account": true,
            "multi_client": true
        })";
        const std::wstring dir = WriteTempConfig(json);
        config::Load(dir);

        assert(config::SavedAccount == "PrimaryAcc");
        assert(config::SavedAccounts.size() == 3);
        assert(config::SavedAccounts[0] == "PrimaryAcc");
        assert(config::SavedAccounts[1] == "AltAcc");
        assert(config::SavedAccounts[2] == "TraderShop");
        assert(config::RememberAccount == true);
        assert(config::MultiClient == true);

        // Test AddSavedAccount moves new account to top and updates active account
        config::AddSavedAccount("BufferFox");
        assert(config::SavedAccount == "BufferFox");
        assert(config::SavedAccounts.size() == 4);
        assert(config::SavedAccounts[0] == "BufferFox");

        // Re-adding existing account moves it to front without duplicates
        config::AddSavedAccount("AltAcc");
        assert(config::SavedAccount == "AltAcc");
        assert(config::SavedAccounts.size() == 4);
        assert(config::SavedAccounts[0] == "AltAcc");

        // Test RemoveSavedAccount
        config::RemoveSavedAccount("AltAcc");
        assert(config::SavedAccounts.size() == 3);
        assert(config::SavedAccount == "BufferFox");

        // Test Backward Compatibility Migration (when only saved_account exists in JSON)
        const char* legacyJson = R"({
            "saved_account": "LegacyUser",
            "remember_account": true
        })";
        const std::wstring legacyDir = WriteTempConfig(legacyJson);
        config::SavedAccounts.clear();
        config::Load(legacyDir);
        assert(config::SavedAccount == "LegacyUser");
        assert(config::SavedAccounts.size() == 1);
        assert(config::SavedAccounts[0] == "LegacyUser");

        RemoveTempConfig();
    }

    std::cout << "[PASS] Config, Language (i18n), and GameSettings tests passed!" << std::endl;
}
