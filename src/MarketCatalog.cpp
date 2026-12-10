// SPDX-License-Identifier: MIT
#include "MarketCatalog.hpp"
#include "MarketCrypto.hpp"
#include "MarketSemVer.hpp"
#include "MarketUtils.hpp"
#include "MarketZip.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <ctime>
#include <iomanip>
#include <set>
#include <sstream>
#include <unordered_set>

namespace GakuMarket::Catalog {
namespace {

using json = nlohmann::json;

bool ParseIso8601UtcEpoch(const std::string& iso, uint64_t& outEpochSec) {
    if (iso.size() < 19) return false;
    std::tm tm{};
    std::istringstream iss(iso.substr(0, 19));
    iss >> std::get_time(&tm, "%Y-%m-%dT%H:%M:%S");
    if (iss.fail()) return false;
#if defined(_WIN32)
    const time_t t = _mkgmtime(&tm);
#else
    const time_t t = timegm(&tm);
#endif
    if (t < 0) return false;
    outEpochSec = static_cast<uint64_t>(t);
    return true;
}

std::string_view StripUtf8BomView(std::string_view text) {
    if (text.size() >= 3 &&
        static_cast<unsigned char>(text[0]) == 0xEF &&
        static_cast<unsigned char>(text[1]) == 0xBB &&
        static_cast<unsigned char>(text[2]) == 0xBF) {
        return text.substr(3);
    }
    return text;
}

json ParseJsonUtf8(std::string_view text) {
    const auto clean = StripUtf8BomView(text);
    return json::parse(clean.begin(), clean.end());
}

struct RepoHostSpec {
    std::string host;     // "github.com" | "gitee.com"
    std::string fullName; // owner/repo
};

RepoHostSpec ExtractRepoSpecFromUrl(std::string_view url) {
    RepoHostSpec out;
    std::string_view rest;
    if (Utils::StartsWithAsciiIgnoreCase(url, "https://github.com/")) {
        out.host = "github.com";
        rest = url.substr(std::string_view("https://github.com/").size());
    } else if (Utils::StartsWithAsciiIgnoreCase(url, "http://github.com/")) {
        out.host = "github.com";
        rest = url.substr(std::string_view("http://github.com/").size());
    } else if (Utils::StartsWithAsciiIgnoreCase(url, "https://gitee.com/")) {
        out.host = "gitee.com";
        rest = url.substr(std::string_view("https://gitee.com/").size());
    } else if (Utils::StartsWithAsciiIgnoreCase(url, "http://gitee.com/")) {
        out.host = "gitee.com";
        rest = url.substr(std::string_view("http://gitee.com/").size());
    } else {
        return out;
    }
    const size_t s1 = rest.find('/');
    if (s1 == std::string_view::npos || s1 == 0) return {};
    const size_t s2 = rest.find_first_of("/?#", s1 + 1);
    std::string_view repo = (s2 == std::string_view::npos)
        ? rest.substr(s1 + 1)
        : rest.substr(s1 + 1, s2 - s1 - 1);
    if (repo.size() > 4 && Utils::IEqualsAscii(repo.substr(repo.size() - 4), ".git")) {
        repo = repo.substr(0, repo.size() - 4);
    }
    if (repo.empty()) return {};
    out.fullName = std::string(rest.substr(0, s1)) + "/" + std::string(repo);
    return out;
}

std::string ExtractRepoFullNameFromUrl(std::string_view url) {
    return ExtractRepoSpecFromUrl(url).fullName;
}

std::string ExtractRepoHostLower(std::string_view url) {
    return ExtractRepoSpecFromUrl(url).host;
}

std::string BuildRepoHostBaseUrl(std::string_view urlOrProviderHint) {
    if (Utils::IEqualsAscii(urlOrProviderHint, "gitee-releases") ||
        ExtractRepoHostLower(urlOrProviderHint) == "gitee.com") {
        return "https://gitee.com";
    }
    return "https://github.com";
}

std::string BuildRepoRawFileUrl(
    std::string_view repoUrlHint,
    const std::string& repoFullName,
    const std::string& branch,
    std::string_view relPath) {
    if (repoFullName.empty()) return {};
    std::string pathErr;
    if (!Utils::ValidateSafeRelativePath(relPath, pathErr)) return {};
    std::string cleanPath(relPath);
    for (char& ch : cleanPath) {
        if (ch == '\\') ch = '/';
    }
    const std::string effBranch = branch.empty() ? "main" : branch;
    if (ExtractRepoHostLower(repoUrlHint) == "gitee.com") {
        return "https://gitee.com/" + repoFullName + "/raw/" + effBranch + "/" + cleanPath;
    }
    return "https://raw.githubusercontent.com/" + repoFullName + "/" + effBranch + "/" + cleanPath;
}

std::string RepoNameOnlyFromFullName(std::string_view repoFullName) {
    const size_t slash = repoFullName.find('/');
    if (slash == std::string_view::npos || slash + 1 >= repoFullName.size()) {
        return std::string(repoFullName);
    }
    return std::string(repoFullName.substr(slash + 1));
}

std::string SanitizeToValidPluginId(std::string_view raw) {
    std::string cleaned;
    cleaned.reserve(raw.size());
    bool prevDot = false;
    for (char ch : raw) {
        const unsigned char u = static_cast<unsigned char>(ch);
        if ((u >= 'a' && u <= 'z') || (u >= '0' && u <= '9')) {
            cleaned.push_back(ch);
            prevDot = false;
        } else if (u >= 'A' && u <= 'Z') {
            cleaned.push_back(static_cast<char>(u - 'A' + 'a'));
            prevDot = false;
        } else if (ch == '/' || ch == '\\' || ch == '.') {
            if (!cleaned.empty() && !prevDot) {
                cleaned.push_back('.');
                prevDot = true;
            }
        } else if (ch == '_' || ch == '-') {
            cleaned.push_back(ch);
            prevDot = false;
        } else {
            if (!cleaned.empty() && cleaned.back() != '-' && cleaned.back() != '.') {
                cleaned.push_back('-');
                prevDot = false;
            }
        }
    }
    while (!cleaned.empty() && !((cleaned.front() >= 'a' && cleaned.front() <= 'z') ||
                                  (cleaned.front() >= '0' && cleaned.front() <= '9'))) {
        cleaned.erase(cleaned.begin());
    }
    while (!cleaned.empty() && cleaned.back() == '.') {
        cleaned.pop_back();
    }
    if (cleaned.size() > 64) {
        cleaned.resize(64);
        while (!cleaned.empty() && cleaned.back() == '.') {
            cleaned.pop_back();
        }
    }
    if (cleaned.empty()) {
        return "github.plugin";
    }
    if (cleaned.size() == 1) {
        cleaned += "-plugin";
    }
    if (!Utils::IsValidPluginId(cleaned)) {
        return "github.plugin";
    }
    return cleaned;
}

std::string NormalizeReadmeLangKey(std::string_view raw) {
    const std::string lower = Utils::ToLowerAscii(Utils::TrimAsciiView(raw));
    if (lower.empty()) return {};
    if (lower == "zh-cn" || lower == "zh-hans" || lower == "zh" || lower == "zh_cn") return "zh-CN";
    if (lower == "zh-tw" || lower == "zh-hant" || lower == "zh-hk" || lower == "zh_tw") return "zh-TW";
    if (lower == "ja" || lower == "ja-jp") return "ja";
    if (lower == "en" || lower == "en-us" || lower == "en-gb") return "en";
    if (lower == "default") return "default";
    return std::string(Utils::TrimAsciiView(raw));
}

std::string NormalizeRepoKey(std::string_view repoFullName, std::string_view repositoryUrl) {
    std::string raw(repoFullName);
    if (raw.empty() && !repositoryUrl.empty()) {
        raw = ExtractRepoFullNameFromUrl(repositoryUrl);
    }
    return Utils::ToLowerAscii(Utils::TrimAsciiView(raw));
}

bool AreSameRepoIdentity(
    std::string_view repoA,
    std::string_view urlA,
    std::string_view repoB,
    std::string_view urlB) {
    const std::string keyA = NormalizeRepoKey(repoA, urlA);
    const std::string keyB = NormalizeRepoKey(repoB, urlB);
    if (keyA.empty() || keyB.empty()) return false;
    if (keyA != keyB) return false;
    const std::string hostA = ExtractRepoHostLower(urlA);
    const std::string hostB = ExtractRepoHostLower(urlB);
    if (!hostA.empty() && !hostB.empty() && hostA != hostB) {
        return false;
    }
    return true;
}

std::string MaxIso8601Utc(const std::string& a, const std::string& b) {
    if (a.empty()) return b;
    if (b.empty()) return a;
    uint64_t ea = 0, eb = 0;
    const bool va = ParseIso8601UtcEpoch(a, ea);
    const bool vb = ParseIso8601UtcEpoch(b, eb);
    if (va && vb) return (ea >= eb) ? a : b;
    if (va) return a;
    if (vb) return b;
    return (a >= b) ? a : b;
}

int CompareIso8601UtcDesc(const std::string& a, const std::string& b) {
    if (a == b) return 0;
    uint64_t ea = 0, eb = 0;
    const bool va = ParseIso8601UtcEpoch(a, ea);
    const bool vb = ParseIso8601UtcEpoch(b, eb);
    if (va && vb) {
        if (ea > eb) return -1;
        if (ea < eb) return 1;
        return 0;
    }
    if (va != vb) return va ? -1 : 1;
    if (a.empty() != b.empty()) return a.empty() ? 1 : -1;
    return (a > b) ? -1 : 1;
}

std::optional<UpstreamInfo> ParseUpstreamObj(const json& u) {
    if (!u.is_object()) return std::nullopt;
    UpstreamInfo info;
    info.repositoryUrl = u.value("repository", u.value("repositoryUrl", ""));
    info.relationship = u.value("relationship", "");
    info.baseVersion = u.value("baseVersion", "");
    if (u.contains("authors") && u["authors"].is_array()) {
        for (const auto& a : u["authors"]) {
            if (a.is_string() && !a.get_ref<const std::string&>().empty()) {
                info.authors.push_back(a.get<std::string>());
            }
        }
    }
    if (!info.Present()) return std::nullopt;
    return info;
}

std::string ResolveIconRawUrl(
    const std::string& iconPathOrUrl,
    const std::string& repoFullName,
    const std::string& defaultBranch,
    std::string_view repoUrlHint = {}) {
    if (iconPathOrUrl.empty()) return {};
    if (Utils::StartsWithAsciiIgnoreCase(iconPathOrUrl, "https://")) {
        return iconPathOrUrl;
    }
    return BuildRepoRawFileUrl(repoUrlHint, repoFullName, defaultBranch, iconPathOrUrl);
}

OwnerProfile ParseOwnerObj(const json& o) {
    OwnerProfile p;
    if (!o.is_object()) return p;
    p.login = o.value("login", "");
    p.displayName = o.value("displayName", o.value("name", ""));
    p.avatarUrl = o.value("avatarUrl", o.value("avatar_url", ""));
    p.profileUrl = o.value("profileUrl", o.value("html_url", ""));
    return p;
}

std::optional<uint32_t> ParseOptionalRevision(const json& obj, const char* key = "revision") {
    if (!obj.is_object() || !obj.contains(key)) return std::nullopt;
    const auto& v = obj[key];
    if (v.is_null()) return std::nullopt;
    if (v.is_number_unsigned()) {
        const uint64_t val = v.get<uint64_t>();
        if (val <= 0xFFFFFFFFull) return static_cast<uint32_t>(val);
        return std::nullopt;
    }
    if (v.is_number_integer()) {
        const int64_t val = v.get<int64_t>();
        if (val >= 0 && val <= static_cast<int64_t>(0xFFFFFFFFull)) {
            return static_cast<uint32_t>(val);
        }
    }
    return std::nullopt;
}

json OptionalRevisionToJson(const std::optional<uint32_t>& rev) {
    return rev.has_value() ? json(*rev) : json(nullptr);
}

std::optional<uint32_t> ParseGakuDerivedRevision(std::string_view versionOrTag) {
    const size_t plusPos = versionOrTag.find('+');
    if (plusPos == std::string_view::npos || plusPos + 1 >= versionOrTag.size()) {
        return std::nullopt;
    }
    const std::string_view build = versionOrTag.substr(plusPos + 1);
    std::vector<std::string_view> parts;
    size_t pos = 0;
    while (pos <= build.size()) {
        const size_t dot = build.find('.', pos);
        if (dot == std::string_view::npos) {
            parts.push_back(build.substr(pos));
            break;
        }
        parts.push_back(build.substr(pos, dot - pos));
        pos = dot + 1;
    }
    for (size_t i = 0; i + 1 < parts.size(); ++i) {
        if (!Utils::IEqualsAscii(parts[i], "gaku")) continue;
        const std::string_view numStr = parts[i + 1];
        if (numStr.empty()) return std::nullopt;
        uint64_t val = 0;
        for (char c : numStr) {
            if (c < '0' || c > '9') {
                val = 0x100000000ull;
                break;
            }
            val = val * 10 + static_cast<uint64_t>(c - '0');
            if (val > 0xFFFFFFFFull) break;
        }
        if (val <= 0xFFFFFFFFull) {
            return static_cast<uint32_t>(val);
        }
        return std::nullopt;
    }
    return std::nullopt;
}

bool UsesGakuDerivedRevisionConvention(
    const PluginManifest& m,
    const ProvenanceSource* src = nullptr) {
    if (m.upstream.has_value() && m.upstream->Present()) return true;
    if (!m.maintainers.empty()) return true;
    if (m.revision.has_value()) return true;
    if (src && src->upstream.has_value() && src->upstream->Present()) return true;
    return false;
}

void ApplyRevisionDerivationAndCheckConsistency(
    const PluginManifest& m,
    const ProvenanceSource* src,
    std::string_view versionOrTag,
    std::optional<uint32_t>& inOutRevision,
    std::vector<std::string>* outWarnings,
    std::string_view contextLabel) {
    if (!UsesGakuDerivedRevisionConvention(m, src)) return;
    const auto derived = ParseGakuDerivedRevision(versionOrTag);
    if (!derived.has_value()) return;
    if (inOutRevision.has_value()) {
        if (*inOutRevision != *derived && outWarnings) {
            outWarnings->push_back(
                std::string("Metadata revision mismatch for ") + m.id +
                " (" + std::string(contextLabel) + "): explicit revision=" +
                std::to_string(*inOutRevision) + ", derived +gaku." +
                std::to_string(*derived));
        }
        return;
    }
    inOutRevision = derived;
}

bool ValidateManifestObj(const json& obj, PluginManifest& m, std::string& outError);

std::optional<bool> ReadPublishedReleaseFlag(const json& obj) {
    const auto value = obj.find("hasPublishedRelease");
    return value != obj.end() && value->is_boolean() ? std::optional{value->get<bool>()} : std::nullopt;
}

std::optional<bool> InspectPublishedReleases(const json& releases) {
    if (!releases.is_array()) return std::nullopt;
    return std::ranges::any_of(releases, [](const json& release) {
        return release.is_object() && !release.value("draft", false) &&
            !release.value("tag_name", "").empty();
    });
}

std::optional<bool> InspectReleaseAtomFeed(std::string_view body) {
    // GitHub's release feed is available when the unauthenticated REST quota is exhausted.
    if (body.find("<feed xmlns=\"http://www.w3.org/2005/Atom\"") == std::string_view::npos ||
        body.find("</feed>") == std::string_view::npos) return std::nullopt;
    return body.find("<entry>") != std::string_view::npos;
}

ReleaseAssetInfo ParseReleaseObj(const json& r) {
    ReleaseAssetInfo info;
    info.releaseTag = r.value("releaseTag", r.value("tag_name", r.value("tag", "")));
    info.version = r.value("version", info.releaseTag);
    if (!info.version.empty() && (info.version.front() == 'v' || info.version.front() == 'V')) {
        info.version.erase(info.version.begin());
    }
    info.revision = ParseOptionalRevision(r, "revision");
    info.prerelease = r.value("prerelease", false);
    info.publishedAtUtc = r.value("publishedAtUtc", r.value("published_at", r.value("created_at", "")));
    info.downloadUrl = r.value("downloadUrl", r.value("browser_download_url", ""));
    info.assetName = r.value("assetName", r.value("name", ""));
    info.sha256 = Utils::ToLowerAscii(r.value("sha256", ""));
    info.checksumUrl = r.value("checksumUrl", "");
    info.releaseNotes = r.value("releaseNotes", r.value("body", ""));
    info.sizeBytes = r.value("sizeBytes", r.value("size", uint64_t{0}));
    if (r.contains("manifest") && r["manifest"].is_object()) {
        PluginManifest relMan;
        std::string mErr;
        if (ValidateManifestObj(r["manifest"], relMan, mErr)) {
            info.releaseManifest = std::move(relMan);
        }
    }
    return info;
}

std::vector<ReleaseAssetInfo> ParseGithubReleasesArray(
    const json& relArr,
    const PluginManifest& manifest,
    const ProvenanceSource* src = nullptr,
    std::vector<std::string>* outWarnings = nullptr) {
    std::vector<ReleaseAssetInfo> out;
    if (!relArr.is_array()) return out;
    for (const auto& rel : relArr) {
        if (!rel.is_object() || rel.value("draft", false)) continue;
        const std::string tagName = rel.value("tag_name", "");
        std::string version = tagName;
        if (!version.empty() && (version.front() == 'v' || version.front() == 'V')) {
            version.erase(version.begin());
        }
        if (version.empty()) continue;
        const bool isPre = rel.value("prerelease", false);
        const std::string pattern = isPre && !manifest.release.prereleaseAssetPattern.empty()
            ? manifest.release.prereleaseAssetPattern
            : manifest.release.assetPattern;

        if (!rel.contains("assets") || !rel["assets"].is_array()) continue;
        std::string zipUrl, zipName, zipDigest, checksumUrl;
        uint64_t zipSize = 0;

        for (const auto& asset : rel["assets"]) {
            if (!asset.is_object()) continue;
            const std::string aName = asset.value("name", "");
            const std::string aUrl = asset.value("browser_download_url", "");
            if (aName.empty() || aUrl.empty()) continue;
            // Skip platform-generated source code archives (especially Gitee /archive/refs/tags/*.zip)
            const std::string aUrlLower = Utils::ToLowerAscii(aUrl);
            if (aUrlLower.find("/archive/refs/") != std::string::npos ||
                aUrlLower.find("/repository/archive/") != std::string::npos) {
                continue;
            }

            if (!manifest.release.checksumAsset.empty() && aName == manifest.release.checksumAsset) {
                checksumUrl = aUrl;
            }
            const auto containsAio = [](std::string_view text) {
                return Utils::ToLowerAscii(text).find("all-in-one") != std::string::npos;
            };
            const bool isZip = aName.size() > 4 &&
                Utils::IEqualsAscii(aName.substr(aName.size() - 4), ".zip");
            if (isZip && (pattern.empty() || WildcardMatchAscii(pattern, aName))) {
                const bool patternWantsAio = containsAio(pattern);
                const bool prevIsAio = !zipName.empty() && containsAio(zipName);
                const bool candIsAio = containsAio(aName);
                if (zipUrl.empty() || (!patternWantsAio && prevIsAio && !candIsAio)) {
                    zipUrl = aUrl;
                    zipName = aName;
                    zipSize = asset.value("size", uint64_t{0});
                    zipDigest.clear();
                    std::string digest = asset.value("digest", "");
                    if (Utils::StartsWithAsciiIgnoreCase(digest, "sha256:")) {
                        zipDigest = Utils::ToLowerAscii(digest.substr(7));
                    }
                }
            }
        }
        if (!zipUrl.empty()) {
            ReleaseAssetInfo info;
            info.version = version;
            info.releaseTag = tagName;
            info.revision = ParseOptionalRevision(rel, "revision");
            ApplyRevisionDerivationAndCheckConsistency(
                manifest, src, tagName, info.revision, outWarnings, tagName);
            info.prerelease = isPre;
            info.publishedAtUtc = rel.value("published_at", rel.value("created_at", ""));
            info.downloadUrl = zipUrl;
            info.assetName = zipName;
            info.sha256 = zipDigest;
            info.checksumUrl = checksumUrl;
            info.releaseNotes = rel.value("body", "");
            info.sizeBytes = zipSize;
            out.push_back(std::move(info));
        }
    }
    return out;
}

bool ValidateManifestObj(const json& obj, PluginManifest& m, std::string& outError) {
    if (!obj.is_object()) {
        outError = "Manifest must be a JSON object";
        return false;
    }
    m = {};
    m.schema = obj.value("schema", "");
    if (m.schema != "gakuloader-plugin/1") {
        outError = "Manifest schema must be 'gakuloader-plugin/1'";
        return false;
    }
    m.id = obj.value("id", "");
    if (!Utils::IsValidPluginId(m.id)) {
        outError = "Invalid plugin id: " + m.id;
        return false;
    }
    m.kind = obj.value("kind", "plugin");
    if (m.kind != "plugin" && m.kind != "system-plugin" && m.kind != "loader" && m.kind != "component") {
        outError = "Unsupported manifest kind: " + m.kind;
        return false;
    }
    m.systemPlugin = (m.kind == "component") ? false : obj.value("systemPlugin", m.kind == "system-plugin");
    m.name = obj.value("name", m.id);
    if (obj.contains("localizedNames") && obj["localizedNames"].is_object()) {
        for (const auto& [k, v] : obj["localizedNames"].items()) {
            if (v.is_string()) m.localizedNames[k] = v.get<std::string>();
        }
    }
    m.summary = obj.value("summary", "");
    if (obj.contains("localizedSummaries") && obj["localizedSummaries"].is_object()) {
        for (const auto& [k, v] : obj["localizedSummaries"].items()) {
            if (v.is_string()) m.localizedSummaries[k] = v.get<std::string>();
        }
    }
    if (obj.contains("localizedReadmes") && obj["localizedReadmes"].is_object()) {
        for (const auto& [k, v] : obj["localizedReadmes"].items()) {
            if (!v.is_string()) continue;
            const std::string normKey = NormalizeReadmeLangKey(k);
            const std::string relPath = v.get<std::string>();
            std::string pathErr;
            if (!normKey.empty() && Utils::ValidateSafeRelativePath(relPath, pathErr)) {
                m.localizedReadmes[normKey] = relPath;
            }
        }
    }
    m.version = obj.value("version", "");
    if (!m.version.empty() && (m.version.front() == 'v' || m.version.front() == 'V')) {
        m.version.erase(m.version.begin());
    }
    m.revision = ParseOptionalRevision(obj, "revision");
    if (obj.contains("authors") && obj["authors"].is_array()) {
        for (const auto& a : obj["authors"]) {
            if (a.is_string()) m.authors.push_back(a.get<std::string>());
        }
    }
    if (obj.contains("maintainers") && obj["maintainers"].is_array()) {
        for (const auto& mt : obj["maintainers"]) {
            if (mt.is_string() && !mt.get_ref<const std::string&>().empty()) {
                m.maintainers.push_back(mt.get<std::string>());
            }
        }
    }
    m.license = obj.value("license", "");
    if (obj.contains("categories") && obj["categories"].is_array()) {
        for (const auto& c : obj["categories"]) {
            if (c.is_string()) m.categories.push_back(c.get<std::string>());
        }
    }
    if (obj.contains("tags") && obj["tags"].is_array()) {
        for (const auto& t : obj["tags"]) {
            if (t.is_string()) m.tags.push_back(t.get<std::string>());
        }
    }
    m.icon = obj.value("icon", "");
    m.iconDark = obj.value("iconDark", "");
    if (obj.contains("links") && obj["links"].is_object()) {
        const auto& l = obj["links"];
        m.repositoryUrl = l.value("repository", "");
        m.issuesUrl = l.value("issues", "");
        m.homepageUrl = l.value("homepage", "");
    } else {
        m.repositoryUrl = obj.value("repository", "");
        m.issuesUrl = obj.value("issues", "");
        m.homepageUrl = obj.value("homepage", "");
    }
    m.defaultBranch = obj.value("defaultBranch", "");
    m.updatedAtUtc = obj.value("updatedAt", obj.value("updatedAtUtc", ""));
    const std::string distCh = obj.value("distributionChannel", "");
    if (distCh == "community" || distCh == "author") {
        m.explicitDistributionChannel = distCh;
    }
    if (obj.contains("upstream")) {
        m.upstream = ParseUpstreamObj(obj["upstream"]);
    }
    if (obj.contains("compatibility") && obj["compatibility"].is_object()) {
        const auto& c = obj["compatibility"];
        m.minLoaderVersion = c.value("minLoaderVersion", "");
        m.abiVersion = c.value("abiVersion", 1u);
    }
    if (obj.contains("dependencies") && obj["dependencies"].is_array()) {
        for (const auto& d : obj["dependencies"]) {
            if (!d.is_object()) continue;
            ManifestDependency dep;
            dep.id = d.value("id", "");
            dep.versionRange = d.value("versionRange", "*");
            dep.kind = d.value("kind", "required");
            if (!dep.id.empty()) m.dependencies.push_back(std::move(dep));
        }
    }
    if (obj.contains("conflicts") && obj["conflicts"].is_array()) {
        for (const auto& c : obj["conflicts"]) {
            if (!c.is_object()) continue;
            ManifestConflict conf;
            conf.id = c.value("id", "");
            conf.versionRange = c.value("versionRange", "*");
            conf.reason = c.value("reason", "");
            if (!conf.id.empty()) m.conflicts.push_back(std::move(conf));
        }
    }
    if (obj.contains("release") && obj["release"].is_object()) {
        const auto& r = obj["release"];
        m.release.provider = r.value("provider", "github-releases");
        m.release.assetPattern = r.value("assetPattern", "");
        m.release.prereleaseAssetPattern = r.value("prereleaseAssetPattern", "");
        m.release.checksumAsset = r.value("checksumAsset", "SHA256SUMS.txt");
    }
    if (!obj.contains("install") || !obj["install"].is_object()) {
        outError = "Manifest missing install object";
        return false;
    }
    const auto& inst = obj["install"];
    m.install.layout = inst.value("layout", m.kind == "loader" ? "game-root-allowlist" : "plugins-root");
    m.install.entryDll = inst.value("entryDll", "");
    if (m.kind == "component") {
        if (inst.contains("layout") && inst["layout"].is_string() &&
            inst["layout"].get<std::string>() != "plugins-root") {
            outError = "Component manifest install.layout must be 'plugins-root'";
            return false;
        }
        m.install.layout = "plugins-root";
        if (!m.install.entryDll.empty() && !Utils::IsValidDllFilenameOnly(m.install.entryDll)) {
            outError = "Manifest install.entryDll must be a pure .dll filename";
            return false;
        }
    } else if (m.kind == "plugin" || m.kind == "system-plugin") {
        if (!Utils::IsValidDllFilenameOnly(m.install.entryDll)) {
            outError = "Manifest install.entryDll must be a pure .dll filename";
            return false;
        }
    }
    if (inst.contains("auxiliaryDlls") && inst["auxiliaryDlls"].is_array()) {
        for (const auto& a : inst["auxiliaryDlls"]) {
            if (a.is_string()) m.install.auxiliaryDlls.push_back(a.get<std::string>());
        }
    }
    if (inst.contains("preservePaths") && inst["preservePaths"].is_array()) {
        for (const auto& p : inst["preservePaths"]) {
            if (p.is_string()) m.install.preservePaths.push_back(p.get<std::string>());
        }
    }
    if (inst.contains("allowlist") && inst["allowlist"].is_array()) {
        for (const auto& a : inst["allowlist"]) {
            if (a.is_string()) m.install.allowlist.push_back(a.get<std::string>());
        }
    }
    return true;
}

std::string JsonString(const json& obj, const char* key, const std::string& fallback = "") {
    if (!obj.is_object() || !obj.contains(key)) return fallback;
    const auto& v = obj[key];
    return v.is_string() ? v.get<std::string>() : fallback;
}

std::vector<std::string> JsonStringList(const json& obj, const char* key) {
    std::vector<std::string> out;
    if (!obj.is_object() || !obj.contains(key)) return out;
    const auto& v = obj[key];
    if (v.is_string()) {
        const std::string trimmed = Utils::TrimAscii(v.get_ref<const std::string&>());
        if (!trimmed.empty()) out.push_back(trimmed);
    } else if (v.is_array()) {
        for (const auto& item : v) {
            if (item.is_string()) {
                const std::string trimmed = Utils::TrimAscii(item.get_ref<const std::string&>());
                if (!trimmed.empty()) out.push_back(trimmed);
            }
        }
    }
    return out;
}

bool ValidateLenientManifestObj(
    const json& obj,
    const std::string& repoFullName,
    PluginManifest& m,
    std::string& outError) {
    if (!obj.is_object()) {
        outError = "Manifest must be a JSON object";
        return false;
    }
    m = {};
    std::string rawSchema = JsonString(obj, "schema");
    if (rawSchema.empty() || Utils::IEqualsAscii(rawSchema, "gakuloader-plugin/v1")) {
        m.schema = "gakuloader-plugin/1";
    } else if (Utils::StartsWithAsciiIgnoreCase(rawSchema, "gakuloader-plugin/")) {
        m.schema = rawSchema;
    } else {
        outError = "Unsupported manifest schema: " + rawSchema;
        return false;
    }

    std::string rawKind = Utils::ToLowerAscii(Utils::TrimAsciiView(JsonString(obj, "kind", "plugin")));
    if (rawKind == "companion" || rawKind == "component") {
        m.kind = "component";
    } else if (rawKind == "system-plugin" || rawKind == "loader" || rawKind == "plugin") {
        m.kind = rawKind;
    } else {
        m.kind = "plugin";
    }
    if (m.kind == "component") {
        m.systemPlugin = false;
    } else if (obj.contains("systemPlugin") && obj["systemPlugin"].is_boolean()) {
        m.systemPlugin = obj["systemPlugin"].get<bool>();
    } else {
        m.systemPlugin = (m.kind == "system-plugin");
    }

    std::string rawName = JsonString(obj, "name");
    if (rawName.empty()) rawName = JsonString(obj, "displayName");
    if (rawName.empty()) rawName = JsonString(obj, "title");
    if (rawName.empty() && !repoFullName.empty()) rawName = RepoNameOnlyFromFullName(repoFullName);

    std::string rawId = JsonString(obj, "id");
    if (rawId.empty()) rawId = JsonString(obj, "pluginId");
    if (rawId.empty()) rawId = JsonString(obj, "packageId");
    if (!rawId.empty() && Utils::IsValidPluginId(rawId)) {
        m.id = rawId;
    } else if (!rawId.empty()) {
        m.id = SanitizeToValidPluginId(rawId);
    } else if (!repoFullName.empty()) {
        m.id = SanitizeToValidPluginId(repoFullName);
    } else if (!rawName.empty()) {
        m.id = SanitizeToValidPluginId(rawName);
    } else {
        outError = "Lenient manifest missing id and repository context";
        return false;
    }

    if (Utils::IEqualsAscii(repoFullName, "crested-ezios/gakumas-vrify") &&
        (rawName.empty() || Utils::IEqualsAscii(rawName, "GakuVRify") ||
         Utils::StartsWithAsciiIgnoreCase(rawName, "GakuVRify "))) {
        rawName = RepoNameOnlyFromFullName(repoFullName);
    } else if (Utils::IEqualsAscii(repoFullName, "abstergo_ezios/gkms-localify-dmm")) {
        rawName = RepoNameOnlyFromFullName(repoFullName);
    }

    m.name = rawName.empty() ? m.id : rawName;
    // Do not retain localizedNames overrides that inject "(OpenXR VR)", "(hosted)",
    // or descriptive Chinese/Japanese suffixes onto project titles.
    m.summary = JsonString(obj, "summary");
    if (m.summary.empty()) {
        m.summary = JsonString(obj, "description");
    }
    if (obj.contains("localizedSummaries") && obj["localizedSummaries"].is_object()) {
        for (const auto& [k, v] : obj["localizedSummaries"].items()) {
            if (v.is_string()) m.localizedSummaries[k] = v.get<std::string>();
        }
    }
    if (obj.contains("localizedReadmes") && obj["localizedReadmes"].is_object()) {
        for (const auto& [k, v] : obj["localizedReadmes"].items()) {
            if (!v.is_string()) continue;
            const std::string normKey = NormalizeReadmeLangKey(k);
            const std::string relPath = v.get<std::string>();
            std::string pathErr;
            if (!normKey.empty() && Utils::ValidateSafeRelativePath(relPath, pathErr)) {
                m.localizedReadmes[normKey] = relPath;
            }
        }
    }
    m.version = JsonString(obj, "version");
    if (!m.version.empty() && (m.version.front() == 'v' || m.version.front() == 'V')) {
        m.version.erase(m.version.begin());
    }
    m.revision = ParseOptionalRevision(obj, "revision");

    m.authors = JsonStringList(obj, "authors");
    if (m.authors.empty()) m.authors = JsonStringList(obj, "author");
    m.maintainers = JsonStringList(obj, "maintainers");
    if (m.maintainers.empty()) m.maintainers = JsonStringList(obj, "maintainer");
    m.license = JsonString(obj, "license");
    m.categories = JsonStringList(obj, "categories");
    m.tags = JsonStringList(obj, "tags");
    m.icon = JsonString(obj, "icon");
    m.iconDark = JsonString(obj, "iconDark");

    if (obj.contains("links") && obj["links"].is_object()) {
        const auto& l = obj["links"];
        m.repositoryUrl = JsonString(l, "repository", JsonString(l, "repositoryUrl"));
        m.issuesUrl = JsonString(l, "issues", JsonString(l, "issuesUrl"));
        m.homepageUrl = JsonString(l, "homepage", JsonString(l, "homepageUrl"));
    }
    if (m.repositoryUrl.empty()) {
        m.repositoryUrl = JsonString(obj, "repository", JsonString(obj, "repositoryUrl"));
    }
    if (m.repositoryUrl.empty() && !repoFullName.empty()) {
        m.repositoryUrl = "https://github.com/" + repoFullName;
    }
    if (m.issuesUrl.empty()) {
        m.issuesUrl = JsonString(obj, "issues", JsonString(obj, "issuesUrl"));
    }
    if (m.homepageUrl.empty()) {
        m.homepageUrl = JsonString(obj, "homepage", JsonString(obj, "homepageUrl"));
    }

    m.defaultBranch = JsonString(obj, "defaultBranch");
    m.updatedAtUtc = JsonString(obj, "updatedAt", JsonString(obj, "updatedAtUtc"));
    const std::string distCh = JsonString(obj, "distributionChannel");
    if (distCh == "community" || distCh == "author") {
        m.explicitDistributionChannel = distCh;
    }
    if (obj.contains("upstream")) {
        m.upstream = ParseUpstreamObj(obj["upstream"]);
    }
    if (obj.contains("compatibility") && obj["compatibility"].is_object()) {
        const auto& c = obj["compatibility"];
        m.minLoaderVersion = JsonString(c, "minLoaderVersion");
        if (c.contains("abiVersion") && c["abiVersion"].is_number_unsigned()) {
            m.abiVersion = c["abiVersion"].get<uint32_t>();
        }
    }
    if (m.minLoaderVersion.empty()) {
        m.minLoaderVersion = JsonString(obj, "minLoaderVersion");
    }
    if (obj.contains("dependencies") && obj["dependencies"].is_array()) {
        for (const auto& d : obj["dependencies"]) {
            if (d.is_string()) {
                ManifestDependency dep;
                dep.id = Utils::TrimAscii(d.get_ref<const std::string&>());
                if (!dep.id.empty()) m.dependencies.push_back(std::move(dep));
            } else if (d.is_object()) {
                ManifestDependency dep;
                dep.id = JsonString(d, "id");
                dep.versionRange = JsonString(d, "versionRange", "*");
                dep.kind = JsonString(d, "kind", "required");
                if (!dep.id.empty()) m.dependencies.push_back(std::move(dep));
            }
        }
    }
    if (obj.contains("conflicts") && obj["conflicts"].is_array()) {
        for (const auto& c : obj["conflicts"]) {
            if (c.is_string()) {
                ManifestConflict conf;
                conf.id = Utils::TrimAscii(c.get_ref<const std::string&>());
                if (!conf.id.empty()) m.conflicts.push_back(std::move(conf));
            } else if (c.is_object()) {
                ManifestConflict conf;
                conf.id = JsonString(c, "id");
                conf.versionRange = JsonString(c, "versionRange", "*");
                conf.reason = JsonString(c, "reason");
                if (!conf.id.empty()) m.conflicts.push_back(std::move(conf));
            }
        }
    }
    if (obj.contains("release") && obj["release"].is_object()) {
        const auto& r = obj["release"];
        m.release.provider = JsonString(r, "provider", "github-releases");
        m.release.assetPattern = JsonString(r, "assetPattern");
        m.release.prereleaseAssetPattern = JsonString(r, "prereleaseAssetPattern");
        m.release.checksumAsset = JsonString(r, "checksumAsset", "SHA256SUMS.txt");
    }

    m.install.layout = (m.kind == "loader") ? "game-root-allowlist" : "plugins-root";
    if (obj.contains("install") && obj["install"].is_object()) {
        const auto& inst = obj["install"];
        const std::string layout = JsonString(inst, "layout");
        if (m.kind != "component" && !layout.empty()) {
            m.install.layout = layout;
        }
        std::string entryDll = JsonString(inst, "entryDll", JsonString(inst, "dll"));
        if (!entryDll.empty() && Utils::IsValidDllFilenameOnly(entryDll)) {
            m.install.entryDll = std::move(entryDll);
        }
        m.install.auxiliaryDlls = JsonStringList(inst, "auxiliaryDlls");
        m.install.preservePaths = JsonStringList(inst, "preservePaths");
        m.install.allowlist = JsonStringList(inst, "allowlist");
    } else {
        std::string topEntry = JsonString(obj, "entryDll");
        if (!topEntry.empty() && Utils::IsValidDllFilenameOnly(topEntry)) {
            m.install.entryDll = std::move(topEntry);
        }
    }
    return true;
}

bool ContainsAnyLowerSubstring(std::string_view haystackLower, std::initializer_list<std::string_view> needles) {
    for (const auto needle : needles) {
        if (haystackLower.find(needle) != std::string_view::npos) return true;
    }
    return false;
}

std::string StripMarkdownBackticks(std::string_view text) {
    std::string out;
    out.reserve(text.size());
    for (char c : text) {
        if (c != '`') out.push_back(c);
    }
    return Utils::TrimAscii(out);
}

bool IsValidYyyyMmDd(std::string_view s) {
    if (s.size() != 10) return false;
    for (size_t i = 0; i < 10; ++i) {
        if (i == 4 || i == 7) {
            if (s[i] != '-') return false;
        } else {
            if (s[i] < '0' || s[i] > '9') return false;
        }
    }
    return true;
}

bool HasGakuLoaderMention(std::string_view text) {
    const std::string lower = Utils::ToLowerAscii(text);
    return lower.find("gakuloader") != std::string::npos;
}

std::string CleanDisplayNameNoForkSuffix(std::string_view rawName, std::string_view repoFullName) {
    std::string trimmed = Utils::TrimAscii(rawName);
    const std::string repoOnly = RepoNameOnlyFromFullName(repoFullName);
    if (trimmed.empty()) return repoOnly;
    const std::string lower = Utils::ToLowerAscii(trimmed);
    const bool looksLikeForkOrVariantLabel =
        lower == "fork" ||
        (lower.size() > 5 && lower.compare(lower.size() - 5, 5, " fork") == 0) ||
        lower.find("gakuloader \xE6\x8F\x92\xE4\xBB\xB6\xE7\x89\x88") != std::string::npos ||
        lower.find("(hosted)") != std::string::npos;
    if (looksLikeForkOrVariantLabel && !repoOnly.empty()) {
        return repoOnly;
    }
    return trimmed;
}

bool HasPluginTopicInList(const std::vector<std::string>& topics) {
    for (const auto& t : topics) {
        if (Utils::IEqualsAscii(Utils::TrimAsciiView(t), "gakuloader-plugin")) {
            return true;
        }
    }
    return false;
}

bool HasGakuLoaderTopicInList(const std::vector<std::string>& topics) {
    for (const auto& t : topics) {
        if (Utils::IEqualsAscii(Utils::TrimAsciiView(t), "gakuloader")) {
            return true;
        }
    }
    return false;
}

std::string FetchIconDataUriCached(
    Network::IHttpTransport& transport,
    const std::string& rawUrl,
    const MarketConfig& config,
    const std::filesystem::path& cacheDir) {
    if (rawUrl.empty()) return {};
    if (Utils::StartsWithAsciiIgnoreCase(rawUrl, "data:")) return rawUrl;
    if (!Utils::StartsWithAsciiIgnoreCase(rawUrl, "https://")) return {};

    Network::HttpRequestOptions opts;
    opts.accept = "image/svg+xml, image/png, image/jpeg, image/webp, image/*;q=0.8";
    opts.allowMirror = true;
    opts.allowAuth = false;
    const auto resp = Network::FetchWithCache(transport, rawUrl, config, cacheDir, false, opts);
    if (!resp.ok || resp.body.empty() || resp.body.size() > 256u * 1024u) {
        return {};
    }

    const std::string urlLower = Utils::ToLowerAscii(rawUrl);
    std::string mime;
    const size_t qPos = urlLower.find_first_of("?#");
    const std::string cleanPath = (qPos == std::string::npos) ? urlLower : urlLower.substr(0, qPos);
    auto endsWith = [&](std::string_view suffix) {
        return cleanPath.size() >= suffix.size() &&
            cleanPath.compare(cleanPath.size() - suffix.size(), suffix.size(), suffix) == 0;
    };
    if (endsWith(".svg")) mime = "image/svg+xml";
    else if (endsWith(".png")) mime = "image/png";
    else if (endsWith(".jpg") || endsWith(".jpeg")) mime = "image/jpeg";
    else if (endsWith(".webp")) mime = "image/webp";
    else if (endsWith(".ico")) mime = "image/x-icon";
    else {
        const std::string_view head = Utils::TrimAsciiView(resp.body);
        if (head.find("<svg") != std::string_view::npos) {
            mime = "image/svg+xml";
        } else if (resp.body.size() >= 8 &&
            static_cast<unsigned char>(resp.body[0]) == 0x89 &&
            resp.body[1] == 'P' && resp.body[2] == 'N' && resp.body[3] == 'G') {
            mime = "image/png";
        } else {
            return {};
        }
    }

    return "data:" + mime + ";base64," +
        Utils::Base64Encode(reinterpret_cast<const uint8_t*>(resp.body.data()), resp.body.size());
}

void RefreshUnreviewedEntrySummaries(CatalogEntry& entry) {
    if (entry.reviewStatus == ReviewStatus::Reviewed) return;
    if (entry.primaryTier == TrustTier::Official || entry.primaryTier == TrustTier::Curated) return;
    static constexpr const char* kLangs[] = {"zh-CN", "zh-TW", "en", "ja"};
    for (const char* l : kLangs) {
        const std::string resolved = ResolvePreferredUnreviewedSummary(
            l, entry.repoAbout, entry.readmeLinesByLang, entry.manifest.summary);
        if (!resolved.empty()) {
            entry.manifest.localizedSummaries[l] = resolved;
        }
    }
    const std::string baseSummary = ResolvePreferredUnreviewedSummary(
        "en", entry.repoAbout, entry.readmeLinesByLang, entry.manifest.summary);
    if (!baseSummary.empty()) {
        entry.manifest.summary = baseSummary;
    }
}

bool IsExcludedNonPluginRepoOrDesc(
    std::string_view repoFullName,
    std::string_view name,
    std::string_view description,
    std::string_view relationHint,
    const std::vector<std::string>& tags) {
    const std::string repoLower = Utils::ToLowerAscii(repoFullName);
    const std::string repoNameLower = Utils::ToLowerAscii(RepoNameOnlyFromFullName(repoFullName));
    const std::string nameLower = Utils::ToLowerAscii(name);
    const std::string descLower = Utils::ToLowerAscii(description);
    const std::string hintLower = Utils::ToLowerAscii(relationHint);
    const std::string combined = repoLower + " " + nameLower + " " + descLower + " " + hintLower;

    // Never include pure ABI/SDK headers, registry data, or mod directory metadata repos.
    if (repoNameLower == "gakuloader-api" || repoNameLower == "gakuloader-registry" ||
        repoNameLower == "mod-directory" || repoNameLower == "kinetexture" ||
        repoNameLower == "gakumas-tl" || repoNameLower == "gakumas-translator" ||
        repoNameLower == "gakumas-proton" || repoNameLower == "gakumas_launcher" ||
        repoNameLower == "gakumas-launcher" || repoNameLower == "gkmslauncher" ||
        repoNameLower == "gakumas-rich-presence" || repoNameLower == "gakumas-rpc-dmm" ||
        repoNameLower == "gakumas-modding" || repoNameLower == "gakumas-photo-studio" ||
        repoNameLower == "gakumas-player" || repoNameLower == "gakumas-pmx-export" ||
        repoNameLower == "gakuenmme") {
        return true;
    }

    bool hasPluginTopic = HasPluginTopicInList(tags);

    if (ContainsAnyLowerSubstring(combined, {
            "\xE4\xBB\x85\xE5\xA4\xB4\xE6\x96\x87\xE4\xBB\xB6", // 仅头文件
            "header-only",
            "abi \xE5\xA4\xB4\xE6\x96\x87\xE4\xBB\xB6",         // ABI 头文件
            "\xE5\xA4\xB4\xE6\x96\x87\xE4\xBB\xB6\xE5\xA5\x91\xE7\xBA\xA6", // 头文件契约
            "\xE6\xB3\xA8\xE5\x86\x8C\xE8\xA1\xA8",             // 注册表
            "\xE7\xA4\xBE\xE5\x8C\xBA\xE7\x9B\xAE\xE5\xBD\x95", // 社区目录
            "discord rich presence",
            "discord rpc",
            "\xE8\xB4\xB4\xE5\x9B\xBE\xE7\xBF\xBB\xE8\xAF\x91\xE8\xB5\x84\xE6\xBA\x90", // 贴图翻译资源
            "\xE7\xBF\xBB\xE8\xAF\x91\xE6\x95\xB0\xE6\x8D\xAE\xE5\x8C\x85",             // 翻译数据包
            "\xE6\x82\xAC\xE6\xB5\xAE\xE7\xAA\x97\xE7\xBF\xBB\xE8\xAF\x91",             // 悬浮窗翻译
            "\xE9\x9B\xB6\xE4\xBE\xB5\xE5\x85\xA5",                                     // 零侵入
            "\xE5\x9F\xBA\xE4\xBA\x8E blender",                                         // 基于 Blender
            "blender",
            "upm \xE5\x8C\x85",                                                         // UPM 包
            "webgl",
            "\xE6\xB5\x8F\xE8\xA7\x88\xE5\x99\xA8\xE4\xB8\xAD",                         // 浏览器中
            "mikumikudance",
            "hlsl \xE7\x9D\x80\xE8\x89\xB2\xE5\x99\xA8",                                 // HLSL 着色器
            "unity \xE5\xB7\xA5\xE7\xA8\x8B",                                           // Unity 工程
            "\xE5\x85\xBC\xE5\xAE\xB9\xE9\x85\x8D\xE7\xBD\xAE\xE6\x96\xB9\xE6\xA1\x88"  // 兼容配置方案
        })) {
        return true;
    }

    if (!hasPluginTopic && ContainsAnyLowerSubstring(combined, {
            "\xE5\x90\xAF\xE5\x8A\xA8\xE5\x99\xA8", // 启动器
            "launcher"
        })) {
        return true;
    }
    return false;
}

std::string ResolveCanonicalOrSynthesizedId(
    const std::string& repoFullName,
    const std::optional<UpstreamInfo>& upstream,
    const std::vector<std::pair<PluginManifest, ProvenanceSource>>& existingItems) {
    static constexpr std::pair<const char*, const char*> kKnownCanonicalIds[] = {
        {"gakuloader", "gakuloader.core"},
        {"gakumarket", "gaku.market"},
        {"gakumotion", "gakumotion"},
        {"gakuaudio", "gakuaudio"},
        {"videoexporter", "videoexporter"},
        {"screenshotmanager", "screenshotmanager"},
        {"gakuburstbridge", "gaku.burst-bridge"},
        {"gakuautotools", "gaku.autotools"},
        {"gakulocalifyrehost", "gkms.re.host"},
        {"gakuactors", "gakuactors"},
        {"gakumas-vrify", "gaku.vrify"},
        {"gakuvrify", "gaku.vrify"},
    };

    const size_t slashPos = repoFullName.find('/');
    const std::string ownerLower = (slashPos != std::string::npos)
        ? Utils::ToLowerAscii(repoFullName.substr(0, slashPos))
        : std::string{};
    const bool isTrustedCanonicalOwner =
        ownerLower == "gaku-mod-tools" || ownerLower == "crested-ezios";
    const std::string repoNameLower = Utils::ToLowerAscii(RepoNameOnlyFromFullName(repoFullName));
    if (isTrustedCanonicalOwner) {
        for (const auto& [knownRepo, canonicalId] : kKnownCanonicalIds) {
            if (repoNameLower == knownRepo) {
                return canonicalId;
            }
        }
    }

    if (upstream.has_value() && !upstream->repositoryUrl.empty()) {
        const std::string upKey = NormalizeRepoKey("", upstream->repositoryUrl);
        if (!upKey.empty()) {
            for (const auto& [em, es] : existingItems) {
                if (NormalizeRepoKey(es.repoFullName, em.repositoryUrl) == upKey &&
                    Utils::IsValidPluginId(em.id) &&
                    (es.tier != TrustTier::GithubDiscovered || es.hasPluginManifest ||
                     es.hasPluginTopic || es.mentionsGakuLoader)) {
                    return em.id;
                }
            }
        }
    }

    if (repoNameLower != "gakumas-vrify" && repoNameLower != "gakuvrify") {
        for (const auto& [knownRepo, canonicalId] : kKnownCanonicalIds) {
            if (repoNameLower == knownRepo) {
                return canonicalId;
            }
        }
    }
    if (upstream.has_value() && !upstream->repositoryUrl.empty() && isTrustedCanonicalOwner) {
        const std::string upFull = ExtractRepoFullNameFromUrl(upstream->repositoryUrl);
        const std::string upRepoLower = Utils::ToLowerAscii(RepoNameOnlyFromFullName(upFull));
        for (const auto& [knownRepo, canonicalId] : kKnownCanonicalIds) {
            if (upRepoLower == knownRepo) {
                return canonicalId;
            }
        }
    }

    return SanitizeToValidPluginId(repoFullName);
}

std::string NormalizeDateToIsoUtc(std::string_view dateOrIso) {
    const std::string trimmed = Utils::TrimAscii(dateOrIso);
    if (trimmed.empty()) return {};
    if (IsValidYyyyMmDd(trimmed)) return trimmed + "T00:00:00Z";
    return trimmed;
}

std::vector<std::string> ExpectedOwnedFilesForManifest(const PluginManifest& m) {
    std::vector<std::string> out;
    if (m.kind == "loader") {
        out.push_back("game-root/version.dll");
        out.push_back("game-root/WebView2Loader.dll");
        out.push_back("local-root/tools/GakuUpdater.exe");
    } else {
        if (!m.install.entryDll.empty()) {
            out.push_back("plugins/" + m.install.entryDll);
        }
        for (const auto& aux : m.install.auxiliaryDlls) {
            if (!aux.empty()) out.push_back("plugins/" + aux);
        }
    }
    return out;
}

} // namespace

bool WildcardMatchAscii(std::string_view pattern, std::string_view text) {
    size_t p = 0, t = 0, star = std::string_view::npos, match = 0;
    while (t < text.size()) {
        if (p < pattern.size() && (pattern[p] == '?' ||
            std::tolower(static_cast<unsigned char>(pattern[p])) ==
            std::tolower(static_cast<unsigned char>(text[t])))) {
            ++p;
            ++t;
        } else if (p < pattern.size() && pattern[p] == '*') {
            star = p++;
            match = t;
        } else if (star != std::string_view::npos) {
            p = star + 1;
            t = ++match;
        } else {
            return false;
        }
    }
    while (p < pattern.size() && pattern[p] == '*') ++p;
    return p == pattern.size();
}

bool ParseManifestJsonText(
    const std::string& jsonText,
    PluginManifest& outManifest,
    std::string& outError) {
    outError.clear();
    try {
        const json obj = ParseJsonUtf8(jsonText);
        return ValidateManifestObj(obj, outManifest, outError);
    } catch (const std::exception& e) {
        outError = std::string("Invalid manifest JSON: ") + e.what();
        return false;
    }
}

bool ParseLenientManifestJsonText(
    const std::string& jsonText,
    const std::string& repoFullName,
    PluginManifest& outManifest,
    std::string& outError) {
    outError.clear();
    try {
        const json obj = ParseJsonUtf8(jsonText);
        return ValidateLenientManifestObj(obj, repoFullName, outManifest, outError);
    } catch (const std::exception& e) {
        outError = std::string("Invalid lenient manifest JSON: ") + e.what();
        return false;
    }
}

bool ParseModDirectoryCatalogJsonText(
    const std::string& jsonText,
    std::vector<ModDirectoryEntry>& outEntries,
    std::string& outError) {
    outEntries.clear();
    outError.clear();
    json doc;
    try {
        doc = json::parse(jsonText);
    } catch (const std::exception& e) {
        outError = std::string("Invalid Mod-Directory catalog.json: ") + e.what();
        return false;
    }
    if (!doc.is_object() || !doc.contains("projects") || !doc["projects"].is_array()) {
        outError = "Mod-Directory catalog.json missing projects array";
        return false;
    }

    auto parseUpstreamField = [](const json& obj, ModDirectoryEntry& dst) {
        if (!obj.contains("upstream")) return;
        const auto& up = obj["upstream"];
        if (up.is_string()) {
            const std::string s = Utils::TrimAscii(up.get_ref<const std::string&>());
            if (!s.empty()) {
                const std::string gh = ExtractRepoFullNameFromUrl(s);
                if (!gh.empty()) {
                    dst.upstreamRepoFullName = gh;
                    dst.upstreamRepositoryUrl = "https://github.com/" + gh;
                } else if (s.find('/') != std::string::npos &&
                           s.find("://") == std::string::npos &&
                           s.find(' ') == std::string::npos) {
                    dst.upstreamRepoFullName = s;
                    dst.upstreamRepositoryUrl = "https://github.com/" + s;
                } else if (Utils::StartsWithAsciiIgnoreCase(s, "https://") ||
                           Utils::StartsWithAsciiIgnoreCase(s, "http://")) {
                    dst.upstreamRepositoryUrl = s;
                }
                if (dst.upstreamRelationship.empty()) dst.upstreamRelationship = "fork";
            }
        } else if (up.is_object()) {
            dst.upstreamRepositoryUrl = JsonString(up, "repository", JsonString(up, "repositoryUrl", JsonString(up, "url")));
            dst.upstreamRepoFullName = JsonString(up, "repoFullName", JsonString(up, "fullName"));
            if (dst.upstreamRepoFullName.empty() && !dst.upstreamRepositoryUrl.empty()) {
                dst.upstreamRepoFullName = ExtractRepoFullNameFromUrl(dst.upstreamRepositoryUrl);
            }
            if (dst.upstreamRepositoryUrl.empty() && !dst.upstreamRepoFullName.empty()) {
                dst.upstreamRepositoryUrl = "https://github.com/" + dst.upstreamRepoFullName;
            }
            dst.upstreamRelationship = JsonString(up, "relationship", dst.upstreamRelationship);
        }
    };

    auto parseDepsField = [](const json& obj, ModDirectoryEntry& dst) {
        if (obj.contains("dependencies") && obj["dependencies"].is_array()) {
            for (const auto& d : obj["dependencies"]) {
                if (d.is_string()) {
                    const std::string v = Utils::TrimAscii(d.get_ref<const std::string&>());
                    if (!v.empty()) dst.dependencies.push_back(v);
                } else if (d.is_object()) {
                    const std::string v = JsonString(d, "id", JsonString(d, "name"));
                    if (!v.empty()) dst.dependencies.push_back(v);
                }
            }
        } else if (obj.contains("requires")) {
            for (const auto& v : JsonStringList(obj, "requires")) {
                dst.dependencies.push_back(v);
            }
        }
    };

    for (const auto& item : doc["projects"]) {
        if (!item.is_object()) continue;
        ModDirectoryEntry e;
        e.section = JsonString(item, "section", JsonString(item, "category"));
        e.name = JsonString(item, "name", JsonString(item, "title", JsonString(item, "displayName")));
        e.repositoryUrl = JsonString(item, "repositoryUrl", JsonString(item, "repository", JsonString(item, "url", JsonString(item, "html_url"))));
        if (e.repositoryUrl.empty() && item.contains("links") && item["links"].is_object()) {
            e.repositoryUrl = JsonString(item["links"], "repository", JsonString(item["links"], "repositoryUrl"));
        }
        e.repoFullName = JsonString(item, "repoFullName", JsonString(item, "fullName", JsonString(item, "full_name", JsonString(item, "repo"))));
        if (e.repoFullName.empty() && !e.repositoryUrl.empty()) {
            e.repoFullName = ExtractRepoFullNameFromUrl(e.repositoryUrl);
        }
        if (e.repositoryUrl.empty() && !e.repoFullName.empty()) {
            e.repositoryUrl = "https://github.com/" + e.repoFullName;
        }
        e.description = StripMarkdownBackticks(JsonString(item, "description", JsonString(item, "summary", JsonString(item, "positioning"))));
        e.relationHint = StripMarkdownBackticks(JsonString(item, "relationHint", JsonString(item, "relation")));
        e.updatedDate = JsonString(item, "updatedAt", JsonString(item, "updatedDate", JsonString(item, "latestDate", JsonString(item, "pushedAt", JsonString(item, "date")))));
        e.isForkEntry = item.value("isFork", item.value("fork", false));
        e.upstreamRelationship = JsonString(item, "relationship");
        parseUpstreamField(item, e);
        if (!e.upstreamRepositoryUrl.empty() || !e.upstreamRepoFullName.empty()) {
            if (e.upstreamRelationship.empty()) e.upstreamRelationship = "fork";
            e.isForkEntry = true;
        }
        parseDepsField(item, e);
        e.tags = JsonStringList(item, "tags");
        for (const auto& tp : JsonStringList(item, "topics")) {
            e.tags.push_back(tp);
        }
        if (e.name.empty() && !e.repoFullName.empty()) {
            e.name = RepoNameOnlyFromFullName(e.repoFullName);
        }

        e.hasGakuLoaderHint = item.value("dependsOnGakuLoader", item.value("gakuloader", false)) ||
            HasGakuLoaderMention(e.description) ||
            HasGakuLoaderMention(e.relationHint);
        for (const auto& d : e.dependencies) {
            if (HasGakuLoaderMention(d)) e.hasGakuLoaderHint = true;
        }
        for (const auto& tg : e.tags) {
            if (HasGakuLoaderMention(tg)) e.hasGakuLoaderHint = true;
        }

        if (!e.repositoryUrl.empty() || !e.repoFullName.empty()) {
            outEntries.push_back(e);
        }

        if (item.contains("forks") && item["forks"].is_array()) {
            for (const auto& fk : item["forks"]) {
                if (!fk.is_object()) continue;
                ModDirectoryEntry fe;
                fe.section = e.section;
                fe.repositoryUrl = JsonString(fk, "repositoryUrl", JsonString(fk, "repository", JsonString(fk, "url", JsonString(fk, "html_url"))));
                fe.repoFullName = JsonString(fk, "repoFullName", JsonString(fk, "fullName", JsonString(fk, "full_name", JsonString(fk, "repo"))));
                if (fe.repoFullName.empty() && !fe.repositoryUrl.empty()) {
                    fe.repoFullName = ExtractRepoFullNameFromUrl(fe.repositoryUrl);
                }
                if (fe.repositoryUrl.empty() && !fe.repoFullName.empty()) {
                    fe.repositoryUrl = "https://github.com/" + fe.repoFullName;
                }
                if (fe.repositoryUrl.empty() && fe.repoFullName.empty()) continue;

                std::string fName = JsonString(fk, "name", JsonString(fk, "label", JsonString(fk, "displayName")));
                if (fName.empty()) fName = RepoNameOnlyFromFullName(fe.repoFullName);
                fe.name = CleanDisplayNameNoForkSuffix(fName, fe.repoFullName);
                if (fe.name.empty()) fe.name = e.name;
                fe.description = StripMarkdownBackticks(JsonString(fk, "description", JsonString(fk, "summary", e.description)));
                fe.relationHint = StripMarkdownBackticks(JsonString(fk, "relationHint", e.relationHint));
                if (!e.name.empty()) {
                    if (!fe.relationHint.empty()) fe.relationHint += "; ";
                    fe.relationHint += "Fork \xE8\x87\xAA " + e.name;
                }
                fe.updatedDate = JsonString(fk, "updatedAt", JsonString(fk, "updatedDate", JsonString(fk, "pushedAt", e.updatedDate)));
                fe.isForkEntry = true;
                fe.upstreamRepoFullName = e.repoFullName;
                fe.upstreamRepositoryUrl = e.repositoryUrl;
                fe.upstreamRelationship = "fork";
                fe.dependencies = e.dependencies;
                parseDepsField(fk, fe);
                fe.tags = JsonStringList(fk, "tags");
                if (fe.tags.empty()) fe.tags = e.tags;
                fe.hasGakuLoaderHint = e.hasGakuLoaderHint || HasGakuLoaderMention(fe.description) || HasGakuLoaderMention(fe.relationHint);
                outEntries.push_back(std::move(fe));
            }
        }
    }
    return true;
}

bool ParseModDirectoryReadmeText(
    const std::string& markdownText,
    std::vector<ModDirectoryEntry>& outEntries,
    std::string& outError) {
    outEntries.clear();
    outError.clear();

    std::string currentSection;
    std::istringstream iss(markdownText);
    std::string line;

    auto extractParentheticalHints = [](std::string_view rawText) -> std::string {
        std::vector<std::string> hints;
        auto tryCollect = [&](std::string_view innerRaw) {
            const std::string inner = StripMarkdownBackticks(innerRaw);
            if (inner.empty()) return;
            const std::string lower = Utils::ToLowerAscii(inner);
            if (ContainsAnyLowerSubstring(lower, {
                    "\xE4\xBE\x9D\xE8\xB5\x96",         // 依赖
                    "fork",
                    "\xE8\xA1\x8D\xE7\x94\x9F\xE8\x87\xAA", // 衍生自
                    "\xE7\xA7\xBB\xE6\xA4\x8D\xE8\x87\xAA", // 移植自
                    "\xE9\x85\x8D\xE5\x90\x88",         // 配合
                    "\xE5\x9F\xBA\xE4\xBA\x8E",         // 基于
                    "gakuloader"
                })) {
                hints.push_back(inner);
            }
        };

        // Fullwidth （...）
        const std::string openFw = "\xEF\xBC\x88";
        const std::string closeFw = "\xEF\xBC\x89";
        size_t pos = 0;
        while ((pos = rawText.find(openFw, pos)) != std::string_view::npos) {
            const size_t start = pos + openFw.size();
            const size_t end = rawText.find(closeFw, start);
            if (end == std::string_view::npos) break;
            tryCollect(rawText.substr(start, end - start));
            pos = end + closeFw.size();
        }
        // ASCII (...)
        pos = 0;
        while ((pos = rawText.find('(', pos)) != std::string_view::npos) {
            const size_t start = pos + 1;
            const size_t end = rawText.find(')', start);
            if (end == std::string_view::npos) break;
            tryCollect(rawText.substr(start, end - start));
            pos = end + 1;
        }

        std::string joined;
        for (size_t i = 0; i < hints.size(); ++i) {
            if (i > 0) joined += "; ";
            joined += hints[i];
        }
        return joined;
    };

    auto parseMarkdownLinks = [](std::string_view cell) {
        std::vector<std::pair<std::string, std::string>> links;
        size_t pos = 0;
        while (pos < cell.size()) {
            const size_t lb = cell.find('[', pos);
            if (lb == std::string_view::npos) break;
            const size_t rb = cell.find(']', lb + 1);
            if (rb == std::string_view::npos) break;
            if (rb + 1 < cell.size() && cell[rb + 1] == '(') {
                const size_t rp = cell.find(')', rb + 2);
                if (rp != std::string_view::npos) {
                    const std::string label = Utils::TrimAscii(cell.substr(lb + 1, rb - lb - 1));
                    const std::string url = Utils::TrimAscii(cell.substr(rb + 2, rp - rb - 2));
                    if (!label.empty() && !url.empty()) {
                        links.emplace_back(label, url);
                    }
                    pos = rp + 1;
                    continue;
                }
            }
            pos = lb + 1;
        }
        return links;
    };

    while (std::getline(iss, line)) {
        if (!line.empty() && line.back() == '\r') line.pop_back();
        const std::string trimmed = Utils::TrimAscii(line);
        if (trimmed.empty()) continue;

        if (Utils::StartsWithAsciiIgnoreCase(trimmed, "## ") &&
            !Utils::StartsWithAsciiIgnoreCase(trimmed, "### ")) {
            const std::string h2 = Utils::TrimAscii(trimmed.substr(3));
            // Only "## 项目索引" contains project tables; reset section on other H2 sections.
            if (h2 != "\xE9\xA1\xB9\xE7\x9B\xAE\xE7\xB4\xA2\xE5\xBC\x95") {
                currentSection.clear();
            }
            continue;
        }
        if (Utils::StartsWithAsciiIgnoreCase(trimmed, "### ")) {
            currentSection = Utils::TrimAscii(trimmed.substr(4));
            continue;
        }
        if (currentSection.empty() || trimmed.front() != '|') continue;

        std::vector<std::string> cells;
        size_t start = 0;
        while (start <= trimmed.size()) {
            const size_t bar = trimmed.find('|', start);
            if (bar == std::string::npos) {
                cells.push_back(Utils::TrimAscii(trimmed.substr(start)));
                break;
            }
            cells.push_back(Utils::TrimAscii(trimmed.substr(start, bar - start)));
            start = bar + 1;
        }
        if (!cells.empty() && cells.front().empty()) cells.erase(cells.begin());
        if (!cells.empty() && cells.back().empty()) cells.pop_back();
        if (cells.size() < 2) continue;

        if (cells[0] == "\xE9\xA1\xB9\xE7\x9B\xAE" ||
            (!cells[0].empty() && (cells[0].front() == ':' || cells[0].front() == '-'))) {
            continue;
        }

        const auto links = parseMarkdownLinks(cells[0]);
        if (links.empty()) continue;

        const std::string descClean = StripMarkdownBackticks(cells[1]);
        const std::string hint = extractParentheticalHints(cells[1]);
        std::string updatedDate;
        if (cells.size() >= 3) {
            const std::string& lastCell = cells.back();
            if (IsValidYyyyMmDd(lastCell)) {
                updatedDate = lastCell;
            }
        }

        const bool rowHasGakuLoaderHint = HasGakuLoaderMention(descClean) || HasGakuLoaderMention(hint);
        std::vector<std::string> rowDeps;
        if (ContainsAnyLowerSubstring(Utils::ToLowerAscii(hint + " " + descClean), {
                "\xE4\xBE\x9D\xE8\xB5\x96 gakuloader", "depend on gakuloader", "gakuloader abi"
            })) {
            rowDeps.push_back("gakuloader.core");
        }

        const std::string& primaryLabel = links[0].first;
        const std::string& primaryRawUrl = links[0].second;
        const RepoHostSpec primarySpec = ExtractRepoSpecFromUrl(primaryRawUrl);
        const std::string primaryGh = primarySpec.fullName;
        const std::string primaryUrl = (!primarySpec.host.empty() && !primarySpec.fullName.empty())
            ? ("https://" + primarySpec.host + "/" + primarySpec.fullName)
            : primaryRawUrl;

        for (size_t i = 0; i < links.size(); ++i) {
            const std::string& linkLabel = links[i].first;
            const std::string& rawUrl = links[i].second;
            const RepoHostSpec spec = ExtractRepoSpecFromUrl(rawUrl);
            const std::string ghFull = spec.fullName;

            ModDirectoryEntry entry;
            entry.section = currentSection;
            entry.repoFullName = ghFull;
            entry.repositoryUrl = (!spec.host.empty() && !spec.fullName.empty())
                ? ("https://" + spec.host + "/" + spec.fullName)
                : rawUrl;
            entry.description = descClean;
            entry.relationHint = hint;
            entry.updatedDate = updatedDate;
            entry.dependencies = rowDeps;
            // In multi-link rows (e.g. standalone upstream + GakuLoader fork), prose mentioning
            // GakuLoader often describes only the fork and must not poison upstream mod entries.
            entry.hasGakuLoaderHint = (links.size() == 1) && rowHasGakuLoaderHint;

            if (i == 0) {
                entry.name = CleanDisplayNameNoForkSuffix(linkLabel, entry.repoFullName);
                entry.isForkEntry = false;
                const std::string hintLower = Utils::ToLowerAscii(hint);
                if (hintLower.find("fork") != std::string::npos) {
                    entry.upstreamRelationship = "fork";
                } else if (hint.find("\xE8\xA1\x8D\xE7\x94\x9F\xE8\x87\xAA") != std::string::npos ||
                           hint.find("\xE7\xA7\xBB\xE6\xA4\x8D\xE8\x87\xAA") != std::string::npos) {
                    entry.upstreamRelationship = "port";
                }
            } else {
                entry.isForkEntry = true;
                entry.upstreamRepoFullName = primaryGh;
                entry.upstreamRepositoryUrl = primaryUrl;
                entry.upstreamRelationship = "fork";
                const std::string repoOnly = RepoNameOnlyFromFullName(entry.repoFullName);
                entry.name = !repoOnly.empty()
                    ? repoOnly
                    : CleanDisplayNameNoForkSuffix(linkLabel, entry.repoFullName);
                if (entry.name.empty()) {
                    entry.name = primaryLabel;
                }
                if (!entry.relationHint.empty()) entry.relationHint += "; ";
                entry.relationHint += "Fork \xE8\x87\xAA " + primaryLabel;
            }

            outEntries.push_back(std::move(entry));
        }
    }
    return true;
}

bool IsModDirectoryGakuLoaderPluginCandidate(const ModDirectoryEntry& entry) {
    if (entry.repoFullName.empty()) {
        return false;
    }
    return !IsExcludedNonPluginRepoOrDesc(
        entry.repoFullName, entry.name, entry.description, entry.relationHint, entry.tags);
}

void SynthesizeGithubDiscoveredPackage(
    const std::string& repoFullName,
    const std::string& repositoryUrl,
    const std::string& defaultBranch,
    const std::string& repoDescription,
    const std::string& pushedAtUtc,
    uint32_t stars,
    const OwnerProfile& owner,
    const std::optional<UpstreamInfo>& upstream,
    const ModDirectoryEntry* modDirHint,
    const std::vector<ReleaseAssetInfo>& releases,
    const std::string& feedId,
    const std::string& feedName,
    const std::string& sourceUrl,
    PluginManifest& outManifest,
    ProvenanceSource& outSource,
    const std::vector<std::pair<PluginManifest, ProvenanceSource>>& existingItems) {
    outManifest = {};
    outSource = {};

    std::optional<UpstreamInfo> effUpstream = upstream;
    if ((!effUpstream.has_value() || !effUpstream->Present()) && modDirHint &&
        (!modDirHint->upstreamRepositoryUrl.empty() || !modDirHint->upstreamRelationship.empty())) {
        UpstreamInfo u;
        u.repositoryUrl = modDirHint->upstreamRepositoryUrl;
        u.relationship = modDirHint->upstreamRelationship.empty() ? "fork" : modDirHint->upstreamRelationship;
        effUpstream = std::move(u);
    }

    outManifest.schema = "gakuloader-plugin/1";
    outManifest.id = ResolveCanonicalOrSynthesizedId(repoFullName, effUpstream, existingItems);
    outManifest.kind = "plugin";
    outManifest.systemPlugin = false;

    std::string displayName = modDirHint
        ? CleanDisplayNameNoForkSuffix(modDirHint->name, repoFullName)
        : std::string{};
    if (displayName.empty()) {
        displayName = RepoNameOnlyFromFullName(repoFullName);
    }
    if (displayName.empty()) {
        displayName = outManifest.id;
    }
    outManifest.name = displayName;

    const std::string trimmedAbout = Utils::TrimAscii(repoDescription);
    outManifest.summary = trimmedAbout;

    OwnerProfile effOwner = owner;
    if (effOwner.login.empty() && !repoFullName.empty()) {
        const size_t slash = repoFullName.find('/');
        if (slash != std::string::npos && slash > 0) {
            effOwner.login = repoFullName.substr(0, slash);
            effOwner.profileUrl = "https://github.com/" + effOwner.login;
        }
    }
    if (effUpstream.has_value() && !effUpstream->authors.empty()) {
        outManifest.authors = effUpstream->authors;
        if (!effOwner.login.empty()) {
            outManifest.maintainers = {effOwner.login};
        }
    } else if (!effOwner.login.empty()) {
        outManifest.authors = {effOwner.login};
    }

    outManifest.repositoryUrl = !repositoryUrl.empty()
        ? repositoryUrl
        : (!repoFullName.empty() ? ("https://github.com/" + repoFullName) : "");
    if (!outManifest.repositoryUrl.empty() &&
        Utils::StartsWithAsciiIgnoreCase(outManifest.repositoryUrl, "https://github.com/")) {
        outManifest.issuesUrl = outManifest.repositoryUrl + "/issues";
    }
    outManifest.defaultBranch = defaultBranch.empty() ? "main" : defaultBranch;
    const std::string fallbackDateIso = modDirHint ? NormalizeDateToIsoUtc(modDirHint->updatedDate) : std::string{};
    outManifest.updatedAtUtc = !pushedAtUtc.empty() ? pushedAtUtc : fallbackDateIso;
    outManifest.upstream = effUpstream;

    auto appendUniqueTag = [&](const std::string& tg) {
        if (tg.empty()) return;
        for (const auto& existing : outManifest.tags) {
            if (Utils::IEqualsAscii(existing, tg)) return;
        }
        outManifest.tags.push_back(tg);
    };
    appendUniqueTag("github-discovered");
    if (modDirHint) {
        appendUniqueTag("mod-directory");
        for (const auto& t : modDirHint->tags) {
            appendUniqueTag(t);
        }
    }

    outManifest.install.layout = "plugins-root";
    outManifest.install.entryDll.clear();

    outSource.tier = TrustTier::GithubDiscovered;
    outSource.feedId = feedId.empty() ? "github-live" : feedId;
    outSource.feedName = feedName.empty() ? "GitHub Live Discovery" : feedName;
    outSource.sourceUrl = !sourceUrl.empty() ? sourceUrl : outManifest.repositoryUrl;
    outSource.repoFullName = repoFullName;
    outSource.defaultBranch = outManifest.defaultBranch;
    outSource.explicitReviewStatus = "unreviewed";
    outSource.pushedAtUtc = pushedAtUtc;
    outSource.updatedAtUtc = outManifest.updatedAtUtc;
    outSource.stars = stars;
    outSource.owner = std::move(effOwner);
    outSource.upstream = effUpstream;
    outSource.releases = releases;
    outSource.hasRelease = !outSource.releases.empty();
    outSource.repoAbout = trimmedAbout;
    bool upstreamIsGakuLoaderPlugin = false;
    if (effUpstream.has_value() && !effUpstream->repositoryUrl.empty()) {
        const std::string upKey = NormalizeRepoKey("", effUpstream->repositoryUrl);
        if (!upKey.empty()) {
            for (const auto& [em, es] : existingItems) {
                if (NormalizeRepoKey(es.repoFullName, em.repositoryUrl) == upKey &&
                    (es.tier != TrustTier::GithubDiscovered || es.hasPluginManifest ||
                     es.hasPluginTopic || es.mentionsGakuLoader)) {
                    upstreamIsGakuLoaderPlugin = true;
                    break;
                }
            }
        }
    }
    outSource.mentionsGakuLoader = HasGakuLoaderMention(repoDescription) ||
        HasGakuLoaderMention(repoFullName) ||
        (modDirHint && modDirHint->hasGakuLoaderHint) ||
        upstreamIsGakuLoaderPlugin;
}

std::string SerializeManifestJsonText(const PluginManifest& m) {
    json doc;
    doc["schema"] = m.schema.empty() ? "gakuloader-plugin/1" : m.schema;
    doc["id"] = m.id;
    doc["kind"] = m.kind;
    doc["systemPlugin"] = m.systemPlugin;
    doc["name"] = m.name;
    if (!m.localizedNames.empty()) doc["localizedNames"] = m.localizedNames;
    doc["summary"] = m.summary;
    if (!m.localizedSummaries.empty()) doc["localizedSummaries"] = m.localizedSummaries;
    if (!m.localizedReadmes.empty()) doc["localizedReadmes"] = m.localizedReadmes;
    if (!m.version.empty()) doc["version"] = m.version;
    if (m.revision.has_value()) doc["revision"] = *m.revision;
    doc["authors"] = m.authors;
    doc["maintainers"] = m.maintainers;
    doc["license"] = m.license;
    if (!m.categories.empty()) doc["categories"] = m.categories;
    if (!m.tags.empty()) doc["tags"] = m.tags;
    if (!m.icon.empty()) doc["icon"] = m.icon;
    if (!m.iconDark.empty()) doc["iconDark"] = m.iconDark;
    if (!m.defaultBranch.empty()) doc["defaultBranch"] = m.defaultBranch;
    if (!m.updatedAtUtc.empty()) doc["updatedAt"] = m.updatedAtUtc;
    if (!m.explicitDistributionChannel.empty()) doc["distributionChannel"] = m.explicitDistributionChannel;
    if (m.upstream.has_value() && m.upstream->Present()) {
        json up;
        if (!m.upstream->repositoryUrl.empty()) up["repository"] = m.upstream->repositoryUrl;
        if (!m.upstream->relationship.empty()) up["relationship"] = m.upstream->relationship;
        if (!m.upstream->authors.empty()) up["authors"] = m.upstream->authors;
        if (!m.upstream->baseVersion.empty()) up["baseVersion"] = m.upstream->baseVersion;
        doc["upstream"] = std::move(up);
    }

    json links = json::object();
    if (!m.repositoryUrl.empty()) links["repository"] = m.repositoryUrl;
    if (!m.issuesUrl.empty()) links["issues"] = m.issuesUrl;
    if (!m.homepageUrl.empty()) links["homepage"] = m.homepageUrl;
    if (!links.empty()) doc["links"] = std::move(links);

    json compat;
    compat["abiVersion"] = m.abiVersion ? m.abiVersion : 1u;
    if (!m.minLoaderVersion.empty()) compat["minLoaderVersion"] = m.minLoaderVersion;
    doc["compatibility"] = std::move(compat);

    json deps = json::array();
    for (const auto& d : m.dependencies) {
        deps.push_back({{"id", d.id}, {"versionRange", d.versionRange}, {"kind", d.kind}});
    }
    doc["dependencies"] = std::move(deps);

    json confs = json::array();
    for (const auto& c : m.conflicts) {
        confs.push_back({{"id", c.id}, {"versionRange", c.versionRange}, {"reason", c.reason}});
    }
    doc["conflicts"] = std::move(confs);

    json rel;
    rel["provider"] = m.release.provider.empty() ? "github-releases" : m.release.provider;
    if (!m.release.assetPattern.empty()) rel["assetPattern"] = m.release.assetPattern;
    if (!m.release.prereleaseAssetPattern.empty()) rel["prereleaseAssetPattern"] = m.release.prereleaseAssetPattern;
    if (!m.release.checksumAsset.empty()) rel["checksumAsset"] = m.release.checksumAsset;
    doc["release"] = std::move(rel);

    json inst;
    inst["layout"] = m.install.layout.empty()
        ? (m.kind == "loader" ? "game-root-allowlist" : "plugins-root")
        : m.install.layout;
    if (m.kind == "loader") {
        if (!m.install.allowlist.empty()) {
            inst["allowlist"] = m.install.allowlist;
        }
        if (!m.install.entryDll.empty()) {
            inst["entryDll"] = m.install.entryDll;
        }
    } else {
        inst["entryDll"] = m.install.entryDll;
        inst["auxiliaryDlls"] = m.install.auxiliaryDlls;
        inst["preservePaths"] = m.install.preservePaths;
    }
    doc["install"] = std::move(inst);

    return doc.dump(2) + "\n";
}

bool SaveManifest(const std::filesystem::path& dataRoot, const PluginManifest& manifest, std::string& outError) {
    if (dataRoot.empty()) {
        outError = "dataRoot is empty";
        return false;
    }
    if (!Utils::IsValidPluginId(manifest.id)) {
        outError = "Invalid plugin id for manifest persistence: " + manifest.id;
        return false;
    }
    const auto path = dataRoot / L"manifests" / Utils::Utf8ToWide(manifest.id + ".json");
    return Utils::WriteTextAtomic(path, SerializeManifestJsonText(manifest), outError);
}

int ComparePackageReleaseVersion(
    std::string_view curVer,
    std::optional<uint32_t> curRev,
    std::string_view candVer,
    std::optional<uint32_t> candRev) {
    const auto curSem = SemVer::Parse(curVer);
    const auto candSem = SemVer::Parse(candVer);
    if (!curSem.valid || !candSem.valid) {
        return 0;
    }
    const int semCmp = SemVer::Compare(curSem, candSem);
    if (semCmp != 0) {
        return semCmp;
    }
    if (curRev.has_value() && candRev.has_value()) {
        if (*curRev < *candRev) return -1;
        if (*curRev > *candRev) return 1;
    }
    return 0;
}

static const LocalPluginInfo* FindLocalPluginForPackage(
    const CatalogEntry& entry,
    const std::vector<LocalPluginInfo>& localPlugins) {
    const auto byId = std::ranges::find(localPlugins, entry.manifest.id, &LocalPluginInfo::pluginId);
    if (byId != localPlugins.end()) return &*byId;

    const auto& entryDll = entry.manifest.install.entryDll;
    if (entryDll.empty()) return nullptr;
    const auto byDll = std::ranges::find_if(localPlugins, [&](const LocalPluginInfo& local) {
        return Utils::IEqualsAscii(local.dllFilename, entryDll);
    });
    return byDll == localPlugins.end() ? nullptr : &*byDll;
}

std::optional<InstalledPackageVersion> GetInstalledPackageVersion(
    const CatalogEntry& entry,
    const InstallReceipt* receipt,
    const std::vector<LocalPluginInfo>& localPlugins,
    const HostBuildSnapshot& hostInfo) {
    if (entry.manifest.id == "gakuloader.core" && !hostInfo.loaderVersion.empty()) {
        return InstalledPackageVersion{hostInfo.loaderVersion,
            receipt && receipt->version == hostInfo.loaderVersion ? receipt->revision : std::nullopt};
    }
    const auto* local = FindLocalPluginForPackage(entry, localPlugins);
    if (local) {
        const auto& version = local->version.empty() ? local->peFileVersion : local->version;
        if (!version.empty() || !receipt) {
            auto revision = local->revision;
            if (!revision && receipt && version == receipt->version) revision = receipt->revision;
            return InstalledPackageVersion{version, revision};
        }
    }
    if (receipt) return InstalledPackageVersion{receipt->version, receipt->revision};
    return std::nullopt;
}

PackagePreference GetPackagePreference(
    const MarketConfig& config,
    const std::string& packageId,
    const InstallReceipt* receipt) {
    if (const auto it = config.packagePrefs.find(packageId); it != config.packagePrefs.end()) {
        return it->second;
    }
    if (receipt) return {receipt->channel, receipt->pinnedVersion};
    return {config.defaultChannel, {}};
}

PluginManifest ResolveManifestForRelease(
    const CatalogEntry& entry,
    const ReleaseAssetInfo& release,
    Network::IHttpTransport* transport,
    const MarketConfig* config,
    const std::filesystem::path& dataRoot) {
    if (release.releaseManifest.has_value() && release.releaseManifest->id == entry.manifest.id) {
        return *release.releaseManifest;
    }

    std::string repo = entry.repoFullName;
    if (repo.empty()) {
        for (const auto& s : entry.allSources) {
            if (!s.repoFullName.empty()) {
                repo = s.repoFullName;
                break;
            }
        }
    }
    if (repo.empty()) {
        repo = ExtractRepoFullNameFromUrl(entry.manifest.repositoryUrl);
    }

    if (!repo.empty() && !release.releaseTag.empty()) {
        const std::string rawUrl = BuildRepoRawFileUrl(
            entry.manifest.repositoryUrl, repo, release.releaseTag, "gakuloader-plugin.json");
        const std::filesystem::path cacheDir = dataRoot.empty()
            ? std::filesystem::path{}
            : (dataRoot / L"feeds-cache" / L"release-manifests");
        const MarketConfig defaultCfg;
        const MarketConfig& cfg = config ? *config : defaultCfg;

        Network::HttpResponse resp;
        if (transport) {
            if (!cacheDir.empty()) {
                resp = Network::FetchWithCache(*transport, rawUrl, cfg, cacheDir, false);
            } else {
                resp = transport->Request(rawUrl, cfg, {});
            }
        } else if (!cacheDir.empty()) {
            const std::string key = Crypto::ComputeSha256Hex(
                reinterpret_cast<const uint8_t*>(rawUrl.data()), rawUrl.size());
            std::string body, readErr;
            if (Utils::ReadTextFile(cacheDir / Utils::Utf8ToWide(key + ".body"), body, readErr)) {
                resp.ok = true;
                resp.body = std::move(body);
            }
        }

        if (resp.ok && !resp.body.empty()) {
            PluginManifest parsed;
            std::string parseErr;
            const bool parsedOk = (entry.primaryTier == TrustTier::GithubDiscovered)
                ? ParseLenientManifestJsonText(resp.body, entry.repoFullName, parsed, parseErr)
                : ParseManifestJsonText(resp.body, parsed, parseErr);
            if (parsedOk && parsed.id == entry.manifest.id) {
                return parsed;
            }
        }
    }

    return entry.manifest;
}

std::optional<PluginManifest> LoadAuthoritativeInstalledManifest(
    const std::filesystem::path& dataRoot,
    const std::string& packageId,
    const std::optional<InstallReceipt>& receipt,
    const std::vector<CatalogEntry>& catalog) {
    if (!dataRoot.empty() && Utils::IsValidPluginId(packageId)) {
        const auto mPath = dataRoot / L"manifests" / Utils::Utf8ToWide(packageId + ".json");
        std::string text, err;
        if (Utils::ReadTextFile(mPath, text, err)) {
            PluginManifest m;
            if (ParseManifestJsonText(text, m, err) && m.id == packageId) {
                return m;
            }
        }
    }

    const std::string recRepo = receipt.has_value()
        ? NormalizeRepoKey(receipt->repoFullName, receipt->repositoryUrl)
        : std::string{};
    if (!recRepo.empty()) {
        for (const auto& e : catalog) {
            if (e.manifest.id == packageId &&
                NormalizeRepoKey(e.repoFullName, e.manifest.repositoryUrl) == recRepo) {
                return e.manifest;
            }
        }
    }

    const CatalogEntry* best = nullptr;
    for (const auto& e : catalog) {
        if (e.manifest.id != packageId) continue;
        if (!best || static_cast<int>(e.primaryTier) < static_cast<int>(best->primaryTier)) {
            best = &e;
        }
    }
    if (best) return best->manifest;
    return std::nullopt;
}

namespace {
bool NormalizeRegistryPackageToManifestObj(const json& item, json& outNormalized) {
    if (!item.is_object() || item.contains("manifest") || item.contains("schema")) {
        return false;
    }
    outNormalized = item;
    outNormalized["schema"] = "gakuloader-plugin/1";
    return true;
}

bool ParseFeedItemsInternal(
    const std::string& jsonText,
    TrustTier authoritativeTier,
    const std::string& feedId,
    const std::string& feedName,
    const std::string& sourceUrl,
    std::vector<std::pair<PluginManifest, ProvenanceSource>>& outItems,
    std::string& outGeneratedAtUtc,
    std::string& outError,
    std::vector<std::string>* outWarnings = nullptr) {
    outItems.clear();
    outGeneratedAtUtc.clear();
    outError.clear();

    json doc;
    try {
        doc = ParseJsonUtf8(jsonText);
    } catch (const std::exception& e) {
        outError = std::string("Invalid feed JSON: ") + e.what();
        return false;
    }
    if (!doc.is_object()) {
        outError = "Feed root must be a JSON object";
        return false;
    }
    const std::string feedSchema = doc.value("schema", "");
    const bool isRegistryFeed = (feedSchema == "gakuloader-registry/1");
    outGeneratedAtUtc = doc.value("generatedAt", doc.value("generatedAtUtc", doc.value("updatedAt", doc.value("updatedAtUtc", ""))));

    const json* arr = nullptr;
    if (doc.contains("packages") && doc["packages"].is_array()) arr = &doc["packages"];
    else if (doc.contains("repositories") && doc["repositories"].is_array()) arr = &doc["repositories"];
    else if (doc.contains("plugins") && doc["plugins"].is_array()) arr = &doc["plugins"];

    if (!arr) {
        outError = "Feed missing packages/repositories array";
        return false;
    }

    for (size_t idx = 0; idx < arr->size(); ++idx) {
        const auto& item = (*arr)[idx];
        if (!item.is_object()) {
            if (outWarnings) {
                outWarnings->push_back("Rejected non-object feed item #" + std::to_string(idx) + " in " + feedName);
            }
            continue;
        }
        json normalizedManifest;
        const json* manifestObjPtr = nullptr;
        if (item.contains("manifest") && item["manifest"].is_object()) {
            manifestObjPtr = &item["manifest"];
        } else if (isRegistryFeed && NormalizeRegistryPackageToManifestObj(item, normalizedManifest)) {
            manifestObjPtr = &normalizedManifest;
        } else {
            manifestObjPtr = &item;
        }

        PluginManifest m;
        std::string mErr;
        if (!ValidateManifestObj(*manifestObjPtr, m, mErr)) {
            if (outWarnings) {
                const std::string itemId = item.value("id", manifestObjPtr->value("id", ""));
                outWarnings->push_back(
                    "Rejected item #" + std::to_string(idx) +
                    (itemId.empty() ? "" : (" (" + itemId + ")")) +
                    " in " + feedName + ": " + mErr);
            }
            continue;
        }

        ProvenanceSource src;
        // Trust clamping: NEVER accept trustTier/tier from remote JSON!
        src.tier = authoritativeTier;
        src.feedId = feedId;
        src.feedName = feedName;
        src.sourceUrl = sourceUrl;

        const std::string itemRepoUrl = item.value("repositoryUrl", item.value("repository", m.repositoryUrl));
        if (m.repositoryUrl.empty() && !itemRepoUrl.empty()) {
            m.repositoryUrl = itemRepoUrl;
        }
        src.repoFullName = item.value("repoFullName", item.value("fullName", ExtractRepoFullNameFromUrl(m.repositoryUrl)));
        src.defaultBranch = item.value("defaultBranch", m.defaultBranch);

        const std::string itemDistCh = item.value("distributionChannel", m.explicitDistributionChannel);
        if (itemDistCh == "community" || itemDistCh == "author") {
            src.explicitDistributionChannel = itemDistCh;
        }
        const std::string itemRevSt = item.value("reviewStatus", "");
        if (itemRevSt == "reviewed" || itemRevSt == "unreviewed") {
            src.explicitReviewStatus = itemRevSt;
        }
        src.pushedAtUtc = item.value("pushedAt", item.value("pushedAtUtc", ""));
        src.addedAtUtc = item.value("addedAt", item.value("addedAtUtc", item.value("verifiedAt", "")));
        src.updatedAtUtc = item.value("updatedAt", item.value("updatedAtUtc", m.updatedAtUtc));
        src.stars = item.value("stars", uint32_t{0});
        src.hasPluginManifest = isRegistryFeed ||
            (item.contains("manifest") && item["manifest"].is_object()) ||
            item.value("schema", "") == "gakuloader-plugin/1";
        src.repoAbout = Utils::TrimAscii(item.value("description", item.value("repoAbout", "")));
        if (item.contains("topics") && item["topics"].is_array()) {
            const auto topics = JsonStringList(item, "topics");
            if (HasPluginTopicInList(topics)) src.hasPluginTopic = true;
            if (HasGakuLoaderTopicInList(topics)) src.mentionsGakuLoader = true;
        }
        if (HasGakuLoaderMention(src.repoAbout)) src.mentionsGakuLoader = true;
        if (item.contains("owner") && item["owner"].is_object()) {
            src.owner = ParseOwnerObj(item["owner"]);
        }
        if (item.contains("upstream")) {
            src.upstream = ParseUpstreamObj(item["upstream"]);
            if (!m.upstream.has_value() && src.upstream.has_value()) {
                m.upstream = src.upstream;
            }
        } else if (m.upstream.has_value()) {
            src.upstream = m.upstream;
        }

        if (!m.version.empty()) {
            ApplyRevisionDerivationAndCheckConsistency(
                m, &src, m.version, m.revision, outWarnings, "manifest");
        }

        src.hasPublishedRelease = ReadPublishedReleaseFlag(item);
        auto readRelease = [&](const json& rel) {
            if (!rel.is_object() || rel.value("draft", false)) return;
            ReleaseAssetInfo info = ParseReleaseObj(rel);
            if (info.version.empty()) return;
            src.hasPublishedRelease = true;
            if (info.downloadUrl.empty()) return;
            ApplyRevisionDerivationAndCheckConsistency(
                m, &src, info.releaseTag.empty() ? info.version : info.releaseTag,
                info.revision, outWarnings, info.version);
            src.releases.push_back(std::move(info));
        };
        if (item.contains("releases") && item["releases"].is_array()) {
            for (const auto& rel : item["releases"]) readRelease(rel);
        } else {
            if (item.contains("latestRelease") && item["latestRelease"].is_object()) {
                readRelease(item["latestRelease"]);
            } else if (item.contains("latest")) {
                readRelease(item["latest"]);
            }
            if (item.contains("latestPrerelease")) readRelease(item["latestPrerelease"]);
        }

        // Sort releases newest SemVer (and highest revision on tie) first
        std::sort(src.releases.begin(), src.releases.end(), [](const ReleaseAssetInfo& a, const ReleaseAssetInfo& b) {
            const auto va = SemVer::Parse(a.version);
            const auto vb = SemVer::Parse(b.version);
            if (va.valid && vb.valid) {
                const int cmp = SemVer::Compare(va, vb);
                if (cmp != 0) return cmp > 0;
                if (a.revision.has_value() != b.revision.has_value()) return a.revision.has_value();
                if (a.revision.has_value() && *a.revision != *b.revision) return *a.revision > *b.revision;
                return false;
            }
            return a.version > b.version;
        });
        src.hasRelease = !src.releases.empty();

        outItems.emplace_back(std::move(m), std::move(src));
    }
    return true;
}
} // namespace

bool ParseFeedJsonText(
    const std::string& jsonText,
    TrustTier authoritativeTier,
    const std::string& feedId,
    const std::string& feedName,
    const std::string& sourceUrl,
    std::vector<ProvenanceSource>& outSources,
    std::map<std::string, PluginManifest>& outManifests,
    std::string& outGeneratedAtUtc,
    std::string& outError,
    std::vector<std::string>* outWarnings) {
    outSources.clear();
    outManifests.clear();
    std::vector<std::pair<PluginManifest, ProvenanceSource>> items;
    if (!ParseFeedItemsInternal(
            jsonText, authoritativeTier, feedId, feedName, sourceUrl,
            items, outGeneratedAtUtc, outError, outWarnings)) {
        return false;
    }
    for (auto& [m, src] : items) {
        outManifests[m.id] = m;
        outSources.push_back(std::move(src));
    }
    return true;
}

bool ParseWithdrawnJsonText(
    const std::string& jsonText,
    std::unordered_map<std::string, WithdrawnInfo>& outWithdrawn,
    std::string& outError) {
    outWithdrawn.clear();
    outError.clear();
    try {
        const json doc = ParseJsonUtf8(jsonText);
        if (!doc.is_object()) {
            outError = "withdrawn.json must be an object";
            return false;
        }
        const json* arr = nullptr;
        if (doc.contains("withdrawn") && doc["withdrawn"].is_array()) arr = &doc["withdrawn"];
        else if (doc.contains("packages") && doc["packages"].is_array()) arr = &doc["packages"];
        if (!arr) return true;

        for (const auto& item : *arr) {
            if (!item.is_object()) continue;
            const std::string id = item.value("id", item.value("packageId", ""));
            if (id.empty()) continue;
            WithdrawnInfo wi;
            wi.withdrawn = true;
            wi.reason = item.value("reason", "Withdrawn by registry maintainers");
            wi.replacementId = item.value("replacementId", "");
            wi.severity = item.value("severity", "high");
            outWithdrawn[id] = std::move(wi);
        }
        return true;
    } catch (const std::exception& e) {
        outError = std::string("Invalid withdrawn.json: ") + e.what();
        return false;
    }
}

bool ParseCompatibilityJsonText(
    const std::string& jsonText,
    std::unordered_map<std::string, CompatibilityInfo>& outCompatibility,
    std::string& outError) {
    outCompatibility.clear();
    outError.clear();
    try {
        const json doc = ParseJsonUtf8(jsonText);
        if (!doc.is_object()) {
            outError = "compatibility.json must be an object";
            return false;
        }
        const json* arr = nullptr;
        if (doc.contains("entries") && doc["entries"].is_array()) arr = &doc["entries"];
        else if (doc.contains("packages") && doc["packages"].is_array()) arr = &doc["packages"];
        if (!arr) return true;

        for (const auto& item : *arr) {
            if (!item.is_object()) continue;
            const std::string id = item.value("id", item.value("packageId", ""));
            if (id.empty()) continue;

            CompatibilityInfo ci;
            ci.source = "registry";
            ci.status = item.value("status", "");
            ci.minLoaderVersion = item.value("minLoaderVersion", "");
            ci.abiVersion = item.value("abiVersion", 0u);
            ci.note = item.value("note", "");
            if (item.contains("localizedNotes") && item["localizedNotes"].is_object()) {
                for (const auto& [k, v] : item["localizedNotes"].items()) {
                    if (v.is_string()) ci.localizedNotes[k] = v.get<std::string>();
                }
            }
            if (item.contains("conflicts") && item["conflicts"].is_array()) {
                for (const auto& c : item["conflicts"]) {
                    if (c.is_string()) {
                        ManifestConflict conf;
                        conf.id = c.get<std::string>();
                        if (!conf.id.empty()) ci.conflicts.push_back(std::move(conf));
                    } else if (c.is_object()) {
                        ManifestConflict conf;
                        conf.id = c.value("id", "");
                        conf.versionRange = c.value("versionRange", "*");
                        conf.reason = c.value("reason", "");
                        if (!conf.id.empty()) ci.conflicts.push_back(std::move(conf));
                    }
                }
            }
            outCompatibility[id] = std::move(ci);
        }
        return true;
    } catch (const std::exception& e) {
        outError = std::string("Invalid compatibility.json: ") + e.what();
        return false;
    }
}

std::vector<CatalogEntry> MergeCatalogSources(
    const std::vector<std::pair<PluginManifest, ProvenanceSource>>& items,
    const std::unordered_map<std::string, WithdrawnInfo>& withdrawnMap,
    const std::unordered_map<std::string, CompatibilityInfo>& compatibilityMap,
    std::vector<std::string>* outWarnings) {
    struct Bucket {
        PluginManifest bestManifest;
        ProvenanceSource bestSource;
        int bestRank{999};
        std::string repoFullName;
        std::vector<ProvenanceSource> allSources;
    };
    std::map<std::string, Bucket> buckets;

    for (const auto& [manifest, source] : items) {
        const int rank = static_cast<int>(source.tier);
        std::string displayRepo = source.repoFullName;
        if (displayRepo.empty() && !manifest.repositoryUrl.empty()) {
            displayRepo = ExtractRepoFullNameFromUrl(manifest.repositoryUrl);
        }
        const std::string repoKey = NormalizeRepoKey(displayRepo, manifest.repositoryUrl);
        const std::string bucketKey = repoKey.empty() ? manifest.id : (manifest.id + "#" + repoKey);

        auto it = buckets.find(bucketKey);
        if (it == buckets.end()) {
            Bucket b;
            b.bestManifest = manifest;
            b.bestSource = source;
            if (b.bestSource.repoFullName.empty()) b.bestSource.repoFullName = displayRepo;
            b.bestRank = rank;
            b.repoFullName = displayRepo;
            b.allSources.push_back(b.bestSource);
            buckets.emplace(bucketKey, std::move(b));
        } else {
            // Preserve every source for the same (id, repoFullName) while deduplicating by highest trust tier.
            ProvenanceSource srcCopy = source;
            if (srcCopy.repoFullName.empty()) srcCopy.repoFullName = displayRepo;
            bool dupFeed = false;
            for (const auto& existing : it->second.allSources) {
                if (existing.tier == srcCopy.tier && existing.feedId == srcCopy.feedId &&
                    existing.sourceUrl == srcCopy.sourceUrl) {
                    dupFeed = true;
                    break;
                }
            }
            if (!dupFeed) {
                it->second.allSources.push_back(srcCopy);
            }
            if (it->second.repoFullName.empty() && !displayRepo.empty()) {
                it->second.repoFullName = displayRepo;
            }
            if (rank < it->second.bestRank ||
                (rank == it->second.bestRank && !it->second.bestSource.hasRelease && srcCopy.hasRelease)) {
                auto prevReadmes = std::move(it->second.bestManifest.localizedReadmes);
                it->second.bestRank = rank;
                it->second.bestManifest = manifest;
                if (it->second.bestManifest.localizedReadmes.empty() && !prevReadmes.empty()) {
                    it->second.bestManifest.localizedReadmes = std::move(prevReadmes);
                }
                it->second.bestSource = std::move(srcCopy);
            } else if (it->second.bestManifest.localizedReadmes.empty() && !manifest.localizedReadmes.empty()) {
                it->second.bestManifest.localizedReadmes = manifest.localizedReadmes;
            }
        }
    }

    std::vector<CatalogEntry> out;
    out.reserve(buckets.size());
    for (auto& [bucketKey, bucket] : buckets) {
        std::sort(bucket.allSources.begin(), bucket.allSources.end(),
            [](const ProvenanceSource& a, const ProvenanceSource& b) {
                return static_cast<int>(a.tier) < static_cast<int>(b.tier);
            });

        CatalogEntry entry;
        entry.manifest = std::move(bucket.bestManifest);
        entry.entryKey = bucketKey;
        entry.repoFullName = !bucket.repoFullName.empty()
            ? bucket.repoFullName
            : ExtractRepoFullNameFromUrl(entry.manifest.repositoryUrl);
        entry.primaryTier = bucket.bestSource.tier;
        entry.primaryFeedId = bucket.bestSource.feedId;
        entry.primarySourceUrl = bucket.bestSource.sourceUrl;
        entry.releases = bucket.bestSource.releases;
        if (entry.releases.empty()) {
            for (const auto& s : bucket.allSources) {
                if (!s.releases.empty()) {
                    entry.releases = s.releases;
                    break;
                }
            }
        }
        entry.hasRelease = !entry.releases.empty();
        if (entry.hasRelease) entry.hasPublishedRelease = true;

        // Merge same-repo activity, stars, owner, defaultBranch, upstream, addedAt
        std::string explicitChannel = bucket.bestSource.explicitDistributionChannel;
        if (explicitChannel.empty()) explicitChannel = entry.manifest.explicitDistributionChannel;

        std::string explicitReview = bucket.bestSource.explicitReviewStatus;
        std::string defaultBranch = !bucket.bestSource.defaultBranch.empty()
            ? bucket.bestSource.defaultBranch
            : entry.manifest.defaultBranch;
        std::string addedAt = bucket.bestSource.addedAtUtc;
        std::string pushedAt = bucket.bestSource.pushedAtUtc;
        std::string manifestUpdated = !bucket.bestSource.updatedAtUtc.empty()
            ? bucket.bestSource.updatedAtUtc
            : entry.manifest.updatedAtUtc;
        uint32_t stars = bucket.bestSource.stars;
        OwnerProfile owner = bucket.bestSource.owner;

        for (const auto& s : bucket.allSources) {
            if (s.hasPublishedRelease == true || (!entry.hasPublishedRelease && s.hasPublishedRelease)) {
                entry.hasPublishedRelease = s.hasPublishedRelease;
            }
            if (explicitChannel.empty() && !s.explicitDistributionChannel.empty()) {
                explicitChannel = s.explicitDistributionChannel;
            }
            if (defaultBranch.empty() && !s.defaultBranch.empty()) {
                defaultBranch = s.defaultBranch;
            }
            if (addedAt.empty() && !s.addedAtUtc.empty()) {
                addedAt = s.addedAtUtc;
            }
            if (manifestUpdated.empty() && !s.updatedAtUtc.empty()) {
                manifestUpdated = s.updatedAtUtc;
            }
            pushedAt = MaxIso8601Utc(pushedAt, s.pushedAtUtc);
            if (s.stars > stars) stars = s.stars;
            if (owner.login.empty() && !s.owner.login.empty()) {
                owner = s.owner;
            } else if (!owner.login.empty() && owner.displayName.empty() && !s.owner.displayName.empty()) {
                owner.displayName = s.owner.displayName;
            }
            if ((!entry.manifest.upstream.has_value() || !entry.manifest.upstream->Present()) &&
                s.upstream.has_value() && s.upstream->Present()) {
                entry.manifest.upstream = s.upstream;
            }
            if (entry.repoAbout.empty() && !s.repoAbout.empty()) {
                entry.repoAbout = s.repoAbout;
            }
            for (const auto& [rk, rv] : s.readmeLinesByLang) {
                if (!rv.empty() && entry.readmeLinesByLang[rk].empty()) {
                    entry.readmeLinesByLang[rk] = rv;
                }
            }
        }

        if (!entry.manifest.version.empty()) {
            ApplyRevisionDerivationAndCheckConsistency(
                entry.manifest, &bucket.bestSource, entry.manifest.version,
                entry.manifest.revision, outWarnings, "merged-manifest");
        }
        for (auto& rel : entry.releases) {
            ApplyRevisionDerivationAndCheckConsistency(
                entry.manifest, &bucket.bestSource,
                rel.releaseTag.empty() ? rel.version : rel.releaseTag,
                rel.revision, outWarnings, rel.version);
        }
        for (auto& s : bucket.allSources) {
            for (auto& rel : s.releases) {
                ApplyRevisionDerivationAndCheckConsistency(
                    entry.manifest, &s,
                    rel.releaseTag.empty() ? rel.version : rel.releaseTag,
                    rel.revision, outWarnings, rel.version);
            }
        }

        if (defaultBranch.empty()) defaultBranch = "main";
        entry.defaultBranch = defaultBranch;
        entry.stars = stars;
        entry.addedAtUtc = addedAt;
        entry.pushedAtUtc = pushedAt;
        entry.manifestUpdatedAtUtc = manifestUpdated;

        if (owner.login.empty() && !entry.repoFullName.empty()) {
            const size_t slash = entry.repoFullName.find('/');
            if (slash != std::string::npos && slash > 0) {
                owner.login = entry.repoFullName.substr(0, slash);
                owner.profileUrl = BuildRepoHostBaseUrl(entry.manifest.repositoryUrl) + "/" + owner.login;
            }
        }
        entry.owner = std::move(owner);

        // Distribution channel: ONLY Gaku-Mod-Tools/* (official community repos) gets Community badge.
        if (entry.primaryTier == TrustTier::Official ||
            Utils::StartsWithAsciiIgnoreCase(entry.repoFullName, "Gaku-Mod-Tools/")) {
            entry.distributionChannel = DistributionChannel::Community;
        } else {
            entry.distributionChannel = DistributionChannel::Author;
        }

        // Review status:
        // - Official defaults to Reviewed unless explicitly marked "unreviewed".
        // - Curated requires explicit "reviewed" (and compatibility confirmation in registry).
        // - CustomFeed / GithubDiscovered / LocalManual remain Unreviewed.
        if (entry.primaryTier == TrustTier::Official) {
            entry.reviewStatus = (explicitReview == "unreviewed")
                ? ReviewStatus::Unreviewed
                : ReviewStatus::Reviewed;
        } else if (entry.primaryTier == TrustTier::Curated) {
            entry.reviewStatus = (explicitReview == "reviewed")
                ? ReviewStatus::Reviewed
                : ReviewStatus::Unreviewed;
        } else {
            entry.reviewStatus = ReviewStatus::Unreviewed;
        }
        entry.unreviewed = (entry.reviewStatus == ReviewStatus::Unreviewed);

        bool anyManifest = (entry.primaryTier == TrustTier::Official ||
            entry.primaryTier == TrustTier::Curated ||
            entry.primaryTier == TrustTier::CustomFeed);
        bool anyPluginTopic = false;
        bool anyMentionGakuLoader = false;
        for (const auto& s : bucket.allSources) {
            if (s.hasPluginManifest) anyManifest = true;
            if (s.hasPluginTopic) anyPluginTopic = true;
            if (s.mentionsGakuLoader) anyMentionGakuLoader = true;
        }
        if (HasGakuLoaderMention(entry.repoAbout)) {
            anyMentionGakuLoader = true;
        }
        if (entry.reviewStatus == ReviewStatus::Reviewed) {
            entry.resultCategory = ResultCategory::Reviewed;
            entry.unconfirmedCompatibility = false;
        } else if (anyManifest || anyPluginTopic ||
                   entry.primaryTier == TrustTier::Official ||
                   entry.primaryTier == TrustTier::Curated ||
                   entry.primaryTier == TrustTier::CustomFeed) {
            entry.resultCategory = ResultCategory::UnreviewedPlugin;
            entry.unconfirmedCompatibility = false;
        } else if (anyMentionGakuLoader) {
            entry.resultCategory = ResultCategory::PotentialCompatible;
            entry.unconfirmedCompatibility = true;
        } else {
            entry.resultCategory = ResultCategory::OtherMod;
            entry.unconfirmedCompatibility = true;
        }

        RefreshUnreviewedEntrySummaries(entry);

        // V1 effectiveUpdatedAtUtc: max(pushedAt, latestRelease.publishedAt), fallback to manifest/catalog updatedAt
        for (const auto& rel : entry.releases) {
            entry.latestReleaseAtUtc = MaxIso8601Utc(entry.latestReleaseAtUtc, rel.publishedAtUtc);
        }
        const std::string githubActivity = MaxIso8601Utc(entry.latestReleaseAtUtc, entry.pushedAtUtc);
        entry.effectiveUpdatedAtUtc = !githubActivity.empty() ? githubActivity : entry.manifestUpdatedAtUtc;
        entry.updatedAtUtc = entry.effectiveUpdatedAtUtc;
        entry.iconUrl = ResolveIconRawUrl(entry.manifest.icon, entry.repoFullName, entry.defaultBranch, entry.manifest.repositoryUrl);
        entry.iconDarkUrl = ResolveIconRawUrl(entry.manifest.iconDark, entry.repoFullName, entry.defaultBranch, entry.manifest.repositoryUrl);

        entry.allSources = std::move(bucket.allSources);

        if (auto wit = withdrawnMap.find(entry.manifest.id); wit != withdrawnMap.end()) {
            entry.withdrawn = wit->second;
        }
        if (auto cit = compatibilityMap.find(entry.manifest.id); cit != compatibilityMap.end()) {
            entry.compatibility = cit->second;
            entry.compatibility.source = "registry";
            if (entry.compatibility.minLoaderVersion.empty()) {
                entry.compatibility.minLoaderVersion = entry.manifest.minLoaderVersion;
            }
            if (entry.compatibility.abiVersion == 0) {
                entry.compatibility.abiVersion = entry.manifest.abiVersion;
            }
        } else {
            entry.compatibility.source = "manifest";
            entry.compatibility.status.clear();
            entry.compatibility.minLoaderVersion = entry.manifest.minLoaderVersion;
            entry.compatibility.abiVersion = entry.manifest.abiVersion;
            entry.compatibility.conflicts = entry.manifest.conflicts;
            if (entry.primaryTier == TrustTier::GithubDiscovered &&
                entry.compatibility.minLoaderVersion.empty()) {
                entry.compatibility.note =
                    "Discovered via community directory or GitHub without a complete manifest or review; compatibility is not guaranteed.";
                entry.compatibility.localizedNotes["zh-CN"] =
                    "\xE6\x9D\xA5\xE6\xBA\x90\xE4\xBA\x8E\xE7\xA4\xBE\xE5\x8C\xBA\xE7\x9B\xAE\xE5\xBD\x95\xE6\x88\x96 GitHub \xE8\x87\xAA\xE5\x8A\xA8\xE5\x8F\x91\xE7\x8E\xB0\xEF\xBC\x8C\xE6\x9C\xAA\xE6\x8F\x90\xE4\xBE\x9B\xE5\xAE\x8C\xE6\x95\xB4\xE6\xB8\x85\xE5\x8D\x95\xE6\x88\x96\xE6\x9C\xAA\xE7\xBB\x8F\xE5\xAE\xA1\xE6\xA0\xB8\xEF\xBC\x8C\xE4\xB8\x8D\xE4\xBF\x9D\xE8\xAF\x81\xE5\x85\xBC\xE5\xAE\xB9\xE6\x80\xA7\xE3\x80\x82";
                entry.compatibility.localizedNotes["zh-TW"] =
                    "\xE4\xBE\x86\xE6\xBA\x90\xE6\x96\xBC\xE7\xA4\xBE\xE7\xBE\xA4\xE7\x9B\xAE\xE9\x8C\x84\xE6\x88\x96 GitHub \xE8\x87\xAA\xE5\x8B\x95\xE7\x99\xBC\xE7\x8F\xBE\xEF\xBC\x8C\xE6\x9C\xAA\xE6\x8F\x90\xE4\xBE\x9B\xE5\xAE\x8C\xE6\x95\xB4\xE6\xB8\x85\xE5\x96\xAE\xE6\x88\x96\xE6\x9C\xAA\xE7\xB6\x93\xE5\xAF\xA9\xE6\xA0\xB8\xEF\xBC\x8C\xE4\xB8\x8D\xE4\xBF\x9D\xE8\xAD\x89\xE7\x9B\xB8\xE5\xAE\xB9\xE6\x80\xA7\xE3\x80\x82";
                entry.compatibility.localizedNotes["en"] = entry.compatibility.note;
                entry.compatibility.localizedNotes["ja"] =
                    "\xE3\x82\xB3\xE3\x83\x9F\xE3\x83\xA5\xE3\x83\x8B\xE3\x83\x86\xE3\x82\xA3\xE3\x83\x87\xE3\x82\xA3\xE3\x83\xAC\xE3\x82\xAF\xE3\x83\x88\xE3\x83\xAA\xE3\x81\xBE\xE3\x81\x9F\xE3\x81\xAF GitHub \xE3\x81\x8B\xE3\x82\x89\xE8\x87\xAA\xE5\x8B\x95\xE6\xA4\x9C\xE5\x87\xBA\xE3\x81\x95\xE3\x82\x8C\xE3\x81\x9F\xE3\x82\x82\xE3\x81\xAE\xE3\x81\xA7\xE3\x80\x81\xE5\xAE\x8C\xE5\x85\xA8\xE3\x81\xAA\xE3\x83\x9E\xE3\x83\x8B\xE3\x83\x95\xE3\x82\xA7\xE3\x82\xB9\xE3\x83\x88\xE3\x81\x8C\xE3\x81\xAA\xE3\x81\x84\xE3\x81\x8B\xE6\x9C\xAA\xE5\xAF\xA9\xE6\x9F\xBB\xE3\x81\xAE\xE3\x81\x9F\xE3\x82\x81\xE3\x80\x81\xE4\xBA\x92\xE6\x8F\x9B\xE6\x80\xA7\xE3\x81\xAF\xE4\xBF\x9D\xE8\xA8\xBC\xE3\x81\x95\xE3\x82\x8C\xE3\x81\xBE\xE3\x81\x9B\xE3\x82\x93\xE3\x80\x82";
            }
        }
        out.push_back(std::move(entry));
    }

    std::sort(out.begin(), out.end(), [](const CatalogEntry& a, const CatalogEntry& b) {
        const int updCmp = CompareIso8601UtcDesc(a.effectiveUpdatedAtUtc, b.effectiveUpdatedAtUtc);
        if (updCmp != 0) return updCmp < 0;
        const int addCmp = CompareIso8601UtcDesc(a.addedAtUtc, b.addedAtUtc);
        if (addCmp != 0) return addCmp < 0;
        return Utils::ToLowerAscii(a.manifest.name) < Utils::ToLowerAscii(b.manifest.name);
    });
    return out;
}

OriginPinStatus CheckOriginPinning(
    const std::optional<InstallReceipt>& receipt,
    TrustTier candidateTier,
    const std::string& candidateFeedId,
    const std::string& candidateOriginUrl,
    const std::string& candidateRepoFullName) {
    OriginPinStatus st;
    st.candidateTier = candidateTier;
    st.candidateFeedId = candidateFeedId;
    st.candidateOriginUrl = candidateOriginUrl;

    if (!receipt.has_value()) {
        st.pinned = false;
        st.originMatches = true;
        st.requiresUserConfirmation = false;
        return st;
    }

    st.pinned = true;
    st.pinnedTier = receipt->originTier;
    st.pinnedFeedId = receipt->originFeedId;
    st.pinnedOriginUrl = receipt->originUrl;

    const std::string recRepo = NormalizeRepoKey(receipt->repoFullName, receipt->repositoryUrl);
    const std::string candRepo = NormalizeRepoKey(candidateRepoFullName, candidateOriginUrl);

    bool repoMatches = false;
    const bool sameTier = (receipt->originTier == candidateTier);
    bool sameFeed = false;
    bool sameUrl = false;

    if (!recRepo.empty() && !candRepo.empty()) {
        repoMatches = AreSameRepoIdentity(
            receipt->repoFullName, receipt->repositoryUrl,
            candidateRepoFullName, candidateOriginUrl);
        sameFeed = (receipt->originFeedId == candidateFeedId) ||
                   (receipt->originTier == TrustTier::Official && candidateTier == TrustTier::Official);
        sameUrl = (receipt->originTier != TrustTier::CustomFeed) ||
                  (receipt->originUrl == candidateOriginUrl);
    } else if (recRepo.empty() && candRepo.empty()) {
        // Neither side has repo identity: require strict match across tier, feedId, and originUrl.
        // LocalManual can never silently match a remote origin (sameTier is false).
        repoMatches = true;
        sameFeed = (receipt->originFeedId == candidateFeedId);
        sameUrl = (receipt->originUrl == candidateOriginUrl);
    } else {
        // One side has repository identity and the other is unknown -> never assume match.
        repoMatches = false;
    }

    if (repoMatches && sameTier && sameFeed && sameUrl) {
        st.originMatches = true;
        st.requiresUserConfirmation = false;
    } else {
        st.originMatches = false;
        st.requiresUserConfirmation = true;
        st.message = std::string("Origin Pinning: installed from ") +
            TrustTierToString(receipt->originTier) + " (" + receipt->originFeedId +
            (!recRepo.empty() ? (", " + recRepo) : "") +
            "), candidate update is from " + TrustTierToString(candidateTier) +
            " (" + candidateFeedId +
            (!candRepo.empty() ? (", " + candRepo) : "") +
            "). Explicit user confirmation required.";
    }
    return st;
}

std::optional<ReleaseAssetInfo> SelectBestRelease(
    const CatalogEntry& entry,
    ReleaseChannel channel,
    const std::string& pinnedVersion,
    const ProvenanceSource* source) {
    auto select = [&](const std::vector<ReleaseAssetInfo>& releases) -> const ReleaseAssetInfo* {
        const ReleaseAssetInfo* best = nullptr;
        for (const auto& release : releases) {
            if (!pinnedVersion.empty() ? release.version != pinnedVersion
                : channel == ReleaseChannel::Stable && release.prerelease) continue;
            if (!best || ComparePackageReleaseVersion(
                    best->version, best->revision, release.version, release.revision) < 0) {
                best = &release;
            }
        }
        return best;
    };
    if (source) {
        if (const auto* best = select(source->releases)) return *best;
    }
    if (const auto* best = select(entry.releases)) return *best;
    return std::nullopt;
}

InstallPlan ResolveInstallPlan(
    const std::string& targetPackageId,
    const std::vector<CatalogEntry>& catalog,
    const std::map<std::string, InstallReceipt>& receipts,
    const std::vector<LocalPluginInfo>& localPlugins,
    const HostBuildSnapshot& hostInfo,
    const MarketConfig& config,
    const std::string& requestedVersion,
    std::optional<ReleaseChannel> channelOverride,
    bool confirmOriginSwitch,
    const std::string& overrideFeedId,
    const std::string& targetRepoFullName,
    bool confirmReplace,
    Network::IHttpTransport* transport,
    const std::filesystem::path& dataRoot) {
    InstallPlan plan;

    const std::string targetRepoNorm = Utils::ToLowerAscii(Utils::TrimAsciiView(targetRepoFullName));

    auto findEntry = [&](const std::string& id, const std::string& repoHintLower = "") -> const CatalogEntry* {
        if (!repoHintLower.empty()) {
            for (const auto& e : catalog) {
                if (e.manifest.id == id &&
                    NormalizeRepoKey(e.repoFullName, e.manifest.repositoryUrl) == repoHintLower) {
                    return &e;
                }
            }
        }
        const CatalogEntry* best = nullptr;
        for (const auto& e : catalog) {
            if (e.manifest.id == id) {
                if (!best || static_cast<int>(e.primaryTier) < static_cast<int>(best->primaryTier)) {
                    best = &e;
                }
            }
        }
        return best;
    };

    const auto receiptIt = receipts.find(targetPackageId);
    std::optional<InstallReceipt> existingReceipt;
    if (receiptIt != receipts.end()) existingReceipt = receiptIt->second;

    std::string rootRepoHint = targetRepoNorm;
    if (rootRepoHint.empty() && existingReceipt.has_value()) {
        rootRepoHint = NormalizeRepoKey(existingReceipt->repoFullName, existingReceipt->repositoryUrl);
    }

    const CatalogEntry* rootEntry = findEntry(targetPackageId, rootRepoHint);
    if (!rootEntry) {
        plan.blockReason = "Package not found in catalog: " + targetPackageId;
        return plan;
    }

    if (rootEntry->withdrawn.withdrawn) {
        plan.blockReason = "Package is withdrawn: " + rootEntry->withdrawn.reason;
        if (!rootEntry->withdrawn.replacementId.empty()) {
            plan.blockReason += " (Recommended replacement: " + rootEntry->withdrawn.replacementId + ")";
        }
        return plan;
    }

    // Select source (either pinned origin, explicit overrideFeedId, or primary source)
    const ProvenanceSource* chosenSource = nullptr;
    if (!overrideFeedId.empty()) {
        for (const auto& s : rootEntry->allSources) {
            if (s.feedId == overrideFeedId) {
                chosenSource = &s;
                break;
            }
        }
    }

    const std::string candRepoLower = NormalizeRepoKey(rootEntry->repoFullName, rootEntry->manifest.repositoryUrl);
    const std::string recRepoLower = existingReceipt.has_value()
        ? NormalizeRepoKey(existingReceipt->repoFullName, existingReceipt->repositoryUrl)
        : std::string{};
    const bool crossRepoConflict = existingReceipt.has_value() &&
        !recRepoLower.empty() && !candRepoLower.empty() &&
        !AreSameRepoIdentity(
            existingReceipt->repoFullName, existingReceipt->repositoryUrl,
            rootEntry->repoFullName, rootEntry->manifest.repositoryUrl);

    if (crossRepoConflict && !confirmReplace) {
        plan.requiresReplacement = true;
        plan.conflictingPackageId = existingReceipt->packageId;
        plan.conflictingRepo = existingReceipt->repoFullName.empty() ? recRepoLower : existingReceipt->repoFullName;
        plan.conflictingVersion = existingReceipt->version;
        plan.blockReason = "Conflicting repository installed for " + targetPackageId + " (" +
            plan.conflictingRepo + " v" + plan.conflictingVersion +
            "). Installing from " + rootEntry->repoFullName + " requires replacing the existing plugin.";
        return plan;
    }

    const auto* unmanagedRoot = !existingReceipt && targetPackageId != "gakuloader.core"
        ? FindLocalPluginForPackage(*rootEntry, localPlugins) : nullptr;
    const bool unmanagedCrossRepo = unmanagedRoot && !unmanagedRoot->runtimeRepositoryUrl.empty() &&
        !AreSameRepoIdentity("", unmanagedRoot->runtimeRepositoryUrl,
            rootEntry->repoFullName, rootEntry->manifest.repositoryUrl);

    if (!chosenSource && existingReceipt.has_value() && !confirmOriginSwitch && !crossRepoConflict) {
        for (const auto& s : rootEntry->allSources) {
            if (s.tier == existingReceipt->originTier && s.feedId == existingReceipt->originFeedId) {
                chosenSource = &s;
                break;
            }
        }
    }
    if (!chosenSource && !rootEntry->allSources.empty()) {
        chosenSource = &rootEntry->allSources.front();
    }

    const TrustTier candTier = chosenSource ? chosenSource->tier : rootEntry->primaryTier;
    const std::string candFeed = chosenSource ? chosenSource->feedId : rootEntry->primaryFeedId;
    const std::string candUrl = chosenSource ? chosenSource->sourceUrl : rootEntry->primarySourceUrl;
    const std::string candRepo = (chosenSource && !chosenSource->repoFullName.empty())
        ? chosenSource->repoFullName
        : rootEntry->repoFullName;

    if (!crossRepoConflict) {
        plan.originPin = CheckOriginPinning(existingReceipt, candTier, candFeed, candUrl, candRepo);
        if (plan.originPin.requiresUserConfirmation && !confirmOriginSwitch) {
            plan.blockReason = plan.originPin.message;
            return plan;
        }
    } else {
        // Explicit replacement from another fork/repository
        plan.originPin.pinned = true;
        plan.originPin.originMatches = false;
        plan.originPin.pinnedTier = existingReceipt->originTier;
        plan.originPin.pinnedFeedId = existingReceipt->originFeedId;
        plan.originPin.pinnedOriginUrl = existingReceipt->originUrl;
        plan.originPin.candidateTier = candTier;
        plan.originPin.candidateFeedId = candFeed;
        plan.originPin.candidateOriginUrl = candUrl;
        plan.originPin.requiresUserConfirmation = false;
    }

    // Resolve installed version map
    std::map<std::string, std::string> installedVersions;
    for (const auto& [id, r] : receipts) {
        installedVersions[id] = r.version;
    }
    for (const auto& lp : localPlugins) {
        if (!lp.pluginId.empty() && (!lp.version.empty() || !installedVersions.contains(lp.pluginId))) {
            installedVersions[lp.pluginId] = lp.version;
        }
    }
    if (!hostInfo.loaderVersion.empty()) {
        installedVersions["gakuloader.core"] = hostInfo.loaderVersion;
    }

    std::unordered_set<std::string> visited;
    std::unordered_set<std::string> visiting;
    std::vector<PlannedInstallStep> orderedSteps;
    std::map<std::string, PluginManifest> resolvedManifests;
    std::map<std::string, const CatalogEntry*> resolvedEntries;
    std::map<std::string, std::string> plannedExpectedFilesLower;

    auto resolveNode = [&](auto& self, const std::string& pkgId, bool isRoot,
                           const std::string& reqRange) -> bool {
        if (visited.count(pkgId)) return true;
        if (visiting.count(pkgId)) {
            plan.blockReason = "Dependency cycle detected involving " + pkgId;
            return false;
        }

        const CatalogEntry* entry = nullptr;
        const ProvenanceSource* nodeSource = nullptr;
        TrustTier nodeTier = TrustTier::LocalManual;
        std::string nodeFeed;
        std::string nodeUrl;
        std::string nodeRepo;

        if (isRoot) {
            entry = rootEntry;
            nodeSource = chosenSource;
            nodeTier = candTier;
            nodeFeed = candFeed;
            nodeUrl = candUrl;
            nodeRepo = candRepo;
        } else {
            // Strict dependency source selection & origin binding:
            // NEVER blindly pick the newest-pushed fork via naive findEntry(pkgId).
            std::vector<const CatalogEntry*> candidates;
            for (const auto& e : catalog) {
                if (e.manifest.id == pkgId) candidates.push_back(&e);
            }
            if (candidates.empty()) {
                plan.blockReason = "Missing required dependency in catalog: " + pkgId;
                return false;
            }

            if (auto depRecIt = receipts.find(pkgId); depRecIt != receipts.end()) {
                const InstallReceipt& depRec = depRecIt->second;
                const std::string depRecRepo = NormalizeRepoKey(depRec.repoFullName, depRec.repositoryUrl);

                if (!depRecRepo.empty()) {
                    for (const CatalogEntry* c : candidates) {
                        if (NormalizeRepoKey(c->repoFullName, c->manifest.repositoryUrl) == depRecRepo) {
                            entry = c;
                            break;
                        }
                    }
                } else {
                    for (const CatalogEntry* c : candidates) {
                        if (!NormalizeRepoKey(c->repoFullName, c->manifest.repositoryUrl).empty()) continue;
                        for (const auto& s : c->allSources) {
                            if (s.tier == depRec.originTier && s.feedId == depRec.originFeedId &&
                                s.sourceUrl == depRec.originUrl) {
                                entry = c;
                                nodeSource = &s;
                                break;
                            }
                        }
                        if (entry) break;
                    }
                }

                if (!entry) {
                    // Fallback only to identify cross-repo/origin conflict explicitly
                    int minRank = 999;
                    for (const CatalogEntry* c : candidates) {
                        const int r = static_cast<int>(c->primaryTier);
                        if (r < minRank) minRank = r;
                    }
                    std::vector<const CatalogEntry*> bestTierCands;
                    for (const CatalogEntry* c : candidates) {
                        if (static_cast<int>(c->primaryTier) == minRank) bestTierCands.push_back(c);
                    }
                    if (bestTierCands.size() > 1) {
                        plan.requiresReplacement = !depRecRepo.empty();
                        plan.conflictingPackageId = depRec.packageId;
                        plan.conflictingRepo = depRec.repoFullName.empty() ? depRecRepo : depRec.repoFullName;
                        plan.conflictingVersion = depRec.version;
                        plan.blockReason = "Installed dependency " + pkgId + " origin (" +
                            (depRec.repoFullName.empty() ? depRec.originFeedId : depRec.repoFullName) +
                            ") is unavailable and catalog has multiple ambiguous sources";
                        return false;
                    }
                    entry = bestTierCands.front();
                }

                const std::string depCandRepo = NormalizeRepoKey(entry->repoFullName, entry->manifest.repositoryUrl);
                const bool depCrossRepo = !depRecRepo.empty() && !depCandRepo.empty() &&
                    !AreSameRepoIdentity(
                        depRec.repoFullName, depRec.repositoryUrl,
                        entry->repoFullName, entry->manifest.repositoryUrl);
                if (depCrossRepo && !confirmReplace) {
                    plan.requiresReplacement = true;
                    plan.conflictingPackageId = depRec.packageId;
                    plan.conflictingRepo = depRec.repoFullName.empty() ? depRecRepo : depRec.repoFullName;
                    plan.conflictingVersion = depRec.version;
                    plan.blockReason = "Conflicting repository installed for dependency " + pkgId + " (" +
                        plan.conflictingRepo + " v" + plan.conflictingVersion +
                        "). Installing from " + entry->repoFullName + " requires replacing the existing plugin.";
                    return false;
                }

                if (!nodeSource && !confirmOriginSwitch && !depCrossRepo) {
                    for (const auto& s : entry->allSources) {
                        if (s.tier == depRec.originTier && s.feedId == depRec.originFeedId) {
                            nodeSource = &s;
                            break;
                        }
                    }
                }
                if (!nodeSource && !entry->allSources.empty()) {
                    nodeSource = &entry->allSources.front();
                }

                nodeTier = nodeSource ? nodeSource->tier : entry->primaryTier;
                nodeFeed = nodeSource ? nodeSource->feedId : entry->primaryFeedId;
                nodeUrl = nodeSource ? nodeSource->sourceUrl : entry->primarySourceUrl;
                nodeRepo = (nodeSource && !nodeSource->repoFullName.empty())
                    ? nodeSource->repoFullName
                    : entry->repoFullName;

                if (!depCrossRepo) {
                    const OriginPinStatus depPin = CheckOriginPinning(depRec, nodeTier, nodeFeed, nodeUrl, nodeRepo);
                    if (depPin.requiresUserConfirmation && !confirmOriginSwitch) {
                        plan.originPin = depPin;
                        plan.blockReason = depPin.message;
                        return false;
                    }
                }
            } else {
                // Dependency not installed via receipt: check manual local DLL conflict first
                if (!confirmReplace) {
                    const std::string& depEntryDll = entry ? entry->manifest.install.entryDll : std::string{};
                    for (const auto& lp : localPlugins) {
                        const bool idMatches = (!lp.pluginId.empty() && lp.pluginId == pkgId);
                        const bool dllMatches = (!depEntryDll.empty() && !lp.dllFilename.empty() &&
                            Utils::IEqualsAscii(lp.dllFilename, depEntryDll));
                        if ((idMatches || dllMatches) && pkgId != "gakuloader.core") {
                            plan.requiresReplacement = true;
                            plan.conflictingPackageId = lp.pluginId.empty() ? pkgId : lp.pluginId;
                            std::string conflictOrigin = "local-manual";
                            if (entry && !lp.runtimeRepositoryUrl.empty() &&
                                !AreSameRepoIdentity("", lp.runtimeRepositoryUrl, entry->repoFullName, entry->manifest.repositoryUrl)) {
                                const std::string rtRepo = ExtractRepoFullNameFromUrl(lp.runtimeRepositoryUrl);
                                conflictOrigin = rtRepo.empty() ? lp.runtimeRepositoryUrl : rtRepo;
                            }
                            plan.conflictingRepo = conflictOrigin;
                            std::string rawConflictVer = !lp.version.empty() ? lp.version : lp.peFileVersion;
                            if (!rawConflictVer.empty() && (rawConflictVer[0] == 'v' || rawConflictVer[0] == 'V')) {
                                rawConflictVer.erase(0, 1);
                            }
                            plan.conflictingVersion = std::move(rawConflictVer);
                            plan.blockReason = "Conflicting local plugin already installed for dependency " + pkgId +
                                " (" + lp.dllFilename + (plan.conflictingVersion.empty() ? "" : (" v" + plan.conflictingVersion)) +
                                "). Replace existing plugin to continue.";
                            return false;
                        }
                    }
                }

                // Prefer unique Official -> Curated -> CustomFeed -> GithubDiscovered;
                // if multiple distinct repos exist at the highest available tier, block with ambiguity error.
                int minRank = 999;
                for (const CatalogEntry* c : candidates) {
                    const int r = static_cast<int>(c->primaryTier);
                    if (r < minRank) minRank = r;
                }
                std::vector<const CatalogEntry*> bestTierCands;
                for (const CatalogEntry* c : candidates) {
                    if (static_cast<int>(c->primaryTier) == minRank) bestTierCands.push_back(c);
                }
                if (bestTierCands.size() > 1) {
                    std::string repoList;
                    for (const CatalogEntry* c : bestTierCands) {
                        if (!repoList.empty()) repoList += ", ";
                        repoList += c->repoFullName.empty() ? c->primaryFeedId : c->repoFullName;
                    }
                    plan.blockReason = "Ambiguous dependency sources for " + pkgId +
                        " at tier " + TrustTierToString(bestTierCands.front()->primaryTier) +
                        " (" + repoList + ")";
                    return false;
                }
                entry = bestTierCands.front();
                nodeSource = entry->allSources.empty() ? nullptr : &entry->allSources.front();
                nodeTier = nodeSource ? nodeSource->tier : entry->primaryTier;
                nodeFeed = nodeSource ? nodeSource->feedId : entry->primaryFeedId;
                nodeUrl = nodeSource ? nodeSource->sourceUrl : entry->primarySourceUrl;
                nodeRepo = (nodeSource && !nodeSource->repoFullName.empty())
                    ? nodeSource->repoFullName
                    : entry->repoFullName;
                if (entry->unreviewed) {
                    plan.warnings.push_back("Unreviewed GitHub-discovered dependency: " + pkgId +
                        (nodeRepo.empty() ? "" : (" (" + nodeRepo + ")")));
                }
            }
        }

        if (entry->withdrawn.withdrawn) {
            plan.blockReason = "Required dependency is withdrawn: " + pkgId;
            return false;
        }

        // Select version first, then resolve release-specific manifest for compatibility/dependency checks
        const auto receiptIt = receipts.find(pkgId);
        const auto* receipt = receiptIt == receipts.end() ? nullptr : &receiptIt->second;
        const auto pref = GetPackagePreference(config, pkgId, receipt);
        const ReleaseChannel chan = (isRoot && channelOverride.has_value())
            ? *channelOverride
            : pref.channel;
        const std::string pinnedVer = isRoot && !requestedVersion.empty()
            ? requestedVersion
            : pref.pinnedVersion;

        const auto selectedRel = SelectBestRelease(*entry, chan, pinnedVer, nodeSource);

        if (!selectedRel.has_value()) {
            plan.blockReason = "No downloadable release available for " + pkgId +
                (pinnedVer.empty() ? "" : (" (pinned " + pinnedVer + ")"));
            return false;
        }
        if (!reqRange.empty() && !SemVer::Satisfies(selectedRel->version, reqRange)) {
            plan.blockReason = "Available version " + selectedRel->version + " of " + pkgId +
                " does not satisfy required range " + reqRange;
            return false;
        }

        const auto installed = GetInstalledPackageVersion(*entry, receipt, localPlugins, hostInfo);
        const auto* unmanaged = !receipt && installed && pkgId != "gakuloader.core"
            ? FindLocalPluginForPackage(*entry, localPlugins) : nullptr;
        const bool switchingOrigin = isRoot && (crossRepoConflict || unmanagedCrossRepo ||
            (plan.originPin.pinned && !plan.originPin.originMatches));
        const int versionOrder = installed ? ComparePackageReleaseVersion(
            installed->version, installed->revision, selectedRel->version, selectedRel->revision) : 0;
        const bool isDowngrade = !switchingOrigin && versionOrder > 0;
        if (isDowngrade && (!isRoot || requestedVersion.empty())) {
            plan.blockReason = "The available release of " + pkgId + " (" + selectedRel->version +
                ") is older than the installed version (" + installed->version + ").";
            return false;
        }
        if (installed && versionOrder == 0 && !switchingOrigin && !unmanaged) {
            plan.blockReason = "No newer release available for " + pkgId + ".";
            return false;
        }
        if (isRoot && unmanagedRoot && !confirmReplace) {
            plan.requiresReplacement = true;
            plan.conflictingPackageId = unmanagedRoot->pluginId.empty() ? pkgId : unmanagedRoot->pluginId;
            plan.conflictingRepo = "local-manual";
            if (unmanagedCrossRepo) {
                const auto repo = ExtractRepoFullNameFromUrl(unmanagedRoot->runtimeRepositoryUrl);
                plan.conflictingRepo = repo.empty() ? unmanagedRoot->runtimeRepositoryUrl : repo;
            }
            plan.conflictingVersion = installed->version;
            if (!plan.conflictingVersion.empty() &&
                (plan.conflictingVersion.front() == 'v' || plan.conflictingVersion.front() == 'V')) {
                plan.conflictingVersion.erase(0, 1);
            }
            plan.blockReason = "Local plugin already installed: " + unmanagedRoot->dllFilename +
                ". Confirm replacement to continue.";
            return false;
        }

        const PluginManifest effectiveManifest = ResolveManifestForRelease(
            *entry, *selectedRel, transport, &config, dataRoot);

        // Check minLoaderVersion and abiVersion against effective release manifest + registry compatibility override
        const std::string& minLoader = (!effectiveManifest.minLoaderVersion.empty())
            ? effectiveManifest.minLoaderVersion
            : (entry->compatibility.source == "registry" ? entry->compatibility.minLoaderVersion : std::string{});
        if (!minLoader.empty() && !hostInfo.loaderVersion.empty()) {
            if (!SemVer::Satisfies(hostInfo.loaderVersion, minLoader)) {
                plan.blockReason = pkgId + " requires GakuLoader " + minLoader +
                    " (current: " + hostInfo.loaderVersion + ")";
                return false;
            }
        }
        if (entry->compatibility.source == "registry" && !entry->compatibility.minLoaderVersion.empty() &&
            !hostInfo.loaderVersion.empty() &&
            !SemVer::Satisfies(hostInfo.loaderVersion, entry->compatibility.minLoaderVersion)) {
            plan.blockReason = pkgId + " requires GakuLoader " + entry->compatibility.minLoaderVersion +
                " (current: " + hostInfo.loaderVersion + ")";
            return false;
        }
        const uint32_t reqAbi = effectiveManifest.abiVersion ? effectiveManifest.abiVersion : 1u;
        if (hostInfo.pluginAbiVersion > 0 && reqAbi > hostInfo.pluginAbiVersion) {
            plan.blockReason = pkgId + " requires plugin ABI v" + std::to_string(reqAbi) +
                " (host ABI: v" + std::to_string(hostInfo.pluginAbiVersion) + ")";
            return false;
        }

        // Check expected file ownership collisions against receipts owned by OTHER packages
        // and against earlier steps in this same plan
        const auto expectedFiles = ExpectedOwnedFilesForManifest(effectiveManifest);
        for (const auto& [otherId, otherReceipt] : receipts) {
            if (otherId == pkgId) continue;
            for (const auto& targetFile : expectedFiles) {
                for (const auto& owned : otherReceipt.ownedFiles) {
                    if (Utils::IEqualsAscii(targetFile, owned)) {
                        plan.fileOwnershipConflicts.push_back(
                            targetFile + " is already owned by installed package " + otherId);
                    }
                }
            }
        }
        for (const auto& targetFile : expectedFiles) {
            const std::string lower = Utils::ToLowerAscii(targetFile);
            if (auto pit = plannedExpectedFilesLower.find(lower);
                pit != plannedExpectedFilesLower.end() && pit->second != pkgId) {
                plan.fileOwnershipConflicts.push_back(
                    targetFile + " conflicts with planned package " + pit->second);
            }
        }
        if (!plan.fileOwnershipConflicts.empty()) {
            plan.blockReason = "File ownership conflict: " + plan.fileOwnershipConflicts.front();
            return false;
        }
        for (const auto& targetFile : expectedFiles) {
            plannedExpectedFilesLower[Utils::ToLowerAscii(targetFile)] = pkgId;
        }

        visiting.insert(pkgId);
        for (const auto& dep : effectiveManifest.dependencies) {
            if (dep.kind == "optional") {
                if (installedVersions.find(dep.id) == installedVersions.end()) {
                    plan.optionalRecommendations.push_back(dep.id + " (" + dep.versionRange + ")");
                }
                continue;
            }
            const auto instIt = installedVersions.find(dep.id);
            if (instIt != installedVersions.end() &&
                SemVer::Satisfies(instIt->second, dep.versionRange)) {
                continue;
            }
            if (!self(self, dep.id, false, dep.versionRange)) return false;
        }
        visiting.erase(pkgId);
        visited.insert(pkgId);

        PlannedInstallStep step;
        step.packageId = pkgId;
        step.name = effectiveManifest.name;
        step.kind = effectiveManifest.kind;
        step.targetVersion = selectedRel->version;
        step.targetRevision = selectedRel->revision.has_value()
            ? selectedRel->revision
            : effectiveManifest.revision;
        step.releaseTag = selectedRel->releaseTag;
        step.tier = nodeTier;
        step.feedId = nodeFeed;
        step.repoFullName = nodeRepo;
        step.isDependency = !isRoot;
        step.isUpdate = !switchingOrigin && versionOrder < 0;
        step.isDowngrade = isDowngrade;
        step.isReplacement = switchingOrigin || unmanaged;
        step.requiresCoreUpdater = (effectiveManifest.kind == "loader");
        orderedSteps.push_back(std::move(step));
        installedVersions[pkgId] = selectedRel->version;
        resolvedManifests[pkgId] = effectiveManifest;
        resolvedEntries[pkgId] = entry;
        return true;
    };

    if (!resolveNode(resolveNode, targetPackageId, true, "")) {
        return plan;
    }

    // Check conflicts across all installed + planned packages using effective release manifests
    for (const auto& step : orderedSteps) {
        if (auto mit = resolvedManifests.find(step.packageId); mit != resolvedManifests.end()) {
            for (const auto& c : mit->second.conflicts) {
                if (auto it = installedVersions.find(c.id); it != installedVersions.end()) {
                    if (SemVer::Satisfies(it->second, c.versionRange)) {
                        plan.conflicts.push_back(step.packageId + " conflicts with " + c.id +
                            (c.reason.empty() ? "" : (": " + c.reason)));
                    }
                }
            }
        }
        if (auto eit = resolvedEntries.find(step.packageId);
            eit != resolvedEntries.end() && eit->second && eit->second->compatibility.source == "registry") {
            for (const auto& c : eit->second->compatibility.conflicts) {
                if (auto it = installedVersions.find(c.id); it != installedVersions.end()) {
                    if (SemVer::Satisfies(it->second, c.versionRange)) {
                        plan.conflicts.push_back(step.packageId + " conflicts with " + c.id +
                            (c.reason.empty() ? "" : (": " + c.reason)));
                    }
                }
            }
        }
    }
    // Reverse conflict check from installed packages (prefer authoritative installed manifest)
    for (const auto& [instId, instVer] : installedVersions) {
        (void)instVer;
        if (resolvedManifests.find(instId) != resolvedManifests.end()) continue;
        std::optional<InstallReceipt> instRec;
        if (auto rit = receipts.find(instId); rit != receipts.end()) instRec = rit->second;
        const auto instManifest = LoadAuthoritativeInstalledManifest(dataRoot, instId, instRec, catalog);
        if (!instManifest.has_value()) continue;
        for (const auto& c : instManifest->conflicts) {
            for (const auto& step : orderedSteps) {
                if (step.packageId == c.id && SemVer::Satisfies(step.targetVersion, c.versionRange)) {
                    plan.conflicts.push_back(instId + " conflicts with " + step.packageId +
                        (c.reason.empty() ? "" : (": " + c.reason)));
                }
            }
        }
    }
    if (!plan.conflicts.empty()) {
        plan.blockReason = plan.conflicts.front();
        return plan;
    }

    if (rootEntry->unreviewed) {
        plan.warnings.push_back("Unreviewed GitHub-discovered repository: verify source code before installing.");
    }

    plan.steps = std::move(orderedSteps);
    plan.allowed = true;
    return plan;
}

bool IsSnapshotStale(const std::string& generatedAtUtc, uint32_t maxAgeHours, uint64_t nowEpochSec) {
    uint64_t snapEpoch = 0;
    if (!ParseIso8601UtcEpoch(generatedAtUtc, snapEpoch)) return true;
    if (nowEpochSec == 0) {
        nowEpochSec = static_cast<uint64_t>(std::time(nullptr));
    }
    if (nowEpochSec <= snapEpoch) return false;
    const uint64_t ageSeconds = nowEpochSec - snapEpoch;
    return ageSeconds > static_cast<uint64_t>(maxAgeHours) * 3600ull;
}

bool LoadConfig(const std::filesystem::path& dataRoot, MarketConfig& outConfig) {
    outConfig = MarketConfig{};
    const auto cfgPath = dataRoot / L"config.json";
    std::string text, err;
    if (!Utils::ReadTextFile(cfgPath, text, err)) return false;
    try {
        const json doc = json::parse(text);
        if (!doc.is_object()) return false;
        outConfig.proxyMode = ProxyModeFromString(doc.value("proxyMode", "system"));
        outConfig.proxyHost = doc.value("proxyHost", "");
        outConfig.proxyPort = static_cast<uint16_t>(doc.value("proxyPort", 7890));
        outConfig.chinaMirrorEnabled = doc.value("chinaMirrorEnabled", false);
        outConfig.mirrorPrefix = doc.value("mirrorPrefix", "https://gh-proxy.com/");
        outConfig.githubPat = doc.value("githubPat", "");
        outConfig.autoStageOfficial = doc.value("autoStageOfficial", true);
        outConfig.includeGithubDiscovered = doc.value("includeGithubDiscovered", true);
        if (doc.contains("resultTypes") && doc["resultTypes"].is_object()) {
            const auto& rt = doc["resultTypes"];
            outConfig.showReviewedPlugins = rt.value("reviewed", true);
            outConfig.showUnreviewedPlugins = rt.value("unreviewedPlugin", true);
            outConfig.showPotentialCompatible = rt.value("potentialCompatible", true);
            outConfig.showOtherMods = rt.value("otherMod", false);
        } else {
            outConfig.showReviewedPlugins = true;
            outConfig.showUnreviewedPlugins = outConfig.includeGithubDiscovered;
            outConfig.showPotentialCompatible = outConfig.includeGithubDiscovered;
            outConfig.showOtherMods = false;
        }
        outConfig.defaultChannel = ChannelFromString(doc.value("defaultChannel", "stable"));
        outConfig.snapshotMaxAgeHours = doc.value("snapshotMaxAgeHours", 48u);
        if (doc.contains("customFeeds") && doc["customFeeds"].is_array()) {
            for (const auto& f : doc["customFeeds"]) {
                if (!f.is_object()) continue;
                CustomFeedSubscription sub;
                sub.id = f.value("id", "");
                sub.name = f.value("name", "");
                sub.url = f.value("url", "");
                sub.enabled = f.value("enabled", true);
                sub.expectedSha256 = f.value("expectedSha256", "");
                sub.lastFetchedUtc = f.value("lastFetchedUtc", "");
                sub.lastError = f.value("lastError", "");
                if (!sub.id.empty() && !sub.url.empty()) {
                    outConfig.customFeeds.push_back(std::move(sub));
                }
            }
        }
        if (doc.contains("packagePrefs") && doc["packagePrefs"].is_object()) {
            for (const auto& [k, v] : doc["packagePrefs"].items()) {
                if (!v.is_object()) continue;
                PackagePreference pref;
                pref.channel = ChannelFromString(v.value("channel", "stable"));
                pref.pinnedVersion = v.value("pinnedVersion", "");
                pref.autoStageOptOut = v.value("autoStageOptOut", false);
                outConfig.packagePrefs[k] = std::move(pref);
            }
        }
        return true;
    } catch (...) {
        return false;
    }
}

bool SaveConfig(const std::filesystem::path& dataRoot, const MarketConfig& config, std::string& outError) {
    json doc;
    doc["schema"] = "gaku.market.config/1";
    doc["proxyMode"] = ProxyModeToString(config.proxyMode);
    doc["proxyHost"] = config.proxyHost;
    doc["proxyPort"] = config.proxyPort;
    doc["chinaMirrorEnabled"] = config.chinaMirrorEnabled;
    doc["mirrorPrefix"] = config.mirrorPrefix;
    doc["githubPat"] = config.githubPat;
    doc["autoStageOfficial"] = config.autoStageOfficial;
    doc["includeGithubDiscovered"] = config.includeGithubDiscovered;
    doc["resultTypes"] = {
        {"reviewed", config.showReviewedPlugins},
        {"unreviewedPlugin", config.showUnreviewedPlugins},
        {"potentialCompatible", config.showPotentialCompatible},
        {"otherMod", config.showOtherMods}
    };
    doc["defaultChannel"] = ChannelToString(config.defaultChannel);
    doc["snapshotMaxAgeHours"] = config.snapshotMaxAgeHours;

    json feeds = json::array();
    for (const auto& f : config.customFeeds) {
        feeds.push_back({
            {"id", f.id},
            {"name", f.name},
            {"url", f.url},
            {"enabled", f.enabled},
            {"expectedSha256", f.expectedSha256},
            {"lastFetchedUtc", f.lastFetchedUtc},
            {"lastError", f.lastError}
        });
    }
    doc["customFeeds"] = std::move(feeds);

    json prefs = json::object();
    for (const auto& [k, p] : config.packagePrefs) {
        prefs[k] = {
            {"channel", ChannelToString(p.channel)},
            {"pinnedVersion", p.pinnedVersion},
            {"autoStageOptOut", p.autoStageOptOut}
        };
    }
    doc["packagePrefs"] = std::move(prefs);

    return Utils::WriteTextAtomic(dataRoot / L"config.json", doc.dump(2) + "\n", outError);
}

bool ParseReceiptJsonText(const std::string& jsonText, InstallReceipt& outReceipt, std::string& outError) {
    outError.clear();
    try {
        const json doc = ParseJsonUtf8(jsonText);
        if (!doc.is_object()) {
            outError = "Receipt must be a JSON object";
            return false;
        }
        outReceipt = {};
        outReceipt.schema = doc.value("schema", "gakuloader-receipt/1");
        outReceipt.packageId = doc.value("packageId", "");
        if (outReceipt.packageId.empty()) {
            outError = "Receipt missing packageId";
            return false;
        }
        outReceipt.kind = doc.value("kind", "plugin");
        outReceipt.version = doc.value("version", "");
        outReceipt.revision = ParseOptionalRevision(doc, "revision");
        outReceipt.releaseTag = doc.value("releaseTag", "");
        outReceipt.assetName = doc.value("assetName", "");
        outReceipt.originTier = TrustTierFromString(doc.value("originTier", "local-manual"));
        outReceipt.originFeedId = doc.value("originFeedId", "");
        outReceipt.originUrl = doc.value("originUrl", "");
        outReceipt.repoFullName = doc.value("repoFullName", "");
        outReceipt.repositoryUrl = doc.value("repositoryUrl", "");
        if (outReceipt.repoFullName.empty() && !outReceipt.repositoryUrl.empty()) {
            outReceipt.repoFullName = ExtractRepoFullNameFromUrl(outReceipt.repositoryUrl);
        }
        outReceipt.channel = ChannelFromString(doc.value("channel", "stable"));
        outReceipt.pinnedVersion = doc.value("pinnedVersion", "");
        outReceipt.installedAtUtc = doc.value("installedAtUtc", "");
        outReceipt.sha256 = doc.value("sha256", "");
        outReceipt.entryDll = doc.value("entryDll", "");
        outReceipt.autoStaged = doc.value("autoStaged", false);
        if (doc.contains("auxiliaryDlls") && doc["auxiliaryDlls"].is_array()) {
            for (const auto& x : doc["auxiliaryDlls"]) {
                if (x.is_string()) outReceipt.auxiliaryDlls.push_back(x.get<std::string>());
            }
        }
        if (doc.contains("ownedFiles") && doc["ownedFiles"].is_array()) {
            for (const auto& x : doc["ownedFiles"]) {
                if (x.is_string()) outReceipt.ownedFiles.push_back(x.get<std::string>());
            }
        }
        return true;
    } catch (const std::exception& e) {
        outError = std::string("Invalid receipt JSON: ") + e.what();
        return false;
    }
}

std::string SerializeReceiptJsonText(const InstallReceipt& receipt) {
    json doc;
    doc["schema"] = receipt.schema.empty() ? "gakuloader-receipt/1" : receipt.schema;
    doc["packageId"] = receipt.packageId;
    doc["kind"] = receipt.kind;
    doc["version"] = receipt.version;
    doc["revision"] = OptionalRevisionToJson(receipt.revision);
    doc["releaseTag"] = receipt.releaseTag;
    doc["assetName"] = receipt.assetName;
    doc["originTier"] = TrustTierToString(receipt.originTier);
    doc["originFeedId"] = receipt.originFeedId;
    doc["originUrl"] = receipt.originUrl;
    if (!receipt.repoFullName.empty()) doc["repoFullName"] = receipt.repoFullName;
    if (!receipt.repositoryUrl.empty()) doc["repositoryUrl"] = receipt.repositoryUrl;
    doc["channel"] = ChannelToString(receipt.channel);
    doc["pinnedVersion"] = receipt.pinnedVersion;
    doc["installedAtUtc"] = receipt.installedAtUtc;
    doc["sha256"] = receipt.sha256;
    doc["entryDll"] = receipt.entryDll;
    doc["auxiliaryDlls"] = receipt.auxiliaryDlls;
    doc["ownedFiles"] = receipt.ownedFiles;
    doc["autoStaged"] = receipt.autoStaged;
    return doc.dump(2) + "\n";
}

std::map<std::string, InstallReceipt> LoadAllReceipts(const std::filesystem::path& dataRoot) {
    std::map<std::string, InstallReceipt> out;
    const auto receiptsDir = dataRoot / L"receipts";
    std::error_code ec;
    if (!std::filesystem::is_directory(receiptsDir, ec)) return out;
    for (const auto& ent : std::filesystem::directory_iterator(receiptsDir, ec)) {
        if (!ent.is_regular_file()) continue;
        if (!Utils::IEqualsAscii(ent.path().extension().string(), ".json")) continue;
        std::string text, err;
        if (!Utils::ReadTextFile(ent.path(), text, err)) continue;
        InstallReceipt r;
        if (ParseReceiptJsonText(text, r, err)) {
            out[r.packageId] = std::move(r);
        }
    }
    return out;
}

bool SaveReceipt(const std::filesystem::path& dataRoot, const InstallReceipt& receipt, std::string& outError) {
    if (!Utils::IsValidPluginId(receipt.packageId)) {
        outError = "Invalid packageId for receipt";
        return false;
    }
    const auto path = dataRoot / L"receipts" / Utils::Utf8ToWide(receipt.packageId + ".json");
    return Utils::WriteTextAtomic(path, SerializeReceiptJsonText(receipt), outError);
}

namespace {

bool BundlePathIsRegular(const std::filesystem::path& root, const std::filesystem::path& relative) {
    if (root.empty() || Utils::IsReparsePoint(root)) return false;
    auto current = root;
    for (const auto& part : relative) {
        current /= part;
        if (Utils::IsReparsePoint(current)) return false;
    }
    std::error_code ec;
    return std::filesystem::is_regular_file(current, ec);
}

bool BundleOriginIsValid(const InstallReceipt& receipt) {
    const bool isSystem = receipt.packageId == "gakuloader.core" || receipt.packageId == "gaku.market";
    if (receipt.originTier != (isSystem ? TrustTier::Official : TrustTier::Curated) ||
        receipt.originFeedId != (isSystem ? "official" : "curated") ||
        receipt.originUrl != (isSystem ? kOfficialFeedUrl : kCuratedFeedUrl)) return false;
    const auto repo = ExtractRepoSpecFromUrl(receipt.repositoryUrl);
    if (isSystem) {
        const auto expected = receipt.packageId == "gakuloader.core" ? "Gaku-Mod-Tools/GakuLoader" : "Gaku-Mod-Tools/GakuMarket";
        if (repo.host != "github.com" || !Utils::IEqualsAscii(repo.fullName, expected)) return false;
    }
    return (repo.host == "github.com" || repo.host == "gitee.com") && !repo.fullName.empty() &&
        receipt.repositoryUrl.starts_with("https://") && Utils::IEqualsAscii(repo.fullName, receipt.repoFullName);
}

bool VerifyBundleFiles(const json& files, const std::filesystem::path& localRoot,
    const std::filesystem::path& gameRoot, const std::unordered_set<std::string>& alreadyOwned,
    InstallReceipt& receipt) {
    if (!files.is_object() || files.empty() || files.size() > 200) return false;
    const bool loader = receipt.kind == "loader";
    if (loader ? receipt.packageId != "gakuloader.core" : !Utils::IsValidDllFilenameOnly(receipt.entryDll)) return false;
    std::unordered_set<std::string> verifiedPaths;
    const std::string entry = loader ? "game-root/version.dll" : Utils::ToLowerAscii("plugins/" + receipt.entryDll);
    const auto stem = receipt.entryDll.substr(0, receipt.entryDll.size() >= 4 ? receipt.entryDll.size() - 4 : 0);
    receipt.ownedFiles.clear();
    for (const auto& [name, expected] : files.items()) {
        std::string root, relative, error;
        if (!expected.is_string() || !Zip::MapArchivePathToTarget(receipt.kind, name, root, relative, error)) return false;
        if (!loader) {
            const bool auxiliary = std::any_of(receipt.auxiliaryDlls.begin(), receipt.auxiliaryDlls.end(),
                [&](const auto& item) { return Utils::IsValidDllFilenameOnly(item) && Utils::IEqualsAscii(relative, item); });
            if (!Utils::IEqualsAscii(relative, receipt.entryDll) && !auxiliary &&
                !Utils::StartsWithAsciiIgnoreCase(relative, stem + "/") &&
                !Utils::StartsWithAsciiIgnoreCase(relative, stem + ".UI/")) return false;
        }
        const std::string lower = Utils::ToLowerAscii(root + "/" + relative);
        if (alreadyOwned.contains(lower) || !verifiedPaths.insert(lower).second) return false;
        const auto base = root == "game-root" ? gameRoot : root == "local-root" ? localRoot : localRoot / L"plugins";
        const std::filesystem::path rel(Utils::Utf8ToWide(relative));
        if (!BundlePathIsRegular(base, rel)) return false;
        std::error_code ec;
        const auto size = std::filesystem::file_size(base / rel, ec);
        if (ec || size > 128ull * 1024 * 1024) return false;
        std::string digest;
        if (!Crypto::ComputeFileSha256Hex(base / rel, digest, error) ||
            !Utils::IEqualsAscii(digest, expected.get_ref<const std::string&>())) return false;
        receipt.ownedFiles.push_back(root + "/" + relative);
    }
    return verifiedPaths.contains(entry) && std::all_of(receipt.auxiliaryDlls.begin(), receipt.auxiliaryDlls.end(),
        [&](const auto& item) { return verifiedPaths.contains(Utils::ToLowerAscii("plugins/" + item)); });
}

bool SaveNewBundleReceipt(const std::filesystem::path& dataRoot, const InstallReceipt& receipt) {
    const auto dir = dataRoot / L"receipts";
    const auto name = Utils::Utf8ToWide(receipt.packageId + ".json");
    const auto target = dir / name;
    const auto temporary = dir / (name + L".bundle-" + std::to_wstring(GetCurrentProcessId()));
    if (Utils::IsReparsePoint(dataRoot) || Utils::IsReparsePoint(dir)) return false;
    std::error_code ec;
    if (std::filesystem::exists(target, ec) || ec || Utils::IsReparsePoint(target)) return false;
    if (Utils::IsReparsePoint(temporary) || Utils::IsReparsePoint(temporary.wstring() + L".tmp")) return false;
    std::string error;
    if (!Utils::WriteTextAtomic(temporary, SerializeReceiptJsonText(receipt), error)) return false;
    if (MoveFileExW(temporary.c_str(), target.c_str(), MOVEFILE_WRITE_THROUGH)) return true;
    std::filesystem::remove(temporary, ec);
    return false;
}

} // namespace

void AdoptBundledPackages(const std::filesystem::path& localRoot, const std::filesystem::path& gameRoot,
    const std::filesystem::path& dataRoot, std::map<std::string, InstallReceipt>& receipts) {
    if (localRoot.empty() || dataRoot.empty()) return;
    const std::filesystem::path manifest = L"docs/All-in-One/market-bundle.json";
    if (!BundlePathIsRegular(localRoot, manifest)) return;
    std::error_code ec;
    const auto size = std::filesystem::file_size(localRoot / manifest, ec);
    if (ec || size > 256 * 1024) return;
    std::string text, error;
    if (!Utils::ReadTextFile(localRoot / manifest, text, error)) return;
    const auto doc = json::parse(text, nullptr, false);
    if (!doc.is_object() || !doc.contains("schema") || doc["schema"] != "gaku.market.bundle/1" ||
        !doc.contains("packages") || !doc["packages"].is_array() || doc["packages"].size() > 32) return;

    std::unordered_set<std::string> existingIds, alreadyOwned;
    for (const auto& [id, receipt] : receipts) {
        existingIds.insert(Utils::ToLowerAscii(id));
        for (const auto& path : receipt.ownedFiles) alreadyOwned.insert(Utils::ToLowerAscii(path));
    }
    for (const auto& package : doc["packages"]) {
        if (!package.is_object() || !package.contains("receipt") || !package.contains("files")) continue;
        InstallReceipt receipt;
        if (!ParseReceiptJsonText(package["receipt"].dump(), receipt, error) ||
            !Utils::IsValidPluginId(receipt.packageId) || existingIds.contains(receipt.packageId) ||
            !BundleOriginIsValid(receipt) || receipt.version.empty() || receipt.releaseTag.empty() ||
            receipt.assetName.empty() || !VerifyBundleFiles(package["files"], localRoot, gameRoot, alreadyOwned, receipt)) continue;
        receipt.schema = "gakuloader-receipt/1";
        receipt.installedAtUtc = Utils::CurrentUtcIso8601();
        receipt.pinnedVersion.clear();
        receipt.autoStaged = false;
        if (!SaveNewBundleReceipt(dataRoot, receipt)) continue;
        for (const auto& path : receipt.ownedFiles) alreadyOwned.insert(Utils::ToLowerAscii(path));
        existingIds.insert(receipt.packageId);
        receipts.emplace(receipt.packageId, std::move(receipt));
    }
}

std::vector<AutoStageHistoryEntry> LoadAutoStageHistory(const std::filesystem::path& dataRoot) {
    std::vector<AutoStageHistoryEntry> out;
    std::string text, err;
    if (!Utils::ReadTextFile(dataRoot / L"auto-stage-history.json", text, err)) return out;
    try {
        const json doc = json::parse(text);
        if (!doc.is_object() || !doc.contains("history") || !doc["history"].is_array()) return out;
        for (const auto& item : doc["history"]) {
            if (!item.is_object()) continue;
            AutoStageHistoryEntry e;
            e.txId = item.value("txId", "");
            e.packageId = item.value("packageId", "");
            e.fromVersion = item.value("fromVersion", "");
            e.toVersion = item.value("toVersion", "");
            e.fromRevision = ParseOptionalRevision(item, "fromRevision");
            e.toRevision = ParseOptionalRevision(item, "toRevision");
            e.timestampUtc = item.value("timestampUtc", "");
            e.status = item.value("status", "");
            e.detail = item.value("detail", "");
            out.push_back(std::move(e));
        }
    } catch (...) {}
    return out;
}

bool AppendAutoStageHistory(
    const std::filesystem::path& dataRoot,
    const AutoStageHistoryEntry& entry,
    std::string& outError) {
    auto hist = LoadAutoStageHistory(dataRoot);
    hist.insert(hist.begin(), entry);
    if (hist.size() > 50) hist.resize(50);

    json arr = json::array();
    for (const auto& h : hist) {
        arr.push_back({
            {"txId", h.txId},
            {"packageId", h.packageId},
            {"fromVersion", h.fromVersion},
            {"toVersion", h.toVersion},
            {"fromRevision", OptionalRevisionToJson(h.fromRevision)},
            {"toRevision", OptionalRevisionToJson(h.toRevision)},
            {"timestampUtc", h.timestampUtc},
            {"status", h.status},
            {"detail", h.detail}
        });
    }
    json doc;
    doc["schema"] = "gaku.market.autostage-history/1";
    doc["history"] = std::move(arr);
    return Utils::WriteTextAtomic(dataRoot / L"auto-stage-history.json", doc.dump(2) + "\n", outError);
}

std::vector<std::pair<PluginManifest, ProvenanceSource>> BuildOfficialSeedItems() {
    std::vector<std::pair<PluginManifest, ProvenanceSource>> out;

    {
        PluginManifest loader;
        loader.schema = "gakuloader-plugin/1";
        loader.id = "gakuloader.core";
        loader.kind = "loader";
        loader.systemPlugin = true;
        loader.name = "GakuLoader";
        loader.summary = "Native plugin host, WebView2 shell, and atomic self-updater for Gakumas.";
        loader.localizedSummaries["zh-CN"] = "面向学园偶像大师的原生插件宿主、WebView2 管理面板与原子自更新框架。";
        loader.localizedSummaries["zh-TW"] = "面向學園偶像大師的原生外掛宿主、WebView2 管理面板與原子自更新框架。";
        loader.localizedSummaries["ja"] = "学園アイドルマスター向けのネイティブプラグインホストおよび自動更新フレームワーク。";
        loader.localizedReadmes = {
            {"zh-CN", "README.md"},
            {"en", "README.en.md"},
            {"ja", "README.ja.md"},
            {"default", "README.md"},
        };
        loader.authors = {"crested-ezios"};
        loader.maintainers = {};
        loader.license = "GPL-3.0-only";
        loader.categories = {"core"};
        loader.tags = {"loader", "core", "gakuloader"};
        loader.repositoryUrl = "https://github.com/Gaku-Mod-Tools/GakuLoader";
        loader.issuesUrl = "https://github.com/Gaku-Mod-Tools/GakuLoader/issues";
        loader.release.assetPattern = "GakuLoader-*-win-x64.zip";
        loader.install.layout = "game-root-allowlist";
        loader.install.allowlist = {
            "version.dll",
            "WebView2Loader.dll",
            "LICENSE",
            "THIRD_PARTY_NOTICES.md",
            "LICENSES/*",
            "deps/*",
            "GakuLoader/tools/GakuUpdater.exe",
        };

        ProvenanceSource src;
        src.tier = TrustTier::Official;
        src.feedId = "official";
        src.feedName = "GakuModTools Community";
        src.sourceUrl = kOfficialFeedUrl;
        src.repoFullName = "Gaku-Mod-Tools/GakuLoader";
        out.emplace_back(std::move(loader), std::move(src));
    }

    {
        PluginManifest market;
        market.schema = "gakuloader-plugin/1";
        market.id = "gaku.market";
        market.kind = "system-plugin";
        market.systemPlugin = true;
        market.name = "GakuMarket";
        market.summary = "Official GakuLoader plugin marketplace and atomic self-update manager.";
        market.localizedSummaries["zh-CN"] = "GakuLoader 官方插件市场与原子自更新管理插件。";
        market.localizedSummaries["zh-TW"] = "GakuLoader 官方外掛市集與原子自更新管理外掛。";
        market.localizedSummaries["en"] = "Official GakuLoader plugin marketplace and atomic self-update manager.";
        market.localizedSummaries["ja"] = "GakuLoader 公式プラグインマーケットおよびアトミック自動更新管理プラグイン。";
        market.localizedReadmes = {
            {"zh-CN", "README.md"},
            {"en", "README.en.md"},
            {"ja", "README.ja.md"},
            {"default", "README.md"},
        };
        market.authors = {"crested-ezios"};
        market.maintainers = {};
        market.license = "MIT";
        market.categories = {"system", "management"};
        market.tags = {"marketplace", "updater", "system-plugin"};
        market.icon = "assets/gakumarket-icon-light.svg";
        market.iconDark = "assets/gakumarket-icon-dark.svg";
        market.repositoryUrl = "https://github.com/Gaku-Mod-Tools/GakuMarket";
        market.issuesUrl = "https://github.com/Gaku-Mod-Tools/GakuMarket/issues";
        market.minLoaderVersion = ">=1.2.0";
        market.release.assetPattern = "GakuMarket-*-win-x64.zip";
        market.install.layout = "plugins-root";
        market.install.entryDll = "GakuMarket.dll";

        ProvenanceSource src;
        src.tier = TrustTier::Official;
        src.feedId = "official";
        src.feedName = "GakuModTools Community";
        src.sourceUrl = kOfficialFeedUrl;
        src.repoFullName = "Gaku-Mod-Tools/GakuMarket";
        out.emplace_back(std::move(market), std::move(src));
    }

    return out;
}

RefreshResult RefreshCatalogFromNetwork(
    Network::IHttpTransport& transport,
    MarketConfig& config,
    const std::filesystem::path& dataRoot,
    bool forceLiveGithubScan,
    bool forceHttpRefresh) {
    RefreshResult result;
    const auto cacheDir = dataRoot / L"feeds-cache";
    std::vector<std::pair<PluginManifest, ProvenanceSource>> items = BuildOfficialSeedItems();
    std::unordered_map<std::string, WithdrawnInfo> withdrawnMap;
    std::unordered_map<std::string, CompatibilityInfo> compatibilityMap;

    auto ingestFeed = [&](const std::string& url, TrustTier tier, const std::string& feedId,
                          const std::string& feedName, const std::string& expectedSha) -> bool {
        const auto resp = Network::FetchWithCache(transport, url, config, cacheDir, forceHttpRefresh);
        if (!resp.ok) {
            result.warnings.push_back("Failed fetching " + feedName + ": " + resp.error);
            return false;
        }
        if (!expectedSha.empty()) {
            const std::string actualSha = Crypto::ComputeSha256Hex(
                reinterpret_cast<const uint8_t*>(resp.body.data()), resp.body.size());
            if (!Utils::IEqualsAscii(actualSha, expectedSha)) {
                result.warnings.push_back("SHA-256 mismatch for feed " + feedName);
                return false;
            }
        }
        std::vector<std::pair<PluginManifest, ProvenanceSource>> feedItems;
        std::string genAt, err;
        if (!ParseFeedItemsInternal(
                resp.body, tier, feedId, feedName, url,
                feedItems, genAt, err, &result.warnings)) {
            result.warnings.push_back("Invalid feed " + feedName + ": " + err);
            return false;
        }
        if (feedId == "github-snapshot" && !genAt.empty()) {
            result.snapshotGeneratedAtUtc = genAt;
        }
        for (auto& fi : feedItems) {
            items.push_back(std::move(fi));
        }
        return true;
    };

    ingestFeed(kOfficialFeedUrl, TrustTier::Official, "official", "Community Registry", "");
    ingestFeed(kCuratedFeedUrl, TrustTier::Curated, "curated", "Curated Registry", "");

    // Fetch withdrawn.json
    {
        const auto wResp = Network::FetchWithCache(transport, kWithdrawnFeedUrl, config, cacheDir, forceHttpRefresh);
        if (wResp.ok) {
            std::string wErr;
            if (!ParseWithdrawnJsonText(wResp.body, withdrawnMap, wErr)) {
                result.warnings.push_back("Invalid withdrawn.json: " + wErr);
            }
        }
    }

    // Fetch compatibility.json
    {
        const auto cResp = Network::FetchWithCache(transport, kCompatibilityFeedUrl, config, cacheDir, forceHttpRefresh);
        if (cResp.ok) {
            std::string cErr;
            if (!ParseCompatibilityJsonText(cResp.body, compatibilityMap, cErr)) {
                result.warnings.push_back("Invalid compatibility.json: " + cErr);
            }
        }
    }

    // Fetch user custom feeds
    for (auto& sub : config.customFeeds) {
        if (!sub.enabled) continue;
        if (ingestFeed(sub.url, TrustTier::CustomFeed, sub.id, sub.name, sub.expectedSha256)) {
            sub.lastFetchedUtc = Utils::CurrentUtcIso8601();
            sub.lastError.clear();
        } else {
            sub.lastError = "Fetch or verification failed";
        }
    }

    bool githubApiRateLimited = false;
    auto isRateLimitResp = [](const Network::HttpResponse& r) {
        if (r.ok) return false;
        if (r.statusCode == 429) return true;
        if (r.statusCode == 403) {
            return r.body.empty() ||
                Utils::ToLowerAscii(r.body).find("rate limit") != std::string::npos;
        }
        return false;
    };
    auto fetchGithubApiCached = [&](const std::string& url, Network::HttpResponse& outResp) -> bool {
        if (githubApiRateLimited) return false;
        Network::HttpRequestOptions apiOpts;
        apiOpts.accept = "application/vnd.github+json";
        apiOpts.allowMirror = false;
        outResp = Network::FetchWithCache(transport, url, config, cacheDir, false, apiOpts);
        if (isRateLimitResp(outResp)) {
            githubApiRateLimited = true;
            result.warnings.push_back("GitHub API rate-limited; using cached/Mod-Directory metadata fallback.");
        }
        return outResp.ok;
    };
    auto fetchGiteeApiCached = [&](const std::string& url, Network::HttpResponse& outResp) -> bool {
        Network::HttpRequestOptions apiOpts;
        apiOpts.accept = "application/json";
        apiOpts.allowMirror = false;
        apiOpts.allowAuth = false;
        outResp = Network::FetchWithCache(transport, url, config, cacheDir, forceHttpRefresh, apiOpts);
        return outResp.ok;
    };

    // Hybrid discovery: tagged.json snapshot first, supplemented by Mod-Directory and live GitHub scan
    const bool needDiscovery = config.includeGithubDiscovered ||
        config.showUnreviewedPlugins || config.showPotentialCompatible || config.showOtherMods;
    if (needDiscovery) {
        const bool snapOk = ingestFeed(
            kTaggedSnapshotUrl, TrustTier::GithubDiscovered, "github-snapshot", "GitHub Topic Snapshot", "");
        result.snapshotStale = !snapOk || IsSnapshotStale(result.snapshotGeneratedAtUtc, config.snapshotMaxAgeHours);

        std::unordered_map<std::string, std::vector<size_t>> knownRepoIndices;
        std::unordered_set<std::string> seenRepos;
        auto registerKnownRepo = [&](size_t idx) {
            const auto& [em, es] = items[idx];
            const std::string key = NormalizeRepoKey(es.repoFullName, em.repositoryUrl);
            if (!key.empty()) {
                knownRepoIndices[key].push_back(idx);
                seenRepos.insert(key);
            }
        };
        for (size_t i = 0; i < items.size(); ++i) {
            registerKnownRepo(i);
        }

        // Supplement from Mod-Directory (catalog.json + README.md)
        std::vector<ModDirectoryEntry> modDirEntries;
        std::unordered_map<std::string, size_t> modDirIndexByRepo;
        {
            const auto catResp = Network::FetchWithCache(transport, kModDirectoryCatalogUrl, config, cacheDir, forceHttpRefresh);
            if (catResp.ok && !catResp.body.empty()) {
                std::vector<ModDirectoryEntry> parsedCat;
                std::string cErr;
                if (ParseModDirectoryCatalogJsonText(catResp.body, parsedCat, cErr)) {
                    for (auto& md : parsedCat) {
                        const std::string key = NormalizeRepoKey(md.repoFullName, md.repositoryUrl);
                        if (!key.empty() && modDirIndexByRepo.find(key) == modDirIndexByRepo.end()) {
                            modDirIndexByRepo[key] = modDirEntries.size();
                            modDirEntries.push_back(std::move(md));
                        }
                    }
                } else {
                    result.warnings.push_back("Invalid Mod-Directory catalog.json: " + cErr);
                }
            }

            const auto mdResp = Network::FetchWithCache(transport, kModDirectoryReadmeUrl, config, cacheDir, forceHttpRefresh);
            if (mdResp.ok && !mdResp.body.empty()) {
                std::vector<ModDirectoryEntry> parsedMd;
                std::string rErr;
                if (ParseModDirectoryReadmeText(mdResp.body, parsedMd, rErr)) {
                    for (auto& md : parsedMd) {
                        const std::string key = NormalizeRepoKey(md.repoFullName, md.repositoryUrl);
                        if (key.empty()) continue;
                        auto it = modDirIndexByRepo.find(key);
                        if (it == modDirIndexByRepo.end()) {
                            modDirIndexByRepo[key] = modDirEntries.size();
                            modDirEntries.push_back(std::move(md));
                        } else {
                            auto& dst = modDirEntries[it->second];
                            if (dst.description.empty()) dst.description = md.description;
                            if (dst.relationHint.empty()) dst.relationHint = md.relationHint;
                            if (dst.section.empty()) dst.section = md.section;
                            if (dst.updatedDate.empty()) dst.updatedDate = md.updatedDate;
                            if (dst.upstreamRepositoryUrl.empty()) dst.upstreamRepositoryUrl = md.upstreamRepositoryUrl;
                            if (dst.upstreamRepoFullName.empty()) dst.upstreamRepoFullName = md.upstreamRepoFullName;
                            if (dst.upstreamRelationship.empty()) dst.upstreamRelationship = md.upstreamRelationship;
                            dst.hasGakuLoaderHint = dst.hasGakuLoaderHint || md.hasGakuLoaderHint;
                        }
                    }
                }
            } else if (!catResp.ok && modDirEntries.empty()) {
                result.warnings.push_back("Failed fetching Mod-Directory: " + mdResp.error);
            }
        }

        for (const auto& md : modDirEntries) {
            const std::string repoKey = NormalizeRepoKey(md.repoFullName, md.repositoryUrl);
            if (repoKey.empty()) continue;

            // If repo already exists in official/curated/custom-feed/tagged.json:
            // DO NOT make redundant GitHub requests and DO NOT overwrite its manifest or summary;
            // only supplement missing upstream relation.
            if (auto kit = knownRepoIndices.find(repoKey); kit != knownRepoIndices.end()) {
                for (const size_t idx : kit->second) {
                    auto& [em, es] = items[idx];
                    if ((!em.upstream.has_value() || !em.upstream->Present()) &&
                        (!md.upstreamRepositoryUrl.empty() || !md.upstreamRelationship.empty())) {
                        UpstreamInfo up;
                        up.repositoryUrl = md.upstreamRepositoryUrl;
                        up.relationship = md.upstreamRelationship.empty() ? "fork" : md.upstreamRelationship;
                        em.upstream = up;
                        if (!es.upstream.has_value() || !es.upstream->Present()) {
                            es.upstream = up;
                        }
                    }
                    if (md.hasGakuLoaderHint) {
                        es.mentionsGakuLoader = true;
                    }
                }
                continue;
            }

            if (!IsModDirectoryGakuLoaderPluginCandidate(md)) {
                continue;
            }
            seenRepos.insert(repoKey);

            const std::string fullName = md.repoFullName;
            const std::string repoHost = ExtractRepoHostLower(md.repositoryUrl);
            const bool isGiteeRepo = (repoHost == "gitee.com");
            std::string defaultBranch = "main";
            std::string repoDesc;
            std::string pushedAtUtc;
            std::string htmlUrl = md.repositoryUrl.empty()
                ? ("https://github.com/" + fullName)
                : md.repositoryUrl;
            uint32_t stars = 0;
            OwnerProfile owner;
            std::optional<UpstreamInfo> repoUpstream;
            bool hadRepoApiMeta = false;

            Network::HttpResponse metaResp;
            const bool fetchedMeta = isGiteeRepo
                ? fetchGiteeApiCached("https://gitee.com/api/v5/repos/" + fullName, metaResp)
                : fetchGithubApiCached("https://api.github.com/repos/" + fullName, metaResp);
            if (fetchedMeta) {
                try {
                    const json rDoc = json::parse(metaResp.body);
                    if (rDoc.is_object()) {
                        hadRepoApiMeta = true;
                        defaultBranch = JsonString(rDoc, "default_branch", "main");
                        if (defaultBranch.empty()) defaultBranch = "main";
                        repoDesc = JsonString(rDoc, "description");
                        pushedAtUtc = JsonString(rDoc, "pushed_at", JsonString(rDoc, "updated_at"));
                        htmlUrl = JsonString(rDoc, "html_url", htmlUrl);
                        if (rDoc.contains("stargazers_count") && rDoc["stargazers_count"].is_number_unsigned()) {
                            stars = rDoc["stargazers_count"].get<uint32_t>();
                        }
                        if (rDoc.contains("owner") && rDoc["owner"].is_object()) {
                            owner = ParseOwnerObj(rDoc["owner"]);
                        }
                        if (!isGiteeRepo && rDoc.value("fork", false) && rDoc.contains("parent") && rDoc["parent"].is_object()) {
                            const auto& parent = rDoc["parent"];
                            UpstreamInfo up;
                            up.relationship = "fork";
                            up.repositoryUrl = JsonString(parent, "html_url");
                            const std::string pFull = JsonString(parent, "full_name");
                            if (up.repositoryUrl.empty() && !pFull.empty()) {
                                up.repositoryUrl = "https://github.com/" + pFull;
                            }
                            if (parent.contains("owner") && parent["owner"].is_object()) {
                                const std::string pLogin = JsonString(parent["owner"], "login");
                                if (!pLogin.empty()) up.authors.push_back(pLogin);
                            }
                            if (up.Present()) repoUpstream = std::move(up);
                        }
                    }
                } catch (...) {}
            }

            if ((!repoUpstream.has_value() || !repoUpstream->Present()) &&
                (!md.upstreamRepositoryUrl.empty() || !md.upstreamRelationship.empty())) {
                UpstreamInfo up;
                up.repositoryUrl = md.upstreamRepositoryUrl;
                up.relationship = md.upstreamRelationship.empty() ? "fork" : md.upstreamRelationship;
                repoUpstream = std::move(up);
            }

            // Fetch gakuloader-plugin.json (lenient parse)
            PluginManifest parsedManifest;
            bool hasManifest = false;
            bool manifestHadExplicitId = false;
            auto tryFetchLenientManifest = [&](const std::string& branch) -> bool {
                const std::string rawUrl = BuildRepoRawFileUrl(htmlUrl, fullName, branch, "gakuloader-plugin.json");
                if (rawUrl.empty()) return false;
                const auto mResp = Network::FetchWithCache(transport, rawUrl, config, cacheDir, false);
                if (!mResp.ok || mResp.body.empty()) return false;
                std::string mErr;
                if (!ParseLenientManifestJsonText(mResp.body, fullName, parsedManifest, mErr)) {
                    return false;
                }
                try {
                    const json rawObj = json::parse(mResp.body);
                    manifestHadExplicitId = rawObj.is_object() &&
                        (!JsonString(rawObj, "id").empty() ||
                         !JsonString(rawObj, "pluginId").empty() ||
                         !JsonString(rawObj, "packageId").empty());
                } catch (...) {}
                defaultBranch = branch;
                return true;
            };

            hasManifest = tryFetchLenientManifest(defaultBranch);
            if (!hasManifest && !hadRepoApiMeta && defaultBranch == "main") {
                hasManifest = tryFetchLenientManifest("master");
            }

            // Fetch releases (even if manifest is absent, using empty pattern to match .zip assets)
            std::vector<ReleaseAssetInfo> releases;
            std::optional<bool> hasPublishedRelease;
            Network::HttpResponse relResp;
            const bool fetchedRel = isGiteeRepo
                ? fetchGiteeApiCached("https://gitee.com/api/v5/repos/" + fullName + "/releases?per_page=10", relResp)
                : fetchGithubApiCached("https://api.github.com/repos/" + fullName + "/releases?per_page=10", relResp);
            if (fetchedRel) {
                try {
                    const json relArr = json::parse(relResp.body);
                    hasPublishedRelease = InspectPublishedReleases(relArr);
                    releases = ParseGithubReleasesArray(relArr, hasManifest ? parsedManifest : PluginManifest{});
                } catch (...) {}
            }

            if (hasManifest) {
                if (!manifestHadExplicitId && repoUpstream.has_value() && repoUpstream->Present()) {
                    parsedManifest.id = ResolveCanonicalOrSynthesizedId(fullName, repoUpstream, items);
                }
                if (parsedManifest.summary.empty() && !repoDesc.empty()) {
                    parsedManifest.summary = repoDesc;
                }
                if ((!parsedManifest.upstream.has_value() || !parsedManifest.upstream->Present()) &&
                    repoUpstream.has_value() && repoUpstream->Present()) {
                    parsedManifest.upstream = repoUpstream;
                }
                if (parsedManifest.defaultBranch.empty()) parsedManifest.defaultBranch = defaultBranch;
                if (parsedManifest.updatedAtUtc.empty()) {
                    parsedManifest.updatedAtUtc = !pushedAtUtc.empty()
                        ? pushedAtUtc
                        : NormalizeDateToIsoUtc(md.updatedDate);
                }

                ProvenanceSource src;
                src.tier = TrustTier::GithubDiscovered;
                src.feedId = "mod-directory";
                src.feedName = "Mod-Directory";
                src.sourceUrl = htmlUrl;
                src.repoFullName = fullName;
                src.defaultBranch = defaultBranch;
                src.explicitReviewStatus = "unreviewed";
                src.pushedAtUtc = pushedAtUtc;
                src.updatedAtUtc = parsedManifest.updatedAtUtc;
                src.stars = stars;
                src.owner = std::move(owner);
                src.upstream = parsedManifest.upstream;
                src.releases = std::move(releases);
                src.hasRelease = !src.releases.empty();
                src.hasPublishedRelease = hasPublishedRelease;
                src.hasPluginManifest = true;
                src.repoAbout = Utils::TrimAscii(repoDesc);
                src.mentionsGakuLoader = md.hasGakuLoaderHint || HasGakuLoaderMention(repoDesc);

                items.emplace_back(std::move(parsedManifest), std::move(src));
                registerKnownRepo(items.size() - 1);
            } else {
                PluginManifest synthM;
                ProvenanceSource synthSrc;
                SynthesizeGithubDiscoveredPackage(
                    fullName, htmlUrl, defaultBranch, repoDesc, pushedAtUtc, stars, owner,
                    repoUpstream, &md, releases, "mod-directory", "Mod-Directory", htmlUrl,
                    synthM, synthSrc, items);
                synthSrc.hasPublishedRelease = hasPublishedRelease;
                items.emplace_back(std::move(synthM), std::move(synthSrc));
                registerKnownRepo(items.size() - 1);
            }
        }

        if (forceLiveGithubScan || result.snapshotStale) {
            result.usedLiveGithubScan = true;
            static constexpr const char* kTopics[] = {"gakuloader-plugin", "gakuloader", "gakumas-plugin", "gakumas"};
            for (const char* topic : kTopics) {
                if (githubApiRateLimited) break;
                const std::string searchUrl =
                    std::string("https://api.github.com/search/repositories?q=topic:") +
                    topic + "&sort=updated&per_page=30";
                Network::HttpRequestOptions apiOpts;
                apiOpts.accept = "application/vnd.github+json";
                apiOpts.allowMirror = false;
                const auto sResp = transport.Request(searchUrl, config, apiOpts);
                if (!sResp.ok) {
                    if (isRateLimitResp(sResp)) {
                        githubApiRateLimited = true;
                    }
                    result.warnings.push_back(std::string("GitHub topic scan failed (") + topic + "): " + sResp.error);
                    continue;
                }
                try {
                    const json sDoc = json::parse(sResp.body);
                    if (!sDoc.contains("items") || !sDoc["items"].is_array()) continue;
                    for (const auto& repo : sDoc["items"]) {
                        if (!repo.is_object()) continue;
                        const std::string fullName = JsonString(repo, "full_name");
                        const std::string defaultBranch = JsonString(repo, "default_branch", "main");
                        const std::string repoKey = NormalizeRepoKey(fullName, "");
                        if (fullName.empty() || repoKey.empty() || !seenRepos.insert(repoKey).second) continue;

                        const std::string htmlUrl = JsonString(repo, "html_url", "https://github.com/" + fullName);
                        const std::string repoDesc = JsonString(repo, "description");
                        const std::string pushedAtUtc = JsonString(repo, "pushed_at");
                        const uint32_t stars = repo.contains("stargazers_count") && repo["stargazers_count"].is_number_unsigned()
                            ? repo["stargazers_count"].get<uint32_t>()
                            : 0u;
                        OwnerProfile owner;
                        if (repo.contains("owner") && repo["owner"].is_object()) {
                            owner = ParseOwnerObj(repo["owner"]);
                        }
                        const std::vector<std::string> repoTopics = JsonStringList(repo, "topics");
                        const std::string langLower = Utils::ToLowerAscii(JsonString(repo, "language"));

                        const std::string rawManifestUrl = "https://raw.githubusercontent.com/" +
                            fullName + "/" + defaultBranch + "/gakuloader-plugin.json";
                        const auto mResp = Network::FetchWithCache(transport, rawManifestUrl, config, cacheDir, forceHttpRefresh);

                        PluginManifest m;
                        std::string mErr;
                        const bool hasManifest = mResp.ok && !mResp.body.empty() &&
                            ParseLenientManifestJsonText(mResp.body, fullName, m, mErr);

                        if (hasManifest) {
                            std::optional<UpstreamInfo> repoUpstream = m.upstream;
                            if ((!repoUpstream.has_value() || !repoUpstream->Present()) && repo.value("fork", false)) {
                                Network::HttpResponse metaResp;
                                if (fetchGithubApiCached("https://api.github.com/repos/" + fullName, metaResp)) {
                                    try {
                                        const json rDoc = json::parse(metaResp.body);
                                        if (rDoc.is_object() && rDoc.contains("parent") && rDoc["parent"].is_object()) {
                                            const auto& parent = rDoc["parent"];
                                            UpstreamInfo up;
                                            up.relationship = "fork";
                                            up.repositoryUrl = JsonString(parent, "html_url");
                                            const std::string pFull = JsonString(parent, "full_name");
                                            if (up.repositoryUrl.empty() && !pFull.empty()) {
                                                up.repositoryUrl = "https://github.com/" + pFull;
                                            }
                                            if (up.Present()) repoUpstream = std::move(up);
                                        }
                                    } catch (...) {}
                                }
                            }
                            if ((!m.upstream.has_value() || !m.upstream->Present()) &&
                                repoUpstream.has_value() && repoUpstream->Present()) {
                                m.upstream = repoUpstream;
                            }
                            if (m.summary.empty() && !repoDesc.empty()) {
                                m.summary = repoDesc;
                            }

                            ProvenanceSource src;
                            src.tier = TrustTier::GithubDiscovered;
                            src.feedId = "github-live";
                            src.feedName = "GitHub Live Discovery";
                            src.sourceUrl = htmlUrl;
                            src.repoFullName = fullName;
                            src.defaultBranch = defaultBranch;
                            src.explicitReviewStatus = "unreviewed";
                            src.pushedAtUtc = pushedAtUtc;
                            src.updatedAtUtc = m.updatedAtUtc.empty() ? pushedAtUtc : m.updatedAtUtc;
                            src.stars = stars;
                            src.owner = std::move(owner);
                            src.upstream = m.upstream;
                            src.hasPluginManifest = true;
                            src.hasPluginTopic = Utils::IEqualsAscii(topic, "gakuloader-plugin") ||
                                HasPluginTopicInList(repoTopics);
                            src.mentionsGakuLoader = HasGakuLoaderTopicInList(repoTopics) ||
                                HasGakuLoaderMention(repoDesc);
                            src.repoAbout = Utils::TrimAscii(repoDesc);

                            Network::HttpResponse rResp;
                            if (fetchGithubApiCached("https://api.github.com/repos/" + fullName + "/releases?per_page=10", rResp)) {
                                try {
                                    const json relArr = json::parse(rResp.body);
                                    src.hasPublishedRelease = InspectPublishedReleases(relArr);
                                    src.releases = ParseGithubReleasesArray(relArr, m);
                                    src.hasRelease = !src.releases.empty();
                                } catch (...) {}
                            }
                            items.emplace_back(std::move(m), std::move(src));
                            registerKnownRepo(items.size() - 1);
                            continue;
                        }

                        // No gakuloader-plugin.json: filter only non-mod infra repos, classify remaining cleanly
                        if (IsExcludedNonPluginRepoOrDesc(fullName, RepoNameOnlyFromFullName(fullName), repoDesc, "", repoTopics)) {
                            continue;
                        }
                        const bool hasExactPluginTopic = Utils::IEqualsAscii(topic, "gakuloader-plugin") ||
                            HasPluginTopicInList(repoTopics);
                        const bool mentionsGakuLoader = HasGakuLoaderTopicInList(repoTopics) ||
                            HasGakuLoaderMention(repoDesc) || HasGakuLoaderMention(fullName);
                        if (!hasExactPluginTopic && !HasGakuLoaderTopicInList(repoTopics) &&
                            (langLower == "python" || langLower == "javascript" || langLower == "typescript" ||
                             langLower == "html" || langLower == "dart" || langLower == "shell")) {
                            continue;
                        }

                        std::optional<UpstreamInfo> repoUpstream;
                        if (repo.value("fork", false)) {
                            Network::HttpResponse metaResp;
                            if (fetchGithubApiCached("https://api.github.com/repos/" + fullName, metaResp)) {
                                try {
                                    const json rDoc = json::parse(metaResp.body);
                                    if (rDoc.is_object() && rDoc.contains("parent") && rDoc["parent"].is_object()) {
                                        const auto& parent = rDoc["parent"];
                                        UpstreamInfo up;
                                        up.relationship = "fork";
                                        up.repositoryUrl = JsonString(parent, "html_url");
                                        const std::string pFull = JsonString(parent, "full_name");
                                        if (up.repositoryUrl.empty() && !pFull.empty()) {
                                            up.repositoryUrl = "https://github.com/" + pFull;
                                        }
                                        if (parent.contains("owner") && parent["owner"].is_object()) {
                                            const std::string pLogin = JsonString(parent["owner"], "login");
                                            if (!pLogin.empty()) up.authors.push_back(pLogin);
                                        }
                                        if (up.Present()) repoUpstream = std::move(up);
                                    }
                                } catch (...) {}
                            }
                        }

                        std::vector<ReleaseAssetInfo> releases;
                        std::optional<bool> hasPublishedRelease;
                        Network::HttpResponse rResp;
                        if (fetchGithubApiCached("https://api.github.com/repos/" + fullName + "/releases?per_page=10", rResp)) {
                            try {
                                const json relArr = json::parse(rResp.body);
                                hasPublishedRelease = InspectPublishedReleases(relArr);
                                releases = ParseGithubReleasesArray(relArr, PluginManifest{});
                            } catch (...) {}
                        }

                        PluginManifest synthM;
                        ProvenanceSource synthSrc;
                        SynthesizeGithubDiscoveredPackage(
                            fullName, htmlUrl, defaultBranch, repoDesc, pushedAtUtc, stars, owner,
                            repoUpstream, nullptr, releases, "github-live", "GitHub Live Discovery", htmlUrl,
                            synthM, synthSrc, items);
                        synthSrc.hasPublishedRelease = hasPublishedRelease;
                        synthSrc.hasPluginTopic = hasExactPluginTopic;
                        synthSrc.mentionsGakuLoader = synthSrc.mentionsGakuLoader || mentionsGakuLoader;
                        items.emplace_back(std::move(synthM), std::move(synthSrc));
                        registerKnownRepo(items.size() - 1);
                    }
                } catch (...) {}
            }
        }
    }

    // Hydrate releases for Official / Curated / CustomFeed entries (and built-in seeds)
    // that did not embed inline releases in their feed JSON (e.g. "latest": null).
    {
        std::unordered_map<std::string, json> relArrCache;
        for (auto& [em, es] : items) {
            if (!es.releases.empty()) continue;
            if (es.tier != TrustTier::Official &&
                es.tier != TrustTier::Curated &&
                es.tier != TrustTier::CustomFeed) {
                continue;
            }

            RepoHostSpec rspec = ExtractRepoSpecFromUrl(em.repositoryUrl);
            if (rspec.fullName.empty() && !es.repoFullName.empty()) {
                rspec.fullName = es.repoFullName;
                rspec.host = Utils::IEqualsAscii(em.release.provider, "gitee-releases")
                    ? "gitee.com"
                    : "github.com";
            }
            if (!rspec.fullName.empty()) {
                const bool useGitee = Utils::IEqualsAscii(em.release.provider, "gitee-releases") ||
                    rspec.host == "gitee.com";
                const std::string cacheKey = (useGitee ? "gitee:" : "github:") + Utils::ToLowerAscii(rspec.fullName);
                auto cit = relArrCache.find(cacheKey);
                if (cit == relArrCache.end()) {
                    Network::HttpResponse relResp;
                    const std::string apiUrl = useGitee
                        ? ("https://gitee.com/api/v5/repos/" + rspec.fullName + "/releases?per_page=10")
                        : ("https://api.github.com/repos/" + rspec.fullName + "/releases?per_page=10");
                    const bool ok = useGitee
                        ? fetchGiteeApiCached(apiUrl, relResp)
                        : fetchGithubApiCached(apiUrl, relResp);
                    if (ok && !relResp.body.empty()) {
                        try {
                            json relArr = ParseJsonUtf8(relResp.body);
                            if (relArr.is_array()) {
                                cit = relArrCache.emplace(cacheKey, std::move(relArr)).first;
                            }
                        } catch (const std::exception& e) {
                            result.warnings.push_back(
                                "Invalid releases JSON for " + rspec.fullName + ": " + e.what());
                        }
                    }
                }
                if (cit != relArrCache.end()) {
                    es.hasPublishedRelease = InspectPublishedReleases(cit->second);
                    es.releases = ParseGithubReleasesArray(cit->second, em, &es, &result.warnings);
                }
            }

            // Fallback: reuse already-loaded releases from matching (id, repo) source (e.g. tagged.json)
            if (es.releases.empty()) {
                for (const auto& [om, os] : items) {
                    if (&om == &em || os.releases.empty()) continue;
                    if (om.id == em.id && AreSameRepoIdentity(es.repoFullName, em.repositoryUrl, os.repoFullName, om.repositoryUrl)) {
                        es.releases = os.releases;
                        for (auto& rel : es.releases) {
                            ApplyRevisionDerivationAndCheckConsistency(
                                em, &es, rel.releaseTag.empty() ? rel.version : rel.releaseTag,
                                rel.revision, &result.warnings, rel.version);
                        }
                        break;
                    }
                }
            }
            es.hasRelease = !es.releases.empty();
        }
    }

    result.entries = MergeCatalogSources(items, withdrawnMap, compatibilityMap, &result.warnings);

    // Retain confirmed public release availability during an offline refresh of an older feed.
    std::unordered_map<std::string, bool> cachedPublicReleases;
    if (!dataRoot.empty()) {
        CachedCatalogSnapshot previous;
        if (LoadCatalogCache(dataRoot, previous)) {
            for (const auto& entry : previous.entries) {
                if (entry.hasPublishedRelease) {
                    cachedPublicReleases.emplace(entry.entryKey, *entry.hasPublishedRelease);
                }
            }
        }
    }

    // Hydrate README snippets/mentions (for unreviewed/discovered summary priority & classification)
    // and cache small icon images as data URIs via MarketNetwork (respecting proxy/mirror settings).
    for (auto& entry : result.entries) {
        if (entry.primaryTier == TrustTier::GithubDiscovered && entry.reviewStatus == ReviewStatus::Unreviewed &&
            !entry.repoFullName.empty()) {
            const std::string branch = entry.defaultBranch.empty() ? "main" : entry.defaultBranch;
            Network::HttpRequestOptions docOpts;
            docOpts.accept = "text/plain, text/markdown, */*";
            bool mentionedInReadme = false;
            auto fetchReadmeLine = [&](const std::string& langKey, const std::string& relPath) {
                if (relPath.empty() || entry.readmeLinesByLang.count(langKey)) return;
                const std::string url = BuildRepoRawFileUrl(entry.manifest.repositoryUrl, entry.repoFullName, branch, relPath);
                if (url.empty()) return;
                const auto r = Network::FetchWithCache(transport, url, config, cacheDir, false, docOpts);
                if (r.ok && !r.body.empty()) {
                    if (HasGakuLoaderMention(r.body)) mentionedInReadme = true;
                    const std::string line = ExtractFirstReadmeBodyLine(r.body);
                    if (!line.empty()) entry.readmeLinesByLang[langKey] = line;
                }
            };
            std::string defaultPath = "README.md";
            if (auto dit = entry.manifest.localizedReadmes.find("default");
                dit != entry.manifest.localizedReadmes.end() && !dit->second.empty()) {
                defaultPath = dit->second;
            }
            fetchReadmeLine("default", defaultPath);
            for (const auto& [lk, lp] : entry.manifest.localizedReadmes) {
                const std::string norm = NormalizeReadmeLangKey(lk);
                if (!norm.empty() && norm != "default") {
                    fetchReadmeLine(norm, lp);
                }
            }
            if (mentionedInReadme && entry.resultCategory == ResultCategory::OtherMod) {
                entry.resultCategory = ResultCategory::PotentialCompatible;
                entry.unconfirmedCompatibility = true;
            }
            RefreshUnreviewedEntrySummaries(entry);
        }

        if (!entry.hasPublishedRelease && entry.resultCategory == ResultCategory::PotentialCompatible &&
            !entry.withdrawn.withdrawn) {
            const auto repo = ExtractRepoSpecFromUrl(entry.manifest.repositoryUrl);
            if (repo.host == "github.com" && !repo.fullName.empty()) {
                Network::HttpRequestOptions atomOptions;
                atomOptions.accept = "application/atom+xml";
                atomOptions.allowAuth = false;
                atomOptions.allowMirror = false;
                const auto response = Network::FetchWithCache(transport,
                    "https://github.com/" + repo.fullName + "/releases.atom", config, cacheDir, false, atomOptions);
                if (response.ok) entry.hasPublishedRelease = InspectReleaseAtomFeed(response.body);
            }
            if (!entry.hasPublishedRelease) {
                if (const auto it = cachedPublicReleases.find(entry.entryKey); it != cachedPublicReleases.end()) {
                    entry.hasPublishedRelease = it->second;
                }
            }
        }

        if (!entry.iconUrl.empty() && entry.cachedIconDataUrl.empty()) {
            entry.cachedIconDataUrl = FetchIconDataUriCached(transport, entry.iconUrl, config, cacheDir);
        }
        if (!entry.iconDarkUrl.empty() && entry.cachedIconDarkUrl.empty()) {
            entry.cachedIconDarkUrl = FetchIconDataUriCached(transport, entry.iconDarkUrl, config, cacheDir);
        }
    }

    if (!dataRoot.empty()) {
        CachedCatalogSnapshot snap;
        snap.entries = result.entries;
        snap.snapshotGeneratedAtUtc = result.snapshotGeneratedAtUtc;
        snap.snapshotStale = result.snapshotStale;
        snap.usedLiveGithubScan = result.usedLiveGithubScan;
        std::string cacheErr;
        SaveCatalogCache(dataRoot, snap, cacheErr);
    }
    return result;
}

namespace {
json SerializeReleaseForCache(const ReleaseAssetInfo& r) {
    json j = {
        {"version", r.version},
        {"releaseTag", r.releaseTag},
        {"revision", OptionalRevisionToJson(r.revision)},
        {"prerelease", r.prerelease},
        {"publishedAtUtc", r.publishedAtUtc},
        {"downloadUrl", r.downloadUrl},
        {"assetName", r.assetName},
        {"sha256", r.sha256},
        {"checksumUrl", r.checksumUrl},
        {"releaseNotes", r.releaseNotes},
        {"sizeBytes", r.sizeBytes}
    };
    if (r.releaseManifest.has_value()) {
        try {
            j["manifest"] = json::parse(SerializeManifestJsonText(*r.releaseManifest));
        } catch (...) {}
    }
    return j;
}

bool HasAttemptedLang(const std::vector<std::string>& list, const std::string& lang) {
    return std::find(list.begin(), list.end(), lang) != list.end();
}

void MarkAttemptedLang(std::vector<std::string>& list, const std::string& lang) {
    if (!lang.empty() && !HasAttemptedLang(list, lang)) {
        list.push_back(lang);
    }
}
} // namespace

bool SaveCatalogCache(
    const std::filesystem::path& dataRoot,
    const CachedCatalogSnapshot& snapshot,
    std::string& outError) {
    if (dataRoot.empty()) {
        outError = "dataRoot is empty";
        return false;
    }
    json entriesArr = json::array();
    for (const auto& e : snapshot.entries) {
        json mJson;
        try {
            mJson = json::parse(SerializeManifestJsonText(e.manifest));
        } catch (...) {
            continue;
        }
        json sourcesArr = json::array();
        for (const auto& s : e.allSources) {
            json sRels = json::array();
            for (const auto& r : s.releases) sRels.push_back(SerializeReleaseForCache(r));
            json sj = {
                {"tier", TrustTierToString(s.tier)},
                {"feedId", s.feedId},
                {"feedName", s.feedName},
                {"sourceUrl", s.sourceUrl},
                {"repoFullName", s.repoFullName},
                {"defaultBranch", s.defaultBranch},
                {"explicitDistributionChannel", s.explicitDistributionChannel},
                {"explicitReviewStatus", s.explicitReviewStatus},
                {"pushedAtUtc", s.pushedAtUtc},
                {"addedAtUtc", s.addedAtUtc},
                {"updatedAtUtc", s.updatedAtUtc},
                {"stars", s.stars},
                {"owner", {
                    {"login", s.owner.login},
                    {"displayName", s.owner.displayName},
                    {"avatarUrl", s.owner.avatarUrl},
                    {"profileUrl", s.owner.profileUrl}
                }},
                {"hasRelease", s.hasRelease},
                {"releases", std::move(sRels)}
            };
            if (s.hasPublishedRelease) sj["hasPublishedRelease"] = *s.hasPublishedRelease;
            if (s.upstream.has_value() && s.upstream->Present()) {
                sj["upstream"] = {
                    {"repository", s.upstream->repositoryUrl},
                    {"relationship", s.upstream->relationship},
                    {"authors", s.upstream->authors},
                    {"baseVersion", s.upstream->baseVersion}
                };
            }
            sourcesArr.push_back(std::move(sj));
        }
        json relsArr = json::array();
        for (const auto& r : e.releases) relsArr.push_back(SerializeReleaseForCache(r));

        json compatConfs = json::array();
        for (const auto& c : e.compatibility.conflicts) {
            compatConfs.push_back({{"id", c.id}, {"versionRange", c.versionRange}, {"reason", c.reason}});
        }

        entriesArr.push_back({
            {"manifest", std::move(mJson)},
            {"entryKey", e.entryKey},
            {"repoFullName", e.repoFullName},
            {"defaultBranch", e.defaultBranch},
            {"primaryTier", TrustTierToString(e.primaryTier)},
            {"primaryFeedId", e.primaryFeedId},
            {"primarySourceUrl", e.primarySourceUrl},
            {"distributionChannel", DistributionChannelToString(e.distributionChannel)},
            {"reviewStatus", ReviewStatusToString(e.reviewStatus)},
            {"hasRelease", e.hasRelease},
            {"hasPublishedRelease", e.hasPublishedRelease ? json(*e.hasPublishedRelease) : json(nullptr)},
            {"unreviewed", e.unreviewed},
            {"withdrawn", {
                {"withdrawn", e.withdrawn.withdrawn},
                {"reason", e.withdrawn.reason},
                {"replacementId", e.withdrawn.replacementId},
                {"severity", e.withdrawn.severity}
            }},
            {"compatibility", {
                {"source", e.compatibility.source},
                {"status", e.compatibility.status},
                {"minLoaderVersion", e.compatibility.minLoaderVersion},
                {"abiVersion", e.compatibility.abiVersion},
                {"conflicts", std::move(compatConfs)},
                {"note", e.compatibility.note},
                {"localizedNotes", e.compatibility.localizedNotes}
            }},
            {"allSources", std::move(sourcesArr)},
            {"releases", std::move(relsArr)},
            {"owner", {
                {"login", e.owner.login},
                {"displayName", e.owner.displayName},
                {"avatarUrl", e.owner.avatarUrl},
                {"profileUrl", e.owner.profileUrl}
            }},
            {"stars", e.stars},
            {"addedAtUtc", e.addedAtUtc},
            {"pushedAtUtc", e.pushedAtUtc},
            {"latestReleaseAtUtc", e.latestReleaseAtUtc},
            {"manifestUpdatedAtUtc", e.manifestUpdatedAtUtc},
            {"effectiveUpdatedAtUtc", e.effectiveUpdatedAtUtc},
            {"updatedAtUtc", e.updatedAtUtc},
            {"resultCategory", ResultCategoryToString(e.resultCategory)},
            {"unconfirmedCompatibility", e.unconfirmedCompatibility},
            {"repoAbout", e.repoAbout},
            {"readmeLinesByLang", e.readmeLinesByLang},
            {"iconUrl", e.iconUrl},
            {"iconDarkUrl", e.iconDarkUrl},
            {"cachedIconDataUrl", e.cachedIconDataUrl},
            {"cachedIconDarkUrl", e.cachedIconDarkUrl}
        });
    }

    json doc;
    doc["schema"] = "gaku.market.catalog-cache/1";
    doc["savedAtUtc"] = Utils::CurrentUtcIso8601();
    doc["snapshotGeneratedAtUtc"] = snapshot.snapshotGeneratedAtUtc;
    doc["snapshotStale"] = snapshot.snapshotStale;
    doc["usedLiveGithubScan"] = snapshot.usedLiveGithubScan;
    doc["entries"] = std::move(entriesArr);

    return Utils::WriteTextAtomic(dataRoot / L"catalog-cache.json", doc.dump(2) + "\n", outError);
}

bool LoadCatalogCache(
    const std::filesystem::path& dataRoot,
    CachedCatalogSnapshot& outSnapshot) {
    outSnapshot = {};
    if (dataRoot.empty()) return false;
    std::string text, err;
    if (!Utils::ReadTextFile(dataRoot / L"catalog-cache.json", text, err)) {
        return false;
    }
    try {
        const json doc = json::parse(text);
        if (!doc.is_object() || doc.value("schema", "") != "gaku.market.catalog-cache/1") {
            return false;
        }
        if (!doc.contains("entries") || !doc["entries"].is_array()) {
            return false;
        }
        outSnapshot.snapshotGeneratedAtUtc = doc.value("snapshotGeneratedAtUtc", "");
        outSnapshot.snapshotStale = doc.value("snapshotStale", false);
        outSnapshot.usedLiveGithubScan = doc.value("usedLiveGithubScan", false);

        std::unordered_set<std::string> seenKeys;
        for (const auto& item : doc["entries"]) {
            if (!item.is_object() || !item.contains("manifest") || !item["manifest"].is_object()) continue;
            CatalogEntry e;
            const TrustTier tierHint = TrustTierFromString(item.value("primaryTier", "local-manual"));
            std::string mErr;
            const bool manifestOk = (tierHint == TrustTier::GithubDiscovered)
                ? ValidateLenientManifestObj(item["manifest"], item.value("repoFullName", ""), e.manifest, mErr)
                : ValidateManifestObj(item["manifest"], e.manifest, mErr);
            if (!manifestOk) continue;

            e.entryKey = item.value("entryKey", e.manifest.id);
            e.repoFullName = item.value("repoFullName", ExtractRepoFullNameFromUrl(e.manifest.repositoryUrl));
            e.defaultBranch = item.value("defaultBranch", e.manifest.defaultBranch.empty() ? "main" : e.manifest.defaultBranch);
            e.primaryTier = TrustTierFromString(item.value("primaryTier", "local-manual"));
            e.primaryFeedId = item.value("primaryFeedId", "");
            e.primarySourceUrl = item.value("primarySourceUrl", "");
            e.distributionChannel = DistributionChannelFromString(item.value("distributionChannel", "author"));
            e.reviewStatus = ReviewStatusFromString(item.value("reviewStatus", "unreviewed"));
            e.unreviewed = item.value("unreviewed", e.reviewStatus == ReviewStatus::Unreviewed);
            if (item.contains("withdrawn") && item["withdrawn"].is_object()) {
                const auto& w = item["withdrawn"];
                e.withdrawn.withdrawn = w.value("withdrawn", false);
                e.withdrawn.reason = w.value("reason", "");
                e.withdrawn.replacementId = w.value("replacementId", "");
                e.withdrawn.severity = w.value("severity", "high");
            }
            if (item.contains("compatibility") && item["compatibility"].is_object()) {
                const auto& c = item["compatibility"];
                e.compatibility.source = c.value("source", "manifest");
                e.compatibility.status = c.value("status", "");
                e.compatibility.minLoaderVersion = c.value("minLoaderVersion", "");
                e.compatibility.abiVersion = c.value("abiVersion", 0u);
                e.compatibility.note = c.value("note", "");
                if (c.contains("localizedNotes") && c["localizedNotes"].is_object()) {
                    for (const auto& [k, v] : c["localizedNotes"].items()) {
                        if (v.is_string()) e.compatibility.localizedNotes[k] = v.get<std::string>();
                    }
                }
                if (c.contains("conflicts") && c["conflicts"].is_array()) {
                    for (const auto& cc : c["conflicts"]) {
                        if (!cc.is_object()) continue;
                        ManifestConflict mc;
                        mc.id = cc.value("id", "");
                        mc.versionRange = cc.value("versionRange", "*");
                        mc.reason = cc.value("reason", "");
                        if (!mc.id.empty()) e.compatibility.conflicts.push_back(std::move(mc));
                    }
                }
            } else {
                e.compatibility.source = "manifest";
                e.compatibility.minLoaderVersion = e.manifest.minLoaderVersion;
                e.compatibility.abiVersion = e.manifest.abiVersion;
                e.compatibility.conflicts = e.manifest.conflicts;
            }
            if (item.contains("allSources") && item["allSources"].is_array()) {
                for (const auto& s : item["allSources"]) {
                    if (!s.is_object()) continue;
                    ProvenanceSource src;
                    src.tier = TrustTierFromString(s.value("tier", "local-manual"));
                    src.feedId = s.value("feedId", "");
                    src.feedName = s.value("feedName", "");
                    src.sourceUrl = s.value("sourceUrl", "");
                    src.repoFullName = s.value("repoFullName", "");
                    src.defaultBranch = s.value("defaultBranch", "");
                    src.explicitDistributionChannel = s.value("explicitDistributionChannel", "");
                    src.explicitReviewStatus = s.value("explicitReviewStatus", "");
                    src.pushedAtUtc = s.value("pushedAtUtc", "");
                    src.addedAtUtc = s.value("addedAtUtc", "");
                    src.updatedAtUtc = s.value("updatedAtUtc", "");
                    src.stars = s.value("stars", uint32_t{0});
                    if (s.contains("owner") && s["owner"].is_object()) {
                        src.owner = ParseOwnerObj(s["owner"]);
                    }
                    if (s.contains("upstream")) {
                        src.upstream = ParseUpstreamObj(s["upstream"]);
                    }
                    if (s.contains("releases") && s["releases"].is_array()) {
                        for (const auto& r : s["releases"]) {
                            if (r.is_object()) src.releases.push_back(ParseReleaseObj(r));
                        }
                    }
                    src.hasRelease = s.value("hasRelease", !src.releases.empty());
                    src.hasPublishedRelease = ReadPublishedReleaseFlag(s);
                    if (src.hasRelease) src.hasPublishedRelease = true;
                    e.allSources.push_back(std::move(src));
                }
            }
            if (item.contains("releases") && item["releases"].is_array()) {
                for (const auto& r : item["releases"]) {
                    if (r.is_object()) e.releases.push_back(ParseReleaseObj(r));
                }
            }
            e.hasRelease = item.value("hasRelease", !e.releases.empty());
            e.hasPublishedRelease = ReadPublishedReleaseFlag(item);
            if (e.hasRelease) e.hasPublishedRelease = true;
            if (item.contains("owner") && item["owner"].is_object()) {
                e.owner = ParseOwnerObj(item["owner"]);
            }
            e.stars = item.value("stars", uint32_t{0});
            e.addedAtUtc = item.value("addedAtUtc", "");
            e.pushedAtUtc = item.value("pushedAtUtc", "");
            e.latestReleaseAtUtc = item.value("latestReleaseAtUtc", "");
            e.manifestUpdatedAtUtc = item.value("manifestUpdatedAtUtc", "");
            e.effectiveUpdatedAtUtc = item.value("effectiveUpdatedAtUtc", "");
            e.updatedAtUtc = item.value("updatedAtUtc", e.effectiveUpdatedAtUtc);
            e.unconfirmedCompatibility = item.value("unconfirmedCompatibility", false);
            if (item.contains("resultCategory") && item["resultCategory"].is_string()) {
                e.resultCategory = ResultCategoryFromString(item["resultCategory"].get<std::string>());
            } else if (e.reviewStatus == ReviewStatus::Reviewed) {
                e.resultCategory = ResultCategory::Reviewed;
            } else {
                e.resultCategory = ResultCategory::UnreviewedPlugin;
            }
            e.repoAbout = item.value("repoAbout", "");
            if (item.contains("readmeLinesByLang") && item["readmeLinesByLang"].is_object()) {
                for (const auto& [rk, rv] : item["readmeLinesByLang"].items()) {
                    if (rv.is_string()) e.readmeLinesByLang[rk] = rv.get<std::string>();
                }
            }
            e.iconUrl = item.value("iconUrl", ResolveIconRawUrl(e.manifest.icon, e.repoFullName, e.defaultBranch));
            e.iconDarkUrl = item.value("iconDarkUrl", ResolveIconRawUrl(e.manifest.iconDark, e.repoFullName, e.defaultBranch));
            e.cachedIconDataUrl = item.value("cachedIconDataUrl", "");
            e.cachedIconDarkUrl = item.value("cachedIconDarkUrl", "");

            seenKeys.insert(Utils::ToLowerAscii(e.entryKey));
            outSnapshot.entries.push_back(std::move(e));
        }
        if (outSnapshot.entries.empty()) return false;

        // Ensure built-in official seed items exist even in older caches.
        const auto seeds = MergeCatalogSources(BuildOfficialSeedItems(), {});
        for (const auto& seed : seeds) {
            if (seenKeys.find(Utils::ToLowerAscii(seed.entryKey)) == seenKeys.end()) {
                outSnapshot.entries.push_back(seed);
            }
        }
        return true;
    } catch (...) {
        outSnapshot = {};
        return false;
    }
}

bool FetchEntryDocs(
    Network::IHttpTransport& transport,
    const MarketConfig& config,
    const std::filesystem::path& dataRoot,
    CatalogEntry& entry,
    const std::string& preferredLang,
    const std::shared_ptr<Network::CancelToken>& cancelToken) {
    auto isCancelled = [&]() -> bool {
        return cancelToken && cancelToken->IsCancelled();
    };
    if (isCancelled()) return false;

    const auto cacheDir = dataRoot / L"feeds-cache";
    std::string repoFullName = entry.repoFullName;
    if (repoFullName.empty()) {
        for (const auto& s : entry.allSources) {
            if (!s.repoFullName.empty()) {
                repoFullName = s.repoFullName;
                break;
            }
        }
    }
    if (repoFullName.empty()) {
        repoFullName = ExtractRepoFullNameFromUrl(entry.manifest.repositoryUrl);
    }

    const std::string targetLang = [&]() {
        const std::string norm = NormalizeReadmeLangKey(preferredLang);
        return norm.empty() ? std::string("zh-CN") : norm;
    }();

    Network::HttpRequestOptions docOpts;
    docOpts.accept = "text/plain, text/markdown, */*";
    docOpts.cancelToken = cancelToken;

    if (!repoFullName.empty()) {
        const std::string branch = entry.defaultBranch.empty() ? "main" : entry.defaultBranch;
        auto fetchRelPath = [&](const std::string& relPath, Network::HttpResponse& outResp) -> bool {
            const std::string url = BuildRepoRawFileUrl(entry.manifest.repositoryUrl, repoFullName, branch, relPath);
            if (url.empty()) return true;
            outResp = Network::FetchWithCache(transport, url, config, cacheDir, false, docOpts);
            if (outResp.cancelled || isCancelled()) return false;
            return true;
        };

        std::string defaultPath = "README.md";
        if (auto dit = entry.manifest.localizedReadmes.find("default");
            dit != entry.manifest.localizedReadmes.end() && !dit->second.empty()) {
            defaultPath = dit->second;
        }

        // 1. Fetch only the requested targetLang if not already fetched or attempted.
        if (targetLang != "default" &&
            !entry.readmeByLang.count(targetLang) &&
            !HasAttemptedLang(entry.attemptedReadmeLangs, targetLang)) {
            if (auto lit = entry.manifest.localizedReadmes.find(targetLang);
                lit != entry.manifest.localizedReadmes.end() && !lit->second.empty()) {
                Network::HttpResponse resp;
                if (!fetchRelPath(lit->second, resp)) return false;
                if (resp.ok && !resp.body.empty()) {
                    entry.readmeByLang[targetLang] = resp.body;
                    if (Utils::IEqualsAscii(lit->second, defaultPath) && !entry.readmeByLang.count("default")) {
                        entry.readmeByLang["default"] = resp.body;
                        MarkAttemptedLang(entry.attemptedReadmeLangs, "default");
                    }
                }
            } else {
                std::vector<const char*> candidates;
                if (targetLang == "zh-CN") {
                    candidates = {"README.zh-CN.md", "README.zh-Hans.md", "README.zh.md"};
                } else if (targetLang == "zh-TW") {
                    candidates = {"README.zh-TW.md", "README.zh-Hant.md"};
                } else if (targetLang == "ja") {
                    candidates = {"README.ja.md"};
                } else if (targetLang == "en") {
                    candidates = {"README.en.md"};
                }
                for (const char* fname : candidates) {
                    Network::HttpResponse resp;
                    if (!fetchRelPath(fname, resp)) return false;
                    if (resp.ok && !resp.body.empty()) {
                        entry.readmeByLang[targetLang] = resp.body;
                        break;
                    }
                }
            }
            MarkAttemptedLang(entry.attemptedReadmeLangs, targetLang);
        }

        // 2. Fetch default README.md as fallback if not already fetched or attempted.
        if (!entry.readmeByLang.count("default") &&
            !HasAttemptedLang(entry.attemptedReadmeLangs, "default")) {
            Network::HttpResponse resp;
            if (!fetchRelPath(defaultPath, resp)) return false;
            if (resp.ok && !resp.body.empty()) {
                entry.readmeByLang["default"] = resp.body;
            }
            MarkAttemptedLang(entry.attemptedReadmeLangs, "default");
        }

        // 3. Fetch CHANGELOG.md once if not already fetched.
        if (!entry.changelogFetched && entry.changelog.empty()) {
            Network::HttpResponse chResp;
            if (!fetchRelPath("CHANGELOG.md", chResp)) return false;
            if (chResp.ok && !chResp.body.empty()) {
                entry.changelog = chResp.body;
                entry.changelogFetched = true;
            }
        }
    }

    if (isCancelled()) return false;

    if (entry.changelog.empty() && !entry.releases.empty()) {
        std::string notes;
        for (size_t i = 0; i < (std::min<size_t>)(entry.releases.size(), 5); ++i) {
            const auto& r = entry.releases[i];
            notes += "## v" + r.version + (r.prerelease ? " (Pre-release)" : "") + "\n";
            if (!r.publishedAtUtc.empty()) notes += "_Published: " + r.publishedAtUtc + "_\n\n";
            notes += (r.releaseNotes.empty() ? "No release notes provided." : r.releaseNotes) + "\n\n";
        }
        entry.changelog = std::move(notes);
    }
    entry.changelogFetched = true;
    for (const auto& [lk, mdBody] : entry.readmeByLang) {
        if (mdBody.empty()) continue;
        if (!entry.readmeLinesByLang.count(lk) || entry.readmeLinesByLang[lk].empty()) {
            const std::string line = ExtractFirstReadmeBodyLine(mdBody);
            if (!line.empty()) entry.readmeLinesByLang[lk] = line;
        }
        if (HasGakuLoaderMention(mdBody) && entry.resultCategory == ResultCategory::OtherMod) {
            entry.resultCategory = ResultCategory::PotentialCompatible;
            entry.unconfirmedCompatibility = true;
        }
    }
    RefreshUnreviewedEntrySummaries(entry);
    return true;
}

bool DoesTextMatchLanguageHeuristic(std::string_view text, std::string_view targetLang) {
    const std::string norm = NormalizeReadmeLangKey(targetLang);
    if (norm.empty() || text.empty()) return false;

    size_t kanaCount = 0;
    size_t cjkCount = 0;
    size_t latinCount = 0;
    size_t i = 0;
    while (i < text.size()) {
        const unsigned char b = static_cast<unsigned char>(text[i]);
        uint32_t cp = 0;
        size_t adv = 1;
        if (b < 0x80u) {
            cp = b;
        } else if ((b & 0xE0u) == 0xC0u && i + 1 < text.size()) {
            cp = ((b & 0x1Fu) << 6) | (static_cast<unsigned char>(text[i + 1]) & 0x3Fu);
            adv = 2;
        } else if ((b & 0xF0u) == 0xE0u && i + 2 < text.size()) {
            cp = ((b & 0x0Fu) << 12) |
                ((static_cast<unsigned char>(text[i + 1]) & 0x3Fu) << 6) |
                (static_cast<unsigned char>(text[i + 2]) & 0x3Fu);
            adv = 3;
        } else if ((b & 0xF8u) == 0xF0u && i + 3 < text.size()) {
            cp = ((b & 0x07u) << 18) |
                ((static_cast<unsigned char>(text[i + 1]) & 0x3Fu) << 12) |
                ((static_cast<unsigned char>(text[i + 2]) & 0x3Fu) << 6) |
                (static_cast<unsigned char>(text[i + 3]) & 0x3Fu);
            adv = 4;
        }
        i += adv;

        if ((cp >= 0x3040u && cp <= 0x30FFu) || (cp >= 0x31F0u && cp <= 0x31FFu)) {
            ++kanaCount;
        } else if ((cp >= 0x4E00u && cp <= 0x9FFFu) || (cp >= 0x3400u && cp <= 0x4DBFu)) {
            ++cjkCount;
        } else if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z')) {
            ++latinCount;
        }
    }

    if (norm == "ja") return kanaCount > 0;
    if (norm == "zh-CN" || norm == "zh-TW") return cjkCount > 0 && kanaCount == 0;
    if (norm == "en") return latinCount > 0 && cjkCount == 0 && kanaCount == 0;
    return false;
}

std::string ExtractFirstReadmeBodyLine(std::string_view markdownText) {
    const std::string_view cleanMd = StripUtf8BomView(markdownText);
    bool inCodeFence = false;
    bool inHtmlComment = false;

    auto cleanInlineMarkdown = [](std::string_view rawLine) -> std::string {
        std::string s = Utils::TrimAscii(rawLine);
        while (!s.empty() && (s.front() == '>' || s.front() == '-' || s.front() == '*')) {
            if (s.size() >= 2 && s[1] == ' ') {
                s = Utils::TrimAscii(s.substr(2));
            } else {
                break;
            }
        }
        // Collapse [text](url) -> text and strip ![alt](url)
        std::string out;
        out.reserve(s.size());
        size_t p = 0;
        while (p < s.size()) {
            if (s[p] == '!' && p + 1 < s.size() && s[p + 1] == '[') {
                const size_t closeBr = s.find(']', p + 2);
                const size_t openPar = (closeBr != std::string::npos) ? s.find('(', closeBr + 1) : std::string::npos;
                const size_t closePar = (openPar == closeBr + 1) ? s.find(')', openPar + 1) : std::string::npos;
                if (closePar != std::string::npos) {
                    p = closePar + 1;
                    continue;
                }
            }
            if (s[p] == '[') {
                const size_t closeBr = s.find(']', p + 1);
                const size_t openPar = (closeBr != std::string::npos) ? s.find('(', closeBr + 1) : std::string::npos;
                const size_t closePar = (openPar == closeBr + 1) ? s.find(')', openPar + 1) : std::string::npos;
                if (closePar != std::string::npos) {
                    out.append(s.substr(p + 1, closeBr - (p + 1)));
                    p = closePar + 1;
                    continue;
                }
            }
            if (s[p] != '`') {
                out.push_back(s[p]);
            }
            ++p;
        }
        // Strip **bold** markers safely
        std::string noBold;
        noBold.reserve(out.size());
        for (size_t k = 0; k < out.size(); ++k) {
            if (k + 1 < out.size() && out[k] == '*' && out[k + 1] == '*') {
                ++k;
                continue;
            }
            noBold.push_back(out[k]);
        }
        return Utils::TrimAscii(noBold);
    };

    size_t pos = 0;
    while (pos <= cleanMd.size()) {
        const size_t nl = cleanMd.find('\n', pos);
        const std::string_view rawLine = (nl == std::string_view::npos)
            ? cleanMd.substr(pos)
            : cleanMd.substr(pos, nl - pos);
        pos = (nl == std::string_view::npos) ? (cleanMd.size() + 1) : (nl + 1);

        const std::string line = Utils::TrimAscii(rawLine);
        if (line.empty()) continue;
        if (inHtmlComment) {
            if (line.find("-->") != std::string::npos) inHtmlComment = false;
            continue;
        }
        if (Utils::StartsWithAsciiIgnoreCase(line, "<!--")) {
            if (line.find("-->") == std::string::npos) inHtmlComment = true;
            continue;
        }
        if (Utils::StartsWithAsciiIgnoreCase(line, "```") ||
            Utils::StartsWithAsciiIgnoreCase(line, "~~~")) {
            inCodeFence = !inCodeFence;
            continue;
        }
        if (inCodeFence) continue;
        if (line.front() == '#' || line.front() == '<' || line.front() == '|') continue;
        if (Utils::StartsWithAsciiIgnoreCase(line, "![") ||
            Utils::StartsWithAsciiIgnoreCase(line, "[![")) {
            continue;
        }
        if (line == "---" || line == "***" || line == "===") continue;
        if (line.find_first_not_of("-=*_ ") == std::string::npos) continue;

        const std::string cleaned = cleanInlineMarkdown(line);
        if (cleaned.empty()) continue;
        // Skip horizontal language-switcher bars like "English | 简体中文 | 繁體中文 | 日本語".
        if (cleaned.find(" | ") != std::string::npos &&
            (cleaned.find("English") != std::string::npos ||
             cleaned.find("\xE7\xAE\x80\xE4\xBD\x93\xE4\xB8\xAD\xE6\x96\x87") != std::string::npos ||
             cleaned.find("\xE7\xB9\x81\xE9\xAB\x94\xE4\xB8\xAD\xE6\x96\x87") != std::string::npos ||
             cleaned.find("\xE6\x97\xA5\xE6\x9C\xAC\xE8\xAA\x9E") != std::string::npos)) {
            continue;
        }

        // Safe UTF-8 truncation <= 200 bytes
        if (cleaned.size() <= 200) return cleaned;
        size_t cut = 200;
        while (cut > 0 && (static_cast<unsigned char>(cleaned[cut]) & 0xC0u) == 0x80u) {
            --cut;
        }
        return Utils::TrimAscii(std::string_view(cleaned).substr(0, cut));
    }
    return {};
}

std::string ResolvePreferredUnreviewedSummary(
    std::string_view targetLang,
    std::string_view repoAbout,
    const std::map<std::string, std::string>& readmeLinesByLang,
    std::string_view fallbackSummary) {
    const std::string about = Utils::TrimAscii(repoAbout);
    const std::string normLang = NormalizeReadmeLangKey(targetLang);

    // 1. GitHub About matching target language
    if (!about.empty() && !normLang.empty() && DoesTextMatchLanguageHeuristic(about, normLang)) {
        return about;
    }

    // 2. README first body line matching target language (explicit lang file OR default README matching target lang)
    if (!normLang.empty()) {
        if (auto it = readmeLinesByLang.find(normLang); it != readmeLinesByLang.end()) {
            const std::string line = Utils::TrimAscii(it->second);
            if (!line.empty()) return line;
        }
        if (auto dit = readmeLinesByLang.find("default"); dit != readmeLinesByLang.end()) {
            const std::string defLine = Utils::TrimAscii(dit->second);
            if (!defLine.empty() && DoesTextMatchLanguageHeuristic(defLine, normLang)) {
                return defLine;
            }
        }
    }

    // 3. GitHub About (any language)
    if (!about.empty()) {
        return about;
    }

    // 4. Default README first body line
    if (auto dit = readmeLinesByLang.find("default"); dit != readmeLinesByLang.end()) {
        const std::string defLine = Utils::TrimAscii(dit->second);
        if (!defLine.empty()) return defLine;
    }

    return Utils::TrimAscii(fallbackSummary);
}

} // namespace GakuMarket::Catalog
