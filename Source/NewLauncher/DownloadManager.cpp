#include "DownloadManager.h"

#include <memory>

#include <map>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <mutex>
#include <random>
#include <sstream>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#define CPPHTTPLIB_OPENSSL_SUPPORT
#include "httplib.h"
#include "DownloadTelemetry.h"
#include "Integrity.h"
#include "Unpack.h"
#include "SslUtils.h"
#include "NetDiagnostics.h"
#include <type_traits>
#include <ws2tcpip.h>

namespace
{
std::filesystem::path MakeDownloadsStagingPath(const std::filesystem::path& destination)
{
    const std::filesystem::path downloadsBase = "LauncherData/downloads";

    std::filesystem::path rel = destination.lexically_normal();
    if (destination.is_absolute())
    {
        std::error_code ec;
        auto relative = std::filesystem::relative(destination, std::filesystem::current_path(), ec);
        if (!ec && !relative.empty() && relative.native().find(L"..") == std::wstring::npos)
        {
            rel = relative.lexically_normal();
        }
        else
        {
            rel = destination.filename();
        }
    }

    std::filesystem::path cleanRel;
    for (const auto& part : rel)
    {
        if (part == "." || part == "..")
            continue;
        cleanRel /= part;
    }

    if (cleanRel.empty())
        cleanRel = destination.filename();

    return downloadsBase / cleanRel;
}

void CleanTemporaryDownloadFiles(const std::filesystem::path& destination)
{
    std::error_code ec;
    const std::filesystem::path staged = MakeDownloadsStagingPath(destination);
    const std::filesystem::path partPath   = staged.string() + ".part";
    const std::filesystem::path metaPath   = staged.string() + ".part.meta";
    const std::filesystem::path tmpPath    = metaPath.string() + ".tmp";
    const std::filesystem::path bakPath    = staged.string() + ".bak";
    const std::filesystem::path backupPath = staged.string() + ".backup";

    std::filesystem::remove(partPath, ec);   ec.clear();
    std::filesystem::remove(metaPath, ec);   ec.clear();
    std::filesystem::remove(tmpPath, ec);    ec.clear();
    std::filesystem::remove(bakPath, ec);    ec.clear();
    std::filesystem::remove(backupPath, ec); ec.clear();

    std::filesystem::remove(destination.string() + ".part", ec); ec.clear();
    std::filesystem::remove(destination.string() + ".part.meta", ec); ec.clear();
    std::filesystem::remove(destination.string() + ".bak", ec); ec.clear();
    std::filesystem::remove(destination.string() + ".backup", ec); ec.clear();
}

struct RemoteInfo
{
    long long size = -1;
    bool rangeSupported = false;
    bool exists = false;
    int status = 0;
};

struct SegmentState
{
    long long start = 0;
    long long end = 0;
    bool complete = false;
};

// One keep-alive connection per worker thread and host. A game client has
// thousands of small files; without reuse each one pays a TCP + TLS handshake and
// an extra CDN round trip, which dominates the total download time.
template <typename Client>
std::map<std::string, std::unique_ptr<Client>>& ClientPool()
{
    thread_local std::map<std::string, std::unique_ptr<Client>> pool;
    return pool;
}

template <typename Client>
Client& PooledClient(const std::string& host, int port)
{
    auto& slot = ClientPool<Client>()[host + ":" + std::to_string(port)];
    if (!slot)
        slot = std::make_unique<Client>(host, port);
    return *slot;
}

template <typename Client>
void DropPooledClient(const std::string& host, int port)
{
    ClientPool<Client>().erase(host + ":" + std::to_string(port));
}

template <typename Client>
void ConfigureClient(Client& client, int timeoutSeconds, int readTimeoutSeconds = 0)
{
    if (readTimeoutSeconds <= 0)
        readTimeoutSeconds = timeoutSeconds;
    client.set_follow_location(true);
    client.set_keep_alive(true);
    client.set_tcp_nodelay(true);
    client.set_connection_timeout(timeoutSeconds, 0);
    client.set_read_timeout(readTimeoutSeconds, 0);
    client.set_write_timeout(timeoutSeconds, 0);
    client.set_socket_options([](socket_t sock)
    {
        int bufSize = 1024 * 1024; // 1 MB TCP receive buffer for high-latency BDP links
        setsockopt(sock, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&bufSize), sizeof(bufSize));
    });
}

template <>
inline void ConfigureClient<httplib::SSLClient>(httplib::SSLClient& client, int timeoutSeconds, int readTimeoutSeconds)
{
    if (readTimeoutSeconds <= 0)
        readTimeoutSeconds = timeoutSeconds;
    ssl_utils::ConfigureSslClient(client);
    client.set_follow_location(true);
    client.set_keep_alive(true);
    client.set_tcp_nodelay(true);
    client.set_connection_timeout(timeoutSeconds, 0);
    client.set_read_timeout(readTimeoutSeconds, 0);
    client.set_write_timeout(timeoutSeconds, 0);
    client.set_socket_options([](socket_t sock)
    {
        int bufSize = 1024 * 1024;
        setsockopt(sock, SOL_SOCKET, SO_RCVBUF, reinterpret_cast<const char*>(&bufSize), sizeof(bufSize));
    });
}

long long CalculateBackoffWithJitter(int baseDelayMs, int attempt)
{
    if (baseDelayMs <= 0)
        return 0;

    const long long expBackoff = static_cast<long long>(baseDelayMs) * (1LL << (std::min)(attempt, 5));
    thread_local std::mt19937_64 rng(std::random_device{}());
    std::uniform_int_distribution<long long> dist(expBackoff / 2, expBackoff);
    return dist(rng);
}

/// "Could not establish connection" says nothing about why: tell a name that does
/// not resolve (DNS / blocked domain) apart from a host that refuses or drops us.
std::string DescribeConnectFailure(const std::string& host)
{
    addrinfo hints{};
    hints.ai_family = AF_UNSPEC;
    hints.ai_socktype = SOCK_STREAM;
    addrinfo* result = nullptr;
    const int rc = getaddrinfo(host.c_str(), nullptr, &hints, &result);
    if (result)
        freeaddrinfo(result);
    if (rc != 0)
        return " (DNS lookup failed, error " + std::to_string(rc) + ")";
    return " (name resolved; connection refused, blocked or dropped)";
}

/// Logs and classifies a failed metadata request (manifest, maintenance flag...).
template <typename Client>
net_diag::Failure RecordFetchFailure(Client& client, const httplib::Result& response,
                                     const std::string& host, const std::string& path)
{
    if (response)
    {
        const int status = response->status;
        net_diag::Record(net_diag::Failure::Http, host, path, "HTTP " + std::to_string(status), status);
        return net_diag::Failure::Http;
    }

    const httplib::Error error = response.error();
    std::string detail = httplib::to_string(error);
    net_diag::Failure kind = net_diag::Failure::Network;
    if constexpr (std::is_same_v<Client, httplib::SSLClient>)
    {
        if (error == httplib::Error::SSLServerVerification ||
            error == httplib::Error::SSLServerHostnameVerification ||
            error == httplib::Error::SSLLoadingCerts)
        {
            kind = net_diag::Failure::Certificate;
            const long verifyResult = client.get_openssl_verify_result();
            if (verifyResult != X509_V_OK)
                detail += std::string(": ") + X509_verify_cert_error_string(verifyResult);
            const std::string& windows = ssl_utils::LastWindowsVerifyError();
            if (!windows.empty())
                detail += "; Windows: " + windows;
        }
    }
    if (error == httplib::Error::Connection)
        detail += DescribeConnectFailure(host);
    net_diag::Record(kind, host, path, detail);
    return kind;
}

template <typename Client>
bool FetchImpl(Client& client, const std::string& path, std::string& outBody, int timeoutSeconds,
               const std::string& host = {}, net_diag::Failure* failure = nullptr, int* httpStatus = nullptr)
{
    ConfigureClient(client, timeoutSeconds);

    const auto response = client.Get(path.c_str());
    if (!response || response->status != 200)
    {
        if (!host.empty())
        {
            const auto kind = RecordFetchFailure(client, response, host, path);
            if (failure) *failure = kind;
            if (httpStatus) *httpStatus = response ? response->status : 0;
        }
        outBody.clear();
        return false;
    }

    outBody = response->body;
    return true;
}

template <typename Client>
DownloadManager::FetchStatus FetchIfChangedImpl(Client& client, const std::string& path,
                                               DownloadManager::Validators& validators,
                                               std::string& outBody, int timeoutSeconds,
                                               const std::string& host = {},
                                               net_diag::Failure* failure = nullptr, int* httpStatus = nullptr)
{
    ConfigureClient(client, timeoutSeconds);
    auto fail = [&](const httplib::Result& result)
    {
        if (!host.empty())
        {
            const auto kind = RecordFetchFailure(client, result, host, path);
            if (failure) *failure = kind;
            if (httpStatus) *httpStatus = result ? result->status : 0;
        }
        return DownloadManager::FetchStatus::Failed;
    };

    httplib::Headers headers;
    const bool conditional = !validators.Empty();
    if (!validators.etag.empty())
        headers.emplace("If-None-Match", validators.etag);
    if (!validators.lastModified.empty())
        headers.emplace("If-Modified-Since", validators.lastModified);
    // httplib treats every 3xx as a redirect, 304 included, and fails it for lack
    // of a Location: handle redirects ourselves on conditional requests.
    if (conditional)
        client.set_follow_location(false);

    const auto response = client.Get(path.c_str(), headers);
    outBody.clear();
    if (!response)
        return fail(response);
    if (response->status == 304 && conditional)
        return DownloadManager::FetchStatus::NotModified;
    if (conditional && response->status > 300 && response->status < 400)
    {
        // A real redirect: fetch it plainly (redirects followed), fresh validators.
        DownloadManager::Validators fresh;
        const auto status = FetchIfChangedImpl(client, path, fresh, outBody, timeoutSeconds, host, failure, httpStatus);
        if (status == DownloadManager::FetchStatus::Fetched)
            validators = fresh;
        return status;
    }
    if (response->status != 200)
        return fail(response);

    outBody = response->body;
    validators.etag = response->get_header_value("ETag");
    validators.lastModified = response->get_header_value("Last-Modified");
    return DownloadManager::FetchStatus::Fetched;
}

template <typename Client>
std::string GetImpl(Client& client, const std::string& path, int timeoutSeconds)
{
    std::string body;
    FetchImpl(client, path, body, timeoutSeconds);
    return body;
}

bool ParseContentRange(const std::string& value, long long& total)
{
    const auto slash = value.find('/');
    if (slash == std::string::npos)
        return false;

    try
    {
        total = std::stoll(value.substr(slash + 1));
    }
    catch (...)
    {
        return false;
    }

    return total >= 0;
}

bool ParseDetailedContentRange(const std::string& value,
                               long long& rangeStart,
                               long long& rangeEnd,
                               long long& total)
{
    const auto bytesPos = value.find("bytes ");
    const auto hyphenPos = value.find('-');
    const auto slashPos = value.find('/');

    if (bytesPos == std::string::npos || hyphenPos == std::string::npos || slashPos == std::string::npos)
        return false;

    try
    {
        rangeStart = std::stoll(value.substr(bytesPos + 6, hyphenPos - (bytesPos + 6)));
        rangeEnd = std::stoll(value.substr(hyphenPos + 1, slashPos - (hyphenPos + 1)));
        const std::string totalStr = value.substr(slashPos + 1);
        total = (totalStr == "*") ? -1 : std::stoll(totalStr);
    }
    catch (...)
    {
        return false;
    }

    return rangeStart >= 0 && rangeEnd >= rangeStart;
}

template <typename Client>
RemoteInfo ProbeRemote(Client& client,
                       const std::string& remotePath,
                       int timeoutSeconds)
{
    RemoteInfo info;
    ConfigureClient(client, timeoutSeconds);

    const std::string& url = remotePath;
    const auto head = client.Head(url.c_str());
    if (head)
    {
        info.status = head->status;
        if (head->status == 200 || head->status == 206)
        {
            info.exists = true;
            if (head->has_header("Content-Length"))
            {
                try
                {
                    info.size = std::stoll(head->get_header_value("Content-Length"));
                }
                catch (...)
                {
                    info.size = -1;
                }
            }

            if (head->has_header("Accept-Ranges"))
            {
                std::string value = head->get_header_value("Accept-Ranges");
                std::transform(value.begin(), value.end(), value.begin(),
                    [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
                info.rangeSupported = value.find("bytes") != std::string::npos;
            }
        }
    }

    // A number of CDNs omit Accept-Ranges on HEAD or do not support HEAD.
    // Probe one byte while discarding body to check Range and get content length.
    if (!info.exists || !info.rangeSupported)
    {
        httplib::Headers headers;
        headers.emplace("Range", "bytes=0-0");

        const auto response = client.Get(url.c_str(), headers,
            [](const char*, size_t)
            {
                return true;
            });

        if (response)
        {
            info.status = response->status;
            if (response->status == 206)
            {
                info.exists = true;
                if (response->has_header("Content-Range"))
                    info.rangeSupported = ParseContentRange(response->get_header_value("Content-Range"), info.size);
            }
            else if (response->status == 200)
            {
                info.exists = true;
                if (response->has_header("Content-Length"))
                {
                    try { info.size = std::stoll(response->get_header_value("Content-Length")); } catch (...) { info.size = -1; }
                }
            }
        }
    }

    return info;
}

std::filesystem::path MakePartPath(const std::filesystem::path& destination)
{
    auto staged = MakeDownloadsStagingPath(destination);
    staged += ".part";
    return staged;
}

std::filesystem::path MakeMetadataPath(const std::filesystem::path& destination)
{
    auto staged = MakeDownloadsStagingPath(destination);
    staged += ".part.meta";
    return staged;
}

bool PreparePartFile(const std::filesystem::path& path, long long size)
{
    std::error_code error;
    const auto parent = path.parent_path();
    if (!parent.empty())
        std::filesystem::create_directories(parent, error);

    const std::wstring widePath = path.wstring();
    HANDLE hFile = CreateFileW(
        widePath.c_str(),
        GENERIC_READ | GENERIC_WRITE,
        FILE_SHARE_READ | FILE_SHARE_WRITE,
        nullptr,
        CREATE_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);

    if (hFile == INVALID_HANDLE_VALUE)
        return false;

    if (size > 0)
    {
        LARGE_INTEGER liSize{};
        liSize.QuadPart = size;
        if (!SetFilePointerEx(hFile, liSize, nullptr, FILE_BEGIN) || !SetEndOfFile(hFile))
        {
            CloseHandle(hFile);
            return false;
        }
    }

    CloseHandle(hFile);
    return true;
}

bool LoadMetadata(const std::filesystem::path& metadataPath,
                  long long remoteSize,
                  long long segmentSize,
                  const std::string& expectedHash,
                  std::vector<SegmentState>& segments)
{
    std::ifstream input(metadataPath);
    if (!input)
        return false;

    long long storedSize = 0;
    long long storedSegmentSize = 0;
    std::string storedHash;
    size_t count = 0;
    if (!(input >> storedSize >> storedSegmentSize >> storedHash >> count))
        return false;

    if (storedSize != remoteSize || storedSegmentSize != segmentSize || count == 0)
        return false;

    if (!expectedHash.empty() && storedHash != expectedHash && storedHash != "*")
        return false;

    segments.clear();
    segments.reserve(count);
    for (size_t i = 0; i < count; ++i)
    {
        int complete = 0;
        if (!(input >> complete))
            return false;

        SegmentState state;
        state.start = static_cast<long long>(i) * segmentSize;
        state.end = (std::min)(remoteSize - 1, state.start + segmentSize - 1);
        state.complete = complete != 0;
        segments.push_back(state);
    }

    return true;
}

bool SaveMetadata(const std::filesystem::path& metadataPath,
                  long long remoteSize,
                  long long segmentSize,
                  const std::string& expectedHash,
                  const std::vector<SegmentState>& segments)
{
    std::error_code error;
    if (metadataPath.has_parent_path())
    {
        std::filesystem::create_directories(metadataPath.parent_path(), error);
        error.clear();
    }

    const std::filesystem::path temporaryPath = metadataPath.string() + ".tmp";
    std::ofstream output(temporaryPath, std::ios::trunc);
    if (!output)
        return false;

    const std::string hashToStore = expectedHash.empty() ? "*" : expectedHash;
    output << remoteSize << ' ' << segmentSize << ' ' << hashToStore << ' ' << segments.size() << '\n';
    for (const auto& segment : segments)
        output << (segment.complete ? 1 : 0) << '\n';

    output.flush();
    output.close();
    if (!output)
        return false;

    if (!MoveFileExW(temporaryPath.wstring().c_str(), metadataPath.wstring().c_str(),
                     MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH))
    {
        std::error_code ec;
        std::filesystem::remove(metadataPath, ec);
        std::filesystem::rename(temporaryPath, metadataPath, ec);
        if (ec)
            return false;
    }
    return true;
}

template <typename Client>
bool DownloadRange(Client& client,
                   const std::string& remotePath,
                   const std::filesystem::path& partPath,
                   long long start,
                   long long end,
                   std::atomic<long long>& segmentProgress,
                   const DownloadManager::ProgressCallback& progress,
                   const DownloadManager::SpeedCallback& speedCallback,
                   const std::chrono::steady_clock::time_point& overallStart,
                   int timeoutSeconds,
                   int readTimeoutSeconds,
                   const DownloadManager::CancelCallback& cancelCheck = {},
                   std::atomic<bool>* rangeIgnored = nullptr)
{
    if (start > end)
        return true;

    if (cancelCheck && cancelCheck())
        return false;

    ConfigureClient(client, timeoutSeconds, readTimeoutSeconds);

    httplib::Headers headers;
    headers.emplace("Range", "bytes=" + std::to_string(start) + "-" + std::to_string(end));

    FILE* fp = _wfsopen(partPath.wstring().c_str(), L"r+b", _SH_DENYNO);
    if (!fp)
        return false;

    if (_fseeki64(fp, start, SEEK_SET) != 0)
    {
        fclose(fp);
        return false;
    }

    long long received = 0;
    const long long expected = end - start + 1;
    auto lastCallbackTime = std::chrono::steady_clock::now();

    const auto response = client.Get(remotePath.c_str(), headers,
        [&](const httplib::Response& res)
        {
            // A 200 to a Range request is the whole file: the server (or a CDN
            // that compresses the type, like Cloudflare with text/plain) does not
            // serve ranges for it. Retrying cannot change that, so say so and stop
            // before the body is transferred.
            if (res.status == 200 && rangeIgnored)
                rangeIgnored->store(true, std::memory_order_relaxed);
            return res.status == 206;
        },
        [&](const char* data, size_t length)
        {
            if (cancelCheck && cancelCheck())
                return false;

            if (received + static_cast<long long>(length) > expected)
                return false;

            const size_t written = fwrite(data, 1, length, fp);
            if (written != length)
                return false;

            received += static_cast<long long>(length);
            segmentProgress.store(received, std::memory_order_relaxed);

            const auto now = std::chrono::steady_clock::now();
            if (now - lastCallbackTime >= std::chrono::milliseconds(16) || received == expected)
            {
                lastCallbackTime = now;
                if (progress)
                    progress(received, expected);

                const double elapsed = std::chrono::duration<double>(now - overallStart).count();
                if (speedCallback)
                    speedCallback(elapsed > 0.0 ? received / elapsed : 0.0);
            }

            return true;
        });

    fflush(fp);
    const bool writeOk = (ferror(fp) == 0);
    fclose(fp);

    bool rangeHeaderValid = false;
    if (response && response->status == 206)
    {
        if (response->has_header("Content-Range"))
        {
            long long rStart = 0, rEnd = 0, rTotal = 0;
            if (ParseDetailedContentRange(response->get_header_value("Content-Range"), rStart, rEnd, rTotal))
            {
                rangeHeaderValid = (rStart == start);
            }
        }
        else
        {
            rangeHeaderValid = (received == expected);
        }
    }

    return writeOk && response && response->status == 206 && rangeHeaderValid && (received == expected) && (!cancelCheck || !cancelCheck());
}

template <typename Client>
bool DownloadSingleWithResume(Client& client,
                              const std::string& remotePath,
                              const std::filesystem::path& partPath,
                              long long totalSize,
                              const DownloadManager::ProgressCallback& progress,
                              const DownloadManager::SpeedCallback& speedCallback,
                              const DownloadManager::Options& options,
                              const DownloadManager::CancelCallback& cancelCheck = {})
{
    if (cancelCheck && cancelCheck())
        return false;

    std::error_code error;
    if (partPath.has_parent_path())
    {
        std::filesystem::create_directories(partPath.parent_path(), error);
        error.clear();
    }

    long long offset = 0;
    if (std::filesystem::exists(partPath, error))
        offset = static_cast<long long>(std::filesystem::file_size(partPath, error));

    if (error || (totalSize > 0 && offset >= totalSize))
    {
        std::filesystem::remove(partPath, error);
        offset = 0;
    }

    const auto overallStart = std::chrono::steady_clock::now();
    std::atomic<long long> downloadedTotal{ offset };
    auto lastCallbackTime = std::chrono::steady_clock::now();
    int progressResets = 0;
    constexpr int kMaxProgressResets = 100;

    for (int attempt = 0; attempt <= options.maxRetries; ++attempt)
    {
        if (cancelCheck && cancelCheck())
            return false;

        ConfigureClient(client, options.connectionTimeoutSeconds, options.readTimeoutSeconds);

        httplib::Headers headers;
        if (offset > 0)
            headers.emplace("Range", "bytes=" + std::to_string(offset) + "-");

        std::ofstream output;
        long long received = 0;
        bool writeFailed = false;

        const auto response = client.Get(remotePath.c_str(), headers,
            [&](const httplib::Response& res)
            {
                if (cancelCheck && cancelCheck())
                    return false;

                std::error_code dirErr;
                const auto parentDir = partPath.parent_path();
                if (!parentDir.empty())
                    std::filesystem::create_directories(parentDir, dirErr);

                if (res.status == 200)
                {
                    offset = 0;
                    downloadedTotal.store(0, std::memory_order_relaxed);
                    output.open(partPath, std::ios::binary | std::ios::trunc);
                }
                else if (res.status == 206)
                {
                    output.open(partPath, std::ios::binary | (offset > 0 ? (std::ios::in | std::ios::out) : std::ios::trunc));
                    if (output.is_open() && offset > 0)
                        output.seekp(offset);
                }
                else if (res.status == 416)
                {
                    offset = 0;
                    downloadedTotal.store(0, std::memory_order_relaxed);
                    std::error_code rmErr;
                    std::filesystem::remove(partPath, rmErr);
                    return false;
                }
                else
                {
                    return false;
                }
                return output.good();
            },
            [&](const char* data, size_t length)
            {
                if (cancelCheck && cancelCheck())
                    return false;

                if (!output.is_open())
                    return false;

                output.write(data, static_cast<std::streamsize>(length));
                if (!output)
                {
                    writeFailed = true;
                    return false;
                }

                received += static_cast<long long>(length);
                downloadedTotal.store(offset + received, std::memory_order_relaxed);

                const auto now = std::chrono::steady_clock::now();
                if (now - lastCallbackTime >= std::chrono::milliseconds(16) ||
                    (totalSize > 0 && (offset + received) == totalSize))
                {
                    lastCallbackTime = now;
                    if (progress)
                        progress(downloadedTotal.load(std::memory_order_relaxed), totalSize);

                    const double elapsed = std::chrono::duration<double>(now - overallStart).count();
                    if (speedCallback)
                    {
                        const long long current = downloadedTotal.load(std::memory_order_relaxed);
                        speedCallback(elapsed > 0.0 ? current / elapsed : 0.0);
                    }
                }

                return true;
            });

        if (output.is_open())
        {
            output.flush();
            output.close();
        }

        if (cancelCheck && cancelCheck())
            return false;

        if (writeFailed)
            return false;

        if (response && response->status == 206 && offset > 0)
        {
            // Strict check of Content-Range
            bool validRange = true;
            const auto it = response->headers.find("Content-Range");
            if (it != response->headers.end())
            {
                long long rStart = 0, rEnd = 0, rTotal = 0;
                if (ParseDetailedContentRange(it->second, rStart, rEnd, rTotal))
                {
                    if (rStart != offset)
                        validRange = false;
                }
            }

            if (!validRange)
            {
                std::filesystem::remove(partPath, error);
                offset = 0;
                downloadedTotal.store(0, std::memory_order_relaxed);
            }
            else
            {
                offset += received;
                if (totalSize <= 0 || offset == totalSize)
                    return true;
            }
        }
        else if (response && (response->status == 200 || (response->status == 206 && offset == 0)))
        {
            offset += received;
            if (totalSize <= 0 || offset == totalSize)
                return true;
        }
        else if (response && response->status == 416)
        {
            std::filesystem::remove(partPath, error);
            offset = 0;
            downloadedTotal.store(0, std::memory_order_relaxed);
        }

        // The server answered that there is no such file: asking again at once changes nothing.
        if (response && response->status == 404)
            return false;

        // A dropped connection that still delivered bytes is progress on a bad
        // link, not a hard failure: resume from the new offset without spending
        // a retry (bounded so a misbehaving server cannot loop forever).
        if (received > 0 && progressResets < kMaxProgressResets)
        {
            ++progressResets;
            attempt = -1;
            error.clear();
            if (std::filesystem::exists(partPath, error))
                offset = static_cast<long long>(std::filesystem::file_size(partPath, error));
            continue;
        }

        if (attempt < options.maxRetries && options.retryDelayMilliseconds > 0)
        {
            const long long backoffMs = CalculateBackoffWithJitter(options.retryDelayMilliseconds, attempt);
            std::this_thread::sleep_for(std::chrono::milliseconds(backoffMs));
        }

        error.clear();
        if (std::filesystem::exists(partPath, error))
            offset = static_cast<long long>(std::filesystem::file_size(partPath, error));
    }

    return false;
}

void ParseHostAndPath(const std::string& rawHost, bool useSsl, std::string& outHost, int& outPort, std::string& outBasePath)
{
    std::string s = rawHost;
    if (s.rfind("https://", 0) == 0)
        s = s.substr(8);
    else if (s.rfind("http://", 0) == 0)
        s = s.substr(7);

    const auto slashPos = s.find('/');
    std::string hostPart;
    if (slashPos != std::string::npos)
    {
        hostPart = s.substr(0, slashPos);
        outBasePath = s.substr(slashPos);
    }
    else
    {
        hostPart = s;
        outBasePath.clear();
    }

    if (!outBasePath.empty() && outBasePath.front() != '/')
        outBasePath = '/' + outBasePath;

    while (outBasePath.size() > 1 && outBasePath.back() == '/')
        outBasePath.pop_back();

    outPort = useSsl ? 443 : 80;
    const auto colonPos = hostPart.rfind(':');
    if (colonPos != std::string::npos)
    {
        outHost = hostPart.substr(0, colonPos);
        try { outPort = std::stoi(hostPart.substr(colonPos + 1)); }
        catch (...) {}
    }
    else
    {
        outHost = hostPart;
    }
}

bool DownloadMulti(const std::string& host,
                   int port,
                   bool useSsl,
                   const std::string& remotePath,
                   const std::filesystem::path& partPath,
                   const std::filesystem::path& metadataPath,
                   long long totalSize,
                   const DownloadManager::ProgressCallback& progress,
                   const DownloadManager::SpeedCallback& speedCallback,
                   const DownloadManager::ErrorCallback& errorCallback,
                   const std::string& expectedHash,
                   const DownloadManager::Options& options,
                   const DownloadManager::CancelCallback& cancelCheck = {},
                   bool* outRangeUnsupported = nullptr)
{
    if (totalSize <= 0 || options.maxConnections < 2)
        return false;

    if (cancelCheck && cancelCheck())
        return false;

    const long long segmentSize = (std::max)(1LL, options.segmentSizeBytes);
    const size_t segmentCount = static_cast<size_t>((totalSize + segmentSize - 1) / segmentSize);

    std::vector<SegmentState> segments;
    if (!LoadMetadata(metadataPath, totalSize, segmentSize, expectedHash, segments))
    {
        segments.reserve(segmentCount);
        for (size_t i = 0; i < segmentCount; ++i)
        {
            SegmentState state;
            state.start = static_cast<long long>(i) * segmentSize;
            state.end = (std::min)(totalSize - 1, state.start + segmentSize - 1);
            segments.push_back(state);
        }

        std::error_code error;
        std::filesystem::remove(partPath, error);
        if (!PreparePartFile(partPath, totalSize))
            return false;
        if (!SaveMetadata(metadataPath, totalSize, segmentSize, expectedHash, segments))
            return false;
    }
    else
    {
        std::error_code error;
        if (!std::filesystem::exists(partPath, error) ||
            static_cast<long long>(std::filesystem::file_size(partPath, error)) != totalSize)
        {
            std::filesystem::remove(partPath, error);
            if (!PreparePartFile(partPath, totalSize))
                return false;
            for (auto& segment : segments)
                segment.complete = false;
            if (!SaveMetadata(metadataPath, totalSize, segmentSize, expectedHash, segments))
                return false;
        }
    }

    std::vector<std::atomic<long long>> segmentProgresses(segments.size());
    for (size_t i = 0; i < segments.size(); ++i)
    {
        const long long bytes = segments[i].end - segments[i].start + 1;
        segmentProgresses[i].store(segments[i].complete ? bytes : 0, std::memory_order_relaxed);
    }

    std::mutex stateMutex;
    std::mutex callbackMutex;
    const auto overallStart = std::chrono::steady_clock::now();
    std::atomic<size_t> nextSegment{ 0 };
    std::atomic<bool> failed{ false };
    std::atomic<bool> rangeIgnored{ false };

    const auto aggregateProgress = [&]() -> long long
    {
        long long total = 0;
        for (auto& segmentProgress : segmentProgresses)
            total += segmentProgress.load(std::memory_order_relaxed);
        return (std::min)(total, totalSize);
    };

    const int connectionCount = (std::max)(1, (std::min)(options.maxConnections,
                                                         static_cast<int>(segments.size())));
    std::vector<std::thread> workers;
    workers.reserve(connectionCount);

    auto runSegmentOnClient = [&](size_t index, auto& clientCaller) -> bool
    {
        auto& segment = segments[index];
        if (segment.complete)
            return true;

        for (int attempt = 0; attempt <= options.maxRetries; ++attempt)
        {
            if (cancelCheck && cancelCheck())
                return false;

            segmentProgresses[index].store(0, std::memory_order_relaxed);

            auto progressProxy = [&](long long, long long)
            {
                std::lock_guard<std::mutex> lock(callbackMutex);
                if (progress)
                    progress(aggregateProgress(), totalSize);
            };
            auto speedProxy = [&](double)
            {
                std::lock_guard<std::mutex> lock(callbackMutex);
                if (speedCallback)
                {
                    const double elapsed = std::chrono::duration<double>(
                        std::chrono::steady_clock::now() - overallStart).count();
                    const long long current = aggregateProgress();
                    speedCallback(elapsed > 0.0 ? current / elapsed : 0.0);
                }
            };

            const bool success = clientCaller(segment.start, segment.end,
                                              segmentProgresses[index],
                                              progressProxy, speedProxy);

            if (success)
            {
                std::lock_guard<std::mutex> lock(stateMutex);
                segment.complete = true;
                segmentProgresses[index].store(
                    segment.end - segment.start + 1, std::memory_order_relaxed);

                if (!SaveMetadata(metadataPath, totalSize, segmentSize, expectedHash, segments))
                    return false;
                return true;
            }

            if (cancelCheck && cancelCheck())
                return false;

            segmentProgresses[index].store(0, std::memory_order_relaxed);

            // No point retrying ranges the server will not serve: give up on
            // segments at once and let the caller use one plain stream.
            if (rangeIgnored.load(std::memory_order_relaxed) || failed.load(std::memory_order_relaxed))
                return false;

            if (attempt < options.maxRetries && options.retryDelayMilliseconds > 0)
            {
                const long long backoffMs = CalculateBackoffWithJitter(options.retryDelayMilliseconds, attempt);
                std::this_thread::sleep_for(std::chrono::milliseconds(backoffMs));
            }
        }

        if (errorCallback)
        {
            std::lock_guard<std::mutex> lock(callbackMutex);
            errorCallback("Segment " + std::to_string(index) + " failed after retries: " + remotePath);
        }

        return false;
    };

    for (int i = 0; i < connectionCount; ++i)
    {
        workers.emplace_back([&]()
        {
            std::unique_ptr<httplib::SSLClient> sslClient;
            std::unique_ptr<httplib::Client> plainClient;

            if (useSsl)
            {
                sslClient = std::make_unique<httplib::SSLClient>(host, port);
                ConfigureClient(*sslClient, options.connectionTimeoutSeconds, options.readTimeoutSeconds);
            }
            else
            {
                plainClient = std::make_unique<httplib::Client>(host, port);
                ConfigureClient(*plainClient, options.connectionTimeoutSeconds, options.readTimeoutSeconds);
            }

            auto caller = [&](long long start, long long end,
                              std::atomic<long long>& segProg,
                              const DownloadManager::ProgressCallback& progCb,
                              const DownloadManager::SpeedCallback& spdCb) -> bool
            {
                if (useSsl)
                {
                    return DownloadRange(*sslClient, remotePath, partPath,
                                         start, end, segProg, progCb, spdCb,
                                         overallStart, options.connectionTimeoutSeconds,
                                         options.readTimeoutSeconds, cancelCheck, &rangeIgnored);
                }
                else
                {
                    return DownloadRange(*plainClient, remotePath, partPath,
                                         start, end, segProg, progCb, spdCb,
                                         overallStart, options.connectionTimeoutSeconds,
                                         options.readTimeoutSeconds, cancelCheck, &rangeIgnored);
                }
            };

            while (!failed.load(std::memory_order_relaxed))
            {
                if (cancelCheck && cancelCheck())
                {
                    failed.store(true, std::memory_order_relaxed);
                    break;
                }

                const size_t index = nextSegment.fetch_add(1, std::memory_order_relaxed);
                if (index >= segments.size())
                    break;

                if (!runSegmentOnClient(index, caller))
                {
                    failed.store(true, std::memory_order_relaxed);
                    break;
                }
            }
        });
    }

    for (auto& worker : workers)
        worker.join();

    if (outRangeUnsupported)
        *outRangeUnsupported = rangeIgnored.load(std::memory_order_relaxed);

    if (failed.load(std::memory_order_relaxed) || (cancelCheck && cancelCheck()))
        return false;

    for (const auto& segment : segments)
    {
        if (!segment.complete)
            return false;
    }

    return true;
}
}

DownloadManager::DownloadManager(std::string host, bool useSsl, Options options)
    : host_(std::move(host)), useSsl_(useSsl), options_(options)
{
    ParseHostAndPath(host_, useSsl_, cleanHost_, port_, basePath_);

    if (options_.maxRetries < 0)
        options_.maxRetries = 0;
    if (options_.connectionTimeoutSeconds <= 0)
        options_.connectionTimeoutSeconds = 10;
    if (options_.retryDelayMilliseconds < 0)
        options_.retryDelayMilliseconds = 0;
    if (options_.maxConnections <= 0)
        options_.maxConnections = 1;
    if (options_.segmentSizeBytes <= 0)
        options_.segmentSizeBytes = 4LL * 1024 * 1024;
}

static std::string EncodeUriPath(const std::string& path)
{
    std::string encoded;
    encoded.reserve(path.size() * 3 / 2);

    for (unsigned char c : path)
    {
        // Preserve unreserved characters and URI path structure delimiters
        if ((c >= 'a' && c <= 'z') ||
            (c >= 'A' && c <= 'Z') ||
            (c >= '0' && c <= '9') ||
            c == '/' || c == '-' || c == '_' || c == '.' || c == '~' || c == '!')
        {
            encoded += static_cast<char>(c);
        }
        else
        {
            char buf[4];
            std::snprintf(buf, sizeof(buf), "%%%02X", c);
            encoded += buf;
        }
    }
    return encoded;
}

std::string DownloadManager::CacheBustingQuery(const std::string& expectedHash)
{
    // Files are replaced in place at the same URL when the game is patched, and the
    // CDN (Cloudflare) may keep the old bytes at the edge. The expected hash in the
    // query makes every published version its own cache key; origins ignore it.
    constexpr size_t kChars = 16;
    if (expectedHash.size() < kChars)
        return {};
    std::string query = "?h=";
    for (size_t i = 0; i < kChars; ++i)
    {
        const char c = static_cast<char>(std::tolower(static_cast<unsigned char>(expectedHash[i])));
        if (!std::isxdigit(static_cast<unsigned char>(c)))
            return {};
        query += c;
    }
    return query;
}

std::string DownloadManager::CombinePath(const std::string& path) const
{
    std::string combined;
    if (basePath_.empty())
    {
        if (path.empty() || path.front() != '/')
            combined = "/" + path;
        else
            combined = path;
    }
    else
    {
        combined = basePath_;
        if (combined.back() == '/' && !path.empty() && path.front() == '/')
        {
            combined.pop_back();
        }
        else if (combined.back() != '/' && (path.empty() || path.front() != '/'))
        {
            combined += '/';
        }
        combined += path;
    }

    return EncodeUriPath(combined);
}

namespace
{
/// Metadata requests (manifest, maintenance flag, launcher hash) are small but gate
/// everything else: try a few times on transient failures before giving up on a host.
constexpr int kMetadataAttempts = 3;

int MetadataTimeoutSeconds(const DownloadManager::Options& options)
{
    // Long enough for a TLS handshake on a slow, lossy or far-away connection.
    const int configured = options.connectionTimeoutSeconds;
    return configured <= 0 ? 8 : (std::min)(configured, 8);
}

template <typename Attempt>
auto WithMetadataRetries(int retryDelayMs, Attempt attempt)
{
    for (int i = 1;; ++i)
    {
        net_diag::Failure failure = net_diag::Failure::None;
        int httpStatus = 0;
        auto result = attempt(failure, httpStatus);
        if (failure == net_diag::Failure::None || i >= kMetadataAttempts ||
            !net_diag::IsTransient(failure, httpStatus))
            return result;
        const int delay = (std::max)(250, retryDelayMs / 2) * i;
        std::this_thread::sleep_for(std::chrono::milliseconds(delay));
    }
}
}

bool DownloadManager::Fetch(const std::string& path, std::string& outBody) const
{
    const std::string fullPath = CombinePath(path);
    const int timeout = MetadataTimeoutSeconds(options_);

    return WithMetadataRetries(options_.retryDelayMilliseconds, [&](net_diag::Failure& failure, int& httpStatus)
    {
        if (useSsl_)
        {
            httplib::SSLClient client(cleanHost_, port_);
            return FetchImpl(client, fullPath, outBody, timeout, cleanHost_, &failure, &httpStatus);
        }
        httplib::Client client(cleanHost_, port_);
        return FetchImpl(client, fullPath, outBody, timeout, cleanHost_, &failure, &httpStatus);
    });
}

DownloadManager::FetchStatus DownloadManager::FetchIfChanged(const std::string& path, Validators& validators,
                                                             std::string& outBody) const
{
    const std::string fullPath = CombinePath(path);
    const int timeout = MetadataTimeoutSeconds(options_);

    return WithMetadataRetries(options_.retryDelayMilliseconds, [&](net_diag::Failure& failure, int& httpStatus)
    {
        if (useSsl_)
        {
            httplib::SSLClient client(cleanHost_, port_);
            return FetchIfChangedImpl(client, fullPath, validators, outBody, timeout, cleanHost_, &failure, &httpStatus);
        }
        httplib::Client client(cleanHost_, port_);
        return FetchIfChangedImpl(client, fullPath, validators, outBody, timeout, cleanHost_, &failure, &httpStatus);
    });
}

std::string DownloadManager::Get(const std::string& path) const
{
    std::string body;
    Fetch(path, body);
    return body;
}

bool DownloadManager::Download(const std::string& remotePath,
                               const std::string& localPath,
                               ProgressCallback progress,
                               SpeedCallback speed,
                               ErrorCallback errorCallback,
                               const std::string& expectedHash,
                               long long knownSize,
                               CancelCallback cancelCheck,
                               const std::string& unpackedHash) const
{
    if (cancelCheck && cancelCheck())
        return false;

    const auto overallStartTime = std::chrono::steady_clock::now();
    const std::filesystem::path destination(localPath);
    const auto partPath = MakePartPath(destination);
    const auto metadataPath = MakeMetadataPath(destination);
    const std::string fullRemotePath = CombinePath(remotePath) + CacheBustingQuery(expectedHash);

    RemoteInfo info;
    if (knownSize >= 0)
    {
        info.exists = true;
        info.size = knownSize;
        info.status = 200;
        info.rangeSupported = true;
    }
    else
    {
        if (useSsl_)
        {
            httplib::SSLClient client(cleanHost_, port_);
            info = ProbeRemote(client, fullRemotePath, options_.connectionTimeoutSeconds);
        }
        else
        {
            httplib::Client client(cleanHost_, port_);
            info = ProbeRemote(client, fullRemotePath, options_.connectionTimeoutSeconds);
        }
    }

    if (cancelCheck && cancelCheck())
        return false;

    // 1. Handle valid 0-byte (empty) files
    if (info.exists && info.size == 0)
    {
        std::error_code error;
        std::filesystem::remove(partPath, error);
        std::filesystem::remove(metadataPath, error);
        std::filesystem::remove(destination, error);

        std::ofstream emptyFile(destination, std::ios::binary | std::ios::trunc);
        emptyFile.close();

        const double elapsed = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - overallStartTime).count();
        download_telemetry::Record({ host_, remotePath, 0, elapsed, 1, false, true });

        if (progress)
            progress(0, 0);
        if (speed)
            speed(0.0);
        return true;
    }

    bool success = false;
    const bool isMulti = (info.exists && info.rangeSupported &&
                          info.size >= options_.multiConnectionThresholdBytes &&
                          options_.maxConnections > 1);

    bool rangeUnsupported = false;
    if (isMulti)
    {
        success = DownloadMulti(cleanHost_, port_, useSsl_, fullRemotePath, partPath, metadataPath,
                                info.size, progress, speed, errorCallback, expectedHash, options_,
                                cancelCheck, &rangeUnsupported);
        if (rangeUnsupported && errorCallback)
            errorCallback("Range requests not served for " + remotePath + "; downloading on one connection");
    }

    bool keepMultiProgress = false;
    if (isMulti && !success && !rangeUnsupported && (!cancelCheck || !cancelCheck()))
    {
        // If some segments already completed, the server does support Range and
        // the failure was the network. Keep .part/.meta so the next attempt
        // resumes instead of throwing the progress away with a single-stream fallback.
        std::vector<SegmentState> saved;
        if (LoadMetadata(metadataPath, info.size, (std::max)(1LL, options_.segmentSizeBytes), expectedHash, saved))
        {
            keepMultiProgress = std::any_of(saved.begin(), saved.end(),
                [](const SegmentState& s) { return s.complete; });
        }
    }

    if (!success && !keepMultiProgress && (!cancelCheck || !cancelCheck()))
    {
        // Standard single download with resume / fallback
        std::error_code error;
        if (!info.rangeSupported || isMulti)
        {
            // If multi failed (e.g. server rejects Range requests or returns 200),
            // clear the metadata and part file to ensure clean fallback
            std::filesystem::remove(metadataPath, error);
            error.clear();
            std::filesystem::remove(partPath, error);
            error.clear();
        }

        const long long targetSize = (info.size > 0) ? info.size : 0;
        if (useSsl_)
        {
            auto& client = PooledClient<httplib::SSLClient>(cleanHost_, port_);
            success = DownloadSingleWithResume(client, fullRemotePath, partPath,
                                               targetSize, progress, speed, options_,
                                               cancelCheck);
            if (!success)
                DropPooledClient<httplib::SSLClient>(cleanHost_, port_);
        }
        else
        {
            auto& client = PooledClient<httplib::Client>(cleanHost_, port_);
            success = DownloadSingleWithResume(client, fullRemotePath, partPath,
                                               targetSize, progress, speed, options_,
                                               cancelCheck);
            if (!success)
                DropPooledClient<httplib::Client>(cleanHost_, port_);
        }
    }

    if (cancelCheck && cancelCheck())
        return false;

    if (!success)
    {
        const double elapsed = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - overallStartTime).count();
        download_telemetry::Record({ host_, remotePath, 0, elapsed, isMulti ? options_.maxConnections : 1, isMulti, false });
        if (errorCallback)
            errorCallback("Download failed for: " + remotePath);
        return false;
    }

    std::error_code error;
    if (!std::filesystem::exists(partPath, error))
    {
        CleanTemporaryDownloadFiles(destination);
        const double elapsed = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - overallStartTime).count();
        download_telemetry::Record({ host_, remotePath, 0, elapsed, isMulti ? options_.maxConnections : 1, isMulti, false });
        if (errorCallback)
            errorCallback("Downloaded file missing part file for: " + remotePath);
        return false;
    }

    const auto downloadedBytes = static_cast<long long>(std::filesystem::file_size(partPath, error));
    if (info.size > 0 && downloadedBytes != info.size)
    {
        CleanTemporaryDownloadFiles(destination);
        const double elapsed = std::chrono::duration<double>(
            std::chrono::steady_clock::now() - overallStartTime).count();
        download_telemetry::Record({ host_, remotePath, 0, elapsed, isMulti ? options_.maxConnections : 1, isMulti, false });
        if (errorCallback)
            errorCallback("Downloaded file size mismatch for: " + remotePath);
        return false;
    }

    // Cryptographic hash validation before committing file
    if (!expectedHash.empty() && (expectedHash.size() == 32 || expectedHash.size() == 64))
    {
        const std::string computedHash = integrity::createHashFromFile(partPath.string(), expectedHash);
        if (_stricmp(computedHash.c_str(), expectedHash.c_str()) != 0)
        {
            CleanTemporaryDownloadFiles(destination);
            const double elapsed = std::chrono::duration<double>(
                std::chrono::steady_clock::now() - overallStartTime).count();
            download_telemetry::Record({ host_, remotePath, 0, elapsed, isMulti ? options_.maxConnections : 1, isMulti, false });
            if (errorCallback)
                errorCallback("Hash verification failed for: " + remotePath + " (expected " + expectedHash + ", got " + computedHash + ")");
            return false;
        }
    }

    if (!unpackedHash.empty())
    {
        // Same steps from here on, with the unpacked file in the place of the downloaded one.
        const std::filesystem::path unpacked = partPath.string() + ".tmp";
        const bool good = UnpackZstd(partPath, unpacked) &&
            _stricmp(integrity::createHashFromFile(unpacked.string(), unpackedHash).c_str(), unpackedHash.c_str()) == 0;
        if (good)
            std::filesystem::rename(unpacked, partPath, error);
        if (!good || error)
        {
            std::filesystem::remove(unpacked, error);
            CleanTemporaryDownloadFiles(destination);
            if (errorCallback)
                errorCallback("Compressed copy could not be opened: " + remotePath);
            return false;
        }
    }

    if (destination.has_parent_path())
    {
        std::filesystem::create_directories(destination.parent_path(), error);
        error.clear();
    }

    // Atomic replacement with retry for momentary antivirus/sharing locks
    bool replaced = false;
    for (int retry = 0; retry < 3; ++retry)
    {
        if (MoveFileExW(partPath.wstring().c_str(), destination.wstring().c_str(),
                        MOVEFILE_REPLACE_EXISTING | MOVEFILE_COPY_ALLOWED | MOVEFILE_WRITE_THROUGH))
        {
            replaced = true;
            break;
        }
        const DWORD err = GetLastError();
        if (err == ERROR_SHARING_VIOLATION || err == ERROR_ACCESS_DENIED)
        {
            std::this_thread::sleep_for(std::chrono::milliseconds(30 * (retry + 1)));
            continue;
        }
        break;
    }

    if (!replaced)
    {
        std::error_code moveError;
        SetFileAttributesW(destination.wstring().c_str(), FILE_ATTRIBUTE_NORMAL);
        const auto backupPath = destination.wstring() + L".orig.tmp";
        std::filesystem::remove(backupPath, moveError);
        moveError.clear();

        const bool hadExisting = std::filesystem::exists(destination, moveError);
        moveError.clear();
        if (hadExisting)
        {
            std::filesystem::rename(destination, backupPath, moveError);
        }

        if (!moveError)
        {
            moveError.clear();
            std::filesystem::rename(partPath, destination, moveError);
            if (moveError)
            {
                moveError.clear();
                std::filesystem::copy_file(
                    partPath,
                    destination,
                    std::filesystem::copy_options::overwrite_existing,
                    moveError);

                if (!moveError)
                {
                    std::filesystem::remove(partPath, moveError);
                    moveError.clear();
                }
            }
        }

        if (moveError)
        {
            // Rollback original file if replacement failed
            if (hadExisting)
            {
                std::error_code rollbackErr;
                std::filesystem::remove(destination, rollbackErr);
                rollbackErr.clear();
                std::filesystem::rename(backupPath, destination, rollbackErr);
            }
            CleanTemporaryDownloadFiles(destination);
            const double elapsed = std::chrono::duration<double>(
                std::chrono::steady_clock::now() - overallStartTime).count();
            download_telemetry::Record({ host_, remotePath, 0, elapsed, isMulti ? options_.maxConnections : 1, isMulti, false });
            if (errorCallback)
                errorCallback("Failed to move completed part file to final destination: " + destination.string());
            return false;
        }

        if (hadExisting)
        {
            std::filesystem::remove(backupPath, moveError);
        }
    }

    CleanTemporaryDownloadFiles(destination);

    const double elapsed = std::chrono::duration<double>(
        std::chrono::steady_clock::now() - overallStartTime).count();
    download_telemetry::Record({ host_, remotePath, downloadedBytes, elapsed, isMulti ? options_.maxConnections : 1, isMulti, true });

    if (progress)
        progress(downloadedBytes, downloadedBytes);
    if (speed)
        speed(0.0);

    return true;
}

void DownloadManager::CleanTemporaryFiles(const std::string& localPath)
{
    CleanTemporaryDownloadFiles(std::filesystem::path(localPath));
}


