#include "Language.h"

#include <filesystem>
#include <fstream>
#include <mutex>
#include <shared_mutex>
#include <algorithm>

#include "Config.h"
#include "json.hpp"

namespace lang
{
namespace
{
    std::shared_mutex s_langMutex;
    std::string s_currentLanguage = "en";

    const Dictionary kEnglishLanguages = 
    {
        {"splash_check",                 "Verifying file: "},
        {"launcher_waiting_server",      "Waiting for server response..."},
        {"launcher_checking",            "Connecting to server..."},
        {"launcher_worker_complete",     "Update complete!"},
        {"launcher_worker_maintenance",  "In Maintenance!"},
        {"launcher_worker_downloading",  "Downloading"},
        {"launcher_game_start",          "GAME START"},
        {"launcher_options",             "OPTION"},
        {"launcher_exit",                "EXIT"},
        {"launcher_verify",              "CHECK FILES"},
        {"launcher_check",               "CHECK FILES"},
        {"launcher_site_desc",           "You can visit our website by"},
        {"launcher_site_click",          "CLICKING HERE"},
        {"launcher_update_launch_fail",  "Failed to launch the updated launcher."},
        {"launcher_update_download_fail","Failed to download the updated launcher."},
        {"launcher_update_check_fail",   "Failed to check for launcher updates."},
        {"launcher_filelist_building",   "Creating update list..."},
        {"launcher_copy_fail",           "Failed to open the launcher!"},
        {"launcher_login_account",       "Account ID"},
        {"launcher_login_password",      "Password"},
        {"launcher_login_connect",       "CONNECT"},
        {"launcher_login_back",          "BACK"},
        {"launcher_login_remember",      "Remember ID"},
        {"launcher_game_running",        "Trickster is running. Please close the game to update."},
        {"settings_title",               "Game Configuration"},
        {"settings_tab_video",           "Video & Display"},
        {"settings_tab_audio",           "Audio"},
        {"settings_tab_graphics",        "Graphics & Capture"},
        {"settings_tab_language",        "Language"},
        {"settings_resolution",          "Screen Resolution"},
        {"settings_fullscreen",          "Full Screen"},
        {"settings_sound_enable",        "Enable Sound"},
        {"settings_sound_stereo",        "Stereo Audio (2 Channels)"},
        {"settings_sound_freq",          "Frequency"},
        {"settings_sound_bit",           "Bit Depth"},
        {"settings_sound_channels",      "Max Audio Channels"},
        {"settings_3d_effect",           "Enable 3D Effects"},
        {"settings_map_effect",          "Enable Map Effects"},
        {"settings_capture_format",      "Screenshot Format"},
        {"settings_capture_quality",     "JPEG Quality"},
        {"settings_save",                "SAVE"},
        {"settings_cancel",              "CANCEL"},
        {"settings_defaults",            "DEFAULTS"},
        {"settings_saved_success",       "Settings saved to registry!"},
        {"settings_suggested_btn",       "Auto-Detect"},
        {"settings_lang_label",          "Launcher Language"},
        {"status_online",                "Server Online"},
        {"status_maintenance",           "Maintenance"},
        {"status_unknown",               "Unknown"},
    };

    const Dictionary kThaiLanguages =
    {
        {"splash_check",                 "กำลังตรวจสอบไฟล์: "},
        {"launcher_waiting_server",      "กำลังรอการตอบกลับจากเซิร์ฟเวอร์..."},
        {"launcher_checking",            "กำลังเชื่อมต่อเซิร์ฟเวอร์..."},
        {"launcher_worker_complete",     "อัปเดตเสร็จสมบูรณ์!"},
        {"launcher_worker_maintenance",  "เซิร์ฟเวอร์ปิดปรับปรุง!"},
        {"launcher_worker_downloading",  "กำลังดาวน์โหลด"},
        {"launcher_game_start",          "เริ่มเกม"},
        {"launcher_options",             "ตั้งค่า"},
        {"launcher_exit",                "ออก"},
        {"launcher_verify",              "ตรวจไฟล์"},
        {"launcher_check",               "ตรวจไฟล์"},
        {"launcher_site_desc",           "คุณสามารถเข้าชมเว็บไซต์ของเราโดย"},
        {"launcher_site_click",          "คลิกที่นี่"},
        {"launcher_update_launch_fail",  "ไม่สามารถเปิดตัวเปิดเกมที่อัปเดตได้"},
        {"launcher_update_download_fail","ไม่สามารถดาวน์โหลดการอัปเดตได้"},
        {"launcher_update_check_fail",   "ไม่สามารถตรวจสอบการอัปเดตได้"},
        {"launcher_filelist_building",   "กำลังสร้างรายการอัปเดต..."},
        {"launcher_copy_fail",           "ไม่สามารถเปิดตัวเปิดเกมได้!"},
        {"launcher_login_account",       "ไอดีผู้เล่น"},
        {"launcher_login_password",      "รหัสผ่าน"},
        {"launcher_login_connect",       "เข้าสู่ระบบ"},
        {"launcher_login_back",          "ย้อนกลับ"},
        {"launcher_login_remember",      "จำไอดี"},
        {"launcher_game_running",        "เกม Trickster กำลังทำงานอยู่ กรุณาปิดเกมก่อนอัปเดต"},
        {"settings_title",               "ตั้งค่าเกม"},
        {"settings_tab_video",           "การแสดงผล"},
        {"settings_tab_audio",           "เสียง"},
        {"settings_tab_graphics",        "กราฟิกและภาพ"},
        {"settings_tab_language",        "ภาษา"},
        {"settings_resolution",          "ความละเอียดหน้าจอ"},
        {"settings_fullscreen",          "เต็มจอ"},
        {"settings_sound_enable",        "เปิดเสียง"},
        {"settings_sound_stereo",        "ระบบเสียงสเตอริโอ (2 ช่อง)"},
        {"settings_sound_freq",          "ความถี่"},
        {"settings_sound_bit",           "บิตเรต"},
        {"settings_sound_channels",      "ช่องสัญญาณเสียงสูงสุด"},
        {"settings_3d_effect",           "เปิดใช้เอฟเฟกต์ 3D"},
        {"settings_map_effect",          "เปิดใช้เอฟเฟกต์แผนที่"},
        {"settings_capture_format",      "รูปแบบภาพหน้าจอ"},
        {"settings_capture_quality",     "คุณภาพ JPEG"},
        {"settings_save",                "บันทึก"},
        {"settings_cancel",              "ยกเลิก"},
        {"settings_defaults",            "ค่าเริ่มต้น"},
        {"settings_saved_success",       "บันทึกการตั้งค่าลงในรีจิสทรีสำเร็จ!"},
        {"settings_suggested_btn",       "ตรวจจับอัตโนมัติ"},
        {"settings_lang_label",          "ภาษาของตัวเปิดเกม"},
        {"status_online",                "เซิร์ฟเวอร์เปิด"},
        {"status_maintenance",           "ปิดปรับปรุง"},
        {"status_unknown",               "กำลังตรวจสอบ"},
    };

    bool InternalLoad(const std::wstring& exeDir, const std::string& languageCode) noexcept
    {
        std::string codeLower;
        codeLower.reserve(languageCode.size());
        for (char c : languageCode)
            codeLower.push_back(static_cast<char>(std::tolower(static_cast<unsigned char>(c))));

        if (codeLower == "th" || codeLower == "th-th" || codeLower == "thai" || codeLower == "thailand")
        {
            Languages = kThaiLanguages;
            s_currentLanguage = "th";
        }
        else
        {
            Languages = kEnglishLanguages;
            s_currentLanguage = "en";
        }

        const std::string langFile = languageCode + ".json";
        const std::wstring wLangFile(langFile.begin(), langFile.end());

        std::vector<std::filesystem::path> candidates;
        if (!exeDir.empty())
        {
            candidates.push_back(std::filesystem::path(exeDir) / L"LauncherData" / L"lang" / wLangFile);
            candidates.push_back(std::filesystem::path(exeDir) / L"lang" / wLangFile);
            candidates.push_back(std::filesystem::path(exeDir) / wLangFile);
        }
        candidates.push_back(std::filesystem::path(L"LauncherData/lang") / wLangFile);
        candidates.push_back(std::filesystem::path(L"lang") / wLangFile);
        candidates.push_back(std::filesystem::path(wLangFile));

        bool loadedFromFile = false;
        for (const auto& path : candidates)
        {
            std::error_code ec;
            if (!std::filesystem::exists(path, ec))
                continue;

            std::ifstream file(path);
            if (!file.is_open())
                continue;

            const auto j = nlohmann::json::parse(file, nullptr, /*allow_exceptions=*/false);
            if (j.is_discarded() || !j.is_object())
                continue;

            for (auto it = j.begin(); it != j.end(); ++it)
            {
                if (it.value().is_string())
                {
                    Languages[it.key()] = it.value().get<std::string>();
                }
            }
            loadedFromFile = true;
            break;
        }

        return loadedFromFile;
    }
}

Dictionary Languages = kEnglishLanguages;

bool Load(const std::wstring& exeDir, const std::string& languageCode) noexcept
{
    try
    {
        std::unique_lock<std::shared_mutex> lock(s_langMutex);

        std::string targetCode = languageCode;
        if (targetCode.empty())
        {
            if (config::Region == "thailand")
                targetCode = "th";
            else
                targetCode = "en";
        }

        const bool loaded = InternalLoad(exeDir, targetCode);

        // Keep config region aligned
        if (s_currentLanguage == "th")
        {
            config::Language = "th";
            config::Region = "thailand";
        }
        else
        {
            config::Language = "en";
            config::Region = "english";
        }

        return loaded || (targetCode == "en" || targetCode == "en-us" || targetCode == "th" || targetCode == "th-th");
    }
    catch (...) {}

    return false;
}

void SetLanguage(const std::string& languageCode, const std::wstring& exeDir) noexcept
{
    try
    {
        std::unique_lock<std::shared_mutex> lock(s_langMutex);
        InternalLoad(exeDir, languageCode);

        if (s_currentLanguage == "th")
        {
            config::Language = "th";
            config::Region = "thailand";
        }
        else
        {
            config::Language = "en";
            config::Region = "english";
        }

        config::Save(exeDir);
    }
    catch (...) {}
}

std::string GetCurrentLanguage() noexcept
{
    std::shared_lock<std::shared_mutex> lock(s_langMutex);
    return s_currentLanguage;
}

bool IsThai() noexcept
{
    std::shared_lock<std::shared_mutex> lock(s_langMutex);
    return s_currentLanguage == "th" || s_currentLanguage == "th-th";
}

std::string GetString(const std::string& key) noexcept 
{
    try
    {
        std::shared_lock<std::shared_mutex> lock(s_langMutex);
        auto it = Languages.find(key);
        if (it != Languages.end())
            return it->second;

        // Fallback to English dictionary if missing in current language
        auto fallbackIt = kEnglishLanguages.find(key);
        if (fallbackIt != kEnglishLanguages.end())
            return fallbackIt->second;
    }
    catch (...) {}

    return "";
}

} // namespace lang