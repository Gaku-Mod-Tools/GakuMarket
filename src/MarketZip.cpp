// SPDX-License-Identifier: MIT
#include "MarketZip.hpp"
#include "MarketCrypto.hpp"
#include "MarketUtils.hpp"

#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <unordered_set>

namespace GakuMarket::Zip {
namespace {

uint16_t ReadLe16(const uint8_t* p) {
    return static_cast<uint16_t>(p[0]) | (static_cast<uint16_t>(p[1]) << 8);
}

uint32_t ReadLe32(const uint8_t* p) {
    return static_cast<uint32_t>(p[0]) |
           (static_cast<uint32_t>(p[1]) << 8) |
           (static_cast<uint32_t>(p[2]) << 16) |
           (static_cast<uint32_t>(p[3]) << 24);
}

struct BitReader {
    const uint8_t* data{nullptr};
    size_t size{0};
    size_t bytePos{0};
    uint32_t bitBuf{0};
    int bitCount{0};

    bool Ensure(int n) {
        while (bitCount < n) {
            if (bytePos >= size) return false;
            bitBuf |= static_cast<uint32_t>(data[bytePos++]) << bitCount;
            bitCount += 8;
        }
        return true;
    }

    bool ReadBits(int n, uint32_t& out) {
        if (n == 0) {
            out = 0;
            return true;
        }
        if (!Ensure(n)) return false;
        out = bitBuf & ((1u << n) - 1u);
        bitBuf >>= n;
        bitCount -= n;
        return true;
    }

    void AlignToByte() {
        const int drop = bitCount & 7;
        bitBuf >>= drop;
        bitCount -= drop;
    }

    bool ReadAlignedBytes(uint8_t* dst, size_t len) {
        AlignToByte();
        while (bitCount >= 8 && len > 0) {
            *dst++ = static_cast<uint8_t>(bitBuf & 0xffu);
            bitBuf >>= 8;
            bitCount -= 8;
            --len;
        }
        if (bytePos + len > size) return false;
        if (len > 0) {
            std::memcpy(dst, data + bytePos, len);
            bytePos += len;
        }
        return true;
    }
};

struct HuffTree {
    static constexpr int kMaxBits = 15;
    std::array<int, kMaxBits + 1> count{};
    std::array<int, kMaxBits + 1> offsets{};
    std::vector<int> symbols;

    bool Build(const int* lengths, int numSymbols) {
        count.fill(0);
        int maxLen = 0;
        for (int i = 0; i < numSymbols; ++i) {
            if (lengths[i] < 0 || lengths[i] > kMaxBits) return false;
            if (lengths[i] > 0) {
                count[lengths[i]]++;
                if (lengths[i] > maxLen) maxLen = lengths[i];
            }
        }
        if (maxLen == 0) {
            symbols.clear();
            return true;
        }
        int left = 1;
        for (int len = 1; len <= kMaxBits; ++len) {
            left <<= 1;
            left -= count[len];
            if (left < 0) return false; // oversubscribed
        }
        int total = 0;
        for (int len = 1; len <= kMaxBits; ++len) {
            offsets[len] = total;
            total += count[len];
        }
        symbols.assign(static_cast<size_t>(total), 0);
        auto nextIdx = offsets;
        for (int sym = 0; sym < numSymbols; ++sym) {
            const int len = lengths[sym];
            if (len > 0) {
                symbols[static_cast<size_t>(nextIdx[len]++)] = sym;
            }
        }
        return true;
    }

    bool Decode(BitReader& br, int& outSymbol) const {
        int code = 0;
        int first = 0;
        int index = 0;
        for (int len = 1; len <= kMaxBits; ++len) {
            uint32_t bit = 0;
            if (!br.ReadBits(1, bit)) return false;
            code |= static_cast<int>(bit);
            const int c = count[len];
            if (code - c < first) {
                const size_t pos = static_cast<size_t>(index + (code - first));
                if (pos >= symbols.size()) return false;
                outSymbol = symbols[pos];
                return true;
            }
            index += c;
            first += c;
            first <<= 1;
            code <<= 1;
        }
        return false;
    }
};

void BuildFixedTrees(HuffTree& litTree, HuffTree& distTree) {
    int litLens[288]{};
    for (int i = 0; i <= 143; ++i) litLens[i] = 8;
    for (int i = 144; i <= 255; ++i) litLens[i] = 9;
    for (int i = 256; i <= 279; ++i) litLens[i] = 7;
    for (int i = 280; i <= 287; ++i) litLens[i] = 8;
    litTree.Build(litLens, 288);

    int distLens[32]{};
    for (int i = 0; i < 32; ++i) distLens[i] = 5;
    distTree.Build(distLens, 32);
}

bool DecodeDynamicTrees(BitReader& br, HuffTree& litTree, HuffTree& distTree) {
    uint32_t hlitRaw = 0, hdistRaw = 0, hclenRaw = 0;
    if (!br.ReadBits(5, hlitRaw) || !br.ReadBits(5, hdistRaw) || !br.ReadBits(4, hclenRaw)) return false;
    const int hlit = static_cast<int>(hlitRaw) + 257;
    const int hdist = static_cast<int>(hdistRaw) + 1;
    const int hclen = static_cast<int>(hclenRaw) + 4;
    if (hlit > 286 || hdist > 30) return false;

    static constexpr int kOrder[19] = {
        16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15
    };
    int clLens[19]{};
    for (int i = 0; i < hclen; ++i) {
        uint32_t v = 0;
        if (!br.ReadBits(3, v)) return false;
        clLens[kOrder[i]] = static_cast<int>(v);
    }
    HuffTree clTree;
    if (!clTree.Build(clLens, 19)) return false;

    std::vector<int> lengths(static_cast<size_t>(hlit + hdist), 0);
    int idx = 0;
    while (idx < hlit + hdist) {
        int sym = 0;
        if (!clTree.Decode(br, sym)) return false;
        if (sym < 16) {
            lengths[static_cast<size_t>(idx++)] = sym;
        } else {
            int repeat = 0;
            int val = 0;
            if (sym == 16) {
                if (idx == 0) return false;
                uint32_t extra = 0;
                if (!br.ReadBits(2, extra)) return false;
                repeat = 3 + static_cast<int>(extra);
                val = lengths[static_cast<size_t>(idx - 1)];
            } else if (sym == 17) {
                uint32_t extra = 0;
                if (!br.ReadBits(3, extra)) return false;
                repeat = 3 + static_cast<int>(extra);
            } else if (sym == 18) {
                uint32_t extra = 0;
                if (!br.ReadBits(7, extra)) return false;
                repeat = 11 + static_cast<int>(extra);
            } else {
                return false;
            }
            if (idx + repeat > hlit + hdist) return false;
            for (int r = 0; r < repeat; ++r) {
                lengths[static_cast<size_t>(idx++)] = val;
            }
        }
    }
    if (lengths[256] == 0) return false;
    return litTree.Build(lengths.data(), hlit) && distTree.Build(lengths.data() + hlit, hdist);
}

bool DecodeHuffmanBlock(
    BitReader& br,
    const HuffTree& litTree,
    const HuffTree& distTree,
    std::vector<uint8_t>& out,
    size_t maxOut,
    std::string& outError) {
    static constexpr int kLenBase[29] = {
        3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31,
        35, 43, 51, 59, 67, 83, 99, 115, 131, 163, 195, 227, 258
    };
    static constexpr int kLenExtra[29] = {
        0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2,
        3, 3, 3, 3, 4, 4, 4, 4, 5, 5, 5, 5, 0
    };
    static constexpr int kDistBase[30] = {
        1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193,
        257, 385, 513, 769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577
    };
    static constexpr int kDistExtra[30] = {
        0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6,
        7, 7, 8, 8, 9, 9, 10, 10, 11, 11, 12, 12, 13, 13
    };

    for (;;) {
        int sym = 0;
        if (!litTree.Decode(br, sym)) {
            outError = "DEFLATE truncated literal symbol";
            return false;
        }
        if (sym < 256) {
            if (out.size() >= maxOut) {
                outError = "DEFLATE output exceeded expected size limit";
                return false;
            }
            out.push_back(static_cast<uint8_t>(sym));
        } else if (sym == 256) {
            return true;
        } else {
            const int lenIdx = sym - 257;
            if (lenIdx < 0 || lenIdx >= 29) {
                outError = "DEFLATE invalid length symbol";
                return false;
            }
            uint32_t extra = 0;
            if (!br.ReadBits(kLenExtra[lenIdx], extra)) {
                outError = "DEFLATE truncated length extra bits";
                return false;
            }
            const size_t length = static_cast<size_t>(kLenBase[lenIdx] + static_cast<int>(extra));

            int distSym = 0;
            if (!distTree.Decode(br, distSym) || distSym < 0 || distSym >= 30) {
                outError = "DEFLATE invalid distance symbol";
                return false;
            }
            uint32_t distExtra = 0;
            if (!br.ReadBits(kDistExtra[distSym], distExtra)) {
                outError = "DEFLATE truncated distance extra bits";
                return false;
            }
            const size_t dist = static_cast<size_t>(kDistBase[distSym] + static_cast<int>(distExtra));
            if (dist == 0 || dist > out.size()) {
                outError = "DEFLATE invalid back-reference distance";
                return false;
            }
            if (out.size() + length > maxOut) {
                outError = "DEFLATE back-reference exceeded expected size limit";
                return false;
            }
            for (size_t i = 0; i < length; ++i) {
                out.push_back(out[out.size() - dist]);
            }
        }
    }
}

bool IsZipMetadataHelperFile(std::string_view normPath) {
    return Utils::IEqualsAscii(normPath, "gakuloader-plugin.json") ||
           Utils::IEqualsAscii(normPath, "SHA256SUMS.txt");
}

} // namespace

uint32_t ComputeCrc32(const uint8_t* data, size_t size) {
    uint32_t crc = 0xFFFFFFFFu;
    for (size_t i = 0; i < size; ++i) {
        crc ^= data[i];
        for (int bit = 0; bit < 8; ++bit) {
            const uint32_t mask = static_cast<uint32_t>(-(static_cast<int32_t>(crc & 1u)));
            crc = (crc >> 1) ^ (0xEDB88320u & mask);
        }
    }
    return ~crc;
}

bool InflateRaw(
    const uint8_t* compressed,
    size_t compressedSize,
    size_t expectedUncompressedSize,
    std::vector<uint8_t>& outData,
    std::string& outError) {
    outData.clear();
    outError.clear();
    if (!compressed && compressedSize > 0) {
        outError = "Null compressed buffer";
        return false;
    }
    outData.reserve(expectedUncompressedSize);
    const size_t maxOut = expectedUncompressedSize;

    BitReader br{compressed, compressedSize, 0, 0, 0};
    bool isFinal = false;
    while (!isFinal) {
        uint32_t bfinal = 0, btype = 0;
        if (!br.ReadBits(1, bfinal) || !br.ReadBits(2, btype)) {
            outError = "DEFLATE truncated block header";
            return false;
        }
        isFinal = (bfinal != 0);
        if (btype == 0) {
            uint8_t hdr[4]{};
            if (!br.ReadAlignedBytes(hdr, 4)) {
                outError = "DEFLATE truncated stored block header";
                return false;
            }
            const uint16_t len = ReadLe16(hdr);
            const uint16_t nlen = ReadLe16(hdr + 2);
            if (static_cast<uint16_t>(len ^ 0xFFFFu) != nlen) {
                outError = "DEFLATE stored block length complement mismatch";
                return false;
            }
            if (outData.size() + len > maxOut) {
                outError = "DEFLATE stored block exceeds expected uncompressed size";
                return false;
            }
            const size_t oldSize = outData.size();
            outData.resize(oldSize + len);
            if (!br.ReadAlignedBytes(outData.data() + oldSize, len)) {
                outError = "DEFLATE stored block truncated";
                return false;
            }
        } else if (btype == 1) {
            HuffTree litTree, distTree;
            BuildFixedTrees(litTree, distTree);
            if (!DecodeHuffmanBlock(br, litTree, distTree, outData, maxOut, outError)) {
                return false;
            }
        } else if (btype == 2) {
            HuffTree litTree, distTree;
            if (!DecodeDynamicTrees(br, litTree, distTree)) {
                outError = "DEFLATE invalid dynamic Huffman tables";
                return false;
            }
            if (!DecodeHuffmanBlock(br, litTree, distTree, outData, maxOut, outError)) {
                return false;
            }
        } else {
            outError = "DEFLATE invalid block type 3";
            return false;
        }
    }
    return true;
}

bool ValidateZipEntryPath(
    std::string_view rawName,
    bool isDirectory,
    uint32_t externalAttrs,
    std::string& outNormalized,
    std::string& outError) {
    outNormalized.clear();
    outError.clear();

    const uint32_t unixMode = (externalAttrs >> 16) & 0xF000u;
    if (unixMode == 0xA000u) {
        outError = "ZIP contains symbolic link entry: " + std::string(rawName);
        return false;
    }

    if (rawName.empty()) {
        outError = "ZIP entry has empty filename";
        return false;
    }
    // Check UNC or absolute prefixes before trimming trailing directory slash
    if (rawName.front() == '/' || rawName.front() == '\\') {
        outError = "ZIP entry uses absolute path: " + std::string(rawName);
        return false;
    }
    if (rawName.size() >= 2 && std::isalpha(static_cast<unsigned char>(rawName[0])) && rawName[1] == ':') {
        outError = "ZIP entry uses drive-letter path: " + std::string(rawName);
        return false;
    }

    std::string trimmed(rawName);
    if (isDirectory && !trimmed.empty() && (trimmed.back() == '/' || trimmed.back() == '\\')) {
        trimmed.pop_back();
    }
    if (trimmed.empty()) {
        outError = "ZIP directory entry is root";
        return false;
    }

    if (!Utils::ValidateSafeRelativePath(trimmed, outError)) {
        outError = "Unsafe ZIP entry '" + std::string(rawName) + "': " + outError;
        return false;
    }

    std::replace(trimmed.begin(), trimmed.end(), '\\', '/');
    outNormalized = std::move(trimmed);
    return true;
}

bool ParseZipDirectory(
    const uint8_t* zipBytes,
    size_t zipSize,
    std::vector<ZipEntryMeta>& outEntries,
    std::string& outError,
    const ExtractLimits& limits) {
    outEntries.clear();
    outError.clear();
    if (!zipBytes || zipSize < 22) {
        outError = "ZIP buffer is too small";
        return false;
    }

    // Locate EOCD signature 0x06054b50 from end (max comment 65535 bytes)
    const size_t minSearch = zipSize > (22 + 65535) ? (zipSize - 22 - 65535) : 0;
    size_t eocdOffset = std::string::npos;
    for (size_t i = zipSize - 22; ; --i) {
        if (ReadLe32(zipBytes + i) == 0x06054b50u) {
            const uint16_t commentLen = ReadLe16(zipBytes + i + 20);
            if (i + 22 + commentLen == zipSize) {
                eocdOffset = i;
                break;
            }
        }
        if (i == minSearch) break;
    }
    if (eocdOffset == std::string::npos) {
        outError = "ZIP End-of-Central-Directory record not found";
        return false;
    }

    const uint16_t diskNum = ReadLe16(zipBytes + eocdOffset + 4);
    const uint16_t cdDisk = ReadLe16(zipBytes + eocdOffset + 6);
    const uint16_t totalEntries = ReadLe16(zipBytes + eocdOffset + 10);
    const uint32_t cdSize = ReadLe32(zipBytes + eocdOffset + 12);
    const uint32_t cdOffset = ReadLe32(zipBytes + eocdOffset + 16);

    if (diskNum != 0 || cdDisk != 0) {
        outError = "Multi-disk ZIP archives are unsupported";
        return false;
    }
    if (totalEntries > limits.maxEntries) {
        outError = "ZIP entry count exceeds security limit";
        return false;
    }
    if (static_cast<uint64_t>(cdOffset) + static_cast<uint64_t>(cdSize) > eocdOffset) {
        outError = "ZIP Central Directory bounds are invalid";
        return false;
    }

    std::unordered_set<std::string> seenLowerPaths;
    uint64_t totalUncompressed = 0;
    size_t cursor = cdOffset;
    for (uint16_t idx = 0; idx < totalEntries; ++idx) {
        if (cursor + 46 > cdOffset + cdSize) {
            outError = "Truncated ZIP Central Directory entry";
            return false;
        }
        if (ReadLe32(zipBytes + cursor) != 0x02014b50u) {
            outError = "Invalid ZIP Central Directory signature";
            return false;
        }
        const uint16_t gpFlag = ReadLe16(zipBytes + cursor + 8);
        const uint16_t method = ReadLe16(zipBytes + cursor + 10);
        const uint32_t crc32 = ReadLe32(zipBytes + cursor + 16);
        const uint32_t compSize = ReadLe32(zipBytes + cursor + 20);
        const uint32_t uncompSize = ReadLe32(zipBytes + cursor + 24);
        const uint16_t nameLen = ReadLe16(zipBytes + cursor + 28);
        const uint16_t extraLen = ReadLe16(zipBytes + cursor + 30);
        const uint16_t commentLen = ReadLe16(zipBytes + cursor + 32);
        const uint32_t extAttr = ReadLe32(zipBytes + cursor + 38);
        const uint32_t localOffset = ReadLe32(zipBytes + cursor + 42);

        if (cursor + 46 + nameLen + extraLen + commentLen > cdOffset + cdSize) {
            outError = "ZIP Central Directory entry extends past Central Directory";
            return false;
        }
        if ((gpFlag & 1u) != 0) {
            outError = "Encrypted ZIP entries are unsupported";
            return false;
        }
        if (compSize == 0xFFFFFFFFu || uncompSize == 0xFFFFFFFFu || localOffset == 0xFFFFFFFFu) {
            outError = "ZIP64 entries exceed standard 32-bit bounds";
            return false;
        }

        ZipEntryMeta meta;
        meta.rawName.assign(reinterpret_cast<const char*>(zipBytes + cursor + 46), nameLen);
        meta.compressionMethod = method;
        meta.crc32 = crc32;
        meta.compressedSize = compSize;
        meta.uncompressedSize = uncompSize;
        meta.externalAttributes = extAttr;
        meta.localHeaderOffset = localOffset;
        meta.isDirectory = (!meta.rawName.empty() &&
            (meta.rawName.back() == '/' || meta.rawName.back() == '\\')) ||
            ((extAttr & 0x10u) != 0 && meta.uncompressedSize == 0);
        meta.isSymlink = (((extAttr >> 16) & 0xF000u) == 0xA000u);

        std::string pathErr;
        if (!ValidateZipEntryPath(meta.rawName, meta.isDirectory, extAttr, meta.normalizedName, pathErr)) {
            outError = pathErr;
            return false;
        }

        const std::string lowerKey = Utils::ToLowerAscii(meta.normalizedName);
        if (!seenLowerPaths.insert(lowerKey).second) {
            outError = "ZIP contains duplicate entry path: " + meta.normalizedName;
            return false;
        }

        if (!meta.isDirectory) {
            if (meta.uncompressedSize > limits.maxEntryBytes) {
                outError = "ZIP entry exceeds max single-file size limit: " + meta.normalizedName;
                return false;
            }
            totalUncompressed += meta.uncompressedSize;
            if (totalUncompressed > limits.maxTotalBytes) {
                outError = "ZIP total uncompressed size exceeds security limit";
                return false;
            }
            if (method != 0 && method != 8) {
                outError = "Unsupported ZIP compression method for " + meta.normalizedName;
                return false;
            }
        }

        outEntries.push_back(std::move(meta));
        cursor += 46 + nameLen + extraLen + commentLen;
    }

    return true;
}

bool MapArchivePathToTarget(
    std::string_view packageKind,
    std::string_view normalizedArchivePath,
    std::string& outTargetRoot,
    std::string& outRelativeTargetPath,
    std::string& outError) {
    outTargetRoot.clear();
    outRelativeTargetPath.clear();
    outError.clear();

    std::string pathErr;
    if (!Utils::ValidateSafeRelativePath(normalizedArchivePath, pathErr)) {
        outError = pathErr;
        return false;
    }
    std::string norm(normalizedArchivePath);
    std::replace(norm.begin(), norm.end(), '\\', '/');

    if (packageKind == "loader") {
        // Allowlist from PLUGIN_MARKETPLACE_ARCHITECTURE.md & UpdateStaging.cpp:
        // version.dll, WebView2Loader.dll, LICENSE, THIRD_PARTY_NOTICES.md, LICENSES/*, deps/*,
        // and GakuLoader/tools/GakuUpdater.exe (or tools/GakuUpdater.exe) -> local-root tools/GakuUpdater.exe
        if (Utils::IEqualsAscii(norm, "GakuLoader/tools/GakuUpdater.exe") ||
            Utils::IEqualsAscii(norm, "tools/GakuUpdater.exe")) {
            outTargetRoot = "local-root";
            outRelativeTargetPath = "tools/GakuUpdater.exe";
            return true;
        }
        if (Utils::IEqualsAscii(norm, "version.dll") ||
            Utils::IEqualsAscii(norm, "WebView2Loader.dll") ||
            Utils::IEqualsAscii(norm, "LICENSE") ||
            Utils::IEqualsAscii(norm, "THIRD_PARTY_NOTICES.md") ||
            Utils::StartsWithAsciiIgnoreCase(norm, "LICENSES/") ||
            Utils::StartsWithAsciiIgnoreCase(norm, "deps/")) {
            outTargetRoot = "game-root";
            outRelativeTargetPath = norm;
            return true;
        }
        outError = "Loader archive entry is not on game-root/local-root allowlist: " + norm;
        return false;
    }

    if (packageKind == "plugin" || packageKind == "system-plugin" || packageKind == "component") {
        std::string pluginRel = norm;
        if (Utils::StartsWithAsciiIgnoreCase(pluginRel, "GakuLoader/plugins/")) {
            pluginRel = pluginRel.substr(std::string_view("GakuLoader/plugins/").size());
        } else if (Utils::StartsWithAsciiIgnoreCase(pluginRel, "plugins/")) {
            pluginRel = pluginRel.substr(std::string_view("plugins/").size());
        } else if (Utils::StartsWithAsciiIgnoreCase(pluginRel, "GakuLoader/")) {
            outError = "Plugin archive attempts to write into protected GakuLoader directory: " + norm;
            return false;
        }
        if (pluginRel.empty()) {
            outError = "Empty plugin relative path";
            return false;
        }
        if (Utils::IEqualsAscii(pluginRel, "version.dll") ||
            Utils::IEqualsAscii(pluginRel, "WebView2Loader.dll") ||
            Utils::IEqualsAscii(pluginRel, "GakuUpdater.exe") ||
            Utils::IEqualsAscii(pluginRel, "gakuloader.ini")) {
            outError = "Plugin archive attempts to overwrite protected core file: " + pluginRel;
            return false;
        }
        outTargetRoot = "plugins";
        outRelativeTargetPath = std::move(pluginRel);
        return true;
    }

    outError = "Unknown package kind: " + std::string(packageKind);
    return false;
}

bool ExtractAndVerifyPackageZip(
    const std::filesystem::path& zipPath,
    const std::filesystem::path& payloadDir,
    std::string_view packageKind,
    std::string_view expectedEntryDll,
    std::vector<ExtractedFile>& outFiles,
    std::string& outError,
    const ExtractLimits& limits,
    std::string* outManifestJson) {
    outFiles.clear();
    outError.clear();
    if (outManifestJson) outManifestJson->clear();

    std::ifstream in(zipPath, std::ios::binary);
    if (!in) {
        outError = "Cannot open ZIP archive: " + Utils::WideToUtf8(zipPath.wstring());
        return false;
    }
    std::vector<uint8_t> zipBytes((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) {
        outError = "Failed reading ZIP archive";
        return false;
    }

    std::vector<ZipEntryMeta> entries;
    if (!ParseZipDirectory(zipBytes.data(), zipBytes.size(), entries, outError, limits)) {
        return false;
    }

    std::error_code ec;
    std::filesystem::create_directories(payloadDir, ec);
    if (ec) {
        outError = "Cannot create payload directory";
        return false;
    }

    bool sawEntryDll = expectedEntryDll.empty();
    for (const auto& entry : entries) {
        if (entry.isDirectory) continue;

        // Read Local File Header
        const size_t lfh = entry.localHeaderOffset;
        if (lfh + 30 > zipBytes.size() || ReadLe32(zipBytes.data() + lfh) != 0x04034b50u) {
            outError = "Invalid ZIP local file header for " + entry.normalizedName;
            return false;
        }
        const uint16_t lfhNameLen = ReadLe16(zipBytes.data() + lfh + 26);
        const uint16_t lfhExtraLen = ReadLe16(zipBytes.data() + lfh + 28);
        const size_t dataOffset = lfh + 30 + lfhNameLen + lfhExtraLen;
        if (dataOffset + entry.compressedSize > zipBytes.size()) {
            outError = "Truncated ZIP entry data for " + entry.normalizedName;
            return false;
        }

        std::vector<uint8_t> plain;
        if (entry.compressionMethod == 0) {
            if (entry.compressedSize != entry.uncompressedSize) {
                outError = "Stored ZIP entry size mismatch for " + entry.normalizedName;
                return false;
            }
            plain.assign(zipBytes.data() + dataOffset, zipBytes.data() + dataOffset + entry.compressedSize);
        } else if (entry.compressionMethod == 8) {
            std::string infErr;
            if (!InflateRaw(zipBytes.data() + dataOffset, entry.compressedSize, entry.uncompressedSize, plain, infErr)) {
                outError = "Failed inflating " + entry.normalizedName + ": " + infErr;
                return false;
            }
            if (plain.size() != entry.uncompressedSize) {
                outError = "Uncompressed size mismatch for " + entry.normalizedName;
                return false;
            }
        }

        const uint32_t actualCrc = ComputeCrc32(plain.data(), plain.size());
        if (actualCrc != entry.crc32) {
            outError = "CRC-32 mismatch for " + entry.normalizedName;
            return false;
        }

        // Metadata/signature files inside ZIP are checked/skipped from target binary writes
        // unless they are non-root metadata. Root SHA256SUMS.* and gakuloader-plugin.json
        // are not copied into plugins/ as runtime DLLs, except we capture gakuloader-plugin.json
        // when requested so the caller can validate & persist it.
        if (outManifestJson && outManifestJson->empty() &&
            Utils::IEqualsAscii(entry.normalizedName, "gakuloader-plugin.json")) {
            outManifestJson->assign(reinterpret_cast<const char*>(plain.data()), plain.size());
        }
        if (packageKind != "loader" && IsZipMetadataHelperFile(entry.normalizedName)) {
            continue;
        }
        if (packageKind == "loader" &&
            (Utils::IEqualsAscii(entry.normalizedName, "SHA256SUMS.txt") ||
             Utils::IEqualsAscii(entry.normalizedName, "gakuloader-plugin.json") ||
             Utils::IEqualsAscii(entry.normalizedName, "INSTALL.txt") ||
             Utils::IEqualsAscii(entry.normalizedName, "package-manifest.json"))) {
            // Distribution documentation and metadata files are permitted in loader release zips,
            // while MapArchivePathToTarget continues to enforce the strict deployment allowlist.
            continue;
        }

        std::string targetRoot, targetRel, mapErr;
        if (!MapArchivePathToTarget(packageKind, entry.normalizedName, targetRoot, targetRel, mapErr)) {
            outError = mapErr;
            return false;
        }

        if (!expectedEntryDll.empty() && targetRoot == "plugins" &&
            Utils::IEqualsAscii(targetRel, expectedEntryDll)) {
            sawEntryDll = true;
        }

        const std::string payloadRel = (targetRoot == "plugins" ? "plugins/" : (targetRoot == "game-root" ? "game-root/" : "local-root/")) + targetRel;
        const std::filesystem::path dstPath = payloadDir / Utils::Utf8ToWide(payloadRel);
        std::filesystem::create_directories(dstPath.parent_path(), ec);
        if (ec) {
            outError = "Failed creating staged payload directory";
            return false;
        }
        {
            std::ofstream out(dstPath, std::ios::binary | std::ios::trunc);
            if (!out) {
                outError = "Cannot write extracted payload file: " + payloadRel;
                return false;
            }
            if (!plain.empty()) {
                out.write(reinterpret_cast<const char*>(plain.data()), static_cast<std::streamsize>(plain.size()));
            }
            out.flush();
            if (!out.good()) {
                outError = "Failed flushing extracted payload file: " + payloadRel;
                return false;
            }
        }

        ExtractedFile ef;
        ef.targetRoot = std::move(targetRoot);
        ef.relativeTargetPath = std::move(targetRel);
        ef.payloadRelPath = payloadRel;
        ef.sha256 = Crypto::ComputeSha256Hex(plain.data(), plain.size());
        ef.sizeBytes = plain.size();
        outFiles.push_back(std::move(ef));
    }

    if (outFiles.empty()) {
        outError = "ZIP archive produced no installable files";
        return false;
    }
    if (!sawEntryDll) {
        outError = "ZIP archive does not contain expected entry DLL: " + std::string(expectedEntryDll);
        return false;
    }
    return true;
}

} // namespace GakuMarket::Zip
