// SPDX-License-Identifier: MIT
#include "MarketCatalog.hpp"
#include "MarketCrypto.hpp"
#include "MarketSemVer.hpp"
#include "MarketUtils.hpp"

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

std::string ExtractRepoFullNameFromUrl(std::string_view url) {
    static constexpr std::string_view kGh = "https://github.com/";
    if (!Utils::StartsWithAsciiIgnoreCase(url, kGh)) return {};
    std::string_view rest = url.substr(kGh.size());
    const size_t s1 = rest.find('/');
    if (s1 == std::string_view::npos || s1 == 0) return {};
    const size_t s2 = rest.find_first_of("/?#", s1 + 1);
    std::string_view repo = (s2 == std::string_view::npos)
        ? rest.substr(s1 + 1)
        : rest.substr(s1 + 1, s2 - s1 - 1);
    if (repo.empty()) return {};
    return std::string(rest.substr(0, s1)) + "/" + std::string(repo);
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
    const std::string& defaultBranch) {
    if (iconPathOrUrl.empty()) return {};
    if (Utils::StartsWithAsciiIgnoreCase(iconPathOrUrl, "https://")) {
        return iconPathOrUrl;
    }
    if (repoFullName.empty()) return {};
    std::string pathErr;
    if (!Utils::ValidateSafeRelativePath(iconPathOrUrl, pathErr)) return {};
    std::string cleanPath = iconPathOrUrl;
    for (char& ch : cleanPath) {
        if (ch == '\\') ch = '/';
    }
    const std::string branch = defaultBranch.empty() ? "main" : defaultBranch;
    return "https://raw.githubusercontent.com/" + repoFullName + "/" + branch + "/" + cleanPath;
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

bool ValidateManifestObj(const json& obj, PluginManifest& m, std::string& outError);

ReleaseAssetInfo ParseReleaseObj(const json& r) {
    ReleaseAssetInfo info;
    info.releaseTag = r.value("releaseTag", r.value("tag_name", r.value("tag", "")));
    info.version = r.value("version", info.releaseTag);
    if (!info.version.empty() && (info.version.front() == 'v' || info.version.front() == 'V')) {
        info.version.erase(info.version.begin());
    }
    info.revision = ParseOptionalRevision(r, "revision");
    info.prerelease = r.value("prerelease", false);
    info.publishedAtUtc = r.value("publishedAtUtc", r.value("published_at", ""));
    info.downloadUrl = r.value("downloadUrl", r.value("browser_download_url", ""));
    info.assetName = r.value("assetName", r.value("name", ""));
    info.sha256 = Utils::ToLowerAscii(r.value("sha256", ""));
    info.checksumUrl = r.value("checksumUrl", "");
    info.signatureUrl = r.value("signatureUrl", "");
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
    const PluginManifest& manifest) {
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
        std::string zipUrl, zipName, zipDigest, checksumUrl, sigUrl;
        uint64_t zipSize = 0;

        for (const auto& asset : rel["assets"]) {
            if (!asset.is_object()) continue;
            const std::string aName = asset.value("name", "");
            const std::string aUrl = asset.value("browser_download_url", "");
            if (aName.empty() || aUrl.empty()) continue;

            if (!manifest.release.checksumAsset.empty() && aName == manifest.release.checksumAsset) {
                checksumUrl = aUrl;
            } else if (!manifest.release.signatureAsset.empty() && aName == manifest.release.signatureAsset) {
                sigUrl = aUrl;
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
            info.prerelease = isPre;
            info.publishedAtUtc = rel.value("published_at", "");
            info.downloadUrl = zipUrl;
            info.assetName = zipName;
            info.sha256 = zipDigest;
            info.checksumUrl = checksumUrl;
            info.signatureUrl = sigUrl;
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
        m.release.signatureAsset = r.value("signatureAsset", "SHA256SUMS.sig");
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
        const json obj = json::parse(jsonText);
        return ValidateManifestObj(obj, outManifest, outError);
    } catch (const std::exception& e) {
        outError = std::string("Invalid manifest JSON: ") + e.what();
        return false;
    }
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
    if (!m.release.signatureAsset.empty()) rel["signatureAsset"] = m.release.signatureAsset;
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
        const std::string rawUrl = "https://raw.githubusercontent.com/" + repo + "/" +
            release.releaseTag + "/gakuloader-plugin.json";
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
            if (ParseManifestJsonText(resp.body, parsed, parseErr) && parsed.id == entry.manifest.id) {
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
bool ParseFeedItemsInternal(
    const std::string& jsonText,
    TrustTier authoritativeTier,
    const std::string& feedId,
    const std::string& feedName,
    const std::string& sourceUrl,
    std::vector<std::pair<PluginManifest, ProvenanceSource>>& outItems,
    std::string& outGeneratedAtUtc,
    std::string& outError) {
    outItems.clear();
    outGeneratedAtUtc.clear();
    outError.clear();

    json doc;
    try {
        doc = json::parse(jsonText);
    } catch (const std::exception& e) {
        outError = std::string("Invalid feed JSON: ") + e.what();
        return false;
    }
    if (!doc.is_object()) {
        outError = "Feed root must be a JSON object";
        return false;
    }
    outGeneratedAtUtc = doc.value("generatedAt", doc.value("generatedAtUtc", doc.value("updatedAt", doc.value("updatedAtUtc", ""))));

    const json* arr = nullptr;
    if (doc.contains("packages") && doc["packages"].is_array()) arr = &doc["packages"];
    else if (doc.contains("repositories") && doc["repositories"].is_array()) arr = &doc["repositories"];
    else if (doc.contains("plugins") && doc["plugins"].is_array()) arr = &doc["plugins"];

    if (!arr) {
        outError = "Feed missing packages/repositories array";
        return false;
    }

    for (const auto& item : *arr) {
        if (!item.is_object()) continue;
        const json& manifestObj = item.contains("manifest") && item["manifest"].is_object()
            ? item["manifest"]
            : item;

        PluginManifest m;
        std::string mErr;
        if (!ValidateManifestObj(manifestObj, m, mErr)) continue;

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

        if (item.contains("releases") && item["releases"].is_array()) {
            for (const auto& rel : item["releases"]) {
                if (!rel.is_object()) continue;
                ReleaseAssetInfo info = ParseReleaseObj(rel);
                if (!info.version.empty() && !info.downloadUrl.empty()) {
                    src.releases.push_back(std::move(info));
                }
            }
        } else {
            if (item.contains("latestRelease") && item["latestRelease"].is_object()) {
                ReleaseAssetInfo info = ParseReleaseObj(item["latestRelease"]);
                if (!info.version.empty() && !info.downloadUrl.empty()) {
                    src.releases.push_back(std::move(info));
                }
            } else if (item.contains("latest") && item["latest"].is_object()) {
                ReleaseAssetInfo info = ParseReleaseObj(item["latest"]);
                if (!info.version.empty() && !info.downloadUrl.empty()) {
                    src.releases.push_back(std::move(info));
                }
            }
            if (item.contains("latestPrerelease") && item["latestPrerelease"].is_object()) {
                ReleaseAssetInfo info = ParseReleaseObj(item["latestPrerelease"]);
                if (!info.version.empty() && !info.downloadUrl.empty()) {
                    src.releases.push_back(std::move(info));
                }
            }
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
    std::string& outError) {
    outSources.clear();
    outManifests.clear();
    std::vector<std::pair<PluginManifest, ProvenanceSource>> items;
    if (!ParseFeedItemsInternal(jsonText, authoritativeTier, feedId, feedName, sourceUrl, items, outGeneratedAtUtc, outError)) {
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
        const json doc = json::parse(jsonText);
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
        const json doc = json::parse(jsonText);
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
    const std::unordered_map<std::string, CompatibilityInfo>& compatibilityMap) {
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
                owner.profileUrl = "https://github.com/" + owner.login;
            }
        }
        entry.owner = std::move(owner);

        // Distribution channel: explicit declaration takes priority over repo/tier inference.
        if (explicitChannel == "community") {
            entry.distributionChannel = DistributionChannel::Community;
        } else if (explicitChannel == "author") {
            entry.distributionChannel = DistributionChannel::Author;
        } else if (entry.primaryTier == TrustTier::Official ||
                   Utils::StartsWithAsciiIgnoreCase(entry.repoFullName, "Gaku-Mod-Tools/")) {
            entry.distributionChannel = DistributionChannel::Community;
        } else {
            entry.distributionChannel = DistributionChannel::Author;
        }

        // Review status: only Official/Curated may be Reviewed; CustomFeed/GithubDiscovered/LocalManual stay Unreviewed.
        if (entry.primaryTier == TrustTier::Official || entry.primaryTier == TrustTier::Curated) {
            entry.reviewStatus = (explicitReview == "unreviewed")
                ? ReviewStatus::Unreviewed
                : ReviewStatus::Reviewed;
        } else {
            entry.reviewStatus = ReviewStatus::Unreviewed;
        }
        entry.unreviewed = (entry.reviewStatus == ReviewStatus::Unreviewed);

        // V1 effectiveUpdatedAtUtc: max(pushedAt, latestRelease.publishedAt), fallback to manifest/catalog updatedAt
        for (const auto& rel : entry.releases) {
            entry.latestReleaseAtUtc = MaxIso8601Utc(entry.latestReleaseAtUtc, rel.publishedAtUtc);
        }
        const std::string githubActivity = MaxIso8601Utc(entry.latestReleaseAtUtc, entry.pushedAtUtc);
        entry.effectiveUpdatedAtUtc = !githubActivity.empty() ? githubActivity : entry.manifestUpdatedAtUtc;
        entry.updatedAtUtc = entry.effectiveUpdatedAtUtc;
        entry.iconUrl = ResolveIconRawUrl(entry.manifest.icon, entry.repoFullName, entry.defaultBranch);
        entry.iconDarkUrl = ResolveIconRawUrl(entry.manifest.iconDark, entry.repoFullName, entry.defaultBranch);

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
        repoMatches = (recRepo == candRepo);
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
    const std::string& pinnedVersion) {
    if (!pinnedVersion.empty()) {
        for (const auto& rel : entry.releases) {
            if (rel.version == pinnedVersion) return rel;
        }
        return std::nullopt;
    }
    for (const auto& rel : entry.releases) {
        if (channel == ReleaseChannel::Stable && rel.prerelease) continue;
        return rel;
    }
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
        !recRepoLower.empty() && !candRepoLower.empty() && (recRepoLower != candRepoLower);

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

    // Also detect manually installed local DLL with same pluginId when no receipt exists
    if (!existingReceipt.has_value() && !confirmReplace) {
        for (const auto& lp : localPlugins) {
            if (!lp.pluginId.empty() && lp.pluginId == targetPackageId && targetPackageId != "gakuloader.core") {
                plan.requiresReplacement = true;
                plan.conflictingPackageId = lp.pluginId;
                plan.conflictingRepo = "local-manual";
                plan.conflictingVersion = lp.version;
                plan.blockReason = "Conflicting local plugin already installed for " + targetPackageId +
                    " (" + lp.dllFilename + (lp.version.empty() ? "" : (" v" + lp.version)) +
                    "). Replace existing plugin to continue.";
                return plan;
            }
        }
    }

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
        if (!lp.pluginId.empty() && installedVersions.find(lp.pluginId) == installedVersions.end()) {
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
                           const std::string& reqRange, const std::string& verReq) -> bool {
        (void)verReq;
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
                const bool depCrossRepo = !depRecRepo.empty() && !depCandRepo.empty() && (depRecRepo != depCandRepo);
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
                    for (const auto& lp : localPlugins) {
                        if (!lp.pluginId.empty() && lp.pluginId == pkgId && pkgId != "gakuloader.core") {
                            plan.requiresReplacement = true;
                            plan.conflictingPackageId = lp.pluginId;
                            plan.conflictingRepo = "local-manual";
                            plan.conflictingVersion = lp.version;
                            plan.blockReason = "Conflicting local plugin already installed for dependency " + pkgId +
                                " (" + lp.dllFilename + (lp.version.empty() ? "" : (" v" + lp.version)) +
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
        PackagePreference pref;
        if (auto pit = config.packagePrefs.find(pkgId); pit != config.packagePrefs.end()) {
            pref = pit->second;
        }
        const ReleaseChannel chan = (isRoot && channelOverride.has_value())
            ? *channelOverride
            : pref.channel;
        const std::string pinnedVer = isRoot && !requestedVersion.empty()
            ? requestedVersion
            : pref.pinnedVersion;

        std::optional<ReleaseAssetInfo> selectedRel;
        if (nodeSource) {
            CatalogEntry tempEntry = *entry;
            tempEntry.releases = nodeSource->releases;
            selectedRel = SelectBestRelease(tempEntry, chan, pinnedVer);
            if (!selectedRel.has_value() && !entry->releases.empty()) {
                selectedRel = SelectBestRelease(*entry, chan, pinnedVer);
            }
        } else {
            selectedRel = SelectBestRelease(*entry, chan, pinnedVer);
        }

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
            if (!self(self, dep.id, false, dep.versionRange, "")) return false;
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
        step.isUpdate = installedVersions.find(pkgId) != installedVersions.end();
        step.requiresSignature = (effectiveManifest.kind == "loader") ||
            (step.tier == TrustTier::Official && effectiveManifest.kind == "system-plugin");
        step.requiresCoreUpdater = (effectiveManifest.kind == "loader");
        orderedSteps.push_back(std::move(step));
        installedVersions[pkgId] = selectedRel->version;
        resolvedManifests[pkgId] = effectiveManifest;
        resolvedEntries[pkgId] = entry;
        return true;
    };

    if (!resolveNode(resolveNode, targetPackageId, true, "", requestedVersion)) {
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
        const json doc = json::parse(jsonText);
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
        loader.localizedNames["zh-CN"] = "GakuLoader 核心加载器";
        loader.localizedNames["zh-TW"] = "GakuLoader 核心載入器";
        loader.localizedNames["en"] = "GakuLoader Core";
        loader.localizedNames["ja"] = "GakuLoader コアローダー";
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
        market.localizedNames["zh-CN"] = "GakuMarket 插件市场";
        market.localizedNames["zh-TW"] = "GakuMarket 外掛市集";
        market.localizedNames["en"] = "GakuMarket Plugin Marketplace";
        market.localizedNames["ja"] = "GakuMarket プラグインマーケット";
        market.summary = "Official GakuLoader plugin marketplace and atomic self-update manager.";
        market.localizedSummaries["zh-CN"] = "GakuLoader 官方插件市场与原子自更新管理插件。";
        market.localizedSummaries["zh-TW"] = "GakuLoader 官方外掛市集與原子自更新管理外掛。";
        market.localizedSummaries["en"] = "Official GakuLoader plugin marketplace and atomic self-update manager.";
        market.localizedSummaries["ja"] = "GakuLoader 公式プラグインマーケットおよびアトミック自動更新管理プラグイン。";
        market.localizedReadmes = {
            {"en", "README.md"},
            {"default", "README.md"},
        };
        market.authors = {"crested-ezios"};
        market.maintainers = {};
        market.license = "MIT";
        market.categories = {"system", "management"};
        market.tags = {"marketplace", "updater", "system-plugin"};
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
        if (!ParseFeedItemsInternal(resp.body, tier, feedId, feedName, url, feedItems, genAt, err)) {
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

    // Hybrid discovery: tagged.json snapshot first, fallback to live GitHub API if missing, stale (>48h), or forced
    if (config.includeGithubDiscovered) {
        const bool snapOk = ingestFeed(
            kTaggedSnapshotUrl, TrustTier::GithubDiscovered, "github-snapshot", "GitHub Topic Snapshot", "");
        result.snapshotStale = !snapOk || IsSnapshotStale(result.snapshotGeneratedAtUtc, config.snapshotMaxAgeHours);
        if (forceLiveGithubScan || result.snapshotStale) {
            result.usedLiveGithubScan = true;
            static constexpr const char* kTopics[] = {"gakumas", "gakumas-plugin", "gakuloader-plugin"};
            std::unordered_set<std::string> seenRepos;
            for (const char* topic : kTopics) {
                const std::string searchUrl =
                    std::string("https://api.github.com/search/repositories?q=topic:") +
                    topic + "&sort=updated&per_page=30";
                Network::HttpRequestOptions apiOpts;
                apiOpts.accept = "application/vnd.github+json";
                apiOpts.allowMirror = false;
                const auto sResp = transport.Request(searchUrl, config, apiOpts);
                if (!sResp.ok) {
                    result.warnings.push_back(std::string("GitHub topic scan failed (") + topic + "): " + sResp.error);
                    continue;
                }
                try {
                    const json sDoc = json::parse(sResp.body);
                    if (!sDoc.contains("items") || !sDoc["items"].is_array()) continue;
                    for (const auto& repo : sDoc["items"]) {
                        if (!repo.is_object()) continue;
                        const std::string fullName = repo.value("full_name", "");
                        const std::string defaultBranch = repo.value("default_branch", "main");
                        if (fullName.empty() || !seenRepos.insert(fullName).second) continue;

                        const std::string rawManifestUrl = "https://raw.githubusercontent.com/" +
                            fullName + "/" + defaultBranch + "/gakuloader-plugin.json";
                        const auto mResp = Network::FetchWithCache(transport, rawManifestUrl, config, cacheDir, forceHttpRefresh);
                        if (!mResp.ok) continue;

                        PluginManifest m;
                        std::string mErr;
                        if (!ParseManifestJsonText(mResp.body, m, mErr)) continue;

                        ProvenanceSource src;
                        src.tier = TrustTier::GithubDiscovered;
                        src.feedId = "github-live";
                        src.feedName = "GitHub Live Discovery";
                        src.sourceUrl = repo.value("html_url", "https://github.com/" + fullName);
                        src.repoFullName = fullName;
                        src.defaultBranch = defaultBranch;
                        src.pushedAtUtc = repo.value("pushed_at", "");
                        src.stars = repo.value("stargazers_count", uint32_t{0});
                        if (repo.contains("owner") && repo["owner"].is_object()) {
                            src.owner = ParseOwnerObj(repo["owner"]);
                        }

                        const std::string relUrl = "https://api.github.com/repos/" + fullName + "/releases?per_page=10";
                        Network::HttpRequestOptions relOpts;
                        relOpts.accept = "application/vnd.github+json";
                        relOpts.allowMirror = false;
                        const auto rResp = transport.Request(relUrl, config, relOpts);
                        if (rResp.ok) {
                            try {
                                const json relArr = json::parse(rResp.body);
                                src.releases = ParseGithubReleasesArray(relArr, m);
                                src.hasRelease = !src.releases.empty();
                            } catch (...) {}
                        }
                        items.emplace_back(std::move(m), std::move(src));
                    }
                } catch (...) {}
            }
        }
    }

    result.entries = MergeCatalogSources(items, withdrawnMap, compatibilityMap);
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
        {"signatureUrl", r.signatureUrl},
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
            {"iconUrl", e.iconUrl},
            {"iconDarkUrl", e.iconDarkUrl}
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
            std::string mErr;
            if (!ValidateManifestObj(item["manifest"], e.manifest, mErr)) continue;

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
                    e.allSources.push_back(std::move(src));
                }
            }
            if (item.contains("releases") && item["releases"].is_array()) {
                for (const auto& r : item["releases"]) {
                    if (r.is_object()) e.releases.push_back(ParseReleaseObj(r));
                }
            }
            e.hasRelease = item.value("hasRelease", !e.releases.empty());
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
            e.iconUrl = item.value("iconUrl", ResolveIconRawUrl(e.manifest.icon, e.repoFullName, e.defaultBranch));
            e.iconDarkUrl = item.value("iconDarkUrl", ResolveIconRawUrl(e.manifest.iconDark, e.repoFullName, e.defaultBranch));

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
            const std::string url = "https://raw.githubusercontent.com/" + repoFullName + "/" + branch + "/" + relPath;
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
    return true;
}

} // namespace GakuMarket::Catalog
