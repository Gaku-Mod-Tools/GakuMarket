// SPDX-License-Identifier: MIT
#include "MarketWebPanel.hpp"
#include "MarketSemVer.hpp"
#include "MarketUtils.hpp"

#include <nlohmann/json.hpp>

#include <algorithm>
#include <cstring>

namespace GakuMarket::WebPanel {
namespace {

using json = nlohmann::json;

std::string MakeOk(uint64_t id, const std::string& resultJson) {
    return "{\"v\":1,\"type\":\"response\",\"id\":" + std::to_string(id) +
           ",\"ok\":true,\"result\":" + resultJson + "}";
}

std::string MakeError(uint64_t id, const std::string& code, const std::string& message,
    const std::string& details = "") {
    json err;
    err["code"] = code;
    err["message"] = message;
    if (!details.empty()) err["details"] = details;
    json env;
    env["v"] = 1;
    env["type"] = "response";
    env["id"] = id;
    env["ok"] = false;
    env["error"] = std::move(err);
    return env.dump();
}

json OptionalRevisionToJson(const std::optional<uint32_t>& rev) {
    return rev.has_value() ? json(*rev) : json(nullptr);
}

json SerializeRelease(const ReleaseAssetInfo& r) {
    return {
        {"version", r.version},
        {"releaseTag", r.releaseTag},
        {"revision", OptionalRevisionToJson(r.revision)},
        {"prerelease", r.prerelease},
        {"publishedAtUtc", r.publishedAtUtc},
        {"downloadUrl", r.downloadUrl},
        {"assetName", r.assetName},
        {"sha256", r.sha256},
        {"releaseNotes", r.releaseNotes},
        {"sizeBytes", r.sizeBytes}
    };
}

json SerializeCatalogEntry(const CatalogEntry& e, bool includeDocs, const MarketConfig& config) {
    auto rewriteIcon = [&](const std::string& raw) -> std::string {
        if (raw.empty()) return {};
        return Network::RewriteUrlForMirror(raw, config.chinaMirrorEnabled, config.mirrorPrefix).effectiveUrl;
    };

    json j;
    j["id"] = e.manifest.id;
    j["entryKey"] = e.entryKey.empty() ? e.manifest.id : e.entryKey;
    j["repoFullName"] = e.repoFullName;
    j["defaultBranch"] = e.defaultBranch;
    j["kind"] = e.manifest.kind;
    j["systemPlugin"] = e.manifest.systemPlugin;
    j["name"] = e.manifest.name;
    j["localizedNames"] = e.manifest.localizedNames;
    j["summary"] = e.manifest.summary;
    j["localizedSummaries"] = e.manifest.localizedSummaries;
    j["localizedReadmes"] = e.manifest.localizedReadmes;
    j["version"] = e.manifest.version;
    j["revision"] = OptionalRevisionToJson(e.manifest.revision);
    j["icon"] = e.manifest.icon;
    j["iconDark"] = e.manifest.iconDark;
    j["iconUrl"] = !e.cachedIconDataUrl.empty() ? e.cachedIconDataUrl : rewriteIcon(e.iconUrl);
    j["iconDarkUrl"] = !e.cachedIconDarkUrl.empty() ? e.cachedIconDarkUrl : rewriteIcon(e.iconDarkUrl);
    j["authors"] = e.manifest.authors;
    j["maintainers"] = e.manifest.maintainers;
    j["license"] = e.manifest.license;
    j["categories"] = e.manifest.categories;
    j["tags"] = e.manifest.tags;
    j["repositoryUrl"] = e.manifest.repositoryUrl;
    j["issuesUrl"] = e.manifest.issuesUrl;
    j["homepageUrl"] = e.manifest.homepageUrl;
    j["minLoaderVersion"] = e.manifest.minLoaderVersion;
    j["entryDll"] = e.manifest.install.entryDll;
    j["auxiliaryDlls"] = e.manifest.install.auxiliaryDlls;

    if (e.manifest.upstream.has_value() && e.manifest.upstream->Present()) {
        j["upstream"] = {
            {"repositoryUrl", e.manifest.upstream->repositoryUrl},
            {"relationship", e.manifest.upstream->relationship},
            {"authors", e.manifest.upstream->authors},
            {"baseVersion", e.manifest.upstream->baseVersion}
        };
    }

    j["owner"] = {
        {"login", e.owner.login},
        {"displayName", e.owner.displayName},
        {"avatarUrl", e.owner.avatarUrl},
        {"profileUrl", e.owner.profileUrl}
    };
    j["stars"] = e.stars;
    j["addedAtUtc"] = e.addedAtUtc;
    j["pushedAtUtc"] = e.pushedAtUtc;
    j["latestReleaseAtUtc"] = e.latestReleaseAtUtc;
    j["manifestUpdatedAtUtc"] = e.manifestUpdatedAtUtc;
    j["effectiveUpdatedAtUtc"] = e.effectiveUpdatedAtUtc;

    json deps = json::array();
    for (const auto& d : e.manifest.dependencies) {
        deps.push_back({{"id", d.id}, {"versionRange", d.versionRange}, {"kind", d.kind}});
    }
    j["dependencies"] = std::move(deps);

    json confs = json::array();
    for (const auto& c : e.manifest.conflicts) {
        confs.push_back({{"id", c.id}, {"versionRange", c.versionRange}, {"reason", c.reason}});
    }
    j["conflicts"] = std::move(confs);

    j["primaryTier"] = TrustTierToString(e.primaryTier);
    j["primaryFeedId"] = e.primaryFeedId;
    j["primarySourceUrl"] = e.primarySourceUrl;
    j["distributionChannel"] = DistributionChannelToString(e.distributionChannel);
    j["reviewStatus"] = ReviewStatusToString(e.reviewStatus);
    j["hasRelease"] = e.hasRelease;
    if (e.hasPublishedRelease) j["hasPublishedRelease"] = *e.hasPublishedRelease;
    j["unreviewed"] = e.unreviewed;
    j["resultCategory"] = ResultCategoryToString(e.resultCategory);
    j["unconfirmedCompatibility"] = e.unconfirmedCompatibility;

    j["withdrawn"] = {
        {"withdrawn", e.withdrawn.withdrawn},
        {"reason", e.withdrawn.reason},
        {"replacementId", e.withdrawn.replacementId},
        {"severity", e.withdrawn.severity}
    };

    json compatConfs = json::array();
    for (const auto& c : e.compatibility.conflicts) {
        compatConfs.push_back({{"id", c.id}, {"versionRange", c.versionRange}, {"reason", c.reason}});
    }
    j["compatibility"] = {
        {"source", e.compatibility.source.empty() ? "manifest" : e.compatibility.source},
        {"status", e.compatibility.status},
        {"minLoaderVersion", e.compatibility.minLoaderVersion},
        {"abiVersion", e.compatibility.abiVersion},
        {"conflicts", std::move(compatConfs)},
        {"note", e.compatibility.note},
        {"localizedNotes", e.compatibility.localizedNotes}
    };

    json sourcesArr = json::array();
    for (const auto& s : e.allSources) {
        json sRels = json::array();
        for (const auto& r : s.releases) sRels.push_back(SerializeRelease(r));
        sourcesArr.push_back({
            {"tier", TrustTierToString(s.tier)},
            {"feedId", s.feedId},
            {"feedName", s.feedName},
            {"sourceUrl", s.sourceUrl},
            {"repoFullName", s.repoFullName},
            {"hasRelease", s.hasRelease},
            {"releases", std::move(sRels)}
        });
    }
    j["allSources"] = std::move(sourcesArr);

    json rels = json::array();
    for (const auto& r : e.releases) rels.push_back(SerializeRelease(r));
    j["releases"] = std::move(rels);

    if (includeDocs) {
        j["readmeByLang"] = e.readmeByLang;
        j["attemptedReadmeLangs"] = e.attemptedReadmeLangs;
        j["changelog"] = e.changelog;
        j["changelogFetched"] = e.changelogFetched;
    }
    return j;
}

std::string NormalizeDetailLangKey(std::string_view raw) {
    const std::string lower = Utils::ToLowerAscii(Utils::TrimAsciiView(raw));
    if (lower.empty()) return {};
    if (lower == "zh-cn" || lower == "zh-hans" || lower == "zh" || lower == "zh_cn") return "zh-CN";
    if (lower == "zh-tw" || lower == "zh-hant" || lower == "zh-hk" || lower == "zh_tw") return "zh-TW";
    if (lower == "ja" || lower == "ja-jp") return "ja";
    if (lower == "en" || lower == "en-us" || lower == "en-gb") return "en";
    if (lower == "default") return "default";
    return std::string(Utils::TrimAsciiView(raw));
}

json SerializeReceipt(const InstallReceipt& r) {
    return {
        {"schema", r.schema},
        {"packageId", r.packageId},
        {"kind", r.kind},
        {"version", r.version},
        {"revision", OptionalRevisionToJson(r.revision)},
        {"releaseTag", r.releaseTag},
        {"assetName", r.assetName},
        {"originTier", TrustTierToString(r.originTier)},
        {"originFeedId", r.originFeedId},
        {"originUrl", r.originUrl},
        {"repoFullName", r.repoFullName},
        {"repositoryUrl", r.repositoryUrl},
        {"channel", ChannelToString(r.channel)},
        {"pinnedVersion", r.pinnedVersion},
        {"installedAtUtc", r.installedAtUtc},
        {"sha256", r.sha256},
        {"entryDll", r.entryDll},
        {"auxiliaryDlls", r.auxiliaryDlls},
        {"ownedFiles", r.ownedFiles},
        {"autoStaged", r.autoStaged}
    };
}

json SerializePlan(const InstallPlan& p) {
    json steps = json::array();
    for (const auto& s : p.steps) {
        steps.push_back({
            {"packageId", s.packageId},
            {"name", s.name},
            {"kind", s.kind},
            {"targetVersion", s.targetVersion},
            {"targetRevision", OptionalRevisionToJson(s.targetRevision)},
            {"releaseTag", s.releaseTag},
            {"tier", TrustTierToString(s.tier)},
            {"feedId", s.feedId},
            {"repoFullName", s.repoFullName},
            {"isDependency", s.isDependency},
            {"isUpdate", s.isUpdate},
            {"isDowngrade", s.isDowngrade},
            {"isReplacement", s.isReplacement},
            {"requiresCoreUpdater", s.requiresCoreUpdater}
        });
    }
    return {
        {"allowed", p.allowed},
        {"blockReason", p.blockReason},
        {"requiresReplacement", p.requiresReplacement},
        {"conflictingPackageId", p.conflictingPackageId},
        {"conflictingRepo", p.conflictingRepo},
        {"conflictingVersion", p.conflictingVersion},
        {"originPin", {
            {"pinned", p.originPin.pinned},
            {"originMatches", p.originPin.originMatches},
            {"pinnedTier", TrustTierToString(p.originPin.pinnedTier)},
            {"pinnedFeedId", p.originPin.pinnedFeedId},
            {"pinnedOriginUrl", p.originPin.pinnedOriginUrl},
            {"candidateTier", TrustTierToString(p.originPin.candidateTier)},
            {"candidateFeedId", p.originPin.candidateFeedId},
            {"candidateOriginUrl", p.originPin.candidateOriginUrl},
            {"requiresUserConfirmation", p.originPin.requiresUserConfirmation},
            {"message", p.originPin.message}
        }},
        {"steps", std::move(steps)},
        {"optionalRecommendations", p.optionalRecommendations},
        {"warnings", p.warnings},
        {"conflicts", p.conflicts},
        {"fileOwnershipConflicts", p.fileOwnershipConflicts}
    };
}

} // namespace

Bridge::Bridge(Network::IHttpTransport& transport, HostHooks hooks, bool syncWorkerForTest)
    : transport_(transport), hooks_(std::move(hooks)), syncWorkerForTest_(syncWorkerForTest) {
    sessionId_ = NextSessionId();

    std::lock_guard<std::mutex> lock(stateMutex_);
    Catalog::LoadConfig(hooks_.dataRoot, config_);
    receipts_ = Catalog::LoadAllReceipts(hooks_.dataRoot);
    const auto hostInfo = hooks_.getHostBuildInfo ? hooks_.getHostBuildInfo() : HostBuildSnapshot{};
    Catalog::AdoptBundledPackages(hooks_.localRoot, Utils::Utf8ToWide(hostInfo.gameRoot), hooks_.dataRoot, receipts_);
    autoStageHistory_ = Catalog::LoadAutoStageHistory(hooks_.dataRoot);

    Catalog::CachedCatalogSnapshot cached;
    Catalog::CachedCatalogSnapshot bundled;
    const auto bundleCatalog = hooks_.localRoot / L"plugins/GakuMarket";
    const bool hasUserCatalog = Catalog::LoadCatalogCache(hooks_.dataRoot, cached) && !cached.entries.empty();
    if (!hooks_.localRoot.empty() && Catalog::LoadCatalogCache(bundleCatalog, bundled)) {
        if (!hasUserCatalog) {
            cached = std::move(bundled);
        } else {
            for (auto& entry : bundled.entries) {
                if (std::none_of(cached.entries.begin(), cached.entries.end(),
                    [&](const auto& existing) { return existing.entryKey == entry.entryKey; })) {
                    cached.entries.push_back(std::move(entry));
                }
            }
        }
    }
    if (!cached.entries.empty()) {
        catalog_ = std::move(cached.entries);
        snapshotGeneratedAtUtc_ = std::move(cached.snapshotGeneratedAtUtc);
        snapshotStale_ = cached.snapshotStale;
        usedLiveGithubScan_ = cached.usedLiveGithubScan;
    } else {
        auto seeds = Catalog::BuildOfficialSeedItems();
        catalog_ = Catalog::MergeCatalogSources(seeds, {});
    }

    if (!syncWorkerForTest_) {
        StartWorkerIfNeeded();
        StartDocWorkerIfNeeded();
    }
}

Bridge::~Bridge() {
    StopDocWorker();
    StopWorker();
}

uint64_t Bridge::NextSessionId() {
    static std::atomic<uint64_t> counter{0};
    return ++counter;
}

void Bridge::StartWorkerIfNeeded() {
    std::lock_guard<std::mutex> lock(workerMutex_);
    if (!workerThread_.joinable()) {
        workerStop_ = false;
        workerThread_ = std::thread([this]() { WorkerLoop(); });
    }
}

void Bridge::StopWorker() {
    {
        std::lock_guard<std::mutex> lock(workerMutex_);
        workerStop_ = true;
    }
    workerCv_.notify_all();
    if (workerThread_.joinable()) {
        workerThread_.join();
    }
}

void Bridge::WorkerLoop() {
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lock(workerMutex_);
            workerCv_.wait(lock, [this]() { return workerStop_ || !workerQueue_.empty(); });
            if (workerStop_ && workerQueue_.empty()) break;
            task = std::move(workerQueue_.front());
            workerQueue_.pop_front();
        }
        if (task) task();
    }
}

void Bridge::EnqueueJob(
    const std::string& jobId,
    const std::string& kind,
    std::function<void(std::string& outMsg, bool& outOk)> fn) {
    auto runner = [this, jobId, kind, fn = std::move(fn)]() {
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            busy_ = true;
            activeJobKind_ = kind;
        }
        stateDirty_.store(true, std::memory_order_release);

        std::string msg;
        bool ok = false;
        try {
            fn(msg, ok);
        } catch (const std::exception& e) {
            ok = false;
            msg = e.what();
        } catch (...) {
            ok = false;
            msg = "Unhandled background job exception";
        }

        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            busy_ = false;
            activeJobKind_.clear();
            PendingJobNotice notice{jobId, kind, ok, msg};
            lastJobNotice_ = notice;
            pendingNotices_.push_back(std::move(notice));
        }
        stateDirty_.store(true, std::memory_order_release);
    };

    if (syncWorkerForTest_) {
        runner();
        Tick();
        return;
    }

    StartWorkerIfNeeded();
    {
        std::lock_guard<std::mutex> lock(workerMutex_);
        workerQueue_.push_back(std::move(runner));
    }
    workerCv_.notify_one();
}

void Bridge::StartDocWorkerIfNeeded() {
    std::lock_guard<std::mutex> lock(docMutex_);
    if (!docThread_.joinable()) {
        docStop_ = false;
        docThread_ = std::thread([this]() { DocWorkerLoop(); });
    }
}

void Bridge::StopDocWorker() {
    std::shared_ptr<Network::CancelToken> toCancel;
    {
        std::lock_guard<std::mutex> lock(docMutex_);
        docStop_ = true;
        docQueue_.clear();
        toCancel = std::move(activeDocCancel_);
        activeDocRequestId_.clear();
    }
    if (toCancel) {
        toCancel->Cancel();
    }
    docCv_.notify_all();
    if (docThread_.joinable()) {
        docThread_.join();
    }
}

void Bridge::DocWorkerLoop() {
    for (;;) {
        std::function<void()> task;
        {
            std::unique_lock<std::mutex> lock(docMutex_);
            docCv_.wait(lock, [this]() { return docStop_ || !docQueue_.empty(); });
            if (docStop_ && docQueue_.empty()) break;
            task = std::move(docQueue_.front());
            docQueue_.pop_front();
        }
        if (task) task();
    }
}

void Bridge::CancelActiveDoc(const std::string& onlyRequestId) {
    std::shared_ptr<Network::CancelToken> toCancel;
    std::string cancelledId;
    {
        std::lock_guard<std::mutex> lock(docMutex_);
        if (!onlyRequestId.empty() && activeDocRequestId_ != onlyRequestId) {
            return;
        }
        cancelledId = activeDocRequestId_;
        toCancel = std::move(activeDocCancel_);
        activeDocRequestId_.clear();
        docQueue_.clear();
    }
    if (toCancel) {
        toCancel->Cancel();
    }
    std::lock_guard<std::mutex> slock(stateMutex_);
    if (onlyRequestId.empty() && cancelledId.empty()) {
        pendingDetailEvents_.clear();
    } else {
        const std::string& targetId = onlyRequestId.empty() ? cancelledId : onlyRequestId;
        pendingDetailEvents_.erase(
            std::remove_if(pendingDetailEvents_.begin(), pendingDetailEvents_.end(),
                [&](const PendingDetailEvent& e) { return e.requestId == targetId; }),
            pendingDetailEvents_.end());
    }
}

GakuStatus Bridge::GetAssets(GakuWebPanelAssetsV1* output) {
    if (!output) return GAKU_E_INVALID_ARGUMENT;
    if (closed_.load(std::memory_order_acquire)) return GAKU_E_SHUTTING_DOWN;
    if (!hooks_.assetsDir) return GAKU_E_UNAVAILABLE;
    const std::wstring dir = hooks_.assetsDir();
    if (dir.empty()) return GAKU_E_UNAVAILABLE;
    assetsDirCache_ = dir;
    output->abiVersion = GAKU_WEB_PANEL_VERSION;
    output->structSize = sizeof(GakuWebPanelAssetsV1);
    output->assetsDir = assetsDirCache_.c_str();
    output->entryPath = L"index.html";
    output->virtualHost = L"gakumarket.invalid";
    return GAKU_OK;
}

void Bridge::OnShow() {
    visible_ = true;
    baselinePending_ = true;
}

void Bridge::OnHide() {
    visible_ = false;
}

void Bridge::SetEventSink(GakuWebPanelEventSink sink, void* userData) {
    std::lock_guard<std::mutex> lock(sinkMutex_);
    sink_ = sink;
    sinkUserData_ = userData;
    if (sink) baselinePending_ = true;
}

GakuStatus Bridge::HandleMessage(
    const char* requestJson,
    uint32_t responseCapacity,
    char* responseJson,
    uint32_t* requiredBytes) {
    if (!requestJson) return GAKU_E_INVALID_ARGUMENT;
    std::string response;
    try {
        response = DispatchRequest(requestJson);
    } catch (...) {
        response = MakeError(0, "internal", "Unhandled bridge exception");
    }
    const uint64_t needed = static_cast<uint64_t>(response.size()) + 1ull;
    if (needed > 0xFFFFFFFFull) return GAKU_E_LIMIT;
    if (requiredBytes) *requiredBytes = static_cast<uint32_t>(needed);
    if (!responseJson || responseCapacity < needed) return GAKU_E_SIZE;
    std::memcpy(responseJson, response.c_str(), static_cast<size_t>(needed));
    return GAKU_OK;
}

void Bridge::OnUiTick() {
    if (closed_.load(std::memory_order_acquire)) return;
    try {
        Tick();
    } catch (...) {}
}

void Bridge::OnShutdown() {
    if (closed_.load(std::memory_order_acquire)) return;
    CancelActiveDoc();
    Emit("bridge.closed", "{\"reason\":\"service-shutdown\"}");
    visible_ = false;
    textInputActive_.store(false, std::memory_order_release);
    {
        std::lock_guard<std::mutex> lock(sinkMutex_);
        sink_ = nullptr;
        sinkUserData_ = nullptr;
        sessionId_ = NextSessionId();
        seq_ = 0;
    }
    baselinePending_ = true;
    lastStateJson_.clear();
    lastAppearanceJson_.clear();
    lastHostLanguage_.clear();
}

void Bridge::Invalidate() {
    closed_.store(true, std::memory_order_release);
    textInputActive_.store(false, std::memory_order_release);
    StopDocWorker();
    StopWorker();
    std::lock_guard<std::mutex> lock(sinkMutex_);
    sink_ = nullptr;
    sinkUserData_ = nullptr;
}

std::string Bridge::HandleMessageForTest(const std::string& requestJson) {
    return DispatchRequest(requestJson.c_str());
}

void Bridge::Emit(const std::string& name, const std::string& payloadJson) {
    std::lock_guard<std::mutex> lock(sinkMutex_);
    if (!sink_ || closed_.load(std::memory_order_acquire)) return;
    const std::string evt = "{\"v\":1,\"type\":\"event\",\"name\":" + json(name).dump() +
        ",\"payload\":" + payloadJson +
        ",\"seq\":" + std::to_string(++seq_) +
        ",\"sid\":" + std::to_string(sessionId_) + "}";
    sink_(sinkUserData_, evt.c_str());
}

std::string Bridge::ResolveHostLanguage() const {
    if (hooks_.language) {
        const std::string lang = hooks_.language();
        if (lang == "en" || lang == "zh-CN" || lang == "zh-TW" || lang == "ja") {
            return lang;
        }
    }
    return "zh-CN";
}

std::string Bridge::BuildAppearanceJson() const {
    AppearanceInfo info;
    if (hooks_.appearance) info = hooks_.appearance();
    return json({{"theme", info.theme}, {"uiScale", info.uiScale}}).dump();
}

void Bridge::RefreshHostBannerLocked() {
    if (!hooks_.setPendingUpdateBanner) return;
    const auto staged = Staging::ReadPendingQueue(hooks_.localRoot);
    bool requiresCore = false;
    std::string summary;
    for (const auto& op : staged) {
        if (op.requiresCoreUpdater || op.kind == "loader") requiresCore = true;
        if (!summary.empty()) summary += ", ";
        summary += op.packageId + "@" + (op.targetVersion.empty() ? op.action : op.targetVersion);
    }
    hooks_.setPendingUpdateBanner(static_cast<uint32_t>(staged.size()), requiresCore, summary);
    if (hooks_.armUpdaterOnExit && requiresCore) {
        hooks_.armUpdaterOnExit(true);
    }
}

std::string Bridge::BuildSnapshotJson() {
    HostBuildSnapshot hostInfo;
    if (hooks_.getHostBuildInfo) hostInfo = hooks_.getHostBuildInfo();

    std::vector<LocalPluginInfo> localPlugins;
    if (hooks_.getLocalPlugins) localPlugins = hooks_.getLocalPlugins();

    std::lock_guard<std::mutex> lock(stateMutex_);
    receipts_ = Catalog::LoadAllReceipts(hooks_.dataRoot);
    autoStageHistory_ = Catalog::LoadAutoStageHistory(hooks_.dataRoot);
    const auto stagedOps = Staging::ReadPendingQueue(hooks_.localRoot);
    const auto lastApply = Staging::ReadLastApplyResult(hooks_.localRoot);

    json catArr = json::array();
    for (const auto& e : catalog_) {
        catArr.push_back(SerializeCatalogEntry(e, false, config_));
    }

    json receiptsObj = json::object();
    for (const auto& [id, r] : receipts_) {
        receiptsObj[id] = SerializeReceipt(r);
    }

    json localArr = json::array();
    for (const auto& lp : localPlugins) {
        json lpObj = {
            {"dllFilename", lp.dllFilename},
            {"pluginId", lp.pluginId},
            {"name", lp.name},
            {"version", lp.version},
            {"subVersion", lp.subVersion},
            {"revision", OptionalRevisionToJson(lp.revision)},
            {"loadState", lp.loadState},
            {"configuredEnabled", lp.configuredEnabled},
            {"isSystemPlugin", lp.isSystemPlugin},
            {"isAuxiliary", lp.isAuxiliary},
            {"hasWebPanel", lp.hasWebPanel},
            {"hasImGuiPanel", lp.hasImGuiPanel},
            {"statusReason", lp.statusReason},
            {"runtimeRepositoryUrl", lp.runtimeRepositoryUrl},
            {"runtimeReleaseUrl", lp.runtimeReleaseUrl},
            {"runtimeMaintainers", lp.runtimeMaintainers},
            {"peFileVersion", lp.peFileVersion},
            {"versionSource", lp.versionSource.empty() ? (lp.version.empty() ? "unknown" : "plugin-abi") : lp.versionSource}
        };
        const InstallReceipt* matchedRec = nullptr;
        if (!lp.pluginId.empty()) {
            if (auto rit = receipts_.find(lp.pluginId); rit != receipts_.end()) {
                matchedRec = &rit->second;
            }
        }
        if (!matchedRec && !lp.dllFilename.empty()) {
            const std::string pluginOwnedPath = "plugins/" + lp.dllFilename;
            for (const auto& [rid, rec] : receipts_) {
                (void)rid;
                if (!rec.entryDll.empty() && Utils::IEqualsAscii(rec.entryDll, lp.dllFilename)) {
                    matchedRec = &rec;
                    break;
                }
                for (const auto& aux : rec.auxiliaryDlls) {
                    if (Utils::IEqualsAscii(aux, lp.dllFilename)) {
                        matchedRec = &rec;
                        break;
                    }
                }
                if (matchedRec) break;
                for (const auto& owned : rec.ownedFiles) {
                    if (Utils::IEqualsAscii(owned, pluginOwnedPath)) {
                        matchedRec = &rec;
                        break;
                    }
                }
                if (matchedRec) break;
            }
        }
        if (matchedRec) {
            lpObj["receipt"] = SerializeReceipt(*matchedRec);
            lpObj["associatedPackageId"] = matchedRec->packageId;
            lpObj["packageKind"] = matchedRec->kind;
            lpObj["isComponent"] = (matchedRec->kind == "component");
        } else if (lp.receipt.has_value()) {
            lpObj["receipt"] = SerializeReceipt(*lp.receipt);
            lpObj["associatedPackageId"] = lp.receipt->packageId;
            lpObj["packageKind"] = lp.receipt->kind;
            lpObj["isComponent"] = (lp.receipt->kind == "component");
        }
        localArr.push_back(std::move(lpObj));
    }

    json stagedArr = json::array();
    for (const auto& s : stagedOps) {
        stagedArr.push_back({
            {"txId", s.txId},
            {"packageId", s.packageId},
            {"kind", s.kind},
            {"action", s.action},
            {"targetVersion", s.targetVersion},
            {"targetRevision", OptionalRevisionToJson(s.targetRevision)},
            {"requiresCoreUpdater", s.requiresCoreUpdater},
            {"fileCount", s.fileCount}
        });
    }

    json feedsArr = json::array();
    for (const auto& f : config_.customFeeds) {
        feedsArr.push_back({
            {"id", f.id},
            {"name", f.name},
            {"url", f.url},
            {"enabled", f.enabled},
            {"expectedSha256", f.expectedSha256},
            {"lastFetchedUtc", f.lastFetchedUtc},
            {"lastError", f.lastError}
        });
    }

    json prefsObj = json::object();
    for (const auto& [k, p] : config_.packagePrefs) {
        prefsObj[k] = {
            {"channel", ChannelToString(p.channel)},
            {"pinnedVersion", p.pinnedVersion},
            {"autoStageOptOut", p.autoStageOptOut}
        };
    }

    json histArr = json::array();
    for (const auto& h : autoStageHistory_) {
        histArr.push_back({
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
    doc["host"] = {
        {"loaderVersion", hostInfo.loaderVersion},
        {"pluginAbiVersion", hostInfo.pluginAbiVersion},
        {"updaterPresent", hostInfo.updaterPresent},
        {"pendingUpdateCount", hostInfo.pendingUpdateCount},
        {"updaterArmedOnExit", hostInfo.updaterArmedOnExit},
        {"gameRoot", hostInfo.gameRoot},
        {"localRoot", hostInfo.localRoot},
        {"pluginsRoot", hostInfo.pluginsRoot},
        {"stagingRoot", hostInfo.stagingRoot},
        {"updaterPath", hostInfo.updaterPath}
    };
    doc["settings"] = {
        {"language", ResolveHostLanguage()},
        {"proxyMode", ProxyModeToString(config_.proxyMode)},
        {"proxyHost", config_.proxyHost},
        {"proxyPort", config_.proxyPort},
        {"chinaMirrorEnabled", config_.chinaMirrorEnabled},
        {"mirrorPrefix", config_.mirrorPrefix},
        {"hasGithubPat", !config_.githubPat.empty()},
        {"autoStageOfficial", config_.autoStageOfficial},
        {"includeGithubDiscovered", config_.includeGithubDiscovered},
        {"resultTypes", {
            {"reviewed", config_.showReviewedPlugins},
            {"unreviewedPlugin", config_.showUnreviewedPlugins},
            {"potentialCompatible", config_.showPotentialCompatible},
            {"otherMod", config_.showOtherMods}
        }},
        {"defaultChannel", ChannelToString(config_.defaultChannel)},
        {"snapshotMaxAgeHours", config_.snapshotMaxAgeHours}
    };
    doc["customFeeds"] = std::move(feedsArr);
    doc["packagePrefs"] = std::move(prefsObj);
    doc["catalog"] = std::move(catArr);
    doc["receipts"] = std::move(receiptsObj);
    doc["localPlugins"] = std::move(localArr);
    doc["stagedOperations"] = std::move(stagedArr);
    doc["autoStageHistory"] = std::move(histArr);
    doc["lastApplyResult"] = {
        {"present", lastApply.present},
        {"timestampUtc", lastApply.timestampUtc},
        {"mode", lastApply.mode},
        {"appliedCount", lastApply.appliedCount},
        {"failedCount", lastApply.failedCount},
        {"deferredCount", lastApply.deferredCount}
    };
    doc["discovery"] = {
        {"snapshotGeneratedAtUtc", snapshotGeneratedAtUtc_},
        {"snapshotStale", snapshotStale_},
        {"usedLiveGithubScan", usedLiveGithubScan_},
        {"warnings", catalogWarnings_}
    };
    doc["busy"] = {
        {"active", busy_},
        {"jobKind", activeJobKind_}
    };
    if (lastJobNotice_.has_value()) {
        doc["lastJobNotice"] = {
            {"jobId", lastJobNotice_->jobId},
            {"kind", lastJobNotice_->kind},
            {"ok", lastJobNotice_->ok},
            {"message", lastJobNotice_->message}
        };
    }
    doc["appearance"] = json::parse(BuildAppearanceJson());
    return doc.dump();
}

std::string Bridge::DispatchRequest(const char* requestJson) {
    json root;
    try {
        root = json::parse(requestJson);
    } catch (...) {
        return MakeError(0, "invalid_params", "Malformed request JSON");
    }
    if (!root.is_object()) {
        return MakeError(0, "invalid_params", "Request must be a JSON object");
    }

    uint64_t id = 0;
    if (root.contains("id") && root["id"].is_number_unsigned()) {
        id = root["id"].get<uint64_t>();
    }
    const int v = root.value("v", 0);
    const std::string type = root.value("type", "");
    const std::string method = root.value("method", "");
    if (v != 1 || type != "request" || !root.contains("id") || !root["id"].is_number() || method.empty()) {
        return MakeError(id, "invalid_params", "Request must carry v=1, type=request, numeric id, and method");
    }
    if (closed_.load(std::memory_order_acquire)) {
        return MakeError(id, "not_allowed", "Bridge is closed");
    }
    std::string paramsDump = "{}";
    if (root.contains("params") && !root["params"].is_null()) {
        if (!root["params"].is_object()) {
            return MakeError(id, "invalid_params", "params must be an object");
        }
        paramsDump = root["params"].dump();
    }

    CmdResult res;
    try {
        res = Dispatch(method, paramsDump);
    } catch (const std::exception& e) {
        res = CmdResult::Err("internal", e.what());
    } catch (...) {
        res = CmdResult::Err("internal", "Unhandled method exception");
    }
    return res.ok ? MakeOk(id, res.body) : MakeError(id, res.code, res.message, res.details);
}

CmdResult Bridge::Dispatch(const std::string& method, const std::string& paramsJson) {
    const json params = json::parse(paramsJson);

    if (method == "bridge.hello") {
        json caps = json::array();
        for (const char* m : kSupportedMethods) caps.push_back(m);
        return CmdResult::Ok(json({
            {"protocol", 1},
            {"sessionId", sessionId_},
            {"pluginVersion", hooks_.pluginVersion},
            {"capabilities", std::move(caps)}
        }).dump());
    }
    if (method == "bridge.ping") {
        return CmdResult::Ok("{\"pong\":true}");
    }
    if (method == "appearance.get") {
        return CmdResult::Ok(BuildAppearanceJson());
    }
    if (method == "shell.setTextInputActive") {
        if (!params.contains("active") || !params["active"].is_boolean()) {
            return CmdResult::Err("invalid_params", "active boolean is required");
        }
        textInputActive_.store(params["active"].get<bool>(), std::memory_order_release);
        return CmdResult::Ok();
    }
    if (method == "state.get") {
        return CmdResult::Ok(BuildSnapshotJson());
    }
    if (method == "catalog.refresh") {
        const bool forceLive = params.value("forceLiveScan", false);
        const bool forceHttp = params.value("forceHttpRefresh", true);
        static std::atomic<uint64_t> jobSeq{1};
        const std::string jobId = "refresh-" + std::to_string(jobSeq.fetch_add(1));
        EnqueueJob(jobId, "catalog.refresh", [this, forceLive, forceHttp](std::string& outMsg, bool& outOk) {
            MarketConfig cfgCopy;
            {
                std::lock_guard<std::mutex> lock(stateMutex_);
                cfgCopy = config_;
            }
            const auto res = Catalog::RefreshCatalogFromNetwork(
                transport_, cfgCopy, hooks_.dataRoot, forceLive, forceHttp);

            HostBuildSnapshot hostInfo = hooks_.getHostBuildInfo ? hooks_.getHostBuildInfo() : HostBuildSnapshot{};
            const auto localPlugins = hooks_.getLocalPlugins ? hooks_.getLocalPlugins() : std::vector<LocalPluginInfo>{};
            std::map<std::string, InstallReceipt> receipts = Catalog::LoadAllReceipts(hooks_.dataRoot);
            const auto autoRes = Staging::RunAutoStageOfficial(
                transport_, cfgCopy, hooks_.localRoot, hooks_.dataRoot,
                res.entries, receipts, hostInfo, localPlugins);

            {
                std::lock_guard<std::mutex> lock(stateMutex_);
                config_.customFeeds = cfgCopy.customFeeds;
                catalog_ = res.entries;
                snapshotGeneratedAtUtc_ = res.snapshotGeneratedAtUtc;
                snapshotStale_ = res.snapshotStale;
                usedLiveGithubScan_ = res.usedLiveGithubScan;
                catalogWarnings_ = res.warnings;
                for (const auto& e : autoRes.errors) catalogWarnings_.push_back("Auto-stage: " + e);
                std::string sErr;
                Catalog::SaveConfig(hooks_.dataRoot, config_, sErr);
                RefreshHostBannerLocked();
            }
            outOk = true;
            outMsg = "Catalog refreshed (" + std::to_string(res.entries.size()) + " packages)";
            if (!autoRes.newlyStaged.empty()) {
                outMsg += ", auto-staged " + std::to_string(autoRes.newlyStaged.size()) + " official update(s)";
            }
        });
        return CmdResult::Ok(json({{"jobId", jobId}, {"started", true}}).dump());
    }
    if (method == "catalog.getDetail") {
        const std::string pkgId = params.value("packageId", "");
        const std::string repoFullName = params.value("repoFullName", "");
        const std::string rawLang = params.value("lang", "");
        std::string reqId = params.value("requestId", "");
        if (pkgId.empty()) return CmdResult::Err("invalid_params", "packageId is required");

        if (reqId.empty()) {
            static std::atomic<uint64_t> detailSeq{1};
            reqId = "detail-" + std::to_string(detailSeq.fetch_add(1, std::memory_order_relaxed));
        }

        const std::string normLang = [&]() {
            const std::string norm = NormalizeDetailLangKey(rawLang.empty() ? ResolveHostLanguage() : rawLang);
            return norm.empty() ? std::string("zh-CN") : norm;
        }();

        auto matchesEntry = [&](const CatalogEntry& e) {
            if (e.manifest.id != pkgId) return false;
            if (!repoFullName.empty()) {
                return Utils::IEqualsAscii(e.repoFullName, repoFullName);
            }
            return true;
        };

        CatalogEntry found;
        bool hasFound = false;
        MarketConfig cfgCopy;
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            cfgCopy = config_;
            for (const auto& e : catalog_) {
                if (matchesEntry(e)) {
                    found = e;
                    hasFound = true;
                    break;
                }
            }
        }
        if (!hasFound) return CmdResult::Err("not_found", "Package not found: " + pkgId);

        auto hasLangOrAttempted = [&](const std::string& l) {
            if (found.readmeByLang.count(l) > 0) return true;
            return std::find(found.attemptedReadmeLangs.begin(), found.attemptedReadmeLangs.end(), l) !=
                   found.attemptedReadmeLangs.end();
        };
        const bool docsReady =
            hasLangOrAttempted(normLang) &&
            hasLangOrAttempted("default") &&
            (found.changelogFetched || !found.changelog.empty());

        CancelActiveDoc();

        if (docsReady) {
            return CmdResult::Ok(json({
                {"requestId", reqId},
                {"loading", false},
                {"entry", SerializeCatalogEntry(found, true, cfgCopy)}
            }).dump());
        }

        auto token = std::make_shared<Network::CancelToken>();
        {
            std::lock_guard<std::mutex> lock(docMutex_);
            activeDocCancel_ = token;
            activeDocRequestId_ = reqId;
        }

        auto docTask = [this, pkgId, repoFullName, normLang, reqId, cfgCopy, found, token]() mutable {
            if (token->IsCancelled()) return;
            bool completed = false;
            std::string errMsg;
            try {
                completed = Catalog::FetchEntryDocs(
                    transport_, cfgCopy, hooks_.dataRoot, found, normLang, token);
            } catch (const std::exception& ex) {
                errMsg = ex.what();
            } catch (...) {
                errMsg = "Unhandled detail fetch exception";
            }

            if (token->IsCancelled()) return;

            bool stillActive = false;
            {
                std::lock_guard<std::mutex> dlock(docMutex_);
                stillActive = (!token->IsCancelled() && activeDocRequestId_ == reqId);
                if (stillActive) {
                    activeDocCancel_.reset();
                    activeDocRequestId_.clear();
                }
            }
            if (!stillActive) return;

            if (completed) {
                std::lock_guard<std::mutex> slock(stateMutex_);
                for (auto& e : catalog_) {
                    if (e.manifest.id == pkgId &&
                        (repoFullName.empty() || Utils::IEqualsAscii(e.repoFullName, repoFullName))) {
                        for (const auto& [k, v] : found.readmeByLang) {
                            e.readmeByLang[k] = v;
                        }
                        for (const auto& [k, v] : found.readmeLinesByLang) {
                            if (!v.empty()) e.readmeLinesByLang[k] = v;
                        }
                        for (const auto& al : found.attemptedReadmeLangs) {
                            if (std::find(e.attemptedReadmeLangs.begin(), e.attemptedReadmeLangs.end(), al) ==
                                e.attemptedReadmeLangs.end()) {
                                e.attemptedReadmeLangs.push_back(al);
                            }
                        }
                        e.resultCategory = found.resultCategory;
                        e.unconfirmedCompatibility = found.unconfirmedCompatibility;
                        if (!found.manifest.summary.empty()) {
                            e.manifest.summary = found.manifest.summary;
                        }
                        for (const auto& [k, v] : found.manifest.localizedSummaries) {
                            if (!v.empty()) e.manifest.localizedSummaries[k] = v;
                        }
                        if (!found.changelog.empty()) e.changelog = found.changelog;
                        if (found.changelogFetched) e.changelogFetched = true;
                        found = e;
                        break;
                    }
                }
                pendingDetailEvents_.push_back({
                    reqId,
                    "detail.loaded",
                    json({
                        {"requestId", reqId},
                        {"packageId", pkgId},
                        {"repoFullName", found.repoFullName},
                        {"lang", normLang},
                        {"entry", SerializeCatalogEntry(found, true, cfgCopy)}
                    }).dump()
                });
            } else {
                std::lock_guard<std::mutex> slock(stateMutex_);
                pendingDetailEvents_.push_back({
                    reqId,
                    "detail.failed",
                    json({
                        {"requestId", reqId},
                        {"packageId", pkgId},
                        {"repoFullName", found.repoFullName},
                        {"lang", normLang},
                        {"error", errMsg.empty() ? "Failed to fetch plugin documentation" : errMsg}
                    }).dump()
                });
            }
        };

        if (syncWorkerForTest_) {
            docTask();
            Tick();
        } else {
            StartDocWorkerIfNeeded();
            {
                std::lock_guard<std::mutex> lock(docMutex_);
                docQueue_.push_back(std::move(docTask));
            }
            docCv_.notify_one();
        }

        return CmdResult::Ok(json({
            {"requestId", reqId},
            {"loading", true},
            {"entry", SerializeCatalogEntry(found, true, cfgCopy)}
        }).dump());
    }
    if (method == "catalog.cancelDetail") {
        const std::string reqId = params.value("requestId", "");
        CancelActiveDoc(reqId);
        return CmdResult::Ok("{\"cancelled\":true}");
    }
    if (method == "package.planInstall") {
        const std::string pkgId = params.value("packageId", "");
        if (pkgId.empty()) return CmdResult::Err("invalid_params", "packageId is required");
        const std::string repoFullName = params.value("repoFullName", "");
        const std::string reqVer = params.value("version", "");
        const std::string chStr = params.value("channel", "");
        std::optional<ReleaseChannel> chOverride;
        if (!chStr.empty()) chOverride = ChannelFromString(chStr);
        const bool confirmSwitch = params.value("confirmOriginSwitch", false);
        const bool confirmReplace = params.value("confirmReplace", false) || params.value("confirmOverwrite", false);
        const std::string feedId = params.value("feedId", "");

        HostBuildSnapshot hostInfo = hooks_.getHostBuildInfo ? hooks_.getHostBuildInfo() : HostBuildSnapshot{};
        std::vector<LocalPluginInfo> localPlugins = hooks_.getLocalPlugins ? hooks_.getLocalPlugins() : std::vector<LocalPluginInfo>{};
        MarketConfig cfgCopy;
        std::vector<CatalogEntry> catCopy;
        std::map<std::string, InstallReceipt> recCopy;
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            cfgCopy = config_;
            catCopy = catalog_;
            receipts_ = Catalog::LoadAllReceipts(hooks_.dataRoot);
            recCopy = receipts_;
        }
        const InstallPlan plan = Catalog::ResolveInstallPlan(
            pkgId, catCopy, recCopy, localPlugins, hostInfo, cfgCopy,
            reqVer, chOverride, confirmSwitch, feedId, repoFullName, confirmReplace,
            &transport_, hooks_.dataRoot);
        return CmdResult::Ok(SerializePlan(plan).dump());
    }
    if (method == "package.install") {
        const std::string pkgId = params.value("packageId", "");
        if (pkgId.empty()) return CmdResult::Err("invalid_params", "packageId is required");
        const std::string repoFullName = params.value("repoFullName", "");
        const std::string reqVer = params.value("version", "");
        const std::string chStr = params.value("channel", "");
        std::optional<ReleaseChannel> chOverride;
        if (!chStr.empty()) chOverride = ChannelFromString(chStr);
        const bool confirmSwitch = params.value("confirmOriginSwitch", false);
        const bool confirmReplace = params.value("confirmReplace", false) || params.value("confirmOverwrite", false);
        const std::string feedId = params.value("feedId", "");

        static std::atomic<uint64_t> jobSeq{1};
        const std::string jobId = "install-" + std::to_string(jobSeq.fetch_add(1));
        EnqueueJob(jobId, "package.install",
            [this, pkgId, repoFullName, reqVer, chOverride, confirmSwitch, confirmReplace, feedId](std::string& outMsg, bool& outOk) {
                HostBuildSnapshot hostInfo = hooks_.getHostBuildInfo ? hooks_.getHostBuildInfo() : HostBuildSnapshot{};
                std::vector<LocalPluginInfo> localPlugins = hooks_.getLocalPlugins ? hooks_.getLocalPlugins() : std::vector<LocalPluginInfo>{};
                MarketConfig cfgCopy;
                std::vector<CatalogEntry> catCopy;
                std::map<std::string, InstallReceipt> recCopy;
                {
                    std::lock_guard<std::mutex> lock(stateMutex_);
                    cfgCopy = config_;
                    catCopy = catalog_;
                    recCopy = Catalog::LoadAllReceipts(hooks_.dataRoot);
                }

                const InstallPlan plan = Catalog::ResolveInstallPlan(
                    pkgId, catCopy, recCopy, localPlugins, hostInfo, cfgCopy,
                    reqVer, chOverride, confirmSwitch, feedId, repoFullName, confirmReplace,
                    &transport_, hooks_.dataRoot);
                if (!plan.allowed) {
                    outOk = false;
                    outMsg = plan.blockReason;
                    return;
                }

                std::vector<Staging::PreparedStagedOp> preparedOps;
                std::map<std::string, std::string> plannedOwnedLower;

                auto findReleaseForStep = [](const std::vector<ReleaseAssetInfo>& rels,
                                             const PlannedInstallStep& step) -> std::optional<ReleaseAssetInfo> {
                    for (const auto& r : rels) {
                        if (r.version == step.targetVersion &&
                            r.revision == step.targetRevision &&
                            (step.releaseTag.empty() || r.releaseTag == step.releaseTag)) {
                            return r;
                        }
                    }
                    for (const auto& r : rels) {
                        if (r.version == step.targetVersion && r.revision == step.targetRevision) {
                            return r;
                        }
                    }
                    for (const auto& r : rels) {
                        if (r.version == step.targetVersion) {
                            return r;
                        }
                    }
                    return std::nullopt;
                };

                for (const auto& step : plan.steps) {
                    const CatalogEntry* entryPtr = nullptr;
                    for (const auto& e : catCopy) {
                        if (e.manifest.id == step.packageId &&
                            (step.repoFullName.empty() || Utils::IEqualsAscii(e.repoFullName, step.repoFullName))) {
                            entryPtr = &e;
                            break;
                        }
                    }
                    if (!entryPtr) {
                        for (const auto& e : catCopy) {
                            if (e.manifest.id == step.packageId) {
                                entryPtr = &e;
                                break;
                            }
                        }
                    }
                    if (!entryPtr) {
                        Staging::CleanupPreparedStagedOps(preparedOps);
                        outOk = false;
                        outMsg = "Catalog entry disappeared: " + step.packageId;
                        return;
                    }
                    const ProvenanceSource* srcPtr = nullptr;
                    for (const auto& s : entryPtr->allSources) {
                        if (s.feedId == step.feedId && s.tier == step.tier) {
                            srcPtr = &s;
                            break;
                        }
                    }
                    if (!srcPtr && !entryPtr->allSources.empty()) srcPtr = &entryPtr->allSources.front();
                    if (!srcPtr) {
                        Staging::CleanupPreparedStagedOps(preparedOps);
                        outOk = false;
                        outMsg = "No source found for " + step.packageId;
                        return;
                    }

                    std::optional<ReleaseAssetInfo> chosenRel = findReleaseForStep(srcPtr->releases, step);
                    if (!chosenRel.has_value()) {
                        chosenRel = findReleaseForStep(entryPtr->releases, step);
                    }
                    if (!chosenRel.has_value()) {
                        Staging::CleanupPreparedStagedOps(preparedOps);
                        outOk = false;
                        outMsg = "Release " + step.targetVersion + " not found for " + step.packageId;
                        return;
                    }

                    std::optional<InstallReceipt> existingRec;
                    if (auto rit = recCopy.find(step.packageId); rit != recCopy.end()) {
                        existingRec = rit->second;
                    }

                    Staging::PreparedStagedOp prep;
                    std::string stageErr;
                    if (!Staging::PreparePackageInstallOrUpdate(
                            transport_, cfgCopy, hooks_.localRoot, hooks_.dataRoot, hostInfo,
                            *entryPtr, *srcPtr, *chosenRel, existingRec, recCopy, localPlugins,
                            plannedOwnedLower, confirmReplace, false, prep, stageErr)) {
                        Staging::CleanupPreparedStagedOps(preparedOps);
                        outOk = false;
                        outMsg = "Failed staging " + step.packageId + ": " + stageErr;
                        return;
                    }
                    for (const auto& owned : prep.ownedFiles) {
                        plannedOwnedLower[Utils::ToLowerAscii(owned)] = step.packageId;
                    }
                    preparedOps.push_back(std::move(prep));
                }

                std::string commitErr;
                if (!Staging::CommitPreparedStagedOps(hooks_.localRoot, preparedOps, commitErr)) {
                    Staging::CleanupPreparedStagedOps(preparedOps);
                    outOk = false;
                    outMsg = "Failed committing staged plan: " + commitErr;
                    return;
                }

                const size_t stagedCount = preparedOps.size();
                {
                    std::lock_guard<std::mutex> lock(stateMutex_);
                    RefreshHostBannerLocked();
                }
                outOk = true;
                outMsg = "Staged " + std::to_string(stagedCount) + " package(s) for apply";
            });
        return CmdResult::Ok(json({{"jobId", jobId}, {"started", true}}).dump());
    }
    if (method == "package.uninstall") {
        const std::string pkgId = params.value("packageId", "");
        if (pkgId.empty()) return CmdResult::Err("invalid_params", "packageId is required");
        const std::string fallbackDll = params.value("dllFilename", "");
        const bool force = params.value("force", false);

        std::vector<LocalPluginInfo> localPlugins = hooks_.getLocalPlugins ? hooks_.getLocalPlugins() : std::vector<LocalPluginInfo>{};
        std::lock_guard<std::mutex> lock(stateMutex_);
        receipts_ = Catalog::LoadAllReceipts(hooks_.dataRoot);
        std::optional<InstallReceipt> rec;
        if (auto rit = receipts_.find(pkgId); rit != receipts_.end()) rec = rit->second;

        Staging::StagedOpSummary staged;
        std::string err;
        if (!Staging::StagePackageUninstall(
                hooks_.localRoot, pkgId, rec, fallbackDll, staged, err,
                hooks_.dataRoot, receipts_, catalog_, localPlugins, force)) {
            return CmdResult::Err("failed", err);
        }
        RefreshHostBannerLocked();
        stateDirty_.store(true, std::memory_order_release);
        return CmdResult::Ok(json({{"txId", staged.txId}, {"packageId", pkgId}}).dump());
    }
    if (method == "package.setEnabled") {
        const std::string dllFilename = params.value("dllFilename", "");
        if (!params.contains("enabled") || !params["enabled"].is_boolean() || dllFilename.empty()) {
            return CmdResult::Err("invalid_params", "dllFilename and enabled boolean are required");
        }
        const bool enabled = params["enabled"].get<bool>();
        if (!hooks_.setPluginEnabled) {
            return CmdResult::Err("unavailable", "Host plugin-management service unavailable");
        }
        std::string err;
        if (!hooks_.setPluginEnabled(dllFilename, enabled, err)) {
            return CmdResult::Err("failed", err.empty() ? "Failed toggling plugin" : err);
        }
        stateDirty_.store(true, std::memory_order_release);
        return CmdResult::Ok(json({{"dllFilename", dllFilename}, {"enabled", enabled}}).dump());
    }
    if (method == "package.setPreferences") {
        const std::string pkgId = params.value("packageId", "");
        if (pkgId.empty()) return CmdResult::Err("invalid_params", "packageId is required");
        std::lock_guard<std::mutex> lock(stateMutex_);
        const auto it = receipts_.find(pkgId);
        auto pref = Catalog::GetPackagePreference(config_, pkgId, it == receipts_.end() ? nullptr : &it->second);
        if (params.contains("channel") && params["channel"].is_string()) {
            pref.channel = ChannelFromString(params["channel"].get<std::string>());
        }
        if (params.contains("pinnedVersion") && params["pinnedVersion"].is_string()) {
            pref.pinnedVersion = params["pinnedVersion"].get<std::string>();
        }
        if (params.contains("autoStageOptOut") && params["autoStageOptOut"].is_boolean()) {
            pref.autoStageOptOut = params["autoStageOptOut"].get<bool>();
        }
        config_.packagePrefs.insert_or_assign(pkgId, std::move(pref));
        std::string err;
        if (!Catalog::SaveConfig(hooks_.dataRoot, config_, err)) {
            return CmdResult::Err("io_error", err);
        }
        stateDirty_.store(true, std::memory_order_release);
        return CmdResult::Ok();
    }
    if (method == "package.switchOrigin") {
        const std::string pkgId = params.value("packageId", "");
        const std::string feedId = params.value("feedId", "");
        const std::string tierStr = params.value("tier", "");
        const std::string originUrl = params.value("sourceUrl", "");
        if (pkgId.empty() || feedId.empty()) {
            return CmdResult::Err("invalid_params", "packageId and feedId are required");
        }
        std::lock_guard<std::mutex> lock(stateMutex_);
        receipts_ = Catalog::LoadAllReceipts(hooks_.dataRoot);
        auto rit = receipts_.find(pkgId);
        if (rit == receipts_.end()) {
            return CmdResult::Err("not_found", "No existing install receipt for " + pkgId);
        }
        rit->second.originTier = TrustTierFromString(tierStr);
        rit->second.originFeedId = feedId;
        rit->second.originUrl = originUrl;
        std::string err;
        if (!Catalog::SaveReceipt(hooks_.dataRoot, rit->second, err)) {
            return CmdResult::Err("io_error", err);
        }
        stateDirty_.store(true, std::memory_order_release);
        return CmdResult::Ok(SerializeReceipt(rit->second).dump());
    }
    if (method == "updates.stageAllOfficial") {
        static std::atomic<uint64_t> jobSeq{1};
        const std::string jobId = "autostage-" + std::to_string(jobSeq.fetch_add(1));
        EnqueueJob(jobId, "updates.stageAllOfficial", [this](std::string& outMsg, bool& outOk) {
            HostBuildSnapshot hostInfo = hooks_.getHostBuildInfo ? hooks_.getHostBuildInfo() : HostBuildSnapshot{};
            const auto localPlugins = hooks_.getLocalPlugins ? hooks_.getLocalPlugins() : std::vector<LocalPluginInfo>{};
            MarketConfig cfgCopy;
            std::vector<CatalogEntry> catCopy;
            {
                std::lock_guard<std::mutex> lock(stateMutex_);
                cfgCopy = config_;
                cfgCopy.autoStageOfficial = true; // explicit trigger always runs
                catCopy = catalog_;
            }
            const auto receipts = Catalog::LoadAllReceipts(hooks_.dataRoot);
            const auto res = Staging::RunAutoStageOfficial(
                transport_, cfgCopy, hooks_.localRoot, hooks_.dataRoot, catCopy, receipts, hostInfo, localPlugins);
            {
                std::lock_guard<std::mutex> lock(stateMutex_);
                RefreshHostBannerLocked();
            }
            outOk = res.errors.empty();
            outMsg = "Staged " + std::to_string(res.newlyStaged.size()) + " official update(s)";
            if (!res.errors.empty()) outMsg += " (with errors: " + res.errors.front() + ")";
        });
        return CmdResult::Ok(json({{"jobId", jobId}, {"started", true}}).dump());
    }
    if (method == "updates.armOnExit") {
        if (!params.contains("armed") || !params["armed"].is_boolean()) {
            return CmdResult::Err("invalid_params", "armed boolean is required");
        }
        const bool armed = params["armed"].get<bool>();
        if (!hooks_.armUpdaterOnExit) {
            return CmdResult::Err("unavailable", "Host updater arming unavailable");
        }
        hooks_.armUpdaterOnExit(armed);
        stateDirty_.store(true, std::memory_order_release);
        return CmdResult::Ok(json({{"armed", armed}}).dump());
    }
    if (method == "updates.applyNow") {
        if (!hooks_.requestExitAndApplyUpdates) {
            return CmdResult::Err("unavailable", "Host requestExitAndApplyUpdates unavailable");
        }
        const bool launchUpdater = params.value("launchUpdaterOnExit", true);
        if (!hooks_.requestExitAndApplyUpdates(launchUpdater)) {
            return CmdResult::Err("failed", "Host declined exit-and-apply request");
        }
        return CmdResult::Ok(json({{"exiting", true}}).dump());
    }
    if (method == "updates.cancelStaged") {
        const std::string txId = params.value("txId", "");
        std::string err;
        if (!Staging::CancelStagedOperation(hooks_.localRoot, txId, err)) {
            return CmdResult::Err("io_error", err);
        }
        {
            std::lock_guard<std::mutex> lock(stateMutex_);
            RefreshHostBannerLocked();
        }
        stateDirty_.store(true, std::memory_order_release);
        return CmdResult::Ok();
    }
    if (method == "feeds.list") {
        std::lock_guard<std::mutex> lock(stateMutex_);
        json arr = json::array();
        for (const auto& f : config_.customFeeds) {
            arr.push_back({
                {"id", f.id}, {"name", f.name}, {"url", f.url},
                {"enabled", f.enabled}, {"expectedSha256", f.expectedSha256},
                {"lastFetchedUtc", f.lastFetchedUtc}, {"lastError", f.lastError}
            });
        }
        return CmdResult::Ok(json({{"feeds", std::move(arr)}}).dump());
    }
    if (method == "feeds.add") {
        const std::string id = params.value("id", "");
        const std::string name = params.value("name", id);
        const std::string url = params.value("url", "");
        if (!Utils::IsValidPluginId(id) ||
            (!Utils::StartsWithAsciiIgnoreCase(url, "https://") &&
             !Utils::StartsWithAsciiIgnoreCase(url, "http://"))) {
            return CmdResult::Err("invalid_params", "Valid feed id and http(s):// url are required");
        }
        std::lock_guard<std::mutex> lock(stateMutex_);
        for (const auto& f : config_.customFeeds) {
            if (f.id == id) return CmdResult::Err("conflict", "Feed id already exists: " + id);
        }
        CustomFeedSubscription sub;
        sub.id = id;
        sub.name = name;
        sub.url = url;
        sub.enabled = params.value("enabled", true);
        sub.expectedSha256 = params.value("expectedSha256", "");
        config_.customFeeds.push_back(std::move(sub));
        std::string err;
        if (!Catalog::SaveConfig(hooks_.dataRoot, config_, err)) {
            return CmdResult::Err("io_error", err);
        }
        stateDirty_.store(true, std::memory_order_release);
        return CmdResult::Ok();
    }
    if (method == "feeds.update") {
        const std::string id = params.value("id", "");
        if (id.empty()) return CmdResult::Err("invalid_params", "id is required");
        std::lock_guard<std::mutex> lock(stateMutex_);
        bool found = false;
        for (auto& f : config_.customFeeds) {
            if (f.id == id) {
                if (params.contains("name") && params["name"].is_string()) f.name = params["name"].get<std::string>();
                if (params.contains("url") && params["url"].is_string()) f.url = params["url"].get<std::string>();
                if (params.contains("enabled") && params["enabled"].is_boolean()) f.enabled = params["enabled"].get<bool>();
                if (params.contains("expectedSha256") && params["expectedSha256"].is_string()) {
                    f.expectedSha256 = params["expectedSha256"].get<std::string>();
                }
                found = true;
                break;
            }
        }
        if (!found) return CmdResult::Err("not_found", "Feed not found: " + id);
        std::string err;
        if (!Catalog::SaveConfig(hooks_.dataRoot, config_, err)) {
            return CmdResult::Err("io_error", err);
        }
        stateDirty_.store(true, std::memory_order_release);
        return CmdResult::Ok();
    }
    if (method == "feeds.remove") {
        const std::string id = params.value("id", "");
        if (id.empty()) return CmdResult::Err("invalid_params", "id is required");
        std::lock_guard<std::mutex> lock(stateMutex_);
        const size_t before = config_.customFeeds.size();
        config_.customFeeds.erase(
            std::remove_if(config_.customFeeds.begin(), config_.customFeeds.end(),
                [&](const CustomFeedSubscription& f) { return f.id == id; }),
            config_.customFeeds.end());
        if (config_.customFeeds.size() == before) {
            return CmdResult::Err("not_found", "Feed not found: " + id);
        }
        std::string err;
        if (!Catalog::SaveConfig(hooks_.dataRoot, config_, err)) {
            return CmdResult::Err("io_error", err);
        }
        stateDirty_.store(true, std::memory_order_release);
        return CmdResult::Ok();
    }
    if (method == "settings.update") {
        std::lock_guard<std::mutex> lock(stateMutex_);
        if (params.contains("proxyMode") && params["proxyMode"].is_string()) {
            config_.proxyMode = ProxyModeFromString(params["proxyMode"].get<std::string>());
        }
        if (params.contains("proxyHost") && params["proxyHost"].is_string()) {
            config_.proxyHost = params["proxyHost"].get<std::string>();
        }
        if (params.contains("proxyPort") && params["proxyPort"].is_number_unsigned()) {
            const uint32_t p = params["proxyPort"].get<uint32_t>();
            if (p <= 65535u) config_.proxyPort = static_cast<uint16_t>(p);
        }
        if (params.contains("chinaMirrorEnabled") && params["chinaMirrorEnabled"].is_boolean()) {
            config_.chinaMirrorEnabled = params["chinaMirrorEnabled"].get<bool>();
        }
        if (params.contains("mirrorPrefix") && params["mirrorPrefix"].is_string()) {
            config_.mirrorPrefix = params["mirrorPrefix"].get<std::string>();
        }
        if (params.contains("githubPat") && params["githubPat"].is_string()) {
            config_.githubPat = params["githubPat"].get<std::string>();
        }
        if (params.value("clearGithubPat", false)) {
            config_.githubPat.clear();
        }
        if (params.contains("autoStageOfficial") && params["autoStageOfficial"].is_boolean()) {
            config_.autoStageOfficial = params["autoStageOfficial"].get<bool>();
        }
        if (params.contains("includeGithubDiscovered") && params["includeGithubDiscovered"].is_boolean()) {
            config_.includeGithubDiscovered = params["includeGithubDiscovered"].get<bool>();
        }
        if (params.contains("resultTypes") && params["resultTypes"].is_object()) {
            const auto& rt = params["resultTypes"];
            if (rt.contains("reviewed") && rt["reviewed"].is_boolean()) {
                config_.showReviewedPlugins = rt["reviewed"].get<bool>();
            }
            if (rt.contains("unreviewedPlugin") && rt["unreviewedPlugin"].is_boolean()) {
                config_.showUnreviewedPlugins = rt["unreviewedPlugin"].get<bool>();
            }
            if (rt.contains("potentialCompatible") && rt["potentialCompatible"].is_boolean()) {
                config_.showPotentialCompatible = rt["potentialCompatible"].get<bool>();
            }
            if (rt.contains("otherMod") && rt["otherMod"].is_boolean()) {
                config_.showOtherMods = rt["otherMod"].get<bool>();
            }
            config_.includeGithubDiscovered =
                config_.showUnreviewedPlugins || config_.showPotentialCompatible || config_.showOtherMods;
        }
        if (params.contains("defaultChannel") && params["defaultChannel"].is_string()) {
            config_.defaultChannel = ChannelFromString(params["defaultChannel"].get<std::string>());
        }
        std::string err;
        if (!Catalog::SaveConfig(hooks_.dataRoot, config_, err)) {
            return CmdResult::Err("io_error", err);
        }
        stateDirty_.store(true, std::memory_order_release);
        return CmdResult::Ok();
    }
    if (method == "link.open") {
        const std::string url = params.value("url", "");
        if (!Utils::StartsWithAsciiIgnoreCase(url, "https://") &&
            !Utils::StartsWithAsciiIgnoreCase(url, "http://")) {
            return CmdResult::Err("invalid_params", "Only http(s):// URLs may be opened");
        }
        if (!hooks_.openExternalUrl) return CmdResult::Err("unavailable", "External URL handler unavailable");
        std::string err;
        if (!hooks_.openExternalUrl(url, err)) return CmdResult::Err("failed", err);
        return CmdResult::Ok();
    }

    return CmdResult::Err("unknown_method", "Unknown method: " + method);
}

void Bridge::Tick() {
    std::vector<PendingJobNotice> notices;
    std::vector<PendingDetailEvent> detailEvents;
    {
        std::lock_guard<std::mutex> lock(stateMutex_);
        notices = std::move(pendingNotices_);
        pendingNotices_.clear();
        detailEvents = std::move(pendingDetailEvents_);
        pendingDetailEvents_.clear();
    }
    for (const auto& n : notices) {
        Emit("job.completed", json({
            {"jobId", n.jobId},
            {"kind", n.kind},
            {"ok", n.ok},
            {"message", n.message}
        }).dump());
    }
    for (const auto& de : detailEvents) {
        Emit(de.eventName, de.payloadJson);
    }

    if (!visible_ && !baselinePending_ && !stateDirty_.load(std::memory_order_acquire)) {
        return;
    }

    const bool baseline = baselinePending_;
    baselinePending_ = false;
    const bool dirty = stateDirty_.exchange(false, std::memory_order_acq_rel);

    const std::string appJson = BuildAppearanceJson();
    if (baseline || appJson != lastAppearanceJson_) {
        lastAppearanceJson_ = appJson;
        Emit("appearance.changed", appJson);
    }

    const std::string curLang = ResolveHostLanguage();
    const bool langChanged = (!lastHostLanguage_.empty() && curLang != lastHostLanguage_);
    if (baseline || langChanged) {
        lastHostLanguage_ = curLang;
        Emit("language.changed", json({{"language", curLang}}).dump());
    }

    if (baseline || dirty || langChanged) {
        const std::string stateJson = BuildSnapshotJson();
        if (baseline || stateJson != lastStateJson_) {
            lastStateJson_ = stateJson;
            Emit("state.changed", stateJson);
        }
    }
}

} // namespace GakuMarket::WebPanel
