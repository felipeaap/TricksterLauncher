#include "Language.h"

#include <unordered_map>

namespace lang
{
namespace
{
    // The launcher is English only. The game client picks its own text
    // language (TrickLibClient reads TRCLIENT_LANGUAGE or the registry).
    const std::unordered_map<std::string, std::string> kStrings =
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
        {"launcher_net_unreachable",     "Can't reach the update server"},
        {"launcher_net_retry_in",        "Can't reach the update server - retrying in {s}s"},
        {"launcher_check_retry_in",      "Update check failed - retrying in {s}s"},
        {"launcher_net_hint_network",    "Check your internet connection and allow Splash.exe in your firewall and antivirus."},
        {"launcher_net_hint_certificate","Secure connection failed. Check your PC's date and time, or turn off HTTPS scanning in your antivirus."},
        {"launcher_net_hint_blocked",    "The server refused the connection. If you use a VPN or proxy, try without it."},
        {"launcher_net_hint_server",     "The update server had a problem. Please try again in a few minutes."},
        {"launcher_retry_now",           "Retry now"},
        {"launcher_filelist_building",   "Creating update list..."},
        {"launcher_setup_fail",          "Failed to open trickster settings!"},
        {"launcher_copy_fail",           "Failed to open the launcher!"},
        {"launcher_login_account",       "Account ID"},
        {"launcher_login_password",      "Password"},
        {"launcher_login_connect",       "CONNECT"},
        {"launcher_login_back",          "BACK"},
        {"launcher_login_remember",      "Remember ID"},
        {"launcher_multi_client",        "Multi-Client"},
        {"launcher_saved_accounts",      "Saved Accounts"},
        {"launcher_new_account",         "+ New Account"},
        {"launcher_no_saved_accounts",   "No saved accounts"},
        {"launcher_game_launched_multi", "Game started! Ready for another account."},
        {"launcher_game_running",        "Trickster is running. Please close the game to update."},
        {"launcher_play",              "Play"},
        {"launcher_connect_short",     "Log in"},
        {"launcher_verify_short",      "Verify"},
        {"launcher_options_short",     "Options"},
        {"launcher_accounts_title",    "Accounts"},
        {"launcher_add_account",       "Add account"},
        {"launcher_login_title",       "Log in to an account"},
        {"launcher_banner_tag",        "NEWS"},
        {"launcher_files_progress",    "File {done} of {total}"},
        {"launcher_account_playing",   "Playing now"},
        {"launcher_account_saved_password", "Password saved · 1 click"},
        {"launcher_account_needs_password", "Asks for password"},
        {"launcher_account_menu_hint", "Account options"},
        {"launcher_account_type_password", "Log in typing the password"},
        {"launcher_remove_account",    "Remove account"},
        {"launcher_no_accounts_hint",  "No saved accounts yet. Add one to log in with a single click next time."},
        {"launcher_clients_open_badge", "{n} open"},
        {"launcher_authenticating",    "Authenticating account..."},
        {"launcher_account_will_ask_password", "Your password will be asked before playing"},
        {"launcher_play_locked_hint",  "Wait for the update to finish to play"},
        {"launcher_preflight_checking", "Confirming the latest version..."},
        {"launcher_preflight_update", "A new update was published. Updating before you play..."},
        {"launcher_preflight_repair", "Some game files are missing or were changed. Repairing before you play..."},
        {"launcher_preflight_offline", "Couldn't confirm the latest version. Check your connection and try again."},
        {"launcher_verified_badge", "Client verified · v{version} · {files} files"},
        {"launcher_save_password",     "Save password"},
        {"launcher_save_password_hint", "Encrypted with your Windows account (DPAPI). Only you, on this PC, can use it."},
        {"launcher_quick_login_tag",   "1-click"},
        {"launcher_quick_login_hint",  "Log in right away with the saved password"},
        {"launcher_forget_password",   "Forget saved password"},
        {"launcher_clients_running",   "{n} game client(s) open - pick another account"},
        {"launcher_saved_password_invalid", "Saved password could not be read. Please type it again."},
        {"launcher_folder_not_writable", "The game folder is read-only, so updates cannot be installed.\nMove the game to a folder you own (for example C:\\Games\\Trickster) instead of Program Files."},
        {"launcher_download_paused",   "Download paused"},
        {"launcher_download_cancelled", "Download cancelled. Click CHECK FILES to resume."},
        {"launcher_retry_in",          "Connection lost - retrying in {s}s..."},
        {"launcher_pause",             "PAUSE"},
        {"launcher_resume",            "RESUME"},
        {"launcher_cancel",            "CANCEL"},
        {"settings_title",               "Game settings"},
        {"settings_tab_video",           "Video & display"},
        {"settings_tab_audio",           "Audio"},
        {"settings_tab_graphics",        "Graphics & capture"},
        {"settings_resolution",          "Screen resolution"},
        {"settings_fullscreen",          "Full screen"},
        {"settings_sound_enable",        "Enable sound"},
        {"settings_sound_stereo",        "Stereo audio (2 channels)"},
        {"settings_sound_freq",          "Frequency"},
        {"settings_sound_bit",           "Bit depth"},
        {"settings_sound_channels",      "Max audio channels"},
        {"settings_3d_effect",           "3D effects"},
        {"settings_map_effect",          "Map effects"},
        {"settings_capture_format",      "Screenshot format"},
        {"settings_capture_quality",     "JPEG quality"},
        {"settings_save",                "Save"},
        {"settings_cancel",              "Cancel"},
        {"settings_defaults",            "Restore defaults"},
        {"settings_saved_success",       "Settings saved to registry!"},
        {"settings_suggested_btn",       "Auto-detect"},
        {"settings_subtitle",            "Saved for the game and used the next time it starts."},
        {"settings_resolution_tip",      "Use 1024 x 768 for the classic 4:3 look, or a 16:9 size for widescreen monitors."},
        {"settings_fullscreen_hint",     "Uses the whole monitor instead of a window."},
        {"settings_sound_hint",          "Music and sound effects in game."},
        {"settings_3d_hint",             "Turn off on older computers for more FPS."},
        {"settings_map_hint",            "Weather and ambient effects on maps."},
        {"settings_quality_hint",        "Only used when the format is JPG."},
        {"settings_custom_res",          "Custom"},
        {"settings_freq_high",           "44,100 Hz (high)"},
        {"settings_freq_low",            "22,050 Hz (low)"},
        {"settings_bit_high",            "16-bit (high quality)"},
        {"settings_bit_low",             "8-bit (standard)"},
        {"settings_quality_low",         "Low"},
        {"settings_quality_middle",      "Medium"},
        {"settings_quality_high",        "High"},
        {"settings_quality_very_high",   "Very high"},
        {"status_online",                "Server Online"},
        {"status_maintenance",           "Maintenance"},
        {"status_unknown",               "Unknown"},
        {"status_offline",               "No connection"},
    };
} // namespace

std::string GetString(const std::string& key) noexcept
{
    try
    {
        const auto it = kStrings.find(key);
        if (it != kStrings.end())
            return it->second;
        return key;
    }
    catch (...) {}

    return {};
}
}
