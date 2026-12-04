// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>

namespace GakuMarket::Crypto {

bool ComputeSha256(const uint8_t* data, size_t size, std::array<uint8_t, 32>& outHash);

std::string HexEncodeLower(const uint8_t* data, size_t size);
std::string ComputeSha256Hex(const uint8_t* data, size_t size);
bool ComputeFileSha256Hex(
    const std::filesystem::path& filePath,
    std::string& outHexLower,
    std::string& outError);

// Parses "<64-hex> [*]<relative-or-name>" lines from SHA256SUMS.txt.
// SHA-256 provides payload integrity checking against the download source;
// distribution authenticity relies on HTTPS and the release platform/maintainer account.
bool ParseSha256Sums(
    std::string_view sumsText,
    std::unordered_map<std::string, std::string>& outMap);

} // namespace GakuMarket::Crypto
