#pragma once

#include <string>

/// Why the last request to an update server failed, so the log and the UI can say
/// what to fix instead of a bare "failed".
namespace net_diag
{
    enum class Failure
    {
        None,        ///< No failure recorded since the last Reset.
        Network,     ///< DNS, refused/blocked connection, timeout, TLS handshake.
        Certificate, ///< The server certificate was not trusted (clock, root store, HTTPS scanning).
        Http         ///< The server answered, but with an error status (403, 5xx...).
    };

    struct Report
    {
        Failure kind = Failure::None;
        std::string host;
        std::string path;
        std::string detail;  ///< Human readable cause, e.g. "Connection timed out".
        int httpStatus = 0;  ///< Set for Failure::Http.
    };

    /// Records a failed request and writes it to the error log. A failure already
    /// logged for the same host+path is repeated only after 10 minutes, so retry
    /// loops do not flood the log.
    void Record(Failure kind, const std::string& host, const std::string& path,
                const std::string& detail, int httpStatus = 0);

    /// The most recent failure (kind None when nothing failed since Reset).
    Report Last();

    /// Forgets the recorded failure; call when a new check starts.
    void Reset();

    /// True when a failure of this kind is worth retrying right away.
    bool IsTransient(Failure kind, int httpStatus);

    /// Language key of the hint that tells the player what to check.
    const char* HintKey(const Report& report);

    /// One line for the log / tooltip: "host/path: detail".
    std::string Describe(const Report& report);
}
