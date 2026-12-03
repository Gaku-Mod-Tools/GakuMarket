// SPDX-License-Identifier: MIT
#include "MarketStaging.hpp"
#include "MarketCrypto.hpp"
#include "MarketSemVer.hpp"
#include "MarketUtils.hpp"
#include "MarketZip.hpp"

#include <nlohmann/json.hpp>

#include <atomic>
#include <unordered_map>

namespace GakuMarket::Staging {
namespace {

using json = nlohmann::json;

std::string MakeTxId(const std::string& packageId) {
    static std::atomic<uint64_t> seq{1};
    const uint64_t n = seq.fetch_add(1, std::memory_order_relaxed);
    SYSTEMTIME st{};
    GetSystemTime(&st);
    char buf[96]{};
    std::snprintf(buf, sizeof(buf), "tx-%s-%04u%02u%02u%02u%02u%02u-%llu",
        packageId.c_str(), st.wYear, st.wMonth, st.wDay,
        st.wHour, st.wMinute, st.wSecond, static_cast<unsigned long long>(n));
    std::string id(buf);
    if (id.size() > 90) id.resize(90);
    return id;
}

json LoadOrInitPendingDoc(const std::filesystem::path& pendingPath) {
    std::string text, err;
    if (Utils::ReadTextFile(pendingPath, text, err)) {
        try {
            json doc = json::parse(text);
            if (doc.is_object() && doc.value("schema", "") == kStagingSchema &&
                doc.contains("operations") && doc["operations"].is_array()) {
                return doc;
            }
        } catch (...) {}
    }
    json doc;
    doc["schema"] = kStagingSchema;
    doc["operations"] = json::array();
    return doc;
}

std::string LookupSignedHash(
    const Crypto::SignedSumsResult& signedSums,
    const std::string& targetRoot,
    const std::string& normalizedRel) {
    auto it = signedSums.fileSha256Lower.find(normalizedRel);
    if (it != signedSums.fileSha256Lower.end()) return it->second;
    if (targetRoot == "local-root") {
        it = signedSums.fileSha256Lower.find("GakuLoader/" + normalizedRel);
        if (it != signedSums.fileSha256Lower.end()) return it->second;
    }
    return {};
}

bool SplitOwnedFilePath(
    const std::string& ownedPath,
    std::string& outTargetRoot,
    std::string& outRelPath) {
    if (Utils::StartsWithAsciiIgnoreCase(ownedPath, "plugins/")) {
        outTargetRoot = "plugins";
        outRelPath = ownedPath.substr(std::string_view("plugins/").size());
        return !outRelPath.empty();
    }
    if (Utils::StartsWithAsciiIgnoreCase(ownedPath, "game-root/")) {
        outTargetRoot = "game-root";
        outRelPath = ownedPath.substr(std::string_view("game-root/").size());
        return !outRelPath.empty();
    }
    if (Utils::StartsWithAsciiIgnoreCase(ownedPath, "local-root/")) {
        outTargetRoot = "local-root";
        outRelPath = ownedPath.substr(std::string_view("local-root/").size());
        return !outRelPath.empty();
    }
    if (!ownedPath.empty() && ownedPath.find('/') == std::string::npos) {
        outTargetRoot = "plugins";
        outRelPath = ownedPath;
        return true;
    }
    return false;
}

} // namespace

std::vector<StagedOpSummary> ReadPendingQueue(const std::filesystem::path& localRoot) {
    std::vector<StagedOpSummary> out;
    const auto pendingPath = localRoot / L"Staging" / L"pending-updates.json";
    std::string text, err;
    if (!Utils::ReadTextFile(pendingPath, text, err)) return out;
    try {
        const json doc = json::parse(text);
        if (!doc.is_object() || doc.value("schema", "") != kStagingSchema ||
            !doc.contains("operations") || !doc["operations"].is_array()) {
            return out;
        }
        for (const auto& op : doc["operations"]) {
            if (!op.is_object()) continue;
            StagedOpSummary s;
            s.txId = op.value("txId", "");
            s.packageId = op.value("packageId", "");
            s.kind = op.value("kind", "plugin");
            s.action = op.value("action", "update");
            s.targetVersion = op.value("targetVersion", "");
            s.requiresCoreUpdater = op.value("requiresCoreUpdater", false);
            s.verifyOfficialSignature = op.value("verifyOfficialSignature", false);
            if (op.contains("files") && op["files"].is_array()) {
                s.fileCount = op["files"].size();
            }
            out.push_back(std::move(s));
        }
    } catch (...) {}
    return out;
}

LastApplyResultSummary ReadLastApplyResult(const std::filesystem::path& localRoot) {
    LastApplyResultSummary res;
    const auto path = localRoot / L"Staging" / L"last-apply-result.json";
    std::string text, err;
    if (!Utils::ReadTextFile(path, text, err)) return res;
    try {
        const json doc = json::parse(text);
        if (!doc.is_object()) return res;
        res.present = true;
        res.timestampUtc = doc.value("timestampUtc", "");
        res.mode = doc.value("mode", "");
        res.appliedCount = doc.value("appliedCount", 0u);
        res.failedCount = doc.value("failedCount", 0u);
        res.deferredCount = doc.value("deferredCount", 0u);
    } catch (...) {}
    return res;
}

bool CancelStagedOperation(
    const std::filesystem::path& localRoot,
    const std::string& txId,
    std::string& outError) {
    outError.clear();
    const auto stagingDir = localRoot / L"Staging";
    const auto pendingPath = stagingDir / L"pending-updates.json";
    std::error_code ec;
    if (!std::filesystem::exists(pendingPath, ec)) return true;

    json doc = LoadOrInitPendingDoc(pendingPath);
    json kept = json::array();
    for (const auto& op : doc["operations"]) {
        if (!op.is_object()) continue;
        const std::string opTx = op.value("txId", "");
        if (txId.empty() || opTx == txId) {
            const std::string pDir = op.value("payloadDir", "");
            if (!pDir.empty()) {
                std::string pErr;
                if (Utils::ValidateSafeRelativePath(pDir, pErr)) {
                    std::filesystem::remove_all(stagingDir / L"payloads" / Utils::Utf8ToWide(pDir), ec);
                }
            }
        } else {
            kept.push_back(op);
        }
    }
    if (kept.empty()) {
        std::filesystem::remove(pendingPath, ec);
        return true;
    }
    doc["operations"] = std::move(kept);
    return Utils::WriteTextAtomic(pendingPath, doc.dump(2) + "\n", outError);
}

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
    std::string& outError) {
    outStaged = {};
    outError.clear();

    const std::string txId = MakeTxId(entry.manifest.id);
    const auto stagingDir = localRoot / L"Staging";
    const auto downloadsDir = stagingDir / L"downloads";
    const auto payloadDir = stagingDir / L"payloads" / Utils::Utf8ToWide(txId);
    const auto zipPath = downloadsDir / Utils::Utf8ToWide(txId + ".zip");

    auto cleanupOnFail = [&]() {
        std::error_code ec;
        std::filesystem::remove(zipPath, ec);
        std::filesystem::remove_all(payloadDir, ec);
    };

    // 1. Download package ZIP
    std::string actualZipSha;
    uint64_t zipBytes = 0;
    if (!transport.DownloadToFile(release.downloadUrl, config, zipPath, actualZipSha, zipBytes, outError)) {
        cleanupOnFail();
        return false;
    }

    if (!release.sha256.empty() && !Utils::IEqualsAscii(actualZipSha, release.sha256)) {
        outError = "Downloaded archive SHA-256 mismatch (expected " + release.sha256 + ", got " + actualZipSha + ")";
        cleanupOnFail();
        return false;
    }

    // 2. Determine whether Ed25519 signature verification is mandatory
    const bool requireEd25519 =
        (entry.manifest.kind == "loader") ||
        (source.tier == TrustTier::Official && entry.manifest.kind == "system-plugin");

    std::string sumsText, sigBase64;
    Crypto::SignedSumsResult signedSums;
    if (requireEd25519) {
        if (release.checksumUrl.empty() || release.signatureUrl.empty()) {
            outError = "Missing SHA256SUMS.txt or SHA256SUMS.sig URL for signed official package " + entry.manifest.id;
            cleanupOnFail();
            return false;
        }
        const auto sumsResp = transport.Request(release.checksumUrl, config, {});
        if (!sumsResp.ok) {
            outError = "Failed downloading SHA256SUMS.txt: " + sumsResp.error;
            cleanupOnFail();
            return false;
        }
        const auto sigResp = transport.Request(release.signatureUrl, config, {});
        if (!sigResp.ok) {
            outError = "Failed downloading SHA256SUMS.sig: " + sigResp.error;
            cleanupOnFail();
            return false;
        }
        sumsText = sumsResp.body;
        sigBase64 = Utils::TrimAscii(sigResp.body);

        if (!Crypto::VerifySignedSums(
                Crypto::kOfficialReleasePublicKeyBase64,
                Crypto::kLoaderReleaseDomainPrefix,
                release.version,
                sumsText,
                sigBase64,
                signedSums,
                outError)) {
            cleanupOnFail();
            return false;
        }
    }

    // 3. Extract & validate ZIP archive safely
    std::vector<Zip::ExtractedFile> extractedFiles;
    std::string embeddedManifestJson;
    if (!Zip::ExtractAndVerifyPackageZip(
            zipPath,
            payloadDir,
            entry.manifest.kind,
            entry.manifest.install.entryDll,
            extractedFiles,
            outError,
            Zip::ExtractLimits{},
            &embeddedManifestJson)) {
        cleanupOnFail();
        return false;
    }

    // Remove temporary downloaded ZIP once extracted & hashed
    {
        std::error_code ec;
        std::filesystem::remove(zipPath, ec);
    }

    // 4. Verify extracted payload files against Ed25519 signed SHA256SUMS if required
    if (requireEd25519) {
        for (const auto& ef : extractedFiles) {
            const std::string signedSha = LookupSignedHash(signedSums, ef.targetRoot, ef.relativeTargetPath);
            if (signedSha.empty()) {
                outError = "Extracted file missing from signed SHA256SUMS.txt: " + ef.relativeTargetPath;
                cleanupOnFail();
                return false;
            }
            if (!Utils::IEqualsAscii(ef.sha256, signedSha)) {
                outError = "Extracted file SHA-256 mismatch against signed SHA256SUMS.txt: " + ef.relativeTargetPath;
                cleanupOnFail();
                return false;
            }
        }
    }

    // 5. Build InstallReceipt and write into Staging/payloads/<txId>/receipt.json
    InstallReceipt receipt;
    receipt.schema = "gakuloader-receipt/1";
    receipt.packageId = entry.manifest.id;
    receipt.kind = entry.manifest.kind;
    receipt.version = release.version;
    receipt.originTier = source.tier;
    receipt.originFeedId = source.feedId;
    receipt.originUrl = source.sourceUrl;
    receipt.repoFullName = !source.repoFullName.empty() ? source.repoFullName : entry.repoFullName;
    receipt.repositoryUrl = entry.manifest.repositoryUrl;
    if (auto pit = config.packagePrefs.find(entry.manifest.id); pit != config.packagePrefs.end()) {
        receipt.channel = pit->second.channel;
        receipt.pinnedVersion = pit->second.pinnedVersion;
    } else {
        receipt.channel = release.prerelease ? ReleaseChannel::Prerelease : ReleaseChannel::Stable;
    }
    receipt.installedAtUtc = Utils::CurrentUtcIso8601();
    receipt.sha256 = actualZipSha;
    receipt.entryDll = entry.manifest.install.entryDll;
    receipt.auxiliaryDlls = entry.manifest.install.auxiliaryDlls;
    receipt.autoStaged = isAutoStaged;
    for (const auto& ef : extractedFiles) {
        receipt.ownedFiles.push_back(ef.targetRoot + "/" + ef.relativeTargetPath);
    }

    const std::string receiptText = Catalog::SerializeReceiptJsonText(receipt);
    if (!Utils::WriteTextAtomic(payloadDir / L"receipt.json", receiptText, outError)) {
        cleanupOnFail();
        return false;
    }

    // 5b. Persist validated gakuloader-plugin.json manifest to PluginData/gaku.market/manifests/<plugin-id>.json
    if (!dataRoot.empty()) {
        PluginManifest manifestToSave = entry.manifest;
        if (!embeddedManifestJson.empty()) {
            PluginManifest parsedEmbedded;
            std::string parseErr;
            if (Catalog::ParseManifestJsonText(embeddedManifestJson, parsedEmbedded, parseErr) &&
                parsedEmbedded.id == entry.manifest.id) {
                manifestToSave = std::move(parsedEmbedded);
            }
        }
        std::string manifestErr;
        Catalog::SaveManifest(dataRoot, manifestToSave, manifestErr);
    }

    // 6. Compute obsolete files to remove if updating from an existing receipt
    std::vector<std::pair<std::string, std::string>> removeOps;
    if (existingReceipt.has_value()) {
        for (const auto& oldOwned : existingReceipt->ownedFiles) {
            bool stillOwned = false;
            for (const auto& newOwned : receipt.ownedFiles) {
                if (Utils::IEqualsAscii(oldOwned, newOwned)) {
                    stillOwned = true;
                    break;
                }
            }
            if (!stillOwned) {
                std::string tRoot, tRel;
                if (SplitOwnedFilePath(oldOwned, tRoot, tRel)) {
                    removeOps.emplace_back(tRoot, tRel);
                }
            }
        }
    }

    // 7. Build gakuloader-staging/1 operation
    const bool requiresCoreUpdater = (entry.manifest.kind == "loader");
    json op;
    op["txId"] = txId;
    op["packageId"] = entry.manifest.id;
    op["kind"] = entry.manifest.kind;
    op["action"] = existingReceipt.has_value() ? "update" : "install";
    op["targetVersion"] = release.version;
    op["payloadDir"] = txId;
    op["requiresCoreUpdater"] = requiresCoreUpdater;
    op["verifyOfficialSignature"] = requireEd25519;

    json filesArr = json::array();
    for (const auto& ef : extractedFiles) {
        filesArr.push_back({
            {"targetRoot", ef.targetRoot},
            {"relativeTargetPath", ef.relativeTargetPath},
            {"payloadRelativePath", ef.payloadRelPath},
            {"sha256", ef.sha256}
        });
    }
    op["files"] = std::move(filesArr);

    if (!removeOps.empty()) {
        json remArr = json::array();
        for (const auto& [rRoot, rRel] : removeOps) {
            remArr.push_back({
                {"targetRoot", rRoot},
                {"relativeTargetPath", rRel}
            });
        }
        op["removeFiles"] = std::move(remArr);
    }

    op["receiptTargetRelPath"] = "PluginData/gaku.market/receipts/" + entry.manifest.id + ".json";
    op["receiptPayloadRelPath"] = "receipt.json";

    if (!existingReceipt.has_value() && entry.manifest.kind != "loader" &&
        !entry.manifest.install.entryDll.empty()) {
        op["iniPluginEnable"] = {
            {"dllFilename", entry.manifest.install.entryDll},
            {"enabled", true}
        };
    }

    if (requireEd25519) {
        op["signature"] = {
            {"domainPrefix", Crypto::kLoaderReleaseDomainPrefix},
            {"version", release.version},
            {"sumsText", sumsText},
            {"sigBase64", sigBase64}
        };
    }

    // Replace any existing queued operation for the same packageId
    const auto pendingPath = stagingDir / L"pending-updates.json";
    json doc = LoadOrInitPendingDoc(pendingPath);
    json newOps = json::array();
    for (const auto& existingOp : doc["operations"]) {
        if (existingOp.is_object() && existingOp.value("packageId", "") == entry.manifest.id) {
            const std::string oldPayload = existingOp.value("payloadDir", "");
            if (!oldPayload.empty() && oldPayload != txId) {
                std::string pErr;
                if (Utils::ValidateSafeRelativePath(oldPayload, pErr)) {
                    std::error_code ec;
                    std::filesystem::remove_all(stagingDir / L"payloads" / Utils::Utf8ToWide(oldPayload), ec);
                }
            }
            continue;
        }
        newOps.push_back(existingOp);
    }
    newOps.push_back(std::move(op));
    doc["operations"] = std::move(newOps);

    if (!Utils::WriteTextAtomic(pendingPath, doc.dump(2) + "\n", outError)) {
        cleanupOnFail();
        return false;
    }

    outStaged.txId = txId;
    outStaged.packageId = entry.manifest.id;
    outStaged.kind = entry.manifest.kind;
    outStaged.action = existingReceipt.has_value() ? "update" : "install";
    outStaged.targetVersion = release.version;
    outStaged.requiresCoreUpdater = requiresCoreUpdater;
    outStaged.verifyOfficialSignature = requireEd25519;
    outStaged.fileCount = extractedFiles.size();
    return true;
}

bool StagePackageUninstall(
    const std::filesystem::path& localRoot,
    const std::string& packageId,
    const std::optional<InstallReceipt>& receipt,
    const std::string& fallbackEntryDll,
    StagedOpSummary& outStaged,
    std::string& outError) {
    outStaged = {};
    outError.clear();

    if (packageId == "gakuloader.core") {
        outError = "Cannot uninstall GakuLoader core";
        return false;
    }

    const std::string txId = MakeTxId(packageId);
    const auto stagingDir = localRoot / L"Staging";
    const auto pendingPath = stagingDir / L"pending-updates.json";

    json remArr = json::array();
    if (receipt.has_value()) {
        for (const auto& owned : receipt->ownedFiles) {
            std::string tRoot, tRel;
            if (SplitOwnedFilePath(owned, tRoot, tRel)) {
                remArr.push_back({
                    {"targetRoot", tRoot},
                    {"relativeTargetPath", tRel}
                });
            }
        }
    }
    if (remArr.empty() && Utils::IsValidDllFilenameOnly(fallbackEntryDll)) {
        remArr.push_back({
            {"targetRoot", "plugins"},
            {"relativeTargetPath", fallbackEntryDll}
        });
    }
    if (remArr.empty()) {
        outError = "No owned files known to uninstall for " + packageId;
        return false;
    }

    json op;
    op["txId"] = txId;
    op["packageId"] = packageId;
    op["kind"] = receipt.has_value() ? receipt->kind : "plugin";
    op["action"] = "uninstall";
    op["targetVersion"] = receipt.has_value() ? receipt->version : "";
    op["payloadDir"] = "";
    op["requiresCoreUpdater"] = false;
    op["verifyOfficialSignature"] = false;
    op["files"] = json::array();
    op["removeFiles"] = std::move(remArr);
    op["receiptTargetRelPath"] = "PluginData/gaku.market/receipts/" + packageId + ".json";
    op["receiptPayloadRelPath"] = "";

    const std::string dllName = receipt.has_value() && !receipt->entryDll.empty()
        ? receipt->entryDll
        : fallbackEntryDll;
    if (Utils::IsValidDllFilenameOnly(dllName)) {
        op["iniPluginEnable"] = {
            {"dllFilename", dllName},
            {"enabled", false}
        };
    }

    json doc = LoadOrInitPendingDoc(pendingPath);
    json newOps = json::array();
    for (const auto& existingOp : doc["operations"]) {
        if (existingOp.is_object() && existingOp.value("packageId", "") == packageId) continue;
        newOps.push_back(existingOp);
    }
    newOps.push_back(std::move(op));
    doc["operations"] = std::move(newOps);

    if (!Utils::WriteTextAtomic(pendingPath, doc.dump(2) + "\n", outError)) {
        return false;
    }

    outStaged.txId = txId;
    outStaged.packageId = packageId;
    outStaged.kind = receipt.has_value() ? receipt->kind : "plugin";
    outStaged.action = "uninstall";
    outStaged.targetVersion = receipt.has_value() ? receipt->version : "";
    return true;
}

AutoStageResult RunAutoStageOfficial(
    Network::IHttpTransport& transport,
    const MarketConfig& config,
    const std::filesystem::path& localRoot,
    const std::filesystem::path& dataRoot,
    const std::vector<CatalogEntry>& catalog,
    const std::map<std::string, InstallReceipt>& receipts,
    const HostBuildSnapshot& hostInfo) {
    AutoStageResult res;
    if (!config.autoStageOfficial) return res;

    const auto pending = ReadPendingQueue(localRoot);

    for (const auto& entry : catalog) {
        if (entry.withdrawn.withdrawn) continue;
        const bool isOfficialOrSystem =
            (entry.primaryTier == TrustTier::Official) ||
            (entry.manifest.kind == "system-plugin") ||
            (entry.manifest.kind == "loader");
        if (!isOfficialOrSystem) continue;

        auto prefIt = config.packagePrefs.find(entry.manifest.id);
        if (prefIt != config.packagePrefs.end() && prefIt->second.autoStageOptOut) continue;

        std::string currentVer;
        std::optional<InstallReceipt> existingReceipt;
        if (entry.manifest.id == "gakuloader.core") {
            currentVer = hostInfo.loaderVersion;
            InstallReceipt synth;
            synth.packageId = "gakuloader.core";
            synth.kind = "loader";
            synth.version = hostInfo.loaderVersion;
            synth.originTier = TrustTier::Official;
            synth.originFeedId = "official";
            existingReceipt = synth;
        } else if (auto rit = receipts.find(entry.manifest.id); rit != receipts.end()) {
            existingReceipt = rit->second;
            currentVer = rit->second.version;
            if (rit->second.originTier != TrustTier::Official) continue; // Origin Pinning!
            if (!rit->second.repoFullName.empty() && !entry.repoFullName.empty() &&
                !Utils::IEqualsAscii(rit->second.repoFullName, entry.repoFullName)) {
                continue; // Never cross-repo auto-update!
            }
        } else {
            continue; // Not installed; auto-stage only updates installed official/system packages
        }

        const ReleaseChannel chan = (prefIt != config.packagePrefs.end())
            ? prefIt->second.channel
            : config.defaultChannel;
        const std::string pinned = (prefIt != config.packagePrefs.end())
            ? prefIt->second.pinnedVersion
            : "";

        const auto bestRel = Catalog::SelectBestRelease(entry, chan, pinned);
        if (!bestRel.has_value()) continue;

        const auto curSem = SemVer::Parse(currentVer);
        const auto candSem = SemVer::Parse(bestRel->version);
        if (!curSem.valid || !candSem.valid || SemVer::Compare(candSem, curSem) <= 0) {
            continue;
        }

        bool alreadyStaged = false;
        for (const auto& p : pending) {
            if (p.packageId == entry.manifest.id && p.targetVersion == bestRel->version) {
                alreadyStaged = true;
                break;
            }
        }
        if (alreadyStaged) continue;

        if (entry.allSources.empty()) continue;
        StagedOpSummary staged;
        std::string stageErr;
        if (StagePackageInstallOrUpdate(
                transport, config, localRoot, dataRoot,
                entry, entry.allSources.front(), *bestRel,
                existingReceipt, true, staged, stageErr)) {
            res.newlyStaged.push_back(staged);
            AutoStageHistoryEntry hist;
            hist.txId = staged.txId;
            hist.packageId = entry.manifest.id;
            hist.fromVersion = currentVer;
            hist.toVersion = bestRel->version;
            hist.timestampUtc = Utils::CurrentUtcIso8601();
            hist.status = "staged";
            hist.detail = "Magpie auto-stage";
            std::string hErr;
            Catalog::AppendAutoStageHistory(dataRoot, hist, hErr);
        } else {
            res.errors.push_back(entry.manifest.id + ": " + stageErr);
            AutoStageHistoryEntry hist;
            hist.packageId = entry.manifest.id;
            hist.fromVersion = currentVer;
            hist.toVersion = bestRel->version;
            hist.timestampUtc = Utils::CurrentUtcIso8601();
            hist.status = "failed";
            hist.detail = stageErr;
            std::string hErr;
            Catalog::AppendAutoStageHistory(dataRoot, hist, hErr);
        }
    }

    return res;
}

} // namespace GakuMarket::Staging
