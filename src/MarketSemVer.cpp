// SPDX-License-Identifier: MIT
#include "MarketSemVer.hpp"
#include "MarketUtils.hpp"

#include <cctype>
#include <cstdlib>

namespace GakuMarket::SemVer {
namespace {

bool ParseUint(std::string_view s, uint32_t& out) {
    if (s.empty()) return false;
    if (s.size() > 1 && s.front() == '0') return false;
    uint64_t val = 0;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
        val = val * 10 + static_cast<uint64_t>(c - '0');
        if (val > 0xFFFFFFFFull) return false;
    }
    out = static_cast<uint32_t>(val);
    return true;
}

bool IsNumericIdent(std::string_view s) {
    if (s.empty()) return false;
    for (char c : s) {
        if (c < '0' || c > '9') return false;
    }
    return true;
}

int CompareIdent(std::string_view a, std::string_view b) {
    const bool na = IsNumericIdent(a);
    const bool nb = IsNumericIdent(b);
    if (na && nb) {
        uint64_t va = std::strtoull(std::string(a).c_str(), nullptr, 10);
        uint64_t vb = std::strtoull(std::string(b).c_str(), nullptr, 10);
        if (va < vb) return -1;
        if (va > vb) return 1;
        return 0;
    }
    if (na != nb) return na ? -1 : 1; // numeric < non-numeric per SemVer 2.0.0
    if (a < b) return -1;
    if (a > b) return 1;
    return 0;
}

bool MatchSingleComparator(const Version& v, std::string_view comp) {
    comp = Utils::TrimAsciiView(comp);
    if (comp.empty() || comp == "*") return true;

    auto parseCore = [](std::string_view s) {
        // Strip leading 'v' if present and parse relaxed or strict version.
        if (!s.empty() && (s.front() == 'v' || s.front() == 'V')) s.remove_prefix(1);
        return Parse(s);
    };

    if (comp.rfind(">=", 0) == 0) {
        Version t = parseCore(comp.substr(2));
        return t.valid && Compare(v, t) >= 0;
    }
    if (comp.rfind("<=", 0) == 0) {
        Version t = parseCore(comp.substr(2));
        return t.valid && Compare(v, t) <= 0;
    }
    if (comp.front() == '>') {
        Version t = parseCore(comp.substr(1));
        return t.valid && Compare(v, t) > 0;
    }
    if (comp.front() == '<') {
        Version t = parseCore(comp.substr(1));
        return t.valid && Compare(v, t) < 0;
    }
    if (comp.front() == '=') {
        Version t = parseCore(comp.substr(1));
        return t.valid && Compare(v, t) == 0;
    }
    if (comp.front() == '^') {
        Version low = parseCore(comp.substr(1));
        if (!low.valid) return false;
        if (Compare(v, low) < 0) return false;
        Version high{};
        high.valid = true;
        if (low.major > 0) {
            high.major = low.major + 1;
        } else if (low.minor > 0) {
            high.minor = low.minor + 1;
        } else {
            high.patch = low.patch + 1;
        }
        if (v.IsPrerelease() && !low.IsPrerelease()) {
            // Prerelease only matches same major.minor.patch tuple unless range specifies prerelease.
            if (v.major != low.major || v.minor != low.minor || v.patch != low.patch) return false;
        }
        return Compare(v, high) < 0;
    }
    if (comp.front() == '~') {
        Version low = parseCore(comp.substr(1));
        if (!low.valid) return false;
        if (Compare(v, low) < 0) return false;
        Version high{};
        high.valid = true;
        high.major = low.major;
        high.minor = low.minor + 1;
        if (v.IsPrerelease() && !low.IsPrerelease()) {
            if (v.major != low.major || v.minor != low.minor || v.patch != low.patch) return false;
        }
        return Compare(v, high) < 0;
    }

    // Bare version string in minLoaderVersion / range: treat as >=version per GakuPluginMetadata.h
    Version t = parseCore(comp);
    if (!t.valid) return false;
    return Compare(v, t) >= 0;
}

bool MatchAndClause(const Version& v, std::string_view clause) {
    size_t i = 0;
    bool anyToken = false;
    while (i < clause.size()) {
        while (i < clause.size() && std::isspace(static_cast<unsigned char>(clause[i]))) ++i;
        if (i >= clause.size()) break;
        size_t start = i;
        while (i < clause.size() && !std::isspace(static_cast<unsigned char>(clause[i]))) ++i;
        std::string_view tok = clause.substr(start, i - start);
        // Handle space between operator and version, e.g. ">= 1.0.0"
        if ((tok == ">=" || tok == "<=" || tok == ">" || tok == "<" || tok == "=") && i < clause.size()) {
            while (i < clause.size() && std::isspace(static_cast<unsigned char>(clause[i]))) ++i;
            size_t vEnd = i;
            while (vEnd < clause.size() && !std::isspace(static_cast<unsigned char>(clause[vEnd]))) ++vEnd;
            std::string merged = std::string(tok) + std::string(clause.substr(i, vEnd - i));
            i = vEnd;
            anyToken = true;
            if (!MatchSingleComparator(v, merged)) return false;
            continue;
        }
        anyToken = true;
        if (!MatchSingleComparator(v, tok)) return false;
    }
    return anyToken;
}

} // namespace

Version Parse(std::string_view text) {
    Version v;
    text = Utils::TrimAsciiView(text);
    if (text.empty()) return v;
    if (!text.empty() && (text.front() == 'v' || text.front() == 'V')) {
        text.remove_prefix(1);
    }

    const size_t plusPos = text.find('+');
    if (plusPos != std::string_view::npos) {
        v.build = std::string(text.substr(plusPos + 1));
        text = text.substr(0, plusPos);
    }

    const size_t dashPos = text.find('-');
    std::string_view core = text;
    std::string_view pre;
    if (dashPos != std::string_view::npos) {
        core = text.substr(0, dashPos);
        pre = text.substr(dashPos + 1);
        if (pre.empty()) return v;
    }

    const size_t dot1 = core.find('.');
    if (dot1 == std::string_view::npos) return v;
    const size_t dot2 = core.find('.', dot1 + 1);
    if (dot2 == std::string_view::npos) return v;
    if (core.find('.', dot2 + 1) != std::string_view::npos) return v;

    if (!ParseUint(core.substr(0, dot1), v.major)) return v;
    if (!ParseUint(core.substr(dot1 + 1, dot2 - dot1 - 1), v.minor)) return v;
    if (!ParseUint(core.substr(dot2 + 1), v.patch)) return v;

    if (!pre.empty()) {
        size_t pos = 0;
        while (pos <= pre.size()) {
            const size_t next = pre.find('.', pos);
            const std::string_view seg = next == std::string_view::npos
                ? pre.substr(pos)
                : pre.substr(pos, next - pos);
            if (seg.empty()) return Version{};
            for (char c : seg) {
                if (!std::isalnum(static_cast<unsigned char>(c)) && c != '-') return Version{};
            }
            v.prerelease.emplace_back(seg);
            if (next == std::string_view::npos) break;
            pos = next + 1;
        }
    }

    v.valid = true;
    return v;
}

int Compare(const Version& a, const Version& b) {
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;

    const bool ap = !a.prerelease.empty();
    const bool bp = !b.prerelease.empty();
    if (!ap && !bp) return 0;
    if (ap && !bp) return -1;
    if (!ap && bp) return 1;

    const size_t n = (std::min)(a.prerelease.size(), b.prerelease.size());
    for (size_t i = 0; i < n; ++i) {
        const int c = CompareIdent(a.prerelease[i], b.prerelease[i]);
        if (c != 0) return c;
    }
    if (a.prerelease.size() < b.prerelease.size()) return -1;
    if (a.prerelease.size() > b.prerelease.size()) return 1;
    return 0;
}

bool Satisfies(const Version& version, std::string_view rangeExpr) {
    if (!version.valid) return false;
    const std::string trimmed = Utils::TrimAscii(rangeExpr);
    if (trimmed.empty() || trimmed == "*") return true;

    // Split by "||" OR clauses
    size_t pos = 0;
    while (pos <= trimmed.size()) {
        const size_t orPos = trimmed.find("||", pos);
        const std::string_view clause = orPos == std::string::npos
            ? std::string_view(trimmed).substr(pos)
            : std::string_view(trimmed).substr(pos, orPos - pos);
        if (MatchAndClause(version, clause)) return true;
        if (orPos == std::string_view::npos) break;
        pos = orPos + 2;
    }
    return false;
}

bool Satisfies(std::string_view versionStr, std::string_view rangeExpr) {
    const Version v = Parse(versionStr);
    return Satisfies(v, rangeExpr);
}

} // namespace GakuMarket::SemVer
