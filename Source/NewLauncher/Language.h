#pragma once
#include <string>
#include <unordered_map>
#include <vector>

#define Dictionary std::unordered_map<std::string, std::string>

namespace lang
{
    struct LanguageInfo
    {
        std::string code;         // e.g. "en-us", "pt-br", "th-th"
        std::string displayName;  // e.g. "English (US)", "Português (Brasil)", "ภาษาไทย (Thai)"
        std::string region;       // e.g. "english", "thailand"
    };

    extern Dictionary Languages;
    bool Load(const std::wstring& exeDir, const std::string& languageCode = "en-us") noexcept;
    std::string GetString(const std::string& key) noexcept;
    void SetLanguage(const std::string& languageCode, const std::wstring& exeDir = L"") noexcept;
    std::string GetCurrentLanguage() noexcept;
    std::vector<LanguageInfo> GetAvailableLanguages(const std::wstring& exeDir = L"") noexcept;
    bool IsThai() noexcept;
}