#include "GameSettings.h"
#define NOMINMAX
#include <windows.h>
#include <string>
#include <vector>
#include "Logger.h"

namespace
{
    const std::vector<ResolutionOption> s_resolutions = {
        { 800,  600,  "800 x 600 (4:3)" },
        { 1024, 768,  "1024 x 768 (4:3)" },
        { 1280, 720,  "1280 x 720 (16:9 HD)" },
        { 1280, 800,  "1280 x 800 (16:10)" },
        { 1366, 768,  "1366 x 768 (16:9)" },
        { 1440, 900,  "1440 x 900 (16:10)" },
        { 1600, 900,  "1600 x 900 (16:9)" },
        { 1680, 1050, "1680 x 1050 (16:10)" },
        { 1920, 1080, "1920 x 1080 (16:9 Full HD)" }
    };

    bool s_mockMode = false;
    bool s_hasMockConfig = false;
    GameConfig s_mockConfig;

    DWORD ReadDword(HKEY hKey, const wchar_t* valueName, DWORD defaultValue) noexcept
    {
        DWORD type = 0;
        DWORD data = 0;
        DWORD size = sizeof(data);
        LONG status = RegQueryValueExW(hKey, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(&data), &size);
        if (status == ERROR_SUCCESS && type == REG_DWORD)
        {
            return data;
        }
        return defaultValue;
    }

    std::string ReadString(HKEY hKey, const wchar_t* valueName, const std::string& defaultValue) noexcept
    {
        wchar_t buffer[256]{};
        DWORD size = sizeof(buffer);
        DWORD type = 0;
        LONG status = RegQueryValueExW(hKey, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(buffer), &size);
        if (status == ERROR_SUCCESS && (type == REG_SZ || type == REG_EXPAND_SZ))
        {
            const int utf8Len = WideCharToMultiByte(CP_UTF8, 0, buffer, -1, nullptr, 0, nullptr, nullptr);
            if (utf8Len > 0)
            {
                std::string result(utf8Len - 1, '\0');
                WideCharToMultiByte(CP_UTF8, 0, buffer, -1, &result[0], utf8Len, nullptr, nullptr);
                return result;
            }
        }
        return defaultValue;
    }

    bool WriteDword(HKEY hKey, const wchar_t* valueName, DWORD value) noexcept
    {
        LONG status = RegSetValueExW(hKey, valueName, 0, REG_DWORD, reinterpret_cast<const BYTE*>(&value), sizeof(value));
        return (status == ERROR_SUCCESS);
    }

    bool WriteString(HKEY hKey, const wchar_t* valueName, const std::string& value) noexcept
    {
        const int wideLen = MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, nullptr, 0);
        if (wideLen <= 0)
            return false;

        std::vector<wchar_t> wideBuf(wideLen);
        MultiByteToWideChar(CP_UTF8, 0, value.c_str(), -1, wideBuf.data(), wideLen);

        LONG status = RegSetValueExW(
            hKey,
            valueName,
            0,
            REG_SZ,
            reinterpret_cast<const BYTE*>(wideBuf.data()),
            static_cast<DWORD>(wideBuf.size() * sizeof(wchar_t)));

        return (status == ERROR_SUCCESS);
    }

    std::string ReadQuality(HKEY hKey, const wchar_t* valueName, const std::string& defaultValue) noexcept
    {
        DWORD qualDword = 0;
        DWORD type = 0;
        DWORD size = sizeof(qualDword);
        LONG status = RegQueryValueExW(hKey, valueName, nullptr, &type, reinterpret_cast<LPBYTE>(&qualDword), &size);
        if (status == ERROR_SUCCESS)
        {
            if (type == REG_DWORD)
            {
                if (qualDword >= 95) return "Very High";
                if (qualDword >= 80) return "High";
                if (qualDword >= 65) return "Middle";
                return "Low";
            }
            if (type == REG_SZ || type == REG_EXPAND_SZ)
            {
                return ReadString(hKey, valueName, defaultValue);
            }
        }
        return defaultValue;
    }

    DWORD QualityToDword(const std::string& quality) noexcept
    {
        if (_stricmp(quality.c_str(), "Very High") == 0) return 100;
        if (_stricmp(quality.c_str(), "High") == 0) return 85;
        if (_stricmp(quality.c_str(), "Middle") == 0) return 70;
        return 50;
    }
}

const std::vector<ResolutionOption>& GameSettings::GetSupportedResolutions() noexcept
{
    return s_resolutions;
}

ResolutionOption GameSettings::GetSuggestedResolution() noexcept
{
    const int screenW = GetSystemMetrics(SM_CXSCREEN);
    const int screenH = GetSystemMetrics(SM_CYSCREEN);

    const auto& resList = GetSupportedResolutions();

    // 1. Check exact match
    for (const auto& r : resList)
    {
        if (r.width == screenW && r.height == screenH)
            return r;
    }

    // 2. Check closest supported resolution that fits within monitor screen
    for (auto it = resList.rbegin(); it != resList.rend(); ++it)
    {
        if (it->width <= screenW && it->height <= screenH)
            return *it;
    }

    // 3. Fallback to default (1024x768)
    return (resList.size() > 1) ? resList[1] : resList[0];
}

GameConfig GameSettings::GetDefaults() noexcept
{
    GameConfig cfg;
    cfg.widthPixel = 1024;
    cfg.heightPixel = 768;
    cfg.fullScreen = false;
    cfg.useSound = true;
    cfg.soundFrequency = 44100;
    cfg.soundBit = 16;
    cfg.soundStereo = true;
    cfg.sample2D = 8;
    cfg.sample3D = 8;
    cfg.streamSample = 2;
    cfg.use3dEffect = true;
    cfg.useMapEffect = true;
    cfg.captureFormat = "JPG";
    cfg.captureQuality = "Very High";
    return cfg;
}

GameConfig GameSettings::Load() noexcept
{
    if (s_mockMode)
    {
        return s_hasMockConfig ? s_mockConfig : GetDefaults();
    }

    GameConfig cfg = GetDefaults();
    HKEY hKey = nullptr;

    LONG status = RegOpenKeyExW(
        HKEY_CURRENT_USER,
        GetRegistrySubKey(),
        0,
        KEY_READ,
        &hKey);

    if (status != ERROR_SUCCESS)
    {
        Logger::Log("GameSettings: Key HKCU\\SOFTWARE\\Ntreev\\Trickster_NT\\Setup does not exist yet; using default settings.");
        return cfg;
    }

    cfg.widthPixel = static_cast<int>(ReadDword(hKey, L"widthPixel", static_cast<DWORD>(cfg.widthPixel)));
    cfg.heightPixel = static_cast<int>(ReadDword(hKey, L"heightPixel", static_cast<DWORD>(cfg.heightPixel)));
    cfg.fullScreen = (ReadDword(hKey, L"Full Screen", cfg.fullScreen ? 1 : 0) != 0);

    cfg.useSound = (ReadDword(hKey, L"UseSound", cfg.useSound ? 1 : 0) != 0);
    cfg.soundFrequency = static_cast<int>(ReadDword(hKey, L"SoundFrequency", static_cast<DWORD>(cfg.soundFrequency)));
    cfg.soundBit = static_cast<int>(ReadDword(hKey, L"SoundBit", static_cast<DWORD>(cfg.soundBit)));
    cfg.soundStereo = (ReadDword(hKey, L"SoundStereo", cfg.soundStereo ? 1 : 0) != 0);
    cfg.sample2D = static_cast<int>(ReadDword(hKey, L"2DSample", static_cast<DWORD>(cfg.sample2D)));
    cfg.sample3D = static_cast<int>(ReadDword(hKey, L"3DSample", static_cast<DWORD>(cfg.sample3D)));
    cfg.streamSample = static_cast<int>(ReadDword(hKey, L"StreamSample", static_cast<DWORD>(cfg.streamSample)));

    cfg.use3dEffect = (ReadDword(hKey, L"Use3DEffect", cfg.use3dEffect ? 1 : 0) != 0);
    cfg.useMapEffect = (ReadDword(hKey, L"UseMapEffect", cfg.useMapEffect ? 1 : 0) != 0);

    cfg.captureFormat = ReadString(hKey, L"CaptureScreenFormat", cfg.captureFormat);
    cfg.captureQuality = ReadQuality(hKey, L"CaptureScreenJPGQuality", cfg.captureQuality);

    RegCloseKey(hKey);
    return cfg;
}

static bool WriteAllValues(HKEY hKey, const GameConfig& config) noexcept
{
    if (!hKey) return false;
    bool success = true;
    success &= WriteDword(hKey, L"widthPixel", static_cast<DWORD>(config.widthPixel));
    success &= WriteDword(hKey, L"heightPixel", static_cast<DWORD>(config.heightPixel));
    success &= WriteDword(hKey, L"Full Screen", config.fullScreen ? 1 : 0);

    success &= WriteDword(hKey, L"UseSound", config.useSound ? 1 : 0);
    success &= WriteDword(hKey, L"SoundFrequency", static_cast<DWORD>(config.soundFrequency));
    success &= WriteDword(hKey, L"SoundBit", static_cast<DWORD>(config.soundBit));
    success &= WriteDword(hKey, L"SoundStereo", config.soundStereo ? 1 : 0);
    success &= WriteDword(hKey, L"2DSample", 8);
    success &= WriteDword(hKey, L"3DSample", 8);
    success &= WriteDword(hKey, L"StreamSample", 2);

    success &= WriteDword(hKey, L"Use3DEffect", config.use3dEffect ? 1 : 0);
    success &= WriteDword(hKey, L"UseMapEffect", config.useMapEffect ? 1 : 0);

    success &= WriteString(hKey, L"CaptureScreenFormat", config.captureFormat);
    success &= WriteDword(hKey, L"CaptureScreenJPGQuality", QualityToDword(config.captureQuality));

    RegFlushKey(hKey);
    return success;
}

static bool TrySaveToKey(HKEY root, const wchar_t* subKey, REGSAM accessFlags, const GameConfig& config) noexcept
{
    HKEY hKey = nullptr;
    DWORD disposition = 0;
    LONG status = RegCreateKeyExW(
        root,
        subKey,
        0,
        nullptr,
        REG_OPTION_NON_VOLATILE,
        accessFlags,
        nullptr,
        &hKey,
        &disposition);

    if (status == ERROR_SUCCESS && hKey)
    {
        bool ok = WriteAllValues(hKey, config);
        RegCloseKey(hKey);
        return ok;
    }
    return false;
}

bool GameSettings::Save(const GameConfig& config) noexcept
{
    if (s_mockMode)
    {
        s_mockConfig = config;
        s_hasMockConfig = true;
        Logger::Log("GameSettings: [Mock Mode] Saved settings to memory (" +
            std::to_string(config.widthPixel) + "x" + std::to_string(config.heightPixel) +
            ", fs=" + std::to_string(config.fullScreen ? 1 : 0) + ").");
        return true;
    }

    bool hkcuOk = false;

    // 1. Try standard HKCU with KEY_SET_VALUE | KEY_QUERY_VALUE | KEY_CREATE_SUB_KEY
    hkcuOk = TrySaveToKey(HKEY_CURRENT_USER, GetRegistrySubKey(), KEY_SET_VALUE | KEY_QUERY_VALUE | KEY_CREATE_SUB_KEY, config);
    if (!hkcuOk)
        hkcuOk = TrySaveToKey(HKEY_CURRENT_USER, GetRegistrySubKey(), KEY_ALL_ACCESS, config);
    if (!hkcuOk)
        hkcuOk = TrySaveToKey(HKEY_CURRENT_USER, GetRegistrySubKey(), KEY_WRITE, config);

    // 2. Also try with explicit 32-bit and 64-bit registry flags for HKCU
    TrySaveToKey(HKEY_CURRENT_USER, GetRegistrySubKey(), KEY_SET_VALUE | KEY_CREATE_SUB_KEY | KEY_WOW64_32KEY, config);
    TrySaveToKey(HKEY_CURRENT_USER, GetRegistrySubKey(), KEY_SET_VALUE | KEY_CREATE_SUB_KEY | KEY_WOW64_64KEY, config);

    // 3. Also sync to HKLM WOW6432Node if available
    TrySaveToKey(HKEY_LOCAL_MACHINE, L"SOFTWARE\\WOW6432Node\\Ntreev\\Trickster_NT\\Setup", KEY_SET_VALUE | KEY_CREATE_SUB_KEY, config);
    TrySaveToKey(HKEY_LOCAL_MACHINE, L"SOFTWARE\\Ntreev\\Trickster_NT\\Setup", KEY_SET_VALUE | KEY_CREATE_SUB_KEY, config);

    if (hkcuOk)
    {
        Logger::Log("GameSettings: Successfully saved settings to HKCU\\SOFTWARE\\Ntreev\\Trickster_NT\\Setup (" + std::to_string(config.widthPixel) + "x" + std::to_string(config.heightPixel) + ", fs=" + std::to_string(config.fullScreen ? 1 : 0) + ").");
    }
    else
    {
        Logger::LogError("GameSettings: Errors occurred while writing values to HKCU\\SOFTWARE\\Ntreev\\Trickster_NT\\Setup.");
    }

    return hkcuOk;
}

void GameSettings::EnableMockMode(bool enable) noexcept
{
    s_mockMode = enable;
    if (!enable)
    {
        s_hasMockConfig = false;
        s_mockConfig = GetDefaults();
    }
}

bool GameSettings::IsMockModeEnabled() noexcept
{
    return s_mockMode;
}

void GameSettings::SetMockConfig(const GameConfig& config) noexcept
{
    s_mockConfig = config;
    s_hasMockConfig = true;
}
