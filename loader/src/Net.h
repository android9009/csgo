#pragma once
#include <atomic>
#include <cstdint>
#include <filesystem>
#include <memory>
#include <string>
#include <string_view>

namespace nl::net {

// Shared between the download worker and the UI thread. Only these counters are
// touched across threads; all text goes through launch::Snapshot.
struct Progress {
    std::atomic<std::uint64_t> received{0};
    std::atomic<std::uint64_t> total{0}; // 0 when the server sends no Content-Length
};

struct TextResult {
    bool ok = false;
    std::string body;
    std::string error;
};

struct DownloadResult {
    bool ok = false;
    std::string error;
    std::uint64_t bytes = 0;
};

// Plain GET into memory. `maxBytes` guards against a hostile manifest.
[[nodiscard]] TextResult GetText(const std::wstring& url, std::size_t maxBytes = 4u * 1024u * 1024u);

// Streams to `destination + ".part"` and renames on success, so a cancelled or
// failed download never leaves a half file under the final name.
[[nodiscard]] DownloadResult DownloadFile(const std::wstring& url,
                                          const std::filesystem::path& destination,
                                          const std::shared_ptr<Progress>& progress,
                                          std::size_t maxBytes = 512u * 1024u * 1024u);

[[nodiscard]] std::wstring Widen(std::string_view text);
[[nodiscard]] std::string Narrow(std::wstring_view text);

// Renders a WinHTTP/Win32 error code with its system message.
[[nodiscard]] std::string ErrorText(unsigned long code);

} // namespace nl::net
