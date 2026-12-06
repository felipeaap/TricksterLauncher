#include "Config.h"

#define NOMINMAX
#include <windows.h>
#include <filesystem>
#include <fstream>
#include <mutex>

#include "json.hpp"
#include "ProductionConfig.h"

namespace config
{
    std::wstring WindowTitle            = production::WindowTitle;
    std::string SubTitle                = production::SubTitle;
    std::string LauncherCDN             = production::Cdn;
    std::vector<std::string> LauncherCDNBackups = {};
    std::string GameExecName            = production::GameExec;
    std::string Region                  = "thailand";
    std::string Language                = "en-us";
    bool IsCDNUsingSSL                  = production::UseSsl;
    std::string AuthEndpointURL         = production::AuthEndpoint;
    std::string AuthToken               = "";
    std::string SavedAccount            = "";
    std::vector<std::string> SavedAccounts = {};
    bool RememberAccount                = true;
    bool MultiClient                    = true;   // launcher stays open for more logins
    float UiScaleOverride               = 0.0f;
    bool ManifestRequireSignature       = true;   // secure by default
    std::string ManifestPublicKeyPem    = production::PublicKeyPem;
    std::vector<std::string> PinnedCertificateHashes = {};

    std::string GetResolvedAuthEndpointURL() noexcept
    {
        if (!AuthEndpointURL.empty())
            return AuthEndpointURL;

        if (LauncherCDN.empty())
            return "";

        std::string url;
        if (LauncherCDN.rfind("http://", 0) == 0 || LauncherCDN.rfind("https://", 0) == 0)
        {
            url = LauncherCDN;
        }
        else
        {
            url = (IsCDNUsingSSL ? "https://" : "http://") + LauncherCDN;
        }

        if (url.back() != '/')
            url += '/';

        url += "auth.php";
        return url;
    }

    void Load(const std::wstring& exeDir) noexcept
    {
        try
        {
            std::error_code ec;
            // Every file that exists is applied, lowest priority first, on top of the
            // compiled-in production defaults:
            //   <exe>\config.json, <exe>\launcher_config.json  - optional overrides (test servers)
            //   LauncherData\launcher_config.json, LauncherData\config.json - user settings (Save)
            const std::filesystem::path candidatePaths[] = {
                std::filesystem::path(exeDir) / L"config.json",
                std::filesystem::path(exeDir) / L"launcher_config.json",
                std::filesystem::path(exeDir) / L"LauncherData" / L"launcher_config.json",
                std::filesystem::path(exeDir) / L"LauncherData" / L"config.json"
            };

            for (const auto& configPath : candidatePaths)
            {
                if (!std::filesystem::exists(configPath, ec))
                    continue;

                std::ifstream file(configPath);
                if (!file.is_open())
                    continue;

                const auto j = nlohmann::json::parse(file, nullptr, /*allow_exceptions=*/false);
                if (j.is_discarded() || !j.is_object())
                    continue;

                auto getString = [&](const char* key, std::string& out)
                {
                    if (j.contains(key) && j[key].is_string())
                        out = j[key].get<std::string>();
                };
                auto getBool = [&](const char* key, bool& out)
                {
                    if (j.contains(key) && j[key].is_boolean())
                        out = j[key].get<bool>();
                };
                auto getWString = [&](const char* key, std::wstring& out)
                {
                    if (j.contains(key) && j[key].is_string())
                    {
                        const auto s = j[key].get<std::string>();
                        const int len = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), nullptr, 0);
                        if (len > 0)
                        {
                            out.resize(len);
                            MultiByteToWideChar(CP_UTF8, 0, s.c_str(), static_cast<int>(s.size()), &out[0], len);
                        }
                        else
                        {
                            out.clear();
                        }
                    }
                };

                getWString("window_title",  WindowTitle);
                getString ("subtitle",      SubTitle);
                getString ("cdn",           LauncherCDN);
                getString ("game_exec",     GameExecName);
                getString ("region",        Region);
                getString ("language",      Language);
                getBool   ("use_ssl",       IsCDNUsingSSL);
                getBool   ("manifest_require_signature", ManifestRequireSignature);
                getString ("manifest_public_key_pem",    ManifestPublicKeyPem);
                getString ("auth_endpoint_url",          AuthEndpointURL);
                getString ("auth_token",                 AuthToken);
                getString ("saved_account",              SavedAccount);
                getBool   ("remember_account",           RememberAccount);
                getBool   ("multi_client",               MultiClient);
                if (j.contains("ui_scale") && j["ui_scale"].is_number())
                    UiScaleOverride = j["ui_scale"].get<float>();

                if (j.contains("saved_accounts") && j["saved_accounts"].is_array())
                {
                    SavedAccounts.clear();
                    for (const auto& item : j["saved_accounts"])
                    {
                        if (item.is_string())
                        {
                            const std::string acc = item.get<std::string>();
                            if (!acc.empty() && std::find(SavedAccounts.begin(), SavedAccounts.end(), acc) == SavedAccounts.end())
                            {
                                SavedAccounts.push_back(acc);
                            }
                        }
                    }
                }

                // Backward compatibility: migrate saved_account into saved_accounts
                if (SavedAccounts.empty() && !SavedAccount.empty() && RememberAccount)
                {
                    SavedAccounts.push_back(SavedAccount);
                }
                if (SavedAccount.empty() && !SavedAccounts.empty())
                {
                    SavedAccount = SavedAccounts.front();
                }

                if (j.contains("pinned_cert_hashes") && j["pinned_cert_hashes"].is_array())
                {
                    PinnedCertificateHashes.clear();
                    for (const auto& item : j["pinned_cert_hashes"])
                        if (item.is_string())
                            PinnedCertificateHashes.push_back(item.get<std::string>());
                }

                if (j.contains("cdn_backups") && j["cdn_backups"].is_array())
                {
                    LauncherCDNBackups.clear();
                    for (const auto& item : j["cdn_backups"])
                        if (item.is_string())
                            LauncherCDNBackups.push_back(item.get<std::string>());
                }

            }

            // A manifest_public.pem next to the exe replaces the embedded key (test servers
            // sign with their own key). Anyone who can write here can replace the exe too.
            {
                std::filesystem::path pubKeyPath = std::filesystem::path(exeDir) / L"LauncherData" / L"manifest_public.pem";
                if (!std::filesystem::exists(pubKeyPath, ec))
                {
                    pubKeyPath = std::filesystem::path(exeDir) / L"manifest_public.pem";
                }
                if (std::filesystem::exists(pubKeyPath, ec))
                {
                    std::ifstream kf(pubKeyPath);
                    if (kf.is_open())
                    {
                        std::stringstream ss;
                        ss << kf.rdbuf();
                        ManifestPublicKeyPem = ss.str();
                    }
                }
            }
        }
        catch (...) {}
    }

    void Save(const std::wstring& exeDir) noexcept
    {
        // Called from the UI thread and from worker threads.
        static std::mutex s_saveMutex;
        std::lock_guard<std::mutex> saveLock(s_saveMutex);
        try
        {
            std::filesystem::path configPath;
            if (!exeDir.empty())
            {
                configPath = std::filesystem::path(exeDir) / L"LauncherData" / L"config.json";
            }
            else
            {
                wchar_t modPath[MAX_PATH]{};
                GetModuleFileNameW(nullptr, modPath, MAX_PATH);
                configPath = std::filesystem::path(modPath).parent_path() / L"LauncherData" / L"config.json";
            }

            nlohmann::json j;
            {
                std::ifstream inFile(configPath);
                if (inFile.is_open())
                {
                    j = nlohmann::json::parse(inFile, nullptr, false);
                }
            }
            if (j.is_discarded() || !j.is_object())
            {
                j = nlohmann::json::object();
            }

            if (RememberAccount)
            {
                j["saved_account"] = SavedAccount;
                j["saved_accounts"] = SavedAccounts;
                j["remember_account"] = true;
            }
            else
            {
                j["saved_account"] = "";
                j["saved_accounts"] = nlohmann::json::array();
                j["remember_account"] = false;
            }

            j["multi_client"] = MultiClient;
            j["language"] = Language;
            j["region"] = Region;

            std::filesystem::create_directories(configPath.parent_path());
            std::ofstream outFile(configPath);
            if (outFile.is_open())
            {
                outFile << j.dump(4);
            }
        }
        catch (...) {}
    }

    void AddSavedAccount(const std::string& account) noexcept
    {
        if (account.empty())
            return;

        auto it = std::find(SavedAccounts.begin(), SavedAccounts.end(), account);
        if (it != SavedAccounts.end())
        {
            SavedAccounts.erase(it);
        }
        SavedAccounts.insert(SavedAccounts.begin(), account);

        if (SavedAccounts.size() > 20)
        {
            SavedAccounts.resize(20);
        }

        SavedAccount = account;
        RememberAccount = true;
    }

    void RemoveSavedAccount(const std::string& account) noexcept
    {
        auto it = std::find(SavedAccounts.begin(), SavedAccounts.end(), account);
        if (it != SavedAccounts.end())
        {
            SavedAccounts.erase(it);
        }
        if (SavedAccount == account)
        {
            SavedAccount = SavedAccounts.empty() ? "" : SavedAccounts.front();
        }
    }
}
