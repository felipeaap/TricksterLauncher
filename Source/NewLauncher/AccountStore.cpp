#include "AccountStore.h"

#include <algorithm>
#include <chrono>
#include <fstream>
#include <sstream>

#define NOMINMAX
#include <windows.h>
#include <wincrypt.h>

#include "Logger.h"
#include "json.hpp"

#pragma comment(lib, "Crypt32.lib")

namespace
{
// Extra entropy so blobs from other DPAPI users on the machine are not interchangeable.
constexpr char kEntropy[] = "TricksterLauncher.Accounts.v1";

long long NowSeconds()
{
    return std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
}

std::string ToBase64(const BYTE* data, DWORD size)
{
    DWORD needed = 0;
    if (!CryptBinaryToStringA(data, size, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, nullptr, &needed))
        return {};
    std::string out(needed, '\0');
    if (!CryptBinaryToStringA(data, size, CRYPT_STRING_BASE64 | CRYPT_STRING_NOCRLF, out.data(), &needed))
        return {};
    out.resize(needed);
    while (!out.empty() && out.back() == '\0')
        out.pop_back();
    return out;
}

std::vector<BYTE> FromBase64(const std::string& text)
{
    DWORD needed = 0;
    if (!CryptStringToBinaryA(text.c_str(), static_cast<DWORD>(text.size()), CRYPT_STRING_BASE64,
                              nullptr, &needed, nullptr, nullptr))
        return {};
    std::vector<BYTE> out(needed);
    if (!CryptStringToBinaryA(text.c_str(), static_cast<DWORD>(text.size()), CRYPT_STRING_BASE64,
                              out.data(), &needed, nullptr, nullptr))
        return {};
    out.resize(needed);
    return out;
}
}

AccountStore::AccountStore(std::filesystem::path file)
    : file_(std::move(file))
{
}

std::string AccountStore::Protect(const std::string& plain)
{
    if (plain.empty())
        return {};

    DATA_BLOB in{ static_cast<DWORD>(plain.size()), reinterpret_cast<BYTE*>(const_cast<char*>(plain.data())) };
    DATA_BLOB entropy{ static_cast<DWORD>(sizeof(kEntropy) - 1), reinterpret_cast<BYTE*>(const_cast<char*>(kEntropy)) };
    DATA_BLOB out{};
    if (!CryptProtectData(&in, L"TricksterLauncher", &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
    {
        Logger::LogError("AccountStore: CryptProtectData failed (" + std::to_string(GetLastError()) + ")");
        return {};
    }

    std::string encoded = ToBase64(out.pbData, out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return encoded;
}

std::optional<std::string> AccountStore::Unprotect(const std::string& base64Blob)
{
    if (base64Blob.empty())
        return std::nullopt;

    std::vector<BYTE> blob = FromBase64(base64Blob);
    if (blob.empty())
        return std::nullopt;

    DATA_BLOB in{ static_cast<DWORD>(blob.size()), blob.data() };
    DATA_BLOB entropy{ static_cast<DWORD>(sizeof(kEntropy) - 1), reinterpret_cast<BYTE*>(const_cast<char*>(kEntropy)) };
    DATA_BLOB out{};
    if (!CryptUnprotectData(&in, nullptr, &entropy, nullptr, nullptr, CRYPTPROTECT_UI_FORBIDDEN, &out))
        return std::nullopt;

    std::string plain(reinterpret_cast<const char*>(out.pbData), out.cbData);
    SecureZeroMemory(out.pbData, out.cbData);
    LocalFree(out.pbData);
    return plain;
}

bool AccountStore::Load()
{
    std::lock_guard<std::mutex> lock(mutex_);
    accounts_.clear();

    std::error_code ec;
    if (!std::filesystem::exists(file_, ec))
        return true;

    try
    {
        std::ifstream in(file_, std::ios::binary);
        if (!in)
            return false;
        const nlohmann::json doc = nlohmann::json::parse(in);
        for (const auto& item : doc.value("accounts", nlohmann::json::array()))
        {
            Account account;
            account.id = item.value("id", "");
            account.nickname = item.value("nickname", "");
            account.protectedPassword = item.value("password_dpapi", "");
            account.lastUsed = item.value("last_used", 0LL);
            if (!account.id.empty() && !FindLocked(account.id))
                accounts_.push_back(std::move(account));
        }
        return true;
    }
    catch (const std::exception& ex)
    {
        Logger::LogError(std::string("AccountStore: failed to parse accounts file: ") + ex.what());
        accounts_.clear();
        return false;
    }
}

bool AccountStore::Save() const
{
    nlohmann::json doc;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        doc["version"] = 1;
        doc["accounts"] = nlohmann::json::array();
        for (const auto& a : accounts_)
        {
            doc["accounts"].push_back({
                { "id", a.id },
                { "nickname", a.nickname },
                { "password_dpapi", a.protectedPassword },
                { "last_used", a.lastUsed }
            });
        }
    }

    std::error_code ec;
    if (file_.has_parent_path())
        std::filesystem::create_directories(file_.parent_path(), ec);

    const std::filesystem::path tmp = file_.string() + ".tmp";
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out)
            return false;
        out << doc.dump(2);
        out.flush();
        if (!out.good())
            return false;
    }

    if (!MoveFileExW(tmp.wstring().c_str(), file_.wstring().c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH))
    {
        std::filesystem::remove(tmp, ec);
        return false;
    }
    return true;
}

std::vector<AccountStore::Account> AccountStore::List() const
{
    std::lock_guard<std::mutex> lock(mutex_);
    std::vector<Account> copy = accounts_;
    std::stable_sort(copy.begin(), copy.end(),
        [](const Account& a, const Account& b) { return a.lastUsed > b.lastUsed; });
    return copy;
}

bool AccountStore::Contains(const std::string& id) const
{
    std::lock_guard<std::mutex> lock(mutex_);
    return FindLocked(id) != nullptr;
}

void AccountStore::Upsert(const std::string& id, const std::optional<std::string>& password)
{
    if (id.empty())
        return;

    std::lock_guard<std::mutex> lock(mutex_);
    Account* account = FindLocked(id);
    if (!account)
    {
        accounts_.push_back(Account{ id });
        account = &accounts_.back();
    }

    if (password.has_value())
        account->protectedPassword = password->empty() ? std::string() : Protect(*password);

    account->lastUsed = NowSeconds();

    // Keep the list bounded: drop the least recently used entries.
    if (accounts_.size() > kMaxAccounts)
    {
        std::stable_sort(accounts_.begin(), accounts_.end(),
            [](const Account& a, const Account& b) { return a.lastUsed > b.lastUsed; });
        accounts_.resize(kMaxAccounts);
    }
}

bool AccountStore::Remove(const std::string& id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    const auto it = std::find_if(accounts_.begin(), accounts_.end(),
        [&](const Account& a) { return a.id == id; });
    if (it == accounts_.end())
        return false;
    accounts_.erase(it);
    return true;
}

bool AccountStore::ForgetPassword(const std::string& id)
{
    std::lock_guard<std::mutex> lock(mutex_);
    Account* account = FindLocked(id);
    if (!account)
        return false;
    account->protectedPassword.clear();
    return true;
}

bool AccountStore::SetNickname(const std::string& id, const std::string& nickname)
{
    std::lock_guard<std::mutex> lock(mutex_);
    Account* account = FindLocked(id);
    if (!account)
        return false;
    account->nickname = nickname;
    return true;
}

std::optional<std::string> AccountStore::GetPassword(const std::string& id) const
{
    std::string blob;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        const Account* account = FindLocked(id);
        if (!account || account->protectedPassword.empty())
            return std::nullopt;
        blob = account->protectedPassword;
    }
    return Unprotect(blob);
}

void AccountStore::ImportIds(const std::vector<std::string>& ids)
{
    std::lock_guard<std::mutex> lock(mutex_);
    // Legacy list is most-recent-first; give older entries smaller timestamps.
    long long stamp = static_cast<long long>(ids.size());
    for (const auto& id : ids)
    {
        if (!id.empty() && !FindLocked(id) && accounts_.size() < kMaxAccounts)
            accounts_.push_back(Account{ id, {}, {}, stamp });
        --stamp;
    }
}

AccountStore::Account* AccountStore::FindLocked(const std::string& id)
{
    for (auto& a : accounts_)
        if (a.id == id)
            return &a;
    return nullptr;
}

const AccountStore::Account* AccountStore::FindLocked(const std::string& id) const
{
    for (const auto& a : accounts_)
        if (a.id == id)
            return &a;
    return nullptr;
}
