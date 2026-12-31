#pragma once

#include <filesystem>

/// Opens a zstd file as another file. False when it is broken, cut short or cannot be written.
bool UnpackZstd(const std::filesystem::path& from, const std::filesystem::path& to);
