// SPDX-License-Identifier: MIT
#pragma once

#include <windows.h>
#include <algorithm>
#include <cctype>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <string_view>

namespace GakuMarket::Utils {

inline std::wstring Utf8ToWide(std::string_view utf8) {
    if (utf8.empty()) return {};
    const int chars = MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), nullptr, 0);
    if (chars <= 0) return {};
    std::wstring out(static_cast<size_t>(chars), L'\0');
    MultiByteToWideChar(
        CP_UTF8, 0, utf8.data(), static_cast<int>(utf8.size()), out.data(), chars);
    return out;
}

inline std::string WideToUtf8(std::wstring_view wide) {
    if (wide.empty()) return {};
    const int bytes = WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
        nullptr, 0, nullptr, nullptr);
    if (bytes <= 0) return {};
    std::string out(static_cast<size_t>(bytes), '\0');
    WideCharToMultiByte(
        CP_UTF8, 0, wide.data(), static_cast<int>(wide.size()),
        out.data(), bytes, nullptr, nullptr);
    return out;
}

inline std::string ToLowerAscii(std::string_view s) {
    std::string out(s);
    for (char& ch : out) {
        ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
    }
    return out;
}

inline bool IEqualsAscii(std::string_view a, std::string_view b) {
    if (a.size() != b.size()) return false;
    for (size_t i = 0; i < a.size(); ++i) {
        if (std::tolower(static_cast<unsigned char>(a[i])) !=
            std::tolower(static_cast<unsigned char>(b[i]))) {
            return false;
        }
    }
    return true;
}

inline bool StartsWithAsciiIgnoreCase(std::string_view text, std::string_view prefix) {
    if (text.size() < prefix.size()) return false;
    return IEqualsAscii(text.substr(0, prefix.size()), prefix);
}

inline std::string_view TrimAsciiView(std::string_view s) {
    size_t start = 0;
    while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
    size_t end = s.size();
    while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
    return s.substr(start, end - start);
}

inline std::string TrimAscii(std::string_view s) {
    return std::string(TrimAsciiView(s));
}

inline std::string CurrentUtcIso8601() {
    SYSTEMTIME st{};
    GetSystemTime(&st);
    char buf[40]{};
    std::snprintf(buf, sizeof(buf), "%04u-%02u-%02uT%02u:%02u:%02uZ",
        st.wYear, st.wMonth, st.wDay, st.wHour, st.wMinute, st.wSecond);
    return buf;
}

inline bool IsReservedWindowsName(std::string_view segment) {
    const size_t dot = segment.find('.');
    const std::string stem = ToLowerAscii(
        dot == std::string_view::npos ? segment : segment.substr(0, dot));
    static constexpr const char* kReserved[] = {
        "con", "prn", "aux", "nul",
        "com1", "com2", "com3", "com4", "com5", "com6", "com7", "com8", "com9",
        "lpt1", "lpt2", "lpt3", "lpt4", "lpt5", "lpt6", "lpt7", "lpt8", "lpt9"
    };
    for (const char* name : kReserved) {
        if (stem == name) return true;
    }
    return false;
}

inline bool ValidateSafeRelativePath(std::string_view relPath, std::string& outError) {
    outError.clear();
    if (relPath.empty() || relPath.size() > 512) {
        outError = "Path is empty or too long";
        return false;
    }
    if (relPath.front() == '/' || relPath.front() == '\\') {
        outError = "Path must be relative";
        return false;
    }
    for (char ch : relPath) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if (u < 0x20 || ch == ':' || ch == '*' || ch == '?' || ch == '"' ||
            ch == '<' || ch == '>' || ch == '|') {
            outError = "Path contains illegal character";
            return false;
        }
    }
    size_t pos = 0;
    while (pos <= relPath.size()) {
        const size_t next = relPath.find_first_of("/\\", pos);
        const std::string_view seg = next == std::string_view::npos
            ? relPath.substr(pos)
            : relPath.substr(pos, next - pos);
        if (seg.empty() || seg == "." || seg == "..") {
            outError = "Path contains empty or traversal segment";
            return false;
        }
        if (seg.back() == ' ' || seg.back() == '.') {
            outError = "Path segment ends with space or dot";
            return false;
        }
        if (IsReservedWindowsName(seg)) {
            outError = "Path uses reserved Windows device name";
            return false;
        }
        if (next == std::string_view::npos) break;
        pos = next + 1;
    }
    return true;
}

inline bool IsValidDllFilenameOnly(std::string_view name) {
    if (name.empty() || name.size() > 255) return false;
    if (name.find('/') != std::string_view::npos ||
        name.find('\\') != std::string_view::npos ||
        name.find(':') != std::string_view::npos) {
        return false;
    }
    if (name == "." || name == ".." || IsReservedWindowsName(name)) return false;
    return name.size() > 4 && IEqualsAscii(name.substr(name.size() - 4), ".dll");
}

inline bool IsValidPluginId(std::string_view id) {
    if (id.size() < 2 || id.size() > 64) return false;
    auto isStart = [](char c) {
        return (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9');
    };
    auto isRest = [&](char c) {
        return isStart(c) || c == '.' || c == '_' || c == '-';
    };
    if (!isStart(id.front())) return false;
    for (size_t i = 1; i < id.size(); ++i) {
        if (!isRest(id[i])) return false;
    }
    if (id.find("..") != std::string_view::npos) return false;
    if (id.back() == '.') return false;
    return true;
}

inline bool ReadTextFile(const std::filesystem::path& path, std::string& outText, std::string& outError) {
    outText.clear();
    outError.clear();
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        outError = "Cannot open file: " + WideToUtf8(path.wstring());
        return false;
    }
    outText.assign((std::istreambuf_iterator<char>(in)), std::istreambuf_iterator<char>());
    if (in.bad()) {
        outError = "Read error on file: " + WideToUtf8(path.wstring());
        return false;
    }
    return true;
}

inline bool WriteTextAtomic(const std::filesystem::path& dst, std::string_view text, std::string& outError) {
    outError.clear();
    std::error_code ec;
    std::filesystem::create_directories(dst.parent_path(), ec);
    if (ec) {
        outError = "Cannot create directory for " + WideToUtf8(dst.wstring());
        return false;
    }
    const std::filesystem::path tmp(dst.wstring() + L".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            outError = "Cannot open temp file " + WideToUtf8(tmp.wstring());
            return false;
        }
        out.write(text.data(), static_cast<std::streamsize>(text.size()));
        out.flush();
        if (!out.good()) {
            outError = "Failed writing temp file " + WideToUtf8(tmp.wstring());
            return false;
        }
    }
    if (!MoveFileExW(tmp.c_str(), dst.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        const DWORD err = GetLastError();
        std::filesystem::remove(tmp, ec);
        outError = "MoveFileExW failed for " + WideToUtf8(dst.wstring()) +
            " (Win32=" + std::to_string(err) + ")";
        return false;
    }
    return true;
}

inline bool IsReparsePoint(const std::filesystem::path& p) {
    const DWORD attrs = GetFileAttributesW(p.c_str());
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_REPARSE_POINT) != 0;
}

inline std::string Base64Encode(const uint8_t* data, size_t size) {
    static constexpr char kAlphabet[] =
        "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
    std::string out;
    out.reserve(((size + 2) / 3) * 4);
    for (size_t i = 0; i < size; i += 3) {
        const uint32_t b0 = data[i];
        const uint32_t b1 = (i + 1 < size) ? data[i + 1] : 0u;
        const uint32_t b2 = (i + 2 < size) ? data[i + 2] : 0u;
        const uint32_t triple = (b0 << 16) | (b1 << 8) | b2;
        out.push_back(kAlphabet[(triple >> 18) & 0x3Fu]);
        out.push_back(kAlphabet[(triple >> 12) & 0x3Fu]);
        out.push_back((i + 1 < size) ? kAlphabet[(triple >> 6) & 0x3Fu] : '=');
        out.push_back((i + 2 < size) ? kAlphabet[triple & 0x3Fu] : '=');
    }
    return out;
}

} // namespace GakuMarket::Utils
