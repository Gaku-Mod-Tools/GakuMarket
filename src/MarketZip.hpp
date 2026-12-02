// SPDX-License-Identifier: MIT
#pragma once

#include "MarketTypes.hpp"

#include <cstdint>
#include <filesystem>
#include <string>
#include <vector>

namespace GakuMarket::Zip {

struct ZipEntryMeta {
    std::string rawName;
    std::string normalizedName;
    uint16_t compressionMethod{0};
    uint32_t crc32{0};
    uint32_t compressedSize{0};
    uint32_t uncompressedSize{0};
    uint32_t externalAttributes{0};
    uint32_t localHeaderOffset{0};
    bool isDirectory{false};
    bool isSymlink{false};
};

struct ExtractedFile {
    std::string targetRoot;         // "plugins" | "game-root" | "local-root"
    std::string relativeTargetPath; // relative to targetRoot
    std::string payloadRelPath;     // relative to payloadDir
    std::string sha256;
    uint64_t sizeBytes{0};
};

struct ExtractLimits {
    uint64_t maxEntryBytes{128ull * 1024ull * 1024ull};
    uint64_t maxTotalBytes{256ull * 1024ull * 1024ull};
    size_t maxEntries{2048};
};

uint32_t ComputeCrc32(const uint8_t* data, size_t size);

bool InflateRaw(
    const uint8_t* compressed,
    size_t compressedSize,
    size_t expectedUncompressedSize,
    std::vector<uint8_t>& outData,
    std::string& outError);

bool ParseZipDirectory(
    const uint8_t* zipBytes,
    size_t zipSize,
    std::vector<ZipEntryMeta>& outEntries,
    std::string& outError,
    const ExtractLimits& limits = {});

bool ValidateZipEntryPath(
    std::string_view rawName,
    bool isDirectory,
    uint32_t externalAttrs,
    std::string& outNormalized,
    std::string& outError);

// Maps an archive entry path to (targetRoot, relativeTargetPath) under strict allowlists.
// Returns false if the path attempts to write outside allowed roots or overwrite core/forbidden files.
bool MapArchivePathToTarget(
    std::string_view packageKind,
    std::string_view normalizedArchivePath,
    std::string& outTargetRoot,
    std::string& outRelativeTargetPath,
    std::string& outError);

bool ExtractAndVerifyPackageZip(
    const std::filesystem::path& zipPath,
    const std::filesystem::path& payloadDir,
    std::string_view packageKind,
    std::string_view expectedEntryDll,
    std::vector<ExtractedFile>& outFiles,
    std::string& outError,
    const ExtractLimits& limits = {},
    std::string* outManifestJson = nullptr);

} // namespace GakuMarket::Zip
