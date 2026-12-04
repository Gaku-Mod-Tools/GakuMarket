// SPDX-License-Identifier: MIT
#pragma once

#include "../include/GakuWebPanel.h"
#include "MarketCatalog.hpp"
#include "MarketNetwork.hpp"
#include "MarketStaging.hpp"
#include "MarketTypes.hpp"

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <filesystem>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

namespace GakuMarket::WebPanel {

struct AppearanceInfo {
    int theme{0};
    float uiScale{1.0f};
};

struct HostHooks {
    std::function<std::wstring()> assetsDir;
    std::function<AppearanceInfo()> appearance;
    std::function<std::string()> language;
    std::function<HostBuildSnapshot()> getHostBuildInfo;
    std::function<std::vector<LocalPluginInfo>()> getLocalPlugins;
    std::function<bool(const std::string& dllFilename, bool enabled, std::string& outError)> setPluginEnabled;
    std::function<void(uint32_t pendingCount, bool requiresCoreUpdater, const std::string& summary)> setPendingUpdateBanner;
    std::function<bool(bool armed)> armUpdaterOnExit;
    std::function<bool(bool launchUpdaterOnExit)> requestExitAndApplyUpdates;
    std::function<bool(const std::string& url, std::string& outError)> openExternalUrl;
    std::filesystem::path localRoot;
    std::filesystem::path dataRoot;
    std::string pluginVersion{"1.0.0"};
};

struct CmdResult {
    bool ok{true};
    std::string body{"{}"};
    std::string code;
    std::string message;
    std::string details;

    static CmdResult Ok(std::string b = "{}") {
        CmdResult r;
        r.body = std::move(b);
        return r;
    }
    static CmdResult Err(std::string c, std::string m, std::string d = "") {
        CmdResult r;
        r.ok = false;
        r.code = std::move(c);
        r.message = std::move(m);
        r.details = std::move(d);
        return r;
    }
};

inline constexpr const char* kSupportedMethods[] = {
    "bridge.hello",
    "bridge.ping",
    "appearance.get",
    "shell.setTextInputActive",
    "state.get",
    "catalog.refresh",
    "catalog.getDetail",
    "catalog.cancelDetail",
    "package.planInstall",
    "package.install",
    "package.uninstall",
    "package.setEnabled",
    "package.setPreferences",
    "package.switchOrigin",
    "updates.stageAllOfficial",
    "updates.armOnExit",
    "updates.applyNow",
    "updates.cancelStaged",
    "feeds.list",
    "feeds.add",
    "feeds.update",
    "feeds.remove",
    "settings.update",
    "link.open",
};

class Bridge {
public:
    Bridge(Network::IHttpTransport& transport, HostHooks hooks, bool syncWorkerForTest = false);
    ~Bridge();

    Bridge(const Bridge&) = delete;
    Bridge& operator=(const Bridge&) = delete;

    uint64_t SessionId() const noexcept { return sessionId_; }
    bool Closed() const noexcept { return closed_.load(std::memory_order_acquire); }
    bool TextInputActive() const noexcept { return textInputActive_.load(std::memory_order_acquire); }

    GakuStatus GetAssets(GakuWebPanelAssetsV1* output);
    void OnShow();
    void OnHide();
    void SetEventSink(GakuWebPanelEventSink sink, void* userData);
    GakuStatus HandleMessage(
        const char* requestJson,
        uint32_t responseCapacity,
        char* responseJson,
        uint32_t* requiredBytes);
    void OnUiTick();
    void OnShutdown();
    void Invalidate();

    // Direct helper for unit tests
    std::string HandleMessageForTest(const std::string& requestJson);

private:
    struct PendingJobNotice {
        std::string jobId;
        std::string kind;
        bool ok{true};
        std::string message;
    };

    struct PendingDetailEvent {
        std::string requestId;
        std::string eventName;
        std::string payloadJson;
    };

    static uint64_t NextSessionId();
    std::string DispatchRequest(const char* requestJson);
    CmdResult Dispatch(const std::string& method, const std::string& paramsJson);

    void StartWorkerIfNeeded();
    void StopWorker();
    void WorkerLoop();
    void EnqueueJob(const std::string& jobId, const std::string& kind, std::function<void(std::string& outMsg, bool& outOk)> fn);

    void StartDocWorkerIfNeeded();
    void StopDocWorker();
    void DocWorkerLoop();
    void CancelActiveDoc(const std::string& onlyRequestId = "");

    void RefreshHostBannerLocked();
    std::string ResolveHostLanguage() const;
    std::string BuildSnapshotJson();
    std::string BuildAppearanceJson() const;

    void Emit(const std::string& name, const std::string& payloadJson);
    void Tick();

    Network::IHttpTransport& transport_;
    HostHooks hooks_;
    bool syncWorkerForTest_{false};

    uint64_t sessionId_{0};
    uint64_t seq_{0};
    std::atomic<bool> closed_{false};
    std::atomic<bool> textInputActive_{false};
    bool visible_{false};
    bool baselinePending_{true};
    std::atomic<bool> stateDirty_{false};

    mutable std::mutex sinkMutex_;
    GakuWebPanelEventSink sink_{nullptr};
    void* sinkUserData_{nullptr};
    std::wstring assetsDirCache_;

    mutable std::mutex stateMutex_;
    MarketConfig config_;
    std::vector<CatalogEntry> catalog_;
    std::map<std::string, InstallReceipt> receipts_;
    std::vector<AutoStageHistoryEntry> autoStageHistory_;
    std::string snapshotGeneratedAtUtc_;
    bool snapshotStale_{false};
    bool usedLiveGithubScan_{false};
    std::vector<std::string> catalogWarnings_;
    bool busy_{false};
    std::string activeJobKind_;
    std::vector<PendingJobNotice> pendingNotices_;
    std::optional<PendingJobNotice> lastJobNotice_;
    std::vector<PendingDetailEvent> pendingDetailEvents_;

    std::string lastStateJson_;
    std::string lastAppearanceJson_;
    std::string lastHostLanguage_;

    std::mutex workerMutex_;
    std::condition_variable workerCv_;
    bool workerStop_{false};
    std::deque<std::function<void()>> workerQueue_;
    std::thread workerThread_;

    std::mutex docMutex_;
    std::condition_variable docCv_;
    bool docStop_{false};
    std::deque<std::function<void()>> docQueue_;
    std::thread docThread_;
    std::shared_ptr<Network::CancelToken> activeDocCancel_;
    std::string activeDocRequestId_;
};

} // namespace GakuMarket::WebPanel
