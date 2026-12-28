#include "Net.h"
#include "Log.h"

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <Windows.h>
#include <winhttp.h>
#endif

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <cwchar>
#include <fstream>
#include <string>
#include <system_error>
#include <thread>
#include <vector>

namespace nl::net {

#ifdef _WIN32
namespace {

struct InternetHandle {
    HINTERNET handle = nullptr;
    InternetHandle() = default;
    explicit InternetHandle(HINTERNET h) : handle(h) {}
    ~InternetHandle() {
        if (handle) WinHttpCloseHandle(handle);
    }
    InternetHandle(const InternetHandle&) = delete;
    InternetHandle& operator=(const InternetHandle&) = delete;
    InternetHandle(InternetHandle&& other) noexcept : handle(other.handle) { other.handle = nullptr; }
    InternetHandle& operator=(InternetHandle&& other) noexcept {
        if (this != &other) {
            if (handle) WinHttpCloseHandle(handle);
            handle = other.handle;
            other.handle = nullptr;
        }
        return *this;
    }
    [[nodiscard]] explicit operator bool() const { return handle != nullptr; }
};

std::string LastErrorText(const char* prefix) {
    const DWORD code = GetLastError();
    return std::string(prefix) + " (error " + std::to_string(code) + ": " + ErrorText(code) + ")";
}

struct UrlParts {
    std::wstring host;
    std::wstring path;
    INTERNET_PORT port = 0;
    bool secure = false;
};

bool CrackUrl(const std::wstring& url, UrlParts& out, std::string& error) {
    URL_COMPONENTS components{};
    components.dwStructSize = sizeof(components);
    components.dwHostNameLength = static_cast<DWORD>(-1);
    components.dwUrlPathLength = static_cast<DWORD>(-1);
    components.dwExtraInfoLength = static_cast<DWORD>(-1);

    if (!WinHttpCrackUrl(url.c_str(), static_cast<DWORD>(url.size()), 0, &components)) {
        error = LastErrorText("could not parse the download URL");
        return false;
    }
    if (components.dwHostNameLength == 0 || components.dwHostNameLength == static_cast<DWORD>(-1)) {
        error = "the download URL has no host";
        return false;
    }

    out.host.assign(components.lpszHostName, components.dwHostNameLength);
    out.port = components.nPort;
    out.secure = components.nScheme == INTERNET_SCHEME_HTTPS;

    std::wstring path;
    if (components.dwUrlPathLength > 0 && components.dwUrlPathLength != static_cast<DWORD>(-1))
        path.assign(components.lpszUrlPath, components.dwUrlPathLength);
    if (components.dwExtraInfoLength > 0 && components.dwExtraInfoLength != static_cast<DWORD>(-1))
        path.append(components.lpszExtraInfo, components.dwExtraInfoLength);
    out.path = path.empty() ? L"/" : path;
    return true;
}

struct RequestOptions {
    const wchar_t* method = L"GET";
    std::wstring headers;      // raw header block, e.g. L"Range: bytes=0-1023"
    bool decompress = true;    // must stay false for byte ranges: ranges apply to
                               // the encoded body, a decoded body would corrupt them
    bool redirects = true;     // false while the redirect chain is resolved by hand
};

// Opens the request and returns the response handle. `session` and `connection`
// must outlive the returned handle; callers hold them in scope.
bool OpenRequest(const std::wstring& url, HINTERNET session, InternetHandle& connection,
                 InternetHandle& request, std::string& error,
                 const RequestOptions& options = RequestOptions{}) {
    UrlParts parts;
    if (!CrackUrl(url, parts, error)) return false;

    connection = InternetHandle(
        WinHttpConnect(session, parts.host.c_str(), parts.port, 0));
    if (!connection) {
        error = LastErrorText("could not connect to the download host");
        return false;
    }

    request = InternetHandle(WinHttpOpenRequest(connection.handle, options.method,
                                                parts.path.c_str(), nullptr, WINHTTP_NO_REFERER,
                                                WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                parts.secure ? WINHTTP_FLAG_SECURE : 0));
    if (!request) {
        error = LastErrorText("could not create the HTTP request");
        return false;
    }

    DWORD redirects = options.redirects ? WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS
                                        : WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    WinHttpSetOption(request.handle, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects));

    if (options.decompress) {
        DWORD decompress = WINHTTP_DECOMPRESSION_FLAG_ALL;
        WinHttpSetOption(request.handle, WINHTTP_OPTION_DECOMPRESSION, &decompress,
                         sizeof(decompress));
    }

    if (!options.headers.empty()) {
        WinHttpAddRequestHeaders(request.handle, options.headers.c_str(),
                                 static_cast<DWORD>(-1), WINHTTP_ADDREQ_FLAG_ADD);
    }

    if (!WinHttpSendRequest(request.handle, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        error = LastErrorText("could not send the HTTP request");
        return false;
    }
    if (!WinHttpReceiveResponse(request.handle, nullptr)) {
        error = LastErrorText("no HTTP response was received");
        return false;
    }
    return true;
}

bool QueryStatus(HINTERNET request, DWORD& status) {
    DWORD size = sizeof(status);
    return WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                               WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                               WINHTTP_NO_HEADER_INDEX) != FALSE;
}

bool CheckStatus(HINTERNET request, std::string& error) {
    DWORD status = 0;
    DWORD size = sizeof(status);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                             WINHTTP_HEADER_NAME_BY_INDEX, &status, &size,
                             WINHTTP_NO_HEADER_INDEX)) {
        error = LastErrorText("could not read the HTTP status code");
        return false;
    }
    if (status < 200 || status >= 300) {
        error = "the server answered with HTTP " + std::to_string(status) + " (404 usually means " \
                "this build is not published on the configured ref)";
        return false;
    }
    return true;
}

std::uint64_t QueryContentLength(HINTERNET request) {
    wchar_t buffer[64]{};
    DWORD size = sizeof(buffer);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_CONTENT_LENGTH,
                             WINHTTP_HEADER_NAME_BY_INDEX, buffer, &size,
                             WINHTTP_NO_HEADER_INDEX)) {
        return 0;
    }
    return _wcstoui64(buffer, nullptr, 10);
}

// "bytes 0-0/63763968" -> 63763968. Tells both the size and that the server
// honoured the range, so one 1-byte probe replaces a HEAD plus a range guess.
bool QueryContentRangeTotal(HINTERNET request, std::uint64_t& total) {
    wchar_t buffer[128]{};
    DWORD size = sizeof(buffer);
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_CUSTOM, const_cast<LPWSTR>(L"Content-Range"),
                             buffer, &size, WINHTTP_NO_HEADER_INDEX)) {
        return false;
    }
    const wchar_t* slash = std::wcsrchr(buffer, L'/');
    if (!slash || slash[1] == L'\0') return false;
    const std::uint64_t parsed = _wcstoui64(slash + 1, nullptr, 10);
    if (parsed == 0) return false;
    total = parsed;
    return true;
}

InternetHandle OpenSession() {
    InternetHandle session(WinHttpOpen(L"NL-Loader/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                       WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) return {};
    // Keep the loader responsive: a dead endpoint must not stall the UI thread
    // for the default two minutes.
    WinHttpSetTimeouts(session.handle, 3000, 3000, 6000, 15000);
    return session;
}

// raw.githubusercontent throttles a single stream, so the download is split over
// several connections. The count scales with the file instead of being pinned to
// four, and every chunk reads in 1 MB blocks instead of 256 KB.
constexpr int kMinChunks = 4;
constexpr int kMaxChunks = 16;
constexpr std::uint64_t kChunkTarget = 1536ull * 1024ull;         // ~1.5 MB per connection
constexpr std::uint64_t kParallelThreshold = 4ull * 1024ull * 1024ull;
constexpr std::size_t kChunkBuffer = 1024u * 1024u;
constexpr std::size_t kStreamBuffer = 256u * 1024u;

int ChunkCount(std::uint64_t total) {
    if (total < kParallelThreshold) return 0;
    std::uint64_t wanted = (total + kChunkTarget - 1) / kChunkTarget;
    if (wanted < static_cast<std::uint64_t>(kMinChunks)) wanted = kMinChunks;
    if (wanted > static_cast<std::uint64_t>(kMaxChunks)) wanted = kMaxChunks;
    return static_cast<int>(wanted);
}

// github.com/<repo>/raw/... answers with a redirect to the CDN. Following it once
// here means every chunk connection talks to the final host directly instead of
// paying an extra round trip each.
bool ReadLocation(HINTERNET request, std::wstring& location, std::string& error) {
    DWORD size = 0;
    WinHttpQueryHeaders(request, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, nullptr,
                        &size, WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) {
        error = "the redirect has no Location header";
        return false;
    }
    std::wstring buffer(size / sizeof(wchar_t) + 1, L'\0');
    if (!WinHttpQueryHeaders(request, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX,
                             buffer.data(), &size, WINHTTP_NO_HEADER_INDEX)) {
        error = LastErrorText("could not read the redirect target");
        return false;
    }
    buffer.resize(wcslen(buffer.c_str()));
    location = std::move(buffer);
    return true;
}

std::wstring ResolveRedirect(const std::wstring& url, HINTERNET session) {
    std::wstring current = url;
    for (int hop = 0; hop < 5; ++hop) {
        RequestOptions options;
        options.decompress = false;
        options.redirects = false;

        InternetHandle connection;
        InternetHandle request;
        std::string error;
        if (!OpenRequest(current, session, connection, request, error, options)) break;
        if (!WinHttpSendRequest(request.handle, WINHTTP_NO_ADDITIONAL_HEADERS, 0,
                                WINHTTP_NO_REQUEST_DATA, 0, 0, 0))
            break;
        if (!WinHttpReceiveResponse(request.handle, nullptr)) break;

        DWORD status = 0;
        if (!QueryStatus(request.handle, status)) break;
        if (status < 300 || status >= 400) break; // no more hops

        std::wstring location;
        if (!ReadLocation(request.handle, location, error)) break;
        if (location.rfind(L"http", 0) == 0) {
            current = location;
        } else if (!location.empty() && location.front() == L'/') {
            UrlParts parts;
            std::string crackError;
            if (!CrackUrl(current, parts, crackError)) break;
            current = (parts.secure ? L"https://" : L"http://") + parts.host + location;
        } else {
            break;
        }
    }
    return current;
}

// One byte range of a parallel download.
struct ChunkPlan {
    std::uint64_t from = 0;
    std::uint64_t to = 0;
    std::filesystem::path file;
};

struct ChunkOutcome {
    bool ok = false;
    std::string error;
};

ChunkOutcome FetchRange(const std::wstring& url, const ChunkPlan& plan,
                        const std::shared_ptr<Progress>& progress, HINTERNET session) {
    ChunkOutcome outcome;

    RequestOptions options;
    options.decompress = false; // ranges address the encoded body
    options.headers = L"Range: bytes=" + std::to_wstring(plan.from) + L"-" +
                      std::to_wstring(plan.to);

    InternetHandle connection;
    InternetHandle request;
    if (!OpenRequest(url, session, connection, request, outcome.error, options))
        return outcome;
    if (!CheckStatus(request.handle, outcome.error)) return outcome;

    // A server that ignores "Range" answers 200 with the whole file; writing
    // that as a slice would silently corrupt the assembly.
    DWORD status = 0;
    if (!QueryStatus(request.handle, status) || status != 206) {
        outcome.error = "the endpoint did not honour the byte range (HTTP " +
                        std::to_string(status) + ")";
        return outcome;
    }

    // The destination is preallocated to the full size, so every worker writes
    // its own slice at its own offset and no stitching pass is needed.
    std::fstream out(plan.file, std::ios::binary | std::ios::in | std::ios::out);
    if (!out.is_open()) {
        outcome.error = "cannot open " + plan.file.string() + " for writing";
        return outcome;
    }
    out.seekp(static_cast<std::streamoff>(plan.from));

    const std::uint64_t expected = plan.to - plan.from + 1;
    std::uint64_t written = 0;
    std::vector<char> buffer(kChunkBuffer);
    while (written < expected) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request.handle, &available)) {
            outcome.error = LastErrorText("could not query the response body");
            return outcome;
        }
        if (available == 0) break;

        const std::uint64_t left = expected - written;
        DWORD want = available < buffer.size() ? available : static_cast<DWORD>(buffer.size());
        if (static_cast<std::uint64_t>(want) > left) want = static_cast<DWORD>(left);

        DWORD read = 0;
        if (!WinHttpReadData(request.handle, buffer.data(), want, &read)) {
            outcome.error = LastErrorText("could not read the response body");
            return outcome;
        }
        if (read == 0) break;

        out.write(buffer.data(), static_cast<std::streamsize>(read));
        if (!out) {
            outcome.error = "failed while writing " + plan.file.string();
            return outcome;
        }
        written += read;
        if (progress) progress->received.fetch_add(read, std::memory_order_relaxed);
    }

    out.flush();
    if (!out) {
        outcome.error = "failed to flush " + plan.file.string();
        return outcome;
    }
    if (written != expected) {
        outcome.error = "short range read (" + std::to_string(written) + " of " +
                        std::to_string(expected) + " bytes)";
        return outcome;
    }
    outcome.ok = true;
    return outcome;
}

// Asks for a single byte to learn both the size and whether ranges work.
bool ProbeRange(const std::wstring& url, std::uint64_t& total, std::string& error,
                HINTERNET session) {
    RequestOptions options;
    options.decompress = false;
    options.headers = L"Range: bytes=0-0";

    InternetHandle connection;
    InternetHandle request;
    if (!OpenRequest(url, session, connection, request, error, options)) return false;
    if (!CheckStatus(request.handle, error)) return false;

    DWORD status = 0;
    if (!QueryStatus(request.handle, status)) {
        error = LastErrorText("could not read the HTTP status code");
        return false;
    }
    if (status != 206) {
        error = "the endpoint ignored the byte range (HTTP " + std::to_string(status) + ")";
        return false;
    }
    return QueryContentRangeTotal(request.handle, total);
}

} // namespace
#endif // _WIN32

std::wstring Widen(std::string_view text) {
#ifdef _WIN32
    if (text.empty()) return {};
    const int needed = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                          nullptr, 0);
    if (needed <= 0) return {};
    std::wstring out(static_cast<std::size_t>(needed), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), needed);
    return out;
#else
    return std::wstring(text.begin(), text.end());
#endif
}

std::string Narrow(std::wstring_view text) {
#ifdef _WIN32
    if (text.empty()) return {};
    const int needed = WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()),
                                           nullptr, 0, nullptr, nullptr);
    if (needed <= 0) return {};
    std::string out(static_cast<std::size_t>(needed), '\0');
    WideCharToMultiByte(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), out.data(), needed,
                        nullptr, nullptr);
    return out;
#else
    return std::string(text.begin(), text.end());
#endif
}

std::string ErrorText(unsigned long code) {
#ifdef _WIN32
    wchar_t* buffer = nullptr;
    const DWORD length = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM | FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, MAKELANGID(LANG_NEUTRAL, SUBLANG_DEFAULT),
        reinterpret_cast<wchar_t*>(&buffer), 0, nullptr);
    std::string out = "unknown error";
    if (length != 0 && buffer) {
        std::wstring text(buffer, length);
        while (!text.empty() && (text.back() == L'\r' || text.back() == L'\n' || text.back() == L' '))
            text.pop_back();
        out = Narrow(text);
    }
    if (buffer) LocalFree(buffer);
    return out;
#else
    (void)code;
    return "unavailable";
#endif
}

TextResult GetText(const std::wstring& url, std::size_t maxBytes) {
    TextResult result;
#ifdef _WIN32
    const InternetHandle session = OpenSession();
    if (!session) {
        result.error = LastErrorText("could not initialize WinHTTP");
        return result;
    }

    InternetHandle connection;
    InternetHandle request;
    if (!OpenRequest(url, session.handle, connection, request, result.error)) return result;
    if (!CheckStatus(request.handle, result.error)) return result;

    std::string body;
    for (;;) {
        DWORD available = 0;
        if (!WinHttpQueryDataAvailable(request.handle, &available)) {
            result.error = LastErrorText("could not query the response body");
            return result;
        }
        if (available == 0) break;
        if (body.size() + available > maxBytes) {
            result.error = "the response is larger than the allowed " + std::to_string(maxBytes) +
                           " bytes";
            return result;
        }
        const std::size_t offset = body.size();
        body.resize(offset + available);
        DWORD read = 0;
        if (!WinHttpReadData(request.handle, body.data() + offset, available, &read)) {
            result.error = LastErrorText("could not read the response body");
            return result;
        }
        body.resize(offset + read);
    }

    result.ok = true;
    result.body = std::move(body);
    return result;
#else
    (void)url;
    (void)maxBytes;
    result.error = "HTTP is only implemented for Windows";
    return result;
#endif
}

namespace {

#ifdef _WIN32
// Fetches `total` bytes as several ranges, each worker writing its own slice of
// a preallocated `partial`. Returns false when any slice failed, leaving the
// caller to fall back to the single-stream path.
bool DownloadParallel(const std::wstring& url, const std::filesystem::path& partial,
                      std::uint64_t total, const std::shared_ptr<Progress>& progress,
                      std::string& error) {
    const InternetHandle session = OpenSession();
    if (!session) {
        error = LastErrorText("could not initialize WinHTTP");
        return false;
    }

    // The caller hands us the already resolved URL, so no worker pays for a
    // redirect and one session is shared by all of them.
    const int chunks = ChunkCount(total);
    if (chunks < 2) {
        error = "not enough slices for a parallel download";
        return false;
    }
    const std::uint64_t chunkSize = (total + static_cast<std::uint64_t>(chunks) - 1) /
                                    static_cast<std::uint64_t>(chunks);

    std::vector<ChunkPlan> plans;
    plans.reserve(static_cast<std::size_t>(chunks));
    for (int i = 0; i < chunks; ++i) {
        const std::uint64_t from = static_cast<std::uint64_t>(i) * chunkSize;
        if (from >= total) break;
        ChunkPlan plan;
        plan.from = from;
        plan.to = std::min(total, from + chunkSize) - 1;
        plan.file = partial;
        plans.push_back(std::move(plan));
    }
    if (plans.size() < 2) {
        error = "not enough slices for a parallel download";
        return false;
    }

    // Preallocate so the workers can write disjoint slices concurrently.
    std::error_code ec;
    {
        std::ofstream create(partial, std::ios::binary | std::ios::trunc);
        if (!create.is_open()) {
            error = "cannot create " + partial.string();
            return false;
        }
    }
    std::filesystem::resize_file(partial, total, ec);
    if (ec) {
        error = "cannot size " + partial.string() + ": " + ec.message();
        std::filesystem::remove(partial, ec);
        return false;
    }

    if (progress) {
        progress->total.store(total, std::memory_order_relaxed);
        progress->received.store(0, std::memory_order_relaxed);
    }
    Log("Downloading {} bytes over {} connections", total, plans.size());

    std::vector<ChunkOutcome> outcomes(plans.size());
    std::vector<std::thread> workers;
    workers.reserve(plans.size());
    for (std::size_t i = 0; i < plans.size(); ++i) {
        workers.emplace_back([&, i]() {
            outcomes[i] = FetchRange(url, plans[i], progress, session.handle);
        });
    }
    for (auto& worker : workers) {
        if (worker.joinable()) worker.join();
    }

    bool ok = true;
    for (std::size_t i = 0; i < outcomes.size(); ++i) {
        if (!outcomes[i].ok) {
            if (ok) error = outcomes[i].error; // keep the first real reason
            ok = false;
            Log("Download slice {} failed: {}", i, outcomes[i].error);
        }
    }

    if (ok && progress) progress->received.store(total, std::memory_order_relaxed);
    if (!ok) std::filesystem::remove(partial, ec);
    return ok;
}
#endif // _WIN32

} // namespace

DownloadResult DownloadFile(const std::wstring& url, const std::filesystem::path& destination,
                            const std::shared_ptr<Progress>& progress, std::size_t maxBytes) {
    DownloadResult result;
#ifdef _WIN32
    std::filesystem::path partial = destination;
    partial += ".part";

    std::error_code dirEc;
    std::filesystem::create_directories(destination.parent_path(), dirEc);

    // Parallel path first: same bytes, one connection per ~1.5 MB.
    {
        const InternetHandle session = OpenSession();
        if (!session) {
            result.error = LastErrorText("could not initialize WinHTTP");
            return result;
        }
        const std::wstring resolved = ResolveRedirect(url, session.handle);
        if (resolved != url) Log("Redirect resolved once; chunks talk to the final host");

        std::uint64_t rangedTotal = 0;
        std::string probeError;
        if (ProbeRange(resolved, rangedTotal, probeError, session.handle) &&
            rangedTotal > kParallelThreshold &&
            rangedTotal <= static_cast<std::uint64_t>(maxBytes)) {
            std::string parallelError;
            if (DownloadParallel(resolved, partial, rangedTotal, progress, parallelError)) {
                std::filesystem::remove(destination, dirEc);
                std::filesystem::rename(partial, destination, dirEc);
                if (dirEc) {
                    result.error = "could not move the download into place: " + dirEc.message();
                    std::filesystem::remove(partial, dirEc);
                    return result;
                }
                result.ok = true;
                result.bytes = rangedTotal;
                return result;
            }
            Log("Parallel download failed ({}); falling back to a single stream",
                parallelError);
        } else if (!probeError.empty()) {
            Log("Byte ranges unavailable: {}", probeError);
        }
    }

    if (progress) {
        progress->total.store(0, std::memory_order_relaxed);
        progress->received.store(0, std::memory_order_relaxed);
    }

    const InternetHandle session = OpenSession();
    if (!session) {
        result.error = LastErrorText("could not initialize WinHTTP");
        return result;
    }

    InternetHandle connection;
    InternetHandle request;
    if (!OpenRequest(url, session.handle, connection, request, result.error)) return result;
    if (!CheckStatus(request.handle, result.error)) return result;

    const std::uint64_t expected = QueryContentLength(request.handle);
    if (progress) {
        progress->total.store(expected, std::memory_order_relaxed);
        progress->received.store(0, std::memory_order_relaxed);
    }

    std::error_code ec;

    std::uint64_t written = 0;
    {
        std::ofstream out(partial, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            result.error = "cannot open " + partial.string() + " for writing";
            return result;
        }

        std::vector<char> buffer(kStreamBuffer);
        for (;;) {
            DWORD available = 0;
            if (!WinHttpQueryDataAvailable(request.handle, &available)) {
                result.error = LastErrorText("could not query the response body");
                out.close();
                std::filesystem::remove(partial, ec);
                return result;
            }
            if (available == 0) break;

            DWORD read = 0;
            const DWORD want = available < buffer.size() ? available
                                                         : static_cast<DWORD>(buffer.size());
            if (!WinHttpReadData(request.handle, buffer.data(), want, &read)) {
                result.error = LastErrorText("could not read the response body");
                out.close();
                std::filesystem::remove(partial, ec);
                return result;
            }
            if (read == 0) break;

            out.write(buffer.data(), static_cast<std::streamsize>(read));
            if (!out) {
                result.error = "failed while writing " + partial.string();
                out.close();
                std::filesystem::remove(partial, ec);
                return result;
            }
            written += read;
            if (written > maxBytes) {
                result.error = "the download exceeded the allowed " + std::to_string(maxBytes) +
                               " bytes";
                out.close();
                std::filesystem::remove(partial, ec);
                return result;
            }
            if (progress) progress->received.store(written, std::memory_order_relaxed);
        }

        out.flush();
        if (!out) {
            result.error = "failed to flush " + partial.string();
            out.close();
            std::filesystem::remove(partial, ec);
            return result;
        }
    }

    if (expected != 0 && written != expected) {
        result.error = "the download is incomplete (" + std::to_string(written) + " of " +
                       std::to_string(expected) + " bytes)";
        std::filesystem::remove(partial, ec);
        return result;
    }

    std::filesystem::remove(destination, ec); // rename() will not replace on all setups
    std::filesystem::rename(partial, destination, ec);
    if (ec) {
        result.error = "could not move the download into place: " + ec.message();
        std::filesystem::remove(partial, ec);
        return result;
    }

    result.ok = true;
    result.bytes = written;
    return result;
#else
    (void)url;
    (void)destination;
    (void)progress;
    (void)maxBytes;
    result.error = "HTTP is only implemented for Windows";
    return result;
#endif
}

} // namespace nl::net
