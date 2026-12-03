#pragma once

#include <functional>
#include <string>
#include <vector>

#include "UpdateTypes.h"

class FileVerifier
{
public:
    using ProgressCallback = std::function<void(size_t, size_t, const Arquivo&)>;

    explicit FileVerifier(ProgressCallback progress = {});

    /// ignoreCache = true forces a full rehash (used by "Check Files") so files
    /// modified without changing size/mtime are still detected.
    int CountUpdates(std::vector<Arquivo>& files, bool ignoreCache = false) const;
    static void RecordInCache(const std::string& filePath, const std::string& fileHash);
    static void RecordInCacheBatch(const std::vector<std::pair<std::string, std::string>>& items);

private:
    ProgressCallback progress_;
};
