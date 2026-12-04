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

bool LookupChecksumHash(
    const std::unordered_map<std::string, std::string>& checksums,
    const std::string& targetRoot,
    const std::string& relativeTargetPath,
    std::string& outSha256) {
    auto it = checksums.find(relativeTargetPath);
    if (it != checksums.end()) {
        outSha256 = it->second;
        return true;
    }
    if (targetRoot == "local-root") {
        it = checksums.find("GakuLoader/" + relativeTargetPath);
        if (it != checksums.end()) {
            outSha256 = it->second;
            return true;
        }
    }
    return false;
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

bool ContainsPathIgnoreCase(const std::vector<std::string>& paths, std::string_view target) {
    for (const auto& p : paths) {
        if (Utils::IEqualsAscii(p, target)) return true;
    }
    return false;
}

std::filesystem::path ResolveTargetDiskPath(
    const HostBuildSnapshot& hostInfo,
    const std::filesystem::path& localRoot,
    std::string_view targetRoot,
    std::string_view relativeTargetPath) {
    const std::filesystem::path effLocal = !hostInfo.localRoot.empty()
        ? std::filesystem::path(Utils::Utf8ToWide(hostInfo.localRoot))
        : localRoot;
    const std::filesystem::path effPlugins = !hostInfo.pluginsRoot.empty()
        ? std::filesystem::path(Utils::Utf8ToWide(hostInfo.pluginsRoot))
        : (effLocal / L"plugins");
    const std::filesystem::path effGame = !hostInfo.gameRoot.empty()
        ? std::filesystem::path(Utils::Utf8ToWide(hostInfo.gameRoot))
        : effLocal.parent_path();

    const std::filesystem::path relW(Utils::Utf8ToWide(relativeTargetPath));
    if (targetRoot == "plugins") return effPlugins / relW;
    if (targetRoot == "local-root") return effLocal / relW;
    if (targetRoot == "game-root") return effGame / relW;
    return effLocal / relW;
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
            s.targetRevision = ParseOptionalRevision(op, "targetRevision");
            s.requiresCoreUpdater = op.value("requiresCoreUpdater", false);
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
    std::string& outError) {
    outPrepared = {};
    outError.clear();

    const PluginManifest expectedManifest = Catalog::ResolveManifestForRelease(
        entry, release, &transport, &config, dataRoot);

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

    // 2. Download & parse SHA256SUMS.txt when available for release integrity verification
    bool hasChecksumMap = false;
    std::unordered_map<std::string, std::string> checksumMap;
    if (!release.checksumUrl.empty()) {
        const auto sumsResp = transport.Request(release.checksumUrl, config, {});
        if (!sumsResp.ok) {
            outError = "Failed downloading SHA256SUMS.txt: " + sumsResp.error;
            cleanupOnFail();
            return false;
        }
        if (!Crypto::ParseSha256Sums(sumsResp.body, checksumMap)) {
            outError = "SHA256SUMS.txt contains no valid entries";
            cleanupOnFail();
            return false;
        }
        hasChecksumMap = true;
    }

    // 3. Extract & validate ZIP archive safely
    std::vector<Zip::ExtractedFile> extractedFiles;
    std::string embeddedManifestJson;
    if (!Zip::ExtractAndVerifyPackageZip(
            zipPath,
            payloadDir,
            expectedManifest.kind,
            expectedManifest.install.entryDll,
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

    // 4. Verify extracted payload files against SHA256SUMS.txt if present
    if (hasChecksumMap) {
        for (const auto& ef : extractedFiles) {
            std::string expectedSha;
            if (LookupChecksumHash(checksumMap, ef.targetRoot, ef.relativeTargetPath, expectedSha) &&
                !Utils::IEqualsAscii(ef.sha256, expectedSha)) {
                outError = "Extracted file SHA-256 mismatch against SHA256SUMS.txt: " + ef.relativeTargetPath;
                cleanupOnFail();
                return false;
            }
        }
        if (!release.assetName.empty()) {
            auto zipIt = checksumMap.find(release.assetName);
            if (zipIt != checksumMap.end() && !Utils::IEqualsAscii(actualZipSha, zipIt->second)) {
                outError = "Archive SHA-256 mismatch against SHA256SUMS.txt: " + release.assetName;
                cleanupOnFail();
                return false;
            }
        }
    }

    // 4b. Package-internal manifest consistency & host compatibility check
    PluginManifest finalManifest = expectedManifest;
    if (!embeddedManifestJson.empty()) {
        PluginManifest parsedEmbedded;
        std::string parseErr;
        if (!Catalog::ParseManifestJsonText(embeddedManifestJson, parsedEmbedded, parseErr)) {
            outError = "Invalid embedded gakuloader-plugin.json: " + parseErr;
            cleanupOnFail();
            return false;
        }
        if (parsedEmbedded.id != entry.manifest.id) {
            outError = "Embedded manifest id mismatch (expected '" + entry.manifest.id +
                "', got '" + parsedEmbedded.id + "')";
            cleanupOnFail();
            return false;
        }
        if (parsedEmbedded.kind != expectedManifest.kind) {
            outError = "Embedded manifest kind mismatch (expected '" + expectedManifest.kind +
                "', got '" + parsedEmbedded.kind + "')";
            cleanupOnFail();
            return false;
        }
        if (!expectedManifest.install.entryDll.empty() &&
            !Utils::IEqualsAscii(parsedEmbedded.install.entryDll, expectedManifest.install.entryDll)) {
            outError = "Embedded manifest entryDll mismatch (expected '" + expectedManifest.install.entryDll +
                "', got '" + parsedEmbedded.install.entryDll + "')";
            cleanupOnFail();
            return false;
        }
        if (expectedManifest.install.entryDll.empty() && !parsedEmbedded.install.entryDll.empty()) {
            const std::string expectedOwned = "plugins/" + parsedEmbedded.install.entryDll;
            bool foundDll = false;
            for (const auto& ef : extractedFiles) {
                if (Utils::IEqualsAscii(ef.targetRoot + "/" + ef.relativeTargetPath, expectedOwned)) {
                    foundDll = true;
                    break;
                }
            }
            if (!foundDll) {
                outError = "ZIP archive does not contain embedded manifest entry DLL: " + parsedEmbedded.install.entryDll;
                cleanupOnFail();
                return false;
            }
        }
        finalManifest = std::move(parsedEmbedded);
    }

    // 4b-2. Single top-level DLL auto-inference for unreviewed / lenient packages with empty entryDll
    if ((finalManifest.kind == "plugin" || finalManifest.kind == "system-plugin") &&
        finalManifest.install.entryDll.empty()) {
        std::vector<std::string> topLevelDlls;
        for (const auto& ef : extractedFiles) {
            if (ef.targetRoot != "plugins") continue;
            if (ef.relativeTargetPath.find('/') != std::string::npos ||
                ef.relativeTargetPath.find('\\') != std::string::npos) {
                continue;
            }
            if (!Utils::IsValidDllFilenameOnly(ef.relativeTargetPath)) continue;
            if (Utils::IEqualsAscii(ef.relativeTargetPath, "version.dll") ||
                Utils::IEqualsAscii(ef.relativeTargetPath, "WebView2Loader.dll") ||
                Utils::IEqualsAscii(ef.relativeTargetPath, "GakuUpdater.exe") ||
                Utils::IEqualsAscii(ef.relativeTargetPath, "gakuloader.ini")) {
                continue;
            }
            topLevelDlls.push_back(ef.relativeTargetPath);
        }

        if (topLevelDlls.size() == 1) {
            finalManifest.install.entryDll = topLevelDlls.front();
        } else if (topLevelDlls.empty()) {
            outError =
                "\xE6\x97\xA0\xE6\xB3\x95\xE7\xA1\xAE\xE5\xAE\x9A\xE6\x8F\x92\xE4\xBB\xB6\xE5\x85\xA5\xE5\x8F\xA3 DLL\xEF\xBC\x88plugins/ \xE6\xA0\xB9\xE7\x9B\xAE\xE5\xBD\x95\xE6\x9C\xAA\xE6\x89\xBE\xE5\x88\xB0 .dll \xE6\x96\x87\xE4\xBB\xB6\xEF\xBC\x89\xEF\xBC\x8C\xE8\xAF\xB7\xE5\x89\x8D\xE5\xBE\x80 GitHub Release \xE6\x89\x8B\xE5\x8A\xA8\xE7\xA1\xAE\xE8\xAE\xA4\xE7\x9B\xAE\xE5\xBD\x95\xE7\xBB\x93\xE6\x9E\x84\xE5\xB9\xB6\xE5\xAE\x89\xE8\xA3\x85\xE3\x80\x82"
                " (No top-level DLL found in plugins/; please visit GitHub Release to verify the archive layout and install manually.)";
            cleanupOnFail();
            return false;
        } else {
            outError =
                "\xE6\x97\xA0\xE6\xB3\x95\xE7\xA1\xAE\xE5\xAE\x9A\xE5\x94\xAF\xE4\xB8\x80\xE6\x8F\x92\xE4\xBB\xB6\xE5\x85\xA5\xE5\x8F\xA3 DLL\xEF\xBC\x88plugins/ \xE6\xA0\xB9\xE7\x9B\xAE\xE5\xBD\x95\xE5\xAD\x98\xE5\x9C\xA8\xE5\xA4\x9A\xE4\xB8\xAA .dll \xE6\x96\x87\xE4\xBB\xB6\xEF\xBC\x89\xEF\xBC\x8C\xE8\xAF\xB7\xE5\x89\x8D\xE5\xBE\x80 GitHub Release \xE6\x89\x8B\xE5\x8A\xA8\xE7\xA1\xAE\xE8\xAE\xA4\xE7\x9B\xAE\xE5\xBD\x95\xE7\xBB\x93\xE6\x9E\x84\xE5\xB9\xB6\xE5\xAE\x89\xE8\xA3\x85\xE3\x80\x82"
                " (Multiple top-level DLLs found in plugins/; please visit GitHub Release to verify the archive layout and install manually.)";
            cleanupOnFail();
            return false;
        }
    }

    if (!finalManifest.minLoaderVersion.empty() && !hostInfo.loaderVersion.empty()) {
        if (!SemVer::Satisfies(hostInfo.loaderVersion, finalManifest.minLoaderVersion)) {
            outError = finalManifest.id + " requires GakuLoader " + finalManifest.minLoaderVersion +
                " (current: " + hostInfo.loaderVersion + ")";
            cleanupOnFail();
            return false;
        }
    }
    const uint32_t reqAbi = finalManifest.abiVersion ? finalManifest.abiVersion : 1u;
    if (hostInfo.pluginAbiVersion > 0 && reqAbi > hostInfo.pluginAbiVersion) {
        outError = finalManifest.id + " requires plugin ABI v" + std::to_string(reqAbi) +
            " (host ABI: v" + std::to_string(hostInfo.pluginAbiVersion) + ")";
        cleanupOnFail();
        return false;
    }
    if (finalManifest.version.empty()) {
        finalManifest.version = release.version;
    }
    if (!finalManifest.revision.has_value() && release.revision.has_value()) {
        finalManifest.revision = release.revision;
    }

    // 4c. Three full-file checks on extractedFiles (across plugins/libs/*, *.UI/*, etc.)
    std::vector<std::string> unmanagedConflicts;
    for (const auto& ef : extractedFiles) {
        const std::string owned = ef.targetRoot + "/" + ef.relativeTargetPath;
        const std::string ownedLower = Utils::ToLowerAscii(owned);

        // (1) Must not conflict with ownedFiles of OTHER installed receipts
        for (const auto& [otherId, otherRec] : allReceipts) {
            if (otherId == entry.manifest.id) continue;
            if (ContainsPathIgnoreCase(otherRec.ownedFiles, owned)) {
                outError = "File ownership conflict: " + owned + " is already owned by installed package " + otherId;
                cleanupOnFail();
                return false;
            }
        }

        // (2) Must not conflict with output files of OTHER steps in the same install plan
        if (auto pit = plannedOwnedFilesLower.find(ownedLower);
            pit != plannedOwnedFilesLower.end() && pit->second != entry.manifest.id) {
            outError = "In-plan file conflict: " + owned + " is claimed by both " +
                pit->second + " and " + entry.manifest.id;
            cleanupOnFail();
            return false;
        }

        // (3) If file already exists on disk and is NOT owned by this package's existing receipt,
        // block unless confirmReplace == true.
        const bool alreadyOwnedBySelf = existingReceipt.has_value() &&
            ContainsPathIgnoreCase(existingReceipt->ownedFiles, owned);
        if (!alreadyOwnedBySelf) {
            const std::filesystem::path diskPath = ResolveTargetDiskPath(
                hostInfo, localRoot, ef.targetRoot, ef.relativeTargetPath);
            std::error_code ec;
            if (std::filesystem::exists(diskPath, ec)) {
                unmanagedConflicts.push_back(owned);
            }
        }
    }
    if (!unmanagedConflicts.empty() && !confirmReplace) {
        std::string listStr;
        for (size_t i = 0; i < unmanagedConflicts.size(); ++i) {
            if (i > 0) listStr += ", ";
            listStr += unmanagedConflicts[i];
        }
        outError = "Unmanaged file(s) already exist on disk and require confirmReplace: " + listStr;
        cleanupOnFail();
        return false;
    }

    // 5. Build InstallReceipt and write receipt.json + authoritative manifest.json into payloadDir
    InstallReceipt receipt;
    receipt.schema = "gakuloader-receipt/1";
    receipt.packageId = entry.manifest.id;
    receipt.kind = finalManifest.kind;
    receipt.version = release.version;
    receipt.revision = release.revision.has_value() ? release.revision : finalManifest.revision;
    receipt.releaseTag = release.releaseTag;
    receipt.assetName = release.assetName;
    receipt.originTier = source.tier;
    receipt.originFeedId = source.feedId;
    receipt.originUrl = source.sourceUrl;
    receipt.repoFullName = !source.repoFullName.empty() ? source.repoFullName : entry.repoFullName;
    receipt.repositoryUrl = finalManifest.repositoryUrl.empty()
        ? entry.manifest.repositoryUrl
        : finalManifest.repositoryUrl;
    if (auto pit = config.packagePrefs.find(entry.manifest.id); pit != config.packagePrefs.end()) {
        receipt.channel = pit->second.channel;
        receipt.pinnedVersion = pit->second.pinnedVersion;
    } else {
        receipt.channel = release.prerelease ? ReleaseChannel::Prerelease : ReleaseChannel::Stable;
    }
    receipt.installedAtUtc = Utils::CurrentUtcIso8601();
    receipt.sha256 = actualZipSha;
    receipt.entryDll = finalManifest.install.entryDll;
    receipt.auxiliaryDlls = finalManifest.install.auxiliaryDlls;
    receipt.autoStaged = isAutoStaged;
    for (const auto& ef : extractedFiles) {
        receipt.ownedFiles.push_back(ef.targetRoot + "/" + ef.relativeTargetPath);
    }

    const std::string receiptText = Catalog::SerializeReceiptJsonText(receipt);
    if (!Utils::WriteTextAtomic(payloadDir / L"receipt.json", receiptText, outError)) {
        cleanupOnFail();
        return false;
    }

    // Write authoritative manifest into payloadDir/manifest.json for atomic commit by Loader
    // (NEVER directly overwrite PluginData/gaku.market/manifests/<id>.json during staging!)
    const std::string manifestText = Catalog::SerializeManifestJsonText(finalManifest);
    if (!Utils::WriteTextAtomic(payloadDir / L"manifest.json", manifestText, outError)) {
        cleanupOnFail();
        return false;
    }

    // 6. Compute obsolete files to remove and old entryDll for INI cleanup if entryDll changed
    std::vector<std::pair<std::string, std::string>> removeOps;
    if (existingReceipt.has_value()) {
        for (const auto& oldOwned : existingReceipt->ownedFiles) {
            if (!ContainsPathIgnoreCase(receipt.ownedFiles, oldOwned)) {
                std::string tRoot, tRel;
                if (SplitOwnedFilePath(oldOwned, tRoot, tRel)) {
                    removeOps.emplace_back(tRoot, tRel);
                }
            }
        }
    }

    std::string oldEntryDll;
    if (existingReceipt.has_value() && !existingReceipt->entryDll.empty() &&
        !Utils::IEqualsAscii(existingReceipt->entryDll, finalManifest.install.entryDll)) {
        oldEntryDll = existingReceipt->entryDll;
    } else if (!existingReceipt.has_value() && confirmReplace) {
        for (const auto& lp : localPlugins) {
            if (!lp.pluginId.empty() && lp.pluginId == entry.manifest.id &&
                !lp.dllFilename.empty() &&
                !Utils::IEqualsAscii(lp.dllFilename, finalManifest.install.entryDll)) {
                oldEntryDll = lp.dllFilename;
                const std::string oldOwned = "plugins/" + lp.dllFilename;
                if (!ContainsPathIgnoreCase(receipt.ownedFiles, oldOwned)) {
                    removeOps.emplace_back("plugins", lp.dllFilename);
                }
                break;
            }
        }
    }

    // 7. Build gakuloader-staging/1 operation
    const bool requiresCoreUpdater = (finalManifest.kind == "loader");
    json op;
    op["txId"] = txId;
    op["packageId"] = entry.manifest.id;
    op["kind"] = finalManifest.kind;
    op["action"] = existingReceipt.has_value() ? "update" : "install";
    op["targetVersion"] = release.version;
    op["targetRevision"] = OptionalRevisionToJson(receipt.revision);
    op["payloadDir"] = txId;
    op["requiresCoreUpdater"] = requiresCoreUpdater;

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
    op["manifestTargetRelPath"] = "PluginData/gaku.market/manifests/" + entry.manifest.id + ".json";
    op["manifestPayloadRelPath"] = "manifest.json";

    if (!oldEntryDll.empty() && Utils::IsValidDllFilenameOnly(oldEntryDll)) {
        op["iniPluginCleanup"] = json::array({oldEntryDll});
    }

    const bool isRunnablePlugin = (finalManifest.kind == "plugin" || finalManifest.kind == "system-plugin");
    if (isRunnablePlugin && !finalManifest.install.entryDll.empty() &&
        (!existingReceipt.has_value() || !oldEntryDll.empty())) {
        op["iniPluginEnable"] = {
            {"dllFilename", finalManifest.install.entryDll},
            {"enabled", true}
        };
    }

    outPrepared.txId = txId;
    outPrepared.payloadDir = payloadDir;
    outPrepared.ownedFiles = receipt.ownedFiles;
    outPrepared.opJsonDump = op.dump();
    outPrepared.summary.txId = txId;
    outPrepared.summary.packageId = entry.manifest.id;
    outPrepared.summary.kind = finalManifest.kind;
    outPrepared.summary.action = existingReceipt.has_value() ? "update" : "install";
    outPrepared.summary.targetVersion = release.version;
    outPrepared.summary.targetRevision = receipt.revision;
    outPrepared.summary.requiresCoreUpdater = requiresCoreUpdater;
    outPrepared.summary.fileCount = extractedFiles.size();
    return true;
}

void CleanupPreparedStagedOps(const std::vector<PreparedStagedOp>& ops) {
    std::error_code ec;
    for (const auto& op : ops) {
        if (!op.payloadDir.empty()) {
            std::filesystem::remove_all(op.payloadDir, ec);
        }
    }
}

bool CommitPreparedStagedOps(
    const std::filesystem::path& localRoot,
    const std::vector<PreparedStagedOp>& ops,
    std::string& outError) {
    outError.clear();
    if (ops.empty()) return true;

    const auto stagingDir = localRoot / L"Staging";
    const auto pendingPath = stagingDir / L"pending-updates.json";
    json doc = LoadOrInitPendingDoc(pendingPath);

    json newOps = json::array();
    for (const auto& existingOp : doc["operations"]) {
        if (!existingOp.is_object()) continue;
        const std::string existingPkg = existingOp.value("packageId", "");
        bool replaced = false;
        for (const auto& prep : ops) {
            if (prep.summary.packageId == existingPkg) {
                const std::string oldPayload = existingOp.value("payloadDir", "");
                if (!oldPayload.empty() && oldPayload != prep.txId) {
                    std::string pErr;
                    if (Utils::ValidateSafeRelativePath(oldPayload, pErr)) {
                        std::error_code ec;
                        std::filesystem::remove_all(stagingDir / L"payloads" / Utils::Utf8ToWide(oldPayload), ec);
                    }
                }
                replaced = true;
                break;
            }
        }
        if (!replaced) {
            newOps.push_back(existingOp);
        }
    }

    for (const auto& prep : ops) {
        try {
            newOps.push_back(json::parse(prep.opJsonDump));
        } catch (const std::exception& e) {
            outError = std::string("Invalid prepared op JSON: ") + e.what();
            return false;
        }
    }
    doc["operations"] = std::move(newOps);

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
    std::string& outError,
    const HostBuildSnapshot& hostInfo,
    const std::map<std::string, InstallReceipt>& allReceipts,
    const std::vector<LocalPluginInfo>& localPlugins,
    bool confirmReplace) {
    outStaged = {};
    outError.clear();

    PreparedStagedOp prep;
    if (!PreparePackageInstallOrUpdate(
            transport, config, localRoot, dataRoot, hostInfo,
            entry, source, release, existingReceipt, allReceipts, localPlugins,
            {}, confirmReplace, isAutoStaged, prep, outError)) {
        return false;
    }

    std::vector<PreparedStagedOp> batch;
    batch.push_back(std::move(prep));
    if (!CommitPreparedStagedOps(localRoot, batch, outError)) {
        CleanupPreparedStagedOps(batch);
        return false;
    }
    outStaged = batch.front().summary;
    return true;
}

bool StagePackageUninstall(
    const std::filesystem::path& localRoot,
    const std::string& packageId,
    const std::optional<InstallReceipt>& receipt,
    const std::string& fallbackEntryDll,
    StagedOpSummary& outStaged,
    std::string& outError,
    const std::filesystem::path& dataRoot,
    const std::map<std::string, InstallReceipt>& allReceipts,
    const std::vector<CatalogEntry>& catalog,
    const std::vector<LocalPluginInfo>& localPlugins,
    bool force) {
    outStaged = {};
    outError.clear();

    if (packageId == "gakuloader.core") {
        outError = "Cannot uninstall GakuLoader core";
        return false;
    }

    // Reverse dependency check (unless force == true)
    if (!force) {
        std::vector<std::string> installedOtherIds;
        for (const auto& [otherId, _] : allReceipts) {
            if (otherId != packageId && otherId != "gakuloader.core") {
                installedOtherIds.push_back(otherId);
            }
        }
        for (const auto& lp : localPlugins) {
            if (!lp.pluginId.empty() && lp.pluginId != packageId && lp.pluginId != "gakuloader.core" &&
                allReceipts.find(lp.pluginId) == allReceipts.end()) {
                if (std::find(installedOtherIds.begin(), installedOtherIds.end(), lp.pluginId) == installedOtherIds.end()) {
                    installedOtherIds.push_back(lp.pluginId);
                }
            }
        }

        std::vector<std::string> dependents;
        for (const auto& otherId : installedOtherIds) {
            std::optional<InstallReceipt> otherRec;
            if (auto rit = allReceipts.find(otherId); rit != allReceipts.end()) {
                otherRec = rit->second;
            }
            const auto otherMan = Catalog::LoadAuthoritativeInstalledManifest(
                dataRoot, otherId, otherRec, catalog);
            if (!otherMan.has_value()) continue;
            for (const auto& dep : otherMan->dependencies) {
                if (dep.id == packageId && dep.kind == "required") {
                    dependents.push_back(otherId);
                    break;
                }
            }
        }
        if (!dependents.empty()) {
            std::string depList;
            for (size_t i = 0; i < dependents.size(); ++i) {
                if (i > 0) depList += ", ";
                depList += dependents[i];
            }
            outError = "Cannot uninstall " + packageId + ": required by installed package(s): " + depList;
            return false;
        }
    }

    const auto authManifest = Catalog::LoadAuthoritativeInstalledManifest(
        dataRoot, packageId, receipt, catalog);
    std::string pkgKind = (receipt.has_value() && !receipt->kind.empty())
        ? receipt->kind
        : (authManifest.has_value() ? authManifest->kind : std::string("plugin"));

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
    if (remArr.empty() && authManifest.has_value()) {
        if (!authManifest->install.entryDll.empty() &&
            Utils::IsValidDllFilenameOnly(authManifest->install.entryDll)) {
            remArr.push_back({
                {"targetRoot", "plugins"},
                {"relativeTargetPath", authManifest->install.entryDll}
            });
        }
        for (const auto& aux : authManifest->install.auxiliaryDlls) {
            if (!aux.empty()) {
                remArr.push_back({
                    {"targetRoot", "plugins"},
                    {"relativeTargetPath", aux}
                });
            }
        }
    }
    if (remArr.empty()) {
        outError = "No owned files known to uninstall for " + packageId;
        return false;
    }

    json op;
    op["txId"] = txId;
    op["packageId"] = packageId;
    op["kind"] = pkgKind;
    op["action"] = "uninstall";
    op["targetVersion"] = receipt.has_value() ? receipt->version : "";
    op["targetRevision"] = OptionalRevisionToJson(
        receipt.has_value() ? receipt->revision : std::optional<uint32_t>{});
    op["payloadDir"] = "";
    op["requiresCoreUpdater"] = false;
    op["files"] = json::array();
    op["removeFiles"] = std::move(remArr);
    op["receiptTargetRelPath"] = "PluginData/gaku.market/receipts/" + packageId + ".json";
    op["receiptPayloadRelPath"] = "";
    op["manifestTargetRelPath"] = "PluginData/gaku.market/manifests/" + packageId + ".json";
    op["manifestPayloadRelPath"] = "";

    const std::string dllName = receipt.has_value() && !receipt->entryDll.empty()
        ? receipt->entryDll
        : fallbackEntryDll;
    if ((pkgKind == "plugin" || pkgKind == "system-plugin") && Utils::IsValidDllFilenameOnly(dllName)) {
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
    outStaged.kind = pkgKind;
    outStaged.action = "uninstall";
    outStaged.targetVersion = receipt.has_value() ? receipt->version : "";
    outStaged.targetRevision = receipt.has_value() ? receipt->revision : std::optional<uint32_t>{};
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
        if (entry.allSources.empty()) continue;

        const ProvenanceSource& candSrc = entry.allSources.front();
        const std::string candRepo = !candSrc.repoFullName.empty() ? candSrc.repoFullName : entry.repoFullName;

        std::string currentVer;
        std::optional<uint32_t> currentRev;
        std::optional<InstallReceipt> existingReceipt;
        bool confirmCoreSeedTakeover = false;

        if (entry.manifest.id == "gakuloader.core") {
            currentVer = hostInfo.loaderVersion;
            if (auto rit = receipts.find("gakuloader.core"); rit != receipts.end()) {
                existingReceipt = rit->second;
                if (rit->second.version == hostInfo.loaderVersion) {
                    currentRev = rit->second.revision;
                } else {
                    existingReceipt->version = hostInfo.loaderVersion;
                }
            } else {
                InstallReceipt synth;
                synth.packageId = "gakuloader.core";
                synth.kind = "loader";
                synth.version = hostInfo.loaderVersion;
                synth.originTier = TrustTier::Official;
                synth.originFeedId = "official";
                synth.originUrl = Catalog::kOfficialFeedUrl;
                synth.repoFullName = "Gaku-Mod-Tools/GakuLoader";
                existingReceipt = synth;
                confirmCoreSeedTakeover = true;
            }
        } else if (auto rit = receipts.find(entry.manifest.id); rit != receipts.end()) {
            existingReceipt = rit->second;
            currentVer = rit->second.version;
            currentRev = rit->second.revision;
            if (rit->second.originTier != TrustTier::Official) continue; // Origin Pinning!
        } else {
            continue; // Not installed; auto-stage only updates installed official/system packages
        }

        const OriginPinStatus pin = Catalog::CheckOriginPinning(
            existingReceipt, candSrc.tier, candSrc.feedId, candSrc.sourceUrl, candRepo);
        if (!pin.originMatches) continue; // Never cross-repo or unknown-origin auto-update!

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
        if (!curSem.valid || !candSem.valid) continue;
        if (Catalog::ComparePackageReleaseVersion(
                currentVer, currentRev, bestRel->version, bestRel->revision) >= 0) {
            continue;
        }

        bool alreadyStaged = false;
        for (const auto& p : pending) {
            if (p.packageId == entry.manifest.id &&
                p.targetVersion == bestRel->version &&
                p.targetRevision == bestRel->revision) {
                alreadyStaged = true;
                break;
            }
        }
        if (alreadyStaged) continue;

        StagedOpSummary staged;
        std::string stageErr;
        if (StagePackageInstallOrUpdate(
                transport, config, localRoot, dataRoot,
                entry, candSrc, *bestRel,
                existingReceipt, true, staged, stageErr,
                hostInfo, receipts, {}, confirmCoreSeedTakeover)) {
            res.newlyStaged.push_back(staged);
            AutoStageHistoryEntry hist;
            hist.txId = staged.txId;
            hist.packageId = entry.manifest.id;
            hist.fromVersion = currentVer;
            hist.toVersion = bestRel->version;
            hist.fromRevision = currentRev;
            hist.toRevision = bestRel->revision;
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
            hist.fromRevision = currentRev;
            hist.toRevision = bestRel->revision;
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
