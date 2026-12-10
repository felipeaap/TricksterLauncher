#include "NetDiagnostics.h"

#include <chrono>
#include <map>
#include <mutex>

#include "Logger.h"

namespace net_diag
{
namespace
{
    std::mutex s_mutex;
    Report s_last;
    struct Logged
    {
        std::string line;
        std::chrono::steady_clock::time_point at;
    };
    /// Last line logged per host+path: a launcher retrying while offline logs the
    /// same failure again only when it changes or every few minutes.
    std::map<std::string, Logged> s_logged;
    constexpr auto kRelogAfter = std::chrono::minutes(10);

    const char* KindName(Failure kind)
    {
        switch (kind)
        {
        case Failure::Network:     return "network";
        case Failure::Certificate: return "certificate";
        case Failure::Http:        return "http";
        default:                   return "none";
        }
    }
}

void Record(Failure kind, const std::string& host, const std::string& path,
            const std::string& detail, int httpStatus)
{
    Report report;
    report.kind = kind;
    report.host = host;
    report.path = path;
    report.detail = detail;
    report.httpStatus = httpStatus;

    const std::string line = std::string("[net:") + KindName(kind) + "] " + Describe(report);
    bool log = false;
    {
        std::lock_guard<std::mutex> lock(s_mutex);
        s_last = report;
        const auto now = std::chrono::steady_clock::now();
        auto& logged = s_logged[host + path];
        if (line != logged.line || now - logged.at >= kRelogAfter)
        {
            logged = Logged{ line, now };
            log = true;
        }
    }
    if (log)
        Logger::LogError(line);
}

Report Last()
{
    std::lock_guard<std::mutex> lock(s_mutex);
    return s_last;
}

void Reset()
{
    std::lock_guard<std::mutex> lock(s_mutex);
    s_last = Report{};
}

bool IsTransient(Failure kind, int httpStatus)
{
    switch (kind)
    {
    case Failure::Network:
        return true;
    case Failure::Http:
        return httpStatus == 408 || httpStatus == 429 || httpStatus >= 500;
    default:
        return false;
    }
}

const char* HintKey(const Report& report)
{
    switch (report.kind)
    {
    case Failure::Certificate:
        return "launcher_net_hint_certificate";
    case Failure::Http:
        return (report.httpStatus == 403 || report.httpStatus == 429)
            ? "launcher_net_hint_blocked"
            : "launcher_net_hint_server";
    case Failure::Network:
        return "launcher_net_hint_network";
    default:
        return "launcher_net_hint_server";
    }
}

std::string Describe(const Report& report)
{
    std::string text = report.host + report.path + ": " + report.detail;
    if (report.kind == Failure::Http && report.detail.find(std::to_string(report.httpStatus)) == std::string::npos)
        text += " (HTTP " + std::to_string(report.httpStatus) + ")";
    return text;
}
}
