// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

namespace GakuMarket::SemVer {

struct Version {
    uint32_t major{0};
    uint32_t minor{0};
    uint32_t patch{0};
    std::vector<std::string> prerelease;
    std::string build;
    bool valid{false};

    bool IsPrerelease() const noexcept { return !prerelease.empty(); }
};

Version Parse(std::string_view text);
int Compare(const Version& a, const Version& b);
bool Satisfies(const Version& version, std::string_view rangeExpr);
bool Satisfies(std::string_view versionStr, std::string_view rangeExpr);

} // namespace GakuMarket::SemVer
