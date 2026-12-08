// SPDX-License-Identifier: MIT
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif

#include "../include/GakuLanguage.h"
#include "../include/GakuPaths.h"
#include "../include/GakuPlugin.h"
#include "../include/GakuPluginManagement.h"
#include "../include/GakuPluginMetadata.h"
#include "../include/GakuWebPanel.h"
#include "../include/GakuAutoToolsRegistry.h"
#include "MarketNetwork.hpp"
#include "MarketStaging.hpp"
#include "MarketUtils.hpp"
#include "MarketWebPanel.hpp"

#include <nlohmann/json.hpp>

#include <windows.h>
#include <shellapi.h>

#include <cstdio>
#include <cstddef>
#include <cstring>
#include <filesystem>
#include <memory>
#include <string>

#pragma comment(lib, "winhttp.lib")
#pragma comment(lib, "bcrypt.lib")
#pragma comment(lib, "ole32.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "user32.lib")
#pragma comment(lib, "version.lib")

namespace {

std::string NormalizePeVersionString(std::wstring_view rawW) {
    std::string s = GakuMarket::Utils::TrimAscii(GakuMarket::Utils::WideToUtf8(rawW));
    if (s.empty()) return {};
    if (s.front() == 'v' || s.front() == 'V') {
        s.erase(s.begin());
    }
    if (s.find(',') != std::string::npos) {
        std::string normalized;
        for (char ch : s) {
            if (ch == ',') normalized.push_back('.');
            else if (ch != ' ') normalized.push_back(ch);
        }
        s = std::move(normalized);
    }
    return s;
}

std::string ReadPeFileVersion(const std::filesystem::path& dllPath) {
    if (dllPath.empty()) return {};
    std::error_code ec;
    if (!std::filesystem::is_regular_file(dllPath, ec)) return {};

    DWORD dummy = 0;
    const DWORD size = GetFileVersionInfoSizeW(dllPath.c_str(), &dummy);
    if (size == 0) return {};

    std::vector<uint8_t> buf(size);
    if (!GetFileVersionInfoW(dllPath.c_str(), 0, size, buf.data())) return {};

    LPVOID trPtr = nullptr;
    UINT trLen = 0;
    if (VerQueryValueW(buf.data(), L"\\VarFileInfo\\Translation", &trPtr, &trLen) &&
        trPtr && trLen >= 4) {
        const auto* words = static_cast<const WORD*>(trPtr);
        for (const wchar_t* field : {L"ProductVersion", L"FileVersion"}) {
            wchar_t subBlock[96]{};
            std::swprintf(subBlock, std::size(subBlock), L"\\StringFileInfo\\%04x%04x\\%s",
                static_cast<unsigned>(words[0]), static_cast<unsigned>(words[1]), field);
            LPVOID valPtr = nullptr;
            UINT valLen = 0;
            if (VerQueryValueW(buf.data(), subBlock, &valPtr, &valLen) && valPtr && valLen > 0) {
                std::string ver = NormalizePeVersionString(static_cast<const wchar_t*>(valPtr));
                if (!ver.empty()) return ver;
            }
        }
    }

    LPVOID fixedPtr = nullptr;
    UINT fixedLen = 0;
    if (VerQueryValueW(buf.data(), L"\\", &fixedPtr, &fixedLen) &&
        fixedPtr && fixedLen >= sizeof(VS_FIXEDFILEINFO)) {
        const auto* ffi = static_cast<const VS_FIXEDFILEINFO*>(fixedPtr);
        const uint32_t major = HIWORD(ffi->dwFileVersionMS);
        const uint32_t minor = LOWORD(ffi->dwFileVersionMS);
        const uint32_t build = HIWORD(ffi->dwFileVersionLS);
        const uint32_t rev = LOWORD(ffi->dwFileVersionLS);
        if (major != 0 || minor != 0 || build != 0 || rev != 0) {
            if (rev == 0) {
                return std::to_string(major) + "." + std::to_string(minor) + "." + std::to_string(build);
            }
            return std::to_string(major) + "." + std::to_string(minor) + "." +
                std::to_string(build) + "." + std::to_string(rev);
        }
    }
    return {};
}

void PopulateRuntimeAndPeMetadata(
    const std::filesystem::path& pluginsRoot,
    GakuMarket::LocalPluginInfo& item) {
    item.versionSource = item.version.empty() ? "unknown" : "plugin-abi";
    if (pluginsRoot.empty() || item.dllFilename.empty()) return;

    const auto dllPath = pluginsRoot / GakuMarket::Utils::Utf8ToWide(item.dllFilename);
    item.peFileVersion = ReadPeFileVersion(dllPath);
    if (item.version.empty() && !item.peFileVersion.empty()) {
        item.version = item.peFileVersion;
        item.versionSource = "pe-resource";
    }

    // Query GakuPlugin_QueryMetadata ONLY on modules already mapped in this process
    // (never LoadLibrary an unactivated/manual DLL here).
    HMODULE mod = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, dllPath.c_str(), &mod) || !mod) {
        GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            GakuMarket::Utils::Utf8ToWide(item.dllFilename).c_str(), &mod);
    }
    if (!mod) return;

    const auto fnQueryMeta = reinterpret_cast<FnGakuPlugin_QueryMetadata>(
        GetProcAddress(mod, "GakuPlugin_QueryMetadata"));
    if (!fnQueryMeta) return;

    GakuPluginMetadataV1 meta{};
    meta.abiVersion = GAKU_METADATA_ABI_VERSION;
    meta.structSize = sizeof(meta);
    if (fnQueryMeta(GAKU_METADATA_ABI_VERSION, sizeof(meta), &meta) != GAKU_OK) return;
    if (meta.structSize < GAKU_METADATA_V1_BASE_SIZE) return;

    if (meta.repositoryUrl && meta.repositoryUrl[0]) {
        item.runtimeRepositoryUrl = meta.repositoryUrl;
    }
    if (meta.releaseUrl && meta.releaseUrl[0]) {
        item.runtimeReleaseUrl = meta.releaseUrl;
    }
    if (meta.maintainers && meta.maintainerCount > 0 && meta.maintainerCount <= 64) {
        for (uint32_t m = 0; m < meta.maintainerCount; ++m) {
            if (meta.maintainers[m] && meta.maintainers[m][0]) {
                item.runtimeMaintainers.emplace_back(meta.maintainers[m]);
            }
        }
    }
    if (!item.revision.has_value() &&
        meta.structSize >= offsetof(GakuPluginMetadataV1, revision) + sizeof(uint32_t) &&
        meta.hasRevision != 0u) {
        item.revision = meta.revision;
    }
}

void ModuleAnchor() {}

std::wstring GetModuleDirectory() {
    HMODULE mod = nullptr;
    if (!GetModuleHandleExW(
            GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&ModuleAnchor), &mod) || !mod) {
        return {};
    }
    wchar_t buffer[32768]{};
    const DWORD len = GetModuleFileNameW(mod, buffer, static_cast<DWORD>(std::size(buffer)));
    if (!len || len >= std::size(buffer)) return {};
    return std::filesystem::path(buffer, buffer + len).parent_path().wstring();
}

struct PluginContext {
    GakuHostApi host{};
    GakuLogService log{};
    GakuRuntimeService runtime{};
    GakuAppearanceService appearance{};
    GakuLanguageServiceV1 languageService{};
    bool hasLanguageService{false};
    GakuPathsV1 paths{};
    bool hasPaths{false};
    GakuPluginManagementServiceV1 mgmt{};
    bool hasMgmt{false};

    std::filesystem::path localRoot;
    std::filesystem::path dataRoot;
    std::wstring assetsDir;

    GakuMarket::Network::WinHttpTransport transport;
    std::unique_ptr<GakuMarket::WebPanel::Bridge> webBridge;
    GakuWebPanelServiceV1 webPanelService{};
    GakuAutoToolsRegistryV1 autoToolsRegistry{};
    bool hasAutoTools{false};

    void Log(GakuLogLevel level, const char* message) const {
        if (log.write && message) {
            log.write(log.context, level, message);
        }
    }
};

GakuStatus ApiWebGetAssets(void* context, GakuWebPanelAssetsV1* output) {
    auto* bridge = static_cast<GakuMarket::WebPanel::Bridge*>(context);
    return bridge ? bridge->GetAssets(output) : GAKU_E_INVALID_ARGUMENT;
}

void ApiWebOnShow(void* context) {
    if (auto* bridge = static_cast<GakuMarket::WebPanel::Bridge*>(context)) bridge->OnShow();
}

void ApiWebOnHide(void* context) {
    if (auto* bridge = static_cast<GakuMarket::WebPanel::Bridge*>(context)) bridge->OnHide();
}

void ApiWebOnUiTick(void* context) {
    if (auto* bridge = static_cast<GakuMarket::WebPanel::Bridge*>(context)) bridge->OnUiTick();
}

void ApiWebSetEventSink(void* context, GakuWebPanelEventSink sink, void* userData) {
    if (auto* bridge = static_cast<GakuMarket::WebPanel::Bridge*>(context)) {
        bridge->SetEventSink(sink, userData);
    }
}

GakuStatus ApiWebHandleMessage(
    void* context,
    const char* requestJson,
    uint32_t responseCapacity,
    char* responseJson,
    uint32_t* requiredBytes) {
    auto* bridge = static_cast<GakuMarket::WebPanel::Bridge*>(context);
    return bridge
        ? bridge->HandleMessage(requestJson, responseCapacity, responseJson, requiredBytes)
        : GAKU_E_INVALID_ARGUMENT;
}

GakuStatus ApiMarketRpcInvoke(
    void* userData,
    const char* argsJson,
    uint32_t responseCapacity,
    char* responseJson,
    uint32_t* requiredBytes) {
    auto* ctx = static_cast<PluginContext*>(userData);
    if (!ctx || !ctx->webBridge) return GAKU_E_UNAVAILABLE;

    std::string method = "state.get";
    nlohmann::json params = nlohmann::json::object();
    if (argsJson && argsJson[0]) {
        try {
            const auto args = nlohmann::json::parse(argsJson);
            if (args.is_object()) {
                if (args.contains("method") && args["method"].is_string()) {
                    method = args["method"].get<std::string>();
                }
                if (args.contains("params") && args["params"].is_object()) {
                    params = args["params"];
                }
            }
        } catch (...) {
            return GAKU_E_INVALID_ARGUMENT;
        }
    }
    const nlohmann::json req = {
        {"v", 1},
        {"type", "request"},
        {"id", 1},
        {"method", method},
        {"params", std::move(params)},
    };
    const std::string reqDump = req.dump();
    return ctx->webBridge->HandleMessage(reqDump.c_str(), responseCapacity, responseJson, requiredBytes);
}

void ApiWebOnShutdown(void* context) {
    if (auto* bridge = static_cast<GakuMarket::WebPanel::Bridge*>(context)) bridge->OnShutdown();
}

GakuStatus Activate(const GakuHostApi* host, void** pluginState) {
    if (!host || !pluginState || !host->queryService || !host->registerService) {
        return GAKU_E_INVALID_ARGUMENT;
    }

    auto ctx = std::make_unique<PluginContext>();
    ctx->host = *host;

    host->queryService(host->hostContext, GAKU_SERVICE_LOG,
        GAKU_SERVICE_VERSION, sizeof(ctx->log), &ctx->log);
    host->queryService(host->hostContext, GAKU_SERVICE_RUNTIME,
        GAKU_SERVICE_VERSION, sizeof(ctx->runtime), &ctx->runtime);
    host->queryService(host->hostContext, GAKU_SERVICE_APPEARANCE,
        GAKU_SERVICE_VERSION, sizeof(ctx->appearance), &ctx->appearance);

    if (host->queryService(host->hostContext, GAKU_SERVICE_LANGUAGE,
            GAKU_LANGUAGE_VERSION, sizeof(ctx->languageService), &ctx->languageService) == GAKU_OK &&
        ctx->languageService.getLanguage) {
        ctx->hasLanguageService = true;
    }

    if (host->queryService(host->hostContext, GAKU_SERVICE_PATHS,
            GAKU_PATHS_VERSION, sizeof(ctx->paths), &ctx->paths) == GAKU_OK &&
        ctx->paths.getRoot && ctx->paths.ensureRoot) {
        ctx->hasPaths = true;
    }

    if (host->queryService(host->hostContext, GAKU_SERVICE_PLUGIN_MANAGEMENT,
            GAKU_PLUGIN_MANAGEMENT_VERSION, sizeof(ctx->mgmt), &ctx->mgmt) == GAKU_OK &&
        ctx->mgmt.getHostBuildInfo) {
        ctx->hasMgmt = true;
    }

    if (ctx->runtime.localRoot && ctx->runtime.localRoot[0]) {
        ctx->localRoot = std::filesystem::path(ctx->runtime.localRoot);
    }
    if (ctx->hasMgmt && ctx->localRoot.empty()) {
        GakuHostBuildInfoV1 info{};
        if (ctx->mgmt.getHostBuildInfo(sizeof(info), &info) == GAKU_OK && info.localRoot[0]) {
            ctx->localRoot = GakuMarket::Utils::Utf8ToWide(info.localRoot);
        }
    }
    if (ctx->localRoot.empty()) {
        const std::wstring dllDir = GetModuleDirectory();
        if (!dllDir.empty()) {
            ctx->localRoot = std::filesystem::path(dllDir).parent_path();
        }
    }

    if (ctx->hasPaths) {
        ctx->paths.ensureRoot(ctx->paths.context, GAKU_PATH_PLUGIN_DATA);
        wchar_t buf[1024]{};
        uint32_t req = 0;
        if (ctx->paths.getRoot(ctx->paths.context, GAKU_PATH_PLUGIN_DATA,
                buf, static_cast<uint32_t>(std::size(buf)), &req) == GAKU_OK && buf[0]) {
            ctx->dataRoot = std::filesystem::path(buf);
        }
    }
    if (ctx->dataRoot.empty()) {
        ctx->dataRoot = ctx->localRoot / L"PluginData" / L"gaku.market";
    }
    std::error_code ec;
    std::filesystem::create_directories(ctx->dataRoot / L"receipts", ec);
    std::filesystem::create_directories(ctx->dataRoot / L"feeds-cache", ec);
    std::filesystem::create_directories(ctx->dataRoot / L"manifests", ec);

    const std::wstring dllDir = GetModuleDirectory();
    if (!dllDir.empty()) {
        ctx->assetsDir = (std::filesystem::path(dllDir) / L"GakuMarket.UI").wstring();
    } else {
        ctx->assetsDir = (std::filesystem::current_path() / L"GakuMarket.UI").wstring();
    }

    PluginContext* rawCtx = ctx.get();
    GakuMarket::WebPanel::HostHooks hooks;
    hooks.pluginVersion = "1.0.1";
    hooks.localRoot = ctx->localRoot;
    hooks.dataRoot = ctx->dataRoot;
    hooks.assetsDir = [rawCtx]() { return rawCtx->assetsDir; };
    hooks.appearance = [rawCtx]() {
        GakuMarket::WebPanel::AppearanceInfo info;
        if (rawCtx->appearance.getAppearance) {
            GakuUiAppearanceV1 data{};
            if (rawCtx->appearance.getAppearance(sizeof(data), &data) == GAKU_OK) {
                info.theme = static_cast<int>(data.theme);
                info.uiScale = data.uiScale;
            }
        }
        return info;
    };
    hooks.language = [rawCtx]() -> std::string {
        if (rawCtx->hasLanguageService && rawCtx->languageService.getLanguage) {
            GakuUiLanguageV1 data{};
            data.abiVersion = GAKU_LANGUAGE_VERSION;
            data.structSize = sizeof(data);
            if (rawCtx->languageService.getLanguage(sizeof(data), &data) == GAKU_OK) {
                switch (data.language) {
                case GAKU_LANGUAGE_ENGLISH: return "en";
                case GAKU_LANGUAGE_SIMPLIFIED_CHINESE: return "zh-CN";
                case GAKU_LANGUAGE_TRADITIONAL_CHINESE: return "zh-TW";
                case GAKU_LANGUAGE_JAPANESE: return "ja";
                default: break;
                }
            }
        }
        return {};
    };
    hooks.getHostBuildInfo = [rawCtx]() {
        GakuMarket::HostBuildSnapshot snap;
        if (rawCtx->hasMgmt && rawCtx->mgmt.getHostBuildInfo) {
            GakuHostBuildInfoV1 info{};
            if (rawCtx->mgmt.getHostBuildInfo(sizeof(info), &info) == GAKU_OK) {
                snap.loaderVersion = info.loaderVersion;
                snap.pluginAbiVersion = info.pluginAbiVersion;
                snap.updaterPresent = (info.updaterPresent != 0);
                snap.pendingUpdateCount = info.pendingUpdateCount;
                snap.updaterArmedOnExit = (info.updaterArmedOnExit != 0);
                snap.gameRoot = info.gameRoot;
                snap.localRoot = info.localRoot;
                snap.pluginsRoot = info.pluginsRoot;
                snap.stagingRoot = info.stagingRoot;
                snap.updaterPath = info.updaterPath;
            }
        }
        return snap;
    };
    hooks.getLocalPlugins = [rawCtx]() {
        std::vector<GakuMarket::LocalPluginInfo> out;
        if (!rawCtx->hasMgmt || !rawCtx->mgmt.getPluginFileCount || !rawCtx->mgmt.getPluginFileAt) {
            return out;
        }
        std::filesystem::path pluginsRoot = rawCtx->localRoot / L"plugins";
        if (rawCtx->mgmt.getHostBuildInfo) {
            GakuHostBuildInfoV1 hInfo{};
            if (rawCtx->mgmt.getHostBuildInfo(sizeof(hInfo), &hInfo) == GAKU_OK && hInfo.pluginsRoot[0]) {
                pluginsRoot = GakuMarket::Utils::Utf8ToWide(hInfo.pluginsRoot);
            }
        }
        uint32_t count = 0;
        if (rawCtx->mgmt.getPluginFileCount(&count) != GAKU_OK) return out;
        for (uint32_t i = 0; i < count; ++i) {
            GakuPluginFileEntryV1 ent{};
            if (rawCtx->mgmt.getPluginFileAt(i, sizeof(ent), &ent) == GAKU_OK) {
                GakuMarket::LocalPluginInfo item;
                item.dllFilename = ent.dllFilename;
                item.pluginId = ent.pluginId;
                item.name = ent.name;
                item.version = ent.version;
                item.subVersion = ent.subVersion;
                item.loadState = static_cast<uint32_t>(ent.state);
                item.configuredEnabled = (ent.flags & GAKU_PLUGIN_FILE_FLAG_CONFIGURED_ENABLED) != 0;
                item.isAuxiliary = (ent.flags & GAKU_PLUGIN_FILE_FLAG_AUXILIARY) != 0;
                item.isSystemPlugin = (ent.flags & GAKU_PLUGIN_FILE_FLAG_SYSTEM_PLUGIN) != 0;
                item.hasWebPanel = (ent.flags & GAKU_PLUGIN_FILE_FLAG_HAS_WEB_PANEL) != 0;
                item.hasImGuiPanel = (ent.flags & GAKU_PLUGIN_FILE_FLAG_HAS_IMGUI_PANEL) != 0;
                item.statusReason = ent.statusReason;
                if (ent.structSize >= offsetof(GakuPluginFileEntryV1, revision) + sizeof(uint32_t) &&
                    ent.hasRevision != 0u) {
                    item.revision = ent.revision;
                }
                PopulateRuntimeAndPeMetadata(pluginsRoot, item);
                out.push_back(std::move(item));
            }
        }
        return out;
    };
    hooks.setPluginEnabled = [rawCtx](const std::string& dllFilename, bool enabled, std::string& outError) -> bool {
        if (!rawCtx->hasMgmt || !rawCtx->mgmt.setPluginEnabled) {
            outError = "gakuloader.plugin-management unavailable";
            return false;
        }
        const GakuStatus st = rawCtx->mgmt.setPluginEnabled(dllFilename.c_str(), enabled ? 1u : 0u);
        if (st != GAKU_OK) {
            outError = "setPluginEnabled failed (status=" + std::to_string(st) + ")";
            return false;
        }
        return true;
    };
    hooks.setPendingUpdateBanner = [rawCtx](uint32_t pendingCount, bool requiresCore, const std::string& summary) {
        if (rawCtx->hasMgmt && rawCtx->mgmt.setPendingUpdateBanner) {
            rawCtx->mgmt.setPendingUpdateBanner(pendingCount, requiresCore ? 1u : 0u, summary.c_str());
        }
    };
    hooks.armUpdaterOnExit = [rawCtx](bool armed) -> bool {
        if (!rawCtx->hasMgmt || !rawCtx->mgmt.armUpdaterOnExit) return false;
        return rawCtx->mgmt.armUpdaterOnExit(armed ? 1u : 0u) == GAKU_OK;
    };
    hooks.requestExitAndApplyUpdates = [rawCtx](bool launchUpdater) -> bool {
        if (!rawCtx->hasMgmt || !rawCtx->mgmt.requestExitAndApplyUpdates) return false;
        return rawCtx->mgmt.requestExitAndApplyUpdates(launchUpdater ? 1u : 0u) == GAKU_OK;
    };
    hooks.openExternalUrl = [](const std::string& url, std::string& outError) -> bool {
        const std::wstring wUrl = GakuMarket::Utils::Utf8ToWide(url);
        if (wUrl.empty()) {
            outError = "Invalid URL";
            return false;
        }
        const auto rc = reinterpret_cast<INT_PTR>(
            ShellExecuteW(nullptr, L"open", wUrl.c_str(), nullptr, nullptr, SW_SHOWNORMAL));
        if (rc <= 32) {
            outError = "ShellExecuteW failed (code " + std::to_string(rc) + ")";
            return false;
        }
        return true;
    };

    ctx->webBridge = std::make_unique<GakuMarket::WebPanel::Bridge>(
        ctx->transport, std::move(hooks), false);

    ctx->webPanelService.abiVersion = GAKU_WEB_PANEL_VERSION;
    ctx->webPanelService.structSize = sizeof(GakuWebPanelServiceV1);
    ctx->webPanelService.context = ctx->webBridge.get();
    ctx->webPanelService.getAssets = &ApiWebGetAssets;
    ctx->webPanelService.onShow = &ApiWebOnShow;
    ctx->webPanelService.onHide = &ApiWebOnHide;
    ctx->webPanelService.onUiTick = &ApiWebOnUiTick;
    ctx->webPanelService.setEventSink = &ApiWebSetEventSink;
    ctx->webPanelService.handleMessage = &ApiWebHandleMessage;
    ctx->webPanelService.onShutdown = &ApiWebOnShutdown;

    const GakuStatus webReg = host->registerService(host->hostContext,
        "gaku.market" GAKU_WEB_PANEL_SERVICE_SUFFIX,
        sizeof(GakuWebPanelServiceV1), &ctx->webPanelService);
    if (webReg == GAKU_OK) {
        ctx->Log(GAKU_LOG_INFO, "[GakuMarket] Registered gaku.market.web-panel/v1");
    } else {
        ctx->Log(GAKU_LOG_WARNING, "[GakuMarket] Failed to register gaku.market.web-panel/v1");
    }

    if (host->queryService(host->hostContext, GAKU_SERVICE_AUTOTOOLS_REGISTRY,
            GAKU_AUTOTOOLS_REGISTRY_VERSION, sizeof(ctx->autoToolsRegistry), &ctx->autoToolsRegistry) == GAKU_OK &&
        ctx->autoToolsRegistry.registerTool) {
        ctx->hasAutoTools = true;
        GakuAutoToolsToolDescV1 tool{};
        tool.abiVersion = GAKU_AUTOTOOLS_REGISTRY_VERSION;
        tool.structSize = sizeof(tool);
        tool.ownerPluginId = "gaku.market";
        tool.name = "market.rpc";
        tool.description = "Invoke GakuMarket WebPanel JSON-RPC methods (state.get, catalog.refresh, catalog.getDetail, package.planInstall, package.install, host.requestExitAndApplyUpdates).";
        tool.inputSchemaJson = "{\"type\":\"object\",\"properties\":{\"method\":{\"type\":\"string\"},\"params\":{\"type\":\"object\"}},\"required\":[\"method\"]}";
        tool.executionThread = GAKU_AUTOTOOLS_THREAD_ANY;
        tool.invoke = &ApiMarketRpcInvoke;
        tool.userData = ctx.get();
        if (ctx->autoToolsRegistry.registerTool(ctx->autoToolsRegistry.context, &tool) == GAKU_OK) {
            ctx->Log(GAKU_LOG_INFO, "[GakuMarket] Registered market.rpc via gakuautotools.registry/v1");
        }
    }

    // Sync pending-updates banner on startup if deferred updates exist
    if (ctx->hasMgmt && ctx->mgmt.setPendingUpdateBanner) {
        const auto staged = GakuMarket::Staging::ReadPendingQueue(ctx->localRoot);
        if (!staged.empty()) {
            bool requiresCore = false;
            std::string summary;
            for (const auto& op : staged) {
                if (op.requiresCoreUpdater || op.kind == "loader") requiresCore = true;
                if (!summary.empty()) summary += ", ";
                summary += op.packageId;
            }
            ctx->mgmt.setPendingUpdateBanner(
                static_cast<uint32_t>(staged.size()), requiresCore ? 1u : 0u, summary.c_str());
            if (requiresCore && ctx->mgmt.armUpdaterOnExit) {
                ctx->mgmt.armUpdaterOnExit(1u);
            }
        }
    }

    ctx->Log(GAKU_LOG_INFO, "[GakuMarket] Activated.");
    *pluginState = ctx.release();
    return GAKU_OK;
}

void Shutdown(void* pluginState) {
    auto* ctx = static_cast<PluginContext*>(pluginState);
    if (!ctx) return;
    if (ctx->hasAutoTools && ctx->autoToolsRegistry.unregisterOwner) {
        ctx->autoToolsRegistry.unregisterOwner(ctx->autoToolsRegistry.context, "gaku.market");
    }
    if (ctx->webBridge) {
        ctx->webBridge->Invalidate();
    }
    ctx->Log(GAKU_LOG_INFO, "[GakuMarket] Shut down.");
    delete ctx;
}

} // namespace

extern "C" GAKU_PLUGIN_EXPORT GakuStatus GakuPlugin_Query(
    uint32_t requestedAbi, uint32_t outputSize, GakuPluginDescriptor* output) {
    if (requestedAbi != GAKU_ABI_VERSION) return GAKU_E_VERSION;
    if (!output) return GAKU_E_INVALID_ARGUMENT;
    if (outputSize < sizeof(GakuPluginDescriptor)) return GAKU_E_SIZE;

    GakuPluginDescriptor desc{};
    desc.abiVersion = GAKU_ABI_VERSION;
    desc.structSize = sizeof(GakuPluginDescriptor);
    desc.id = "gaku.market";
    desc.name = "GakuMarket";
    desc.version = "1.0.1";
    desc.activate = &Activate;
    desc.shutdown = &Shutdown;
    *output = desc;
    return GAKU_OK;
}

extern "C" GAKU_PLUGIN_EXPORT GakuStatus GakuPlugin_QueryRole(
    uint32_t requestedAbi, uint32_t outputSize, GakuPluginRoleV1* output) {
    if (requestedAbi != GAKU_PLUGIN_ROLE_ABI_VERSION) return GAKU_E_VERSION;
    if (!output) return GAKU_E_INVALID_ARGUMENT;
    if (outputSize < sizeof(GakuPluginRoleV1)) return GAKU_E_SIZE;

    GakuPluginRoleV1 role{};
    role.abiVersion = GAKU_PLUGIN_ROLE_ABI_VERSION;
    role.structSize = sizeof(GakuPluginRoleV1);
    role.role = GAKU_PLUGIN_ROLE_SYSTEM;
    role.flags = 0u;
    *output = role;
    return GAKU_OK;
}

extern "C" GAKU_PLUGIN_EXPORT GakuStatus GakuPlugin_QueryMetadata(
    uint32_t requestedAbi, uint32_t outputSize, GakuPluginMetadataV1* output) {
    if (requestedAbi != GAKU_METADATA_ABI_VERSION) return GAKU_E_VERSION;
    if (!output) return GAKU_E_INVALID_ARGUMENT;
    if (outputSize < GAKU_METADATA_V1_BASE_SIZE) return GAKU_E_SIZE;

    static const GakuPluginLocalizedTextV1 kLocalizedSummaries[] = {
        {"en", "Official GakuLoader plugin marketplace and atomic self-update manager."},
        {"zh-Hans", "GakuLoader 官方插件市场与原子自更新管理插件。"},
        {"zh-Hant", "GakuLoader 官方外掛市集與原子自更新管理外掛。"},
        {"ja", "GakuLoader 公式プラグインマーケットおよびアトミック自動更新管理プラグイン。"},
    };

    const uint32_t copySize = (outputSize >= sizeof(GakuPluginMetadataV1))
        ? static_cast<uint32_t>(sizeof(GakuPluginMetadataV1))
        : GAKU_METADATA_V1_BASE_SIZE;

    const GakuPluginMetadataV1 metadata{
        GAKU_METADATA_ABI_VERSION,
        copySize,
        "crested-ezios",
        0u,
        0u,
        nullptr,
        "",
        "stable",
        "Official GakuLoader plugin marketplace and atomic self-update manager.",
        static_cast<uint32_t>(std::size(kLocalizedSummaries)),
        0u,
        kLocalizedSummaries,
        "https://github.com/Gaku-Mod-Tools/GakuMarket",
        "https://github.com/Gaku-Mod-Tools/GakuMarket/releases",
        "https://github.com/Gaku-Mod-Tools/GakuMarket/issues",
        "MIT",
        "1.2.0",
        0u,
        0u,
        nullptr,
        0u,
        0u,
        nullptr,
        0u,
        0u,
    };
    std::memcpy(output, &metadata, copySize);
    return GAKU_OK;
}
