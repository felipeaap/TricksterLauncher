#pragma once
#include <string>

namespace lang
{
    /// English UI text for a key; returns the key itself when it is unknown.
    std::string GetString(const std::string& key) noexcept;
}
