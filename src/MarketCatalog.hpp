// SPDX-License-Identifier: MIT
#pragma once

#include "MarketNetwork.hpp"
#include "MarketTypes.hpp"

#include <filesystem>
#include <map>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace GakuMarket::Catalog {

inline constexpr const char* kOfficialFeedUrl =
    "https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/official.json";
inline constexpr const char* kCuratedFeedUrl =
    "https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/curated.json";
inline constexpr const char* kWithdrawnFeedUrl =
    "https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/withdrawn.json";
inline constexpr const char* kCompatibilityFeedUrl =
    "https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/compatibility.json";
inline constexpr const char* kTaggedSnapshotUrl =
    "https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/dist/tagged.json";
inline constexpr const char* kModDirectoryCatalogUrl =
    "https://raw.githubusercontent.com/Gaku-Mod-Tools/Mod-Directory/main/catalog.json";
inline constexpr const char* kModDirectoryReadmeUrl =
    "https://raw.githubusercontent.com/Gaku-Mod-Tools/Mod-Directory/main/README.md";

struct ModDirectoryEntry {
    std::string section;
    std::string name;
    std::string repoFullName;
    std::string repositoryUrl;
    std::string description;
    std::string relationHint;
    std::string updatedDate;
    bool isForkEntry{false};
    std::string upstreamRepoFullName;
    std::string upstreamRepositoryUrl;
    std::string upstreamRelationship;
    std::vector<std::string> dependencies;
    std::vector<std::string> tags;
    bool hasGakuLoaderHint{false};
};

// Manifest validation, serialization & persistence
bool ParseManifestJsonText(
    const std::string& jsonText,
    PluginManifest& outManifest,
    std::string& outError);
bool ParseLenientManifestJsonText(
    const std::string& jsonText,
    const std::string& repoFullName,
    PluginManifest& outManifest,
    std::string& outError);
std::string SerializeManifestJsonText(const PluginManifest& manifest);
bool SaveManifest(const std::filesystem::path& dataRoot, const PluginManifest& manifest, std::string& outError);

// Mod-Directory catalog.json & README.md parsing and GakuLoader ecosystem filtering
bool ParseModDirectoryCatalogJsonText(
    const std::string& jsonText,
    std::vector<ModDirectoryEntry>& outEntries,
    std::string& outError);
bool ParseModDirectoryReadmeText(
    const std::string& markdownText,
    std::vector<ModDirectoryEntry>& outEntries,
    std::string& outError);
bool IsModDirectoryGakuLoaderPluginCandidate(const ModDirectoryEntry& entry);

// Synthesizes a GithubDiscovered PluginManifest + ProvenanceSource when gakuloader-plugin.json is absent.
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
    const std::vector<std::pair<PluginManifest, ProvenanceSource>>& existingItems = {});

// Compares two releases of the SAME distribution identity (same packageId & repo).
// Returns <0 if cur < cand (update available), 0 if equal or revision incomparable, >0 if cur > cand.
int ComparePackageReleaseVersion(
    std::string_view curVer,
    std::optional<uint32_t> curRev,
    std::string_view candVer,
    std::optional<uint32_t> candRev);

struct InstalledPackageVersion {
    std::string version;
    std::optional<uint32_t> revision;
};

std::optional<InstalledPackageVersion> GetInstalledPackageVersion(
    const CatalogEntry& entry,
    const InstallReceipt* receipt,
    const std::vector<LocalPluginInfo>& localPlugins,
    const HostBuildSnapshot& hostInfo);

PackagePreference GetPackagePreference(
    const MarketConfig& config,
    const std::string& packageId,
    const InstallReceipt* receipt);

// Resolves effective manifest for a specific release:
// 1. Embedded release.releaseManifest
// 2. Fetch & cache raw.githubusercontent.com/<repo>/<releaseTag>/gakuloader-plugin.json
//    under feeds-cache/release-manifests/
// 3. Fallback to entry.manifest
PluginManifest ResolveManifestForRelease(
    const CatalogEntry& entry,
    const ReleaseAssetInfo& release,
    Network::IHttpTransport* transport = nullptr,
    const MarketConfig* config = nullptr,
    const std::filesystem::path& dataRoot = {});

// Loads authoritative manifest for an installed package:
// 1. PluginData/gaku.market/manifests/<packageId>.json
// 2. Fallback to matching CatalogEntry in catalog
std::optional<PluginManifest> LoadAuthoritativeInstalledManifest(
    const std::filesystem::path& dataRoot,
    const std::string& packageId,
    const std::optional<InstallReceipt>& receipt,
    const std::vector<CatalogEntry>& catalog);

// Parses feed JSON (official.json, curated.json, custom-feed, or dist/tagged.json).
// IMPORTANT: authoritativeTier is ALWAYS enforced; remote JSON cannot self-elevate trust tier.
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
    std::vector<std::string>* outWarnings = nullptr);

// Parses withdrawn.json
bool ParseWithdrawnJsonText(
    const std::string& jsonText,
    std::unordered_map<std::string, WithdrawnInfo>& outWithdrawn,
    std::string& outError);

// Parses compatibility.json
bool ParseCompatibilityJsonText(
    const std::string& jsonText,
    std::unordered_map<std::string, CompatibilityInfo>& outCompatibility,
    std::string& outError);

// Merges all provenance sources, deduplicating by (id, repoFullName) using highest-trust tier (lowest rank),
// preserving ALL provenance sources, and applying withdrawn & compatibility overrides.
std::vector<CatalogEntry> MergeCatalogSources(
    const std::vector<std::pair<PluginManifest, ProvenanceSource>>& items,
    const std::unordered_map<std::string, WithdrawnInfo>& withdrawnMap,
    const std::unordered_map<std::string, CompatibilityInfo>& compatibilityMap = {},
    std::vector<std::string>* outWarnings = nullptr);

// Origin Pinning check
OriginPinStatus CheckOriginPinning(
    const std::optional<InstallReceipt>& receipt,
    TrustTier candidateTier,
    const std::string& candidateFeedId,
    const std::string& candidateOriginUrl,
    const std::string& candidateRepoFullName = "");

// Selects best release for channel and optional pinnedVersion
std::optional<ReleaseAssetInfo> SelectBestRelease(
    const CatalogEntry& entry,
    ReleaseChannel channel,
    const std::string& pinnedVersion = "",
    const ProvenanceSource* source = nullptr);

// Resolves install plan: minLoaderVersion, Origin Pinning, conflicts, recursive required dependencies,
// and receipt ownedFiles[] collision detection.
InstallPlan ResolveInstallPlan(
    const std::string& targetPackageId,
    const std::vector<CatalogEntry>& catalog,
    const std::map<std::string, InstallReceipt>& receipts,
    const std::vector<LocalPluginInfo>& localPlugins,
    const HostBuildSnapshot& hostInfo,
    const MarketConfig& config,
    const std::string& requestedVersion = "",
    std::optional<ReleaseChannel> channelOverride = std::nullopt,
    bool confirmOriginSwitch = false,
    const std::string& overrideFeedId = "",
    const std::string& targetRepoFullName = "",
    bool confirmReplace = false,
    Network::IHttpTransport* transport = nullptr,
    const std::filesystem::path& dataRoot = {});

// Checks whether a snapshot ISO-8601 UTC timestamp is older than maxAgeHours (or missing/invalid).
bool IsSnapshotStale(const std::string& generatedAtUtc, uint32_t maxAgeHours, uint64_t nowEpochSec = 0);

// Config & Receipt & History persistence
bool LoadConfig(const std::filesystem::path& dataRoot, MarketConfig& outConfig);
bool SaveConfig(const std::filesystem::path& dataRoot, const MarketConfig& config, std::string& outError);

bool ParseReceiptJsonText(const std::string& jsonText, InstallReceipt& outReceipt, std::string& outError);
std::string SerializeReceiptJsonText(const InstallReceipt& receipt);

std::map<std::string, InstallReceipt> LoadAllReceipts(const std::filesystem::path& dataRoot);
void AdoptBundledPackages(const std::filesystem::path& localRoot, const std::filesystem::path& gameRoot,
    const std::filesystem::path& dataRoot, std::map<std::string, InstallReceipt>& receipts);
bool SaveReceipt(const std::filesystem::path& dataRoot, const InstallReceipt& receipt, std::string& outError);

std::vector<AutoStageHistoryEntry> LoadAutoStageHistory(const std::filesystem::path& dataRoot);
bool AppendAutoStageHistory(
    const std::filesystem::path& dataRoot,
    const AutoStageHistoryEntry& entry,
    std::string& outError);

// Built-in official seed baseline (gakuloader.core + gaku.market)
std::vector<std::pair<PluginManifest, ProvenanceSource>> BuildOfficialSeedItems();

// Wildcard matcher for release asset patterns (e.g. "GakuMotion-*-win-x64.zip")
bool WildcardMatchAscii(std::string_view pattern, std::string_view text);

// Refresh catalog using Network::IHttpTransport (supports mock transport in tests!)
struct RefreshResult {
    std::vector<CatalogEntry> entries;
    std::string snapshotGeneratedAtUtc;
    bool snapshotStale{false};
    bool usedLiveGithubScan{false};
    std::vector<std::string> warnings;
};

RefreshResult RefreshCatalogFromNetwork(
    Network::IHttpTransport& transport,
    MarketConfig& config,
    const std::filesystem::path& dataRoot,
    bool forceLiveGithubScan,
    bool forceHttpRefresh);

// Persistent local catalog cache (zero network I/O on startup)
struct CachedCatalogSnapshot {
    std::vector<CatalogEntry> entries;
    std::string snapshotGeneratedAtUtc;
    bool snapshotStale{false};
    bool usedLiveGithubScan{false};
};

bool SaveCatalogCache(
    const std::filesystem::path& dataRoot,
    const CachedCatalogSnapshot& snapshot,
    std::string& outError);
bool LoadCatalogCache(
    const std::filesystem::path& dataRoot,
    CachedCatalogSnapshot& outSnapshot);

// Fetch multi-language README (zh-CN, zh-TW, en, ja) and changelog for a catalog entry.
// Returns false if cancelled via cancelToken.
bool FetchEntryDocs(
    Network::IHttpTransport& transport,
    const MarketConfig& config,
    const std::filesystem::path& dataRoot,
    CatalogEntry& entry,
    const std::string& preferredLang,
    const std::shared_ptr<Network::CancelToken>& cancelToken = nullptr);

// Language-aware summary helpers (for unreviewed/auto-discovered packages)
bool DoesTextMatchLanguageHeuristic(std::string_view text, std::string_view targetLang);
std::string ExtractFirstReadmeBodyLine(std::string_view markdownText);
std::string ResolvePreferredUnreviewedSummary(
    std::string_view targetLang,
    std::string_view repoAbout,
    const std::map<std::string, std::string>& readmeLinesByLang,
    std::string_view fallbackSummary = {});

} // namespace GakuMarket::Catalog
