#pragma once

#include <filesystem>
#include <functional>
#include <string>

/// The check that runs right before a client is started: the newest signed
/// manifest, the launcher's own hash and every client file must agree.
namespace preflight
{
enum class Result { UpToDate, NeedsUpdate, Maintenance, Unreachable };

struct Timings
{
    double fetchMs = 0;    ///< manifest.json + maintenance.txt (in parallel)
    double parseMs = 0;    ///< JSON parse + RSA signature check
    double launcherMs = 0; ///< hash of the running launcher
    double filesMs = 0;    ///< presence/size/hash of every client file
    double totalMs = 0;
};

struct Outcome
{
    Result result = Result::Unreachable;
    int latestVersion = 0;
    size_t fileCount = 0;
    int outdatedFiles = 0;
    bool launcherOutdated = false;
    Timings timings;
};

/// Returns false when the path could not be fetched.
using FetchFunction = std::function<bool(const std::string& path, std::string& body)>;

/// launcherExe may be empty to skip the self-hash (tests). File paths in the
/// manifest are resolved against the current directory, like the installer.
Outcome Run(const FetchFunction& fetch, const std::filesystem::path& launcherExe);

std::string Describe(const Outcome& outcome);
}
