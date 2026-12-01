// SPDX-License-Identifier: MIT
#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <string>
#include <string_view>
#include <unordered_map>
#include <vector>

namespace GakuMarket::Crypto {

// Embedded Ed25519 public key (raw 32 bytes, Base64) matching GakuLoader's UpdateCrypto.hpp.
inline constexpr const char* kOfficialReleasePublicKeyBase64 =
    "NbiL01bQ9zjJsiCPZ2e1yToLGgnx/IhetcalK8yeOPQ=";

inline constexpr const char* kLoaderReleaseDomainPrefix = "gakuloader release";

bool ComputeSha256(const uint8_t* data, size_t size, std::array<uint8_t, 32>& outHash);
bool ComputeSha512(const uint8_t* data, size_t size, std::array<uint8_t, 64>& outHash);

std::string HexEncodeLower(const uint8_t* data, size_t size);
std::string ComputeSha256Hex(const uint8_t* data, size_t size);
bool ComputeFileSha256Hex(
    const std::filesystem::path& filePath,
    std::string& outHexLower,
    std::string& outError);

bool DecodeBase64(std::string_view encoded, std::vector<uint8_t>& outBytes);

bool VerifyEd25519(
    const uint8_t publicKey[32],
    const uint8_t* message,
    size_t messageLen,
    const uint8_t signature[64]);

struct SignedSumsResult {
    std::unordered_map<std::string, std::string> fileSha256Lower;
};

// Verifies "<domainPrefix> <version>\n<sumsText>" against sigBase64 using publicKeyBase64.
bool VerifySignedSums(
    std::string_view publicKeyBase64,
    std::string_view domainPrefix,
    std::string_view version,
    std::string_view sumsText,
    std::string_view sigBase64,
    SignedSumsResult& outResult,
    std::string& outError);

// Parses SHA256SUMS.txt lines without signature verification (used only after sig verified or for checksum lookup).
bool ParseSha256Sums(
    std::string_view sumsText,
    std::unordered_map<std::string, std::string>& outMap);

} // namespace GakuMarket::Crypto
