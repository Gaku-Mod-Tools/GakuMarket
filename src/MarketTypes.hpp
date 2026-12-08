// SPDX-License-Identifier: MIT
#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <string>
#include <vector>

namespace GakuMarket {

// 5-tier trust ranking (lower numeric rank = higher trust).
enum class TrustTier : int {
    Official = 0,
    Curated = 1,
    CustomFeed = 2,
    GithubDiscovered = 3,
    LocalManual = 4,
};

inline const char* TrustTierToString(TrustTier tier) {
    switch (tier) {
    case TrustTier::Official: return "official";
    case TrustTier::Curated: return "curated";
    case TrustTier::CustomFeed: return "custom-feed";
    case TrustTier::GithubDiscovered: return "github-discovered";
    case TrustTier::LocalManual: return "local-manual";
    }
    return "local-manual";
}

inline TrustTier TrustTierFromString(const std::string& s) {
    if (s == "official") return TrustTier::Official;
    if (s == "curated") return TrustTier::Curated;
    if (s == "custom-feed") return TrustTier::CustomFeed;
    if (s == "github-discovered") return TrustTier::GithubDiscovered;
    return TrustTier::LocalManual;
}

enum class ReleaseChannel {
    Stable = 0,
    Prerelease = 1,
};

inline const char* ChannelToString(ReleaseChannel ch) {
    return ch == ReleaseChannel::Prerelease ? "prerelease" : "stable";
}

inline ReleaseChannel ChannelFromString(const std::string& s) {
    return (s == "prerelease") ? ReleaseChannel::Prerelease : ReleaseChannel::Stable;
}

enum class DistributionChannel {
    Community = 0,
    Author = 1,
};

inline const char* DistributionChannelToString(DistributionChannel ch) {
    return ch == DistributionChannel::Community ? "community" : "author";
}

inline DistributionChannel DistributionChannelFromString(const std::string& s) {
    return (s == "community") ? DistributionChannel::Community : DistributionChannel::Author;
}

enum class ReviewStatus {
    Reviewed = 0,
    Unreviewed = 1,
};

inline const char* ReviewStatusToString(ReviewStatus st) {
    return st == ReviewStatus::Reviewed ? "reviewed" : "unreviewed";
}

inline ReviewStatus ReviewStatusFromString(const std::string& s) {
    return (s == "reviewed") ? ReviewStatus::Reviewed : ReviewStatus::Unreviewed;
}

enum class ResultCategory {
    Reviewed = 0,
    UnreviewedPlugin = 1,
    PotentialCompatible = 2,
    OtherMod = 3,
};

inline const char* ResultCategoryToString(ResultCategory cat) {
    switch (cat) {
    case ResultCategory::Reviewed: return "reviewed";
    case ResultCategory::UnreviewedPlugin: return "unreviewed-plugin";
    case ResultCategory::PotentialCompatible: return "potential-compatible";
    case ResultCategory::OtherMod: return "other-mod";
    }
    return "unreviewed-plugin";
}

inline ResultCategory ResultCategoryFromString(const std::string& s) {
    if (s == "reviewed") return ResultCategory::Reviewed;
    if (s == "potential-compatible") return ResultCategory::PotentialCompatible;
    if (s == "other-mod") return ResultCategory::OtherMod;
    return ResultCategory::UnreviewedPlugin;
}

enum class ProxyMode {
    System = 0,
    Direct = 1,
    Http = 2,
    Socks5 = 3,
};

inline const char* ProxyModeToString(ProxyMode mode) {
    switch (mode) {
    case ProxyMode::System: return "system";
    case ProxyMode::Direct: return "direct";
    case ProxyMode::Http: return "http";
    case ProxyMode::Socks5: return "socks5";
    }
    return "system";
}

inline ProxyMode ProxyModeFromString(const std::string& s) {
    if (s == "direct") return ProxyMode::Direct;
    if (s == "http") return ProxyMode::Http;
    if (s == "socks5") return ProxyMode::Socks5;
    return ProxyMode::System;
}

struct CustomFeedSubscription {
    std::string id;
    std::string name;
    std::string url;
    bool enabled{true};
    std::string expectedSha256; // optional feed integrity digest
    std::string lastFetchedUtc;
    std::string lastError;
};

struct PackagePreference {
    ReleaseChannel channel{ReleaseChannel::Stable};
    std::string pinnedVersion;
    bool autoStageOptOut{false};
};

struct MarketConfig {
    ProxyMode proxyMode{ProxyMode::System};
    std::string proxyHost;
    uint16_t proxyPort{7890};
    bool chinaMirrorEnabled{false};
    std::string mirrorPrefix{"https://gh-proxy.com/"};
    std::string githubPat; // NEVER sent to mirrors!
    bool autoStageOfficial{true};
    bool includeGithubDiscovered{true};
    bool showReviewedPlugins{true};
    bool showUnreviewedPlugins{true};
    bool showPotentialCompatible{true};
    bool showOtherMods{false};
    ReleaseChannel defaultChannel{ReleaseChannel::Stable};
    uint32_t snapshotMaxAgeHours{48};
    std::vector<CustomFeedSubscription> customFeeds;
    std::map<std::string, PackagePreference> packagePrefs;
};

struct ManifestDependency {
    std::string id;
    std::string versionRange{"*"};
    std::string kind{"required"}; // "required" | "optional"
};

struct ManifestConflict {
    std::string id;
    std::string versionRange{"*"};
    std::string reason;
};

struct ManifestReleaseConfig {
    std::string provider{"github-releases"};
    std::string assetPattern;
    std::string prereleaseAssetPattern;
    std::string checksumAsset{"SHA256SUMS.txt"};
};

struct ManifestInstallConfig {
    std::string layout{"plugins-root"}; // "plugins-root" | "game-root-allowlist"
    std::string entryDll;
    std::vector<std::string> auxiliaryDlls;
    std::vector<std::string> preservePaths;
    std::vector<std::string> allowlist;
};

struct UpstreamInfo {
    std::string repositoryUrl;
    std::string relationship; // "fork" | "port" | "rehost" | ...
    std::vector<std::string> authors;
    std::string baseVersion;

    bool Present() const noexcept {
        return !repositoryUrl.empty() || !relationship.empty();
    }
};

struct OwnerProfile {
    std::string login;
    std::string displayName;
    std::string avatarUrl;
    std::string profileUrl;
};

struct PluginManifest {
    std::string schema;
    std::string id;
    std::string kind{"plugin"}; // "plugin" | "system-plugin" | "loader" | "component"
    bool systemPlugin{false};
    std::string name;
    std::map<std::string, std::string> localizedNames;
    std::string summary;
    std::map<std::string, std::string> localizedSummaries;
    std::map<std::string, std::string> localizedReadmes;
    std::string version;
    std::optional<uint32_t> revision;
    std::vector<std::string> authors;
    std::vector<std::string> maintainers;
    std::string license;
    std::vector<std::string> categories;
    std::vector<std::string> tags;
    std::string icon;
    std::string iconDark;
    std::string repositoryUrl;
    std::string issuesUrl;
    std::string homepageUrl;
    std::string defaultBranch;
    std::string updatedAtUtc;
    std::string explicitDistributionChannel; // "" | "community" | "author"
    std::optional<UpstreamInfo> upstream;
    std::string minLoaderVersion;
    uint32_t abiVersion{1};
    std::vector<ManifestDependency> dependencies;
    std::vector<ManifestConflict> conflicts;
    ManifestReleaseConfig release;
    ManifestInstallConfig install;
};

struct ReleaseAssetInfo {
    std::string version;
    bool prerelease{false};
    std::string publishedAtUtc;
    std::string downloadUrl;
    std::string assetName;
    std::string sha256; // 64-hex if provided by feed/digest
    std::string checksumUrl;
    std::string releaseNotes;
    uint64_t sizeBytes{0};
    std::string releaseTag;
    std::optional<uint32_t> revision;
    std::optional<PluginManifest> releaseManifest;
};

struct ProvenanceSource {
    TrustTier tier{TrustTier::LocalManual};
    std::string feedId;
    std::string feedName;
    std::string sourceUrl;
    std::string repoFullName; // owner/repo
    std::string defaultBranch;
    std::string explicitDistributionChannel; // "" | "community" | "author"
    std::string explicitReviewStatus; // "" | "reviewed" | "unreviewed"
    std::string pushedAtUtc;
    std::string addedAtUtc;
    std::string updatedAtUtc;
    uint32_t stars{0};
    OwnerProfile owner;
    std::optional<UpstreamInfo> upstream;
    std::vector<ReleaseAssetInfo> releases;
    bool hasRelease{false};
    bool hasPluginManifest{false};
    bool hasPluginTopic{false};
    bool mentionsGakuLoader{false};
    std::string repoAbout;
    std::map<std::string, std::string> readmeLinesByLang;
    std::optional<bool> hasPublishedRelease;
};

struct WithdrawnInfo {
    bool withdrawn{false};
    std::string reason;
    std::string replacementId;
    std::string severity{"high"}; // "high" | "deprecated"
};

struct CompatibilityInfo {
    std::string source{"manifest"}; // "registry" | "manifest"
    std::string status;             // "" | "compatible" | "conflict"
    std::string minLoaderVersion;
    uint32_t abiVersion{0};
    std::vector<ManifestConflict> conflicts;
    std::string note;
    std::map<std::string, std::string> localizedNotes;
};

struct CatalogEntry {
    PluginManifest manifest;
    std::string entryKey;
    std::string repoFullName;
    std::string defaultBranch{"main"};
    TrustTier primaryTier{TrustTier::LocalManual};
    std::string primaryFeedId;
    std::string primarySourceUrl;
    DistributionChannel distributionChannel{DistributionChannel::Author};
    ReviewStatus reviewStatus{ReviewStatus::Unreviewed};
    std::vector<ProvenanceSource> allSources;
    std::vector<ReleaseAssetInfo> releases;
    bool hasRelease{false};
    bool unreviewed{false};
    ResultCategory resultCategory{ResultCategory::UnreviewedPlugin};
    bool unconfirmedCompatibility{false};
    std::string repoAbout;
    std::map<std::string, std::string> readmeLinesByLang;
    WithdrawnInfo withdrawn;
    CompatibilityInfo compatibility;
    std::map<std::string, std::string> readmeByLang; // "zh-CN", "zh-TW", "en", "ja", "default"
    std::vector<std::string> attemptedReadmeLangs;
    std::string changelog;
    bool changelogFetched{false};
    OwnerProfile owner;
    uint32_t stars{0};
    std::string addedAtUtc;
    std::string pushedAtUtc;
    std::string latestReleaseAtUtc;
    std::string manifestUpdatedAtUtc;
    std::string effectiveUpdatedAtUtc;
    std::string updatedAtUtc;
    std::string iconUrl;
    std::string iconDarkUrl;
    std::string cachedIconDataUrl;
    std::string cachedIconDarkUrl;
    std::optional<bool> hasPublishedRelease; // Independent of a compatible Market install asset.
};

struct InstallReceipt {
    std::string schema{"gakuloader-receipt/1"};
    std::string packageId;
    std::string kind{"plugin"};
    std::string version;
    std::optional<uint32_t> revision;
    std::string releaseTag;
    std::string assetName;
    TrustTier originTier{TrustTier::LocalManual};
    std::string originFeedId;
    std::string originUrl;
    std::string repoFullName;
    std::string repositoryUrl;
    ReleaseChannel channel{ReleaseChannel::Stable};
    std::string pinnedVersion;
    std::string installedAtUtc;
    std::string sha256;
    std::string entryDll;
    std::vector<std::string> auxiliaryDlls;
    std::vector<std::string> ownedFiles; // relative paths under targetRoot (prefixed e.g. "plugins/Foo.dll" or "game-root/version.dll")
    bool autoStaged{false};
};

struct LocalPluginInfo {
    std::string dllFilename;
    std::string pluginId;
    std::string name;
    std::string version;
    std::string subVersion;
    std::optional<uint32_t> revision;
    uint32_t loadState{0};
    bool configuredEnabled{true};
    bool isSystemPlugin{false};
    bool isAuxiliary{false};
    bool hasWebPanel{false};
    bool hasImGuiPanel{false};
    std::string statusReason;
    std::string runtimeRepositoryUrl;
    std::string runtimeReleaseUrl;
    std::vector<std::string> runtimeMaintainers;
    std::string peFileVersion;
    std::string versionSource; // "plugin-abi" | "pe-resource" | "unknown"
    std::optional<InstallReceipt> receipt;
};

struct AutoStageHistoryEntry {
    std::string txId;
    std::string packageId;
    std::string fromVersion;
    std::string toVersion;
    std::optional<uint32_t> fromRevision;
    std::optional<uint32_t> toRevision;
    std::string timestampUtc;
    std::string status; // "staged" | "applied" | "failed"
    std::string detail;
};

struct HostBuildSnapshot {
    std::string loaderVersion{"1.1.0"};
    uint32_t pluginAbiVersion{1};
    bool updaterPresent{false};
    uint32_t pendingUpdateCount{0};
    bool updaterArmedOnExit{false};
    std::string gameRoot;
    std::string localRoot;
    std::string pluginsRoot;
    std::string stagingRoot;
    std::string updaterPath;
};

struct OriginPinStatus {
    bool pinned{false};
    bool originMatches{true};
    TrustTier pinnedTier{TrustTier::LocalManual};
    std::string pinnedFeedId;
    std::string pinnedOriginUrl;
    TrustTier candidateTier{TrustTier::LocalManual};
    std::string candidateFeedId;
    std::string candidateOriginUrl;
    bool requiresUserConfirmation{false};
    std::string message;
};

struct PlannedInstallStep {
    std::string packageId;
    std::string name;
    std::string kind;
    std::string targetVersion;
    std::optional<uint32_t> targetRevision;
    std::string releaseTag;
    TrustTier tier{TrustTier::LocalManual};
    std::string feedId;
    std::string repoFullName;
    bool isDependency{false};
    bool isUpdate{false};
    bool isDowngrade{false};
    bool isReplacement{false};
    bool requiresCoreUpdater{false};
};

struct InstallPlan {
    bool allowed{false};
    std::string blockReason;
    bool requiresReplacement{false};
    std::string conflictingPackageId;
    std::string conflictingRepo;
    std::string conflictingVersion;
    OriginPinStatus originPin;
    std::vector<PlannedInstallStep> steps;
    std::vector<std::string> optionalRecommendations;
    std::vector<std::string> warnings;
    std::vector<std::string> conflicts;
    std::vector<std::string> fileOwnershipConflicts;
};

} // namespace GakuMarket
