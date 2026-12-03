#pragma once

#include <filesystem>
#include <mutex>
#include <optional>
#include <string>
#include <vector>

/// Saved game accounts. Passwords are encrypted with Windows DPAPI
/// (CryptProtectData, current-user scope): only the same Windows user on the
/// same machine can decrypt them, and they are never written in plain text.
class AccountStore
{
public:
    struct Account
    {
        std::string id;
        std::string nickname;
        std::string protectedPassword; ///< Base64 DPAPI blob, empty when no password is saved.
        long long lastUsed = 0;        ///< Unix time (seconds) of the last successful login.

        bool HasPassword() const noexcept { return !protectedPassword.empty(); }
    };

    explicit AccountStore(std::filesystem::path file);

    bool Load();
    bool Save() const;

    /// Accounts ordered by most recently used first.
    std::vector<Account> List() const;
    bool Contains(const std::string& id) const;

    /// Adds or updates an account and marks it as just used.
    /// password: std::nullopt keeps the stored password, "" forgets it.
    void Upsert(const std::string& id, const std::optional<std::string>& password);
    bool Remove(const std::string& id);
    bool ForgetPassword(const std::string& id);
    bool SetNickname(const std::string& id, const std::string& nickname);

    /// Decrypted password, or std::nullopt when none is saved / DPAPI fails.
    std::optional<std::string> GetPassword(const std::string& id) const;

    /// One-time import of legacy config "saved_accounts" (IDs only).
    void ImportIds(const std::vector<std::string>& ids);

    static std::string Protect(const std::string& plain);
    static std::optional<std::string> Unprotect(const std::string& base64Blob);

    static constexpr size_t kMaxAccounts = 50;

private:
    Account* FindLocked(const std::string& id);
    const Account* FindLocked(const std::string& id) const;

    std::filesystem::path file_;
    mutable std::mutex mutex_;
    std::vector<Account> accounts_;
};
