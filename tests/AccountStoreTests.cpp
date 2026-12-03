#include <cassert>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <iterator>
#include <string>

#include "../Source/NewLauncher/AccountStore.h"

void RunAccountStoreTests()
{
    std::cout << "[TEST] Running AccountStore tests..." << std::endl;

    const std::filesystem::path tmpDir =
        std::filesystem::temp_directory_path() / "TricksterAccountStoreTests";
    std::filesystem::remove_all(tmpDir);
    std::filesystem::create_directories(tmpDir);
    const std::filesystem::path file = tmpDir / "LauncherData" / "accounts.json";

    // ── Test 1: DPAPI round-trip ──
    {
        const std::string secret = "s3cr3t-Pa55";
        const std::string blob = AccountStore::Protect(secret);
        assert(!blob.empty());
        assert(blob.find(secret) == std::string::npos);
        const auto plain = AccountStore::Unprotect(blob);
        assert(plain.has_value() && *plain == secret);

        // Tampered blob must not decrypt
        std::string tampered = blob;
        tampered[tampered.size() / 2] = (tampered[tampered.size() / 2] == 'A') ? 'B' : 'A';
        assert(!AccountStore::Unprotect(tampered).has_value());
    }

    // ── Test 2: Save / load, ordering, password never stored in plain text ──
    {
        AccountStore store(file);
        assert(store.Load());
        store.Upsert("alpha", std::string("pw-alpha"));
        store.Upsert("bravo", std::nullopt);         // ID only
        store.Upsert("charlie", std::string("pw-charlie"));
        assert(store.Save());

        std::ifstream in(file, std::ios::binary);
        const std::string raw((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
        assert(raw.find("pw-alpha") == std::string::npos);
        assert(raw.find("pw-charlie") == std::string::npos);

        AccountStore reloaded(file);
        assert(reloaded.Load());
        const auto list = reloaded.List();
        assert(list.size() == 3);
        assert(reloaded.GetPassword("alpha").value_or("") == "pw-alpha");
        assert(!reloaded.GetPassword("bravo").has_value());
        assert(reloaded.GetPassword("charlie").value_or("") == "pw-charlie");
    }

    // ── Test 3: Upsert keeps / forgets password, remove ──
    {
        AccountStore store(file);
        assert(store.Load());
        store.Upsert("alpha", std::nullopt);              // keep
        assert(store.GetPassword("alpha").value_or("") == "pw-alpha");
        assert(store.List().front().id == "alpha");       // most recent first

        store.Upsert("alpha", std::string());             // forget
        assert(!store.GetPassword("alpha").has_value());

        assert(store.ForgetPassword("charlie"));
        assert(!store.GetPassword("charlie").has_value());

        assert(store.Remove("bravo"));
        assert(!store.Contains("bravo"));
        assert(!store.Remove("bravo"));
    }

    // ── Test 4: Legacy ID import (no duplicates) ──
    {
        AccountStore store(tmpDir / "import.json");
        store.ImportIds({ "first", "second", "first", "" });
        const auto list = store.List();
        assert(list.size() == 2);
        assert(list[0].id == "first");
        assert(!list[0].HasPassword());
    }

    std::filesystem::remove_all(tmpDir);
    std::cout << "[PASS] AccountStore tests passed!" << std::endl;
}
