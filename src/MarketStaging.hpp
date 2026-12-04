// SPDX-License-Identifier: MIT
#pragma once

#include "MarketCatalog.hpp"
#include "MarketNetwork.hpp"
#include "MarketTypes.hpp"

#include <filesystem>
#include <string>
#include <vector>

namespace GakuMarket::Staging {

inline constexpr const char* kStagingSchema = "gakuloader-staging/1";

struct StagedOpSummary {
    std::string txId;
    std::string packageId;
    std::string kind;
    std::string action;
    std::string targetVersion;
    std::optional<uint32_t> targetRevision;
    bool requiresCoreUpdater{false};
    bool verifyOfficialSignature{false};
    size_t fileCount{0};
};

struct PreparedStagedOp {
    StagedOpSummary summary;
    std::string txId;
    std::filesystem::path payloadDir;
    std::vector<std::string> ownedFiles;
    std::string opJsonDump;
};

struct LastApplyResultSummary {
    bool present{false};
    std::string timestampUtc;
    std::string mode;
    uint32_t appliedCount{0};
    uint32_t failedCount{0};
    uint32_t deferredCount{0};
};

// Reads pending-updates.json summary
std::vector<StagedOpSummary> ReadPendingQueue(const std::filesystem::path& localRoot);
LastApplyResultSummary ReadLastApplyResult(const std::filesystem::path& localRoot);

// Removes a staged transaction from pending-updates.json (or all if txId is empty) and cleans its payloadDir.
bool CancelStagedOperation(
    const std::filesystem::path& localRoot,
    const std::string& txId,
    std::string& outError);

// Downloads, verifies, extracts, checks full-file ownership/unmanaged conflicts, and writes
// staged payloadDir (receipt.json + manifest.json) WITHOUT touching pending-updates.json yet.
bool PreparePackageInstallOrUpdate(
    Network::IHttpTransport& transport,
    const MarketConfig& config,
    const std::filesystem::path& localRoot,
    const std::filesystem::path& dataRoot,
    const HostBuildSnapshot& hostInfo,
    const CatalogEntry& entry,
    const ProvenanceSource& source,
    const ReleaseAssetInfo& release,
    const std::optional<InstallReceipt>& existingReceipt,
    const std::map<std::string, InstallReceipt>& allReceipts,
    const std::vector<LocalPluginInfo>& localPlugins,
    const std::map<std::string, std::string>& plannedOwnedFilesLower,
    bool confirmReplace,
    bool isAutoStaged,
    PreparedStagedOp& outPrepared,
    std::string& outError);

void CleanupPreparedStagedOps(const std::vector<PreparedStagedOp>& ops);

bool CommitPreparedStagedOps(
    const std::filesystem::path& localRoot,
    const std::vector<PreparedStagedOp>& ops,
    std::string& outError);

// Downloads, verifies (SHA-256 + Ed25519 for loader/official system plugins), extracts ZIP safely,
// writes staged receipt & manifest, and appends operation to Staging/pending-updates.json atomically.
bool StagePackageInstallOrUpdate(
    Network::IHttpTransport& transport,
    const MarketConfig& config,
    const std::filesystem::path& localRoot,
    const std::filesystem::path& dataRoot,
    const CatalogEntry& entry,
    const ProvenanceSource& source,
    const ReleaseAssetInfo& release,
    const std::optional<InstallReceipt>& existingReceipt,
    bool isAutoStaged,
    StagedOpSummary& outStaged,
    std::string& outError,
    const HostBuildSnapshot& hostInfo = {},
    const std::map<std::string, InstallReceipt>& allReceipts = {},
    const std::vector<LocalPluginInfo>& localPlugins = {},
    bool confirmReplace = false);

// Stages an uninstall transaction (removes ownedFiles + receipt + manifest, NEVER touches Configs/PluginData/UserData).
// Checks reverse required dependencies unless force == true.
bool StagePackageUninstall(
    const std::filesystem::path& localRoot,
    const std::string& packageId,
    const std::optional<InstallReceipt>& receipt,
    const std::string& fallbackEntryDll,
    StagedOpSummary& outStaged,
    std::string& outError,
    const std::filesystem::path& dataRoot = {},
    const std::map<std::string, InstallReceipt>& allReceipts = {},
    const std::vector<CatalogEntry>& catalog = {},
    const std::vector<LocalPluginInfo>& localPlugins = {},
    bool force = false);

// Magpie-style auto-stage for official & system plugins.
struct AutoStageResult {
    std::vector<StagedOpSummary> newlyStaged;
    std::vector<std::string> errors;
};

AutoStageResult RunAutoStageOfficial(
    Network::IHttpTransport& transport,
    const MarketConfig& config,
    const std::filesystem::path& localRoot,
    const std::filesystem::path& dataRoot,
    const std::vector<CatalogEntry>& catalog,
    const std::map<std::string, InstallReceipt>& receipts,
    const HostBuildSnapshot& hostInfo);

// Serializes a staging operation JSON object (exposed for unit tests).
std::string BuildPendingUpdatesJson(
    const std::vector<StagedOpSummary>& dummyFilter = {});

} // namespace GakuMarket::Staging
