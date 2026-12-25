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

#include <cstdlib>
#include <cwchar>
#include <fstream>
#include <string>
#include <system_error>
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

// Opens the request and returns the response handle. `session` and `connection`
// must outlive the returned handle; callers hold them in scope.
bool OpenRequest(const std::wstring& url, HINTERNET session, InternetHandle& connection,
                 InternetHandle& request, std::string& error) {
    UrlParts parts;
    if (!CrackUrl(url, parts, error)) return false;

    connection = InternetHandle(
        WinHttpConnect(session, parts.host.c_str(), parts.port, 0));
    if (!connection) {
        error = LastErrorText("could not connect to the download host");
        return false;
    }

    request = InternetHandle(WinHttpOpenRequest(connection.handle, L"GET", parts.path.c_str(),
                                                nullptr, WINHTTP_NO_REFERER,
                                                WINHTTP_DEFAULT_ACCEPT_TYPES,
                                                parts.secure ? WINHTTP_FLAG_SECURE : 0));
    if (!request) {
        error = LastErrorText("could not create the HTTP request");
        return false;
    }

    DWORD redirects = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(request.handle, WINHTTP_OPTION_REDIRECT_POLICY, &redirects, sizeof(redirects));

    DWORD decompress = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(request.handle, WINHTTP_OPTION_DECOMPRESSION, &decompress,
                     sizeof(decompress));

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

InternetHandle OpenSession() {
    InternetHandle session(WinHttpOpen(L"NL-Loader/1.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                       WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) return {};
    // Keep the loader responsive: a dead endpoint must not stall the UI thread
    // for the default two minutes.
    WinHttpSetTimeouts(session.handle, 3000, 3000, 6000, 15000);
    return session;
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

DownloadResult DownloadFile(const std::wstring& url, const std::filesystem::path& destination,
                            const std::shared_ptr<Progress>& progress, std::size_t maxBytes) {
    DownloadResult result;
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

    const std::uint64_t expected = QueryContentLength(request.handle);
    if (progress) {
        progress->total.store(expected, std::memory_order_relaxed);
        progress->received.store(0, std::memory_order_relaxed);
    }

    std::filesystem::path partial = destination;
    partial += ".part";

    std::error_code ec;
    std::filesystem::create_directories(destination.parent_path(), ec);

    std::uint64_t written = 0;
    {
        std::ofstream out(partial, std::ios::binary | std::ios::trunc);
        if (!out.is_open()) {
            result.error = "cannot open " + partial.string() + " for writing";
            return result;
        }

        std::vector<char> buffer(64 * 1024);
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
