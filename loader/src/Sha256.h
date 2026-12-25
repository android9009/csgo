#pragma once
#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>

namespace nl::crypto {

// Minimal SHA-256 (FIPS 180-4). Used to verify downloaded cheat builds against
// the hash published in versions.json; nothing here is security-sensitive
// beyond that integrity check.
class Sha256 {
  public:
    Sha256();

    void Update(const void* data, std::size_t size);
    void Update(std::string_view text) { Update(text.data(), text.size()); }
    [[nodiscard]] std::array<std::uint8_t, 32> Final();

  private:
    void Transform(const std::uint8_t* block);

    std::array<std::uint32_t, 8> state_{};
    std::array<std::uint8_t, 64> buffer_{};
    std::size_t buffered_ = 0;
    std::uint64_t total_ = 0;
};

[[nodiscard]] std::array<std::uint8_t, 32> Sha256Of(std::string_view text);

// Lowercase hex, 64 characters.
[[nodiscard]] std::string ToHex(const std::array<std::uint8_t, 32>& digest);

// Case-insensitive compare of a hex digest string against a computed digest.
[[nodiscard]] bool MatchesHex(const std::array<std::uint8_t, 32>& digest, std::string_view hex);

} // namespace nl::crypto
