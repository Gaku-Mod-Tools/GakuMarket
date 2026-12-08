// SPDX-License-Identifier: MIT
#include "../include/GakuPluginManagement.h"
#include "../include/GakuPluginMetadata.h"
#include "MarketCatalog.hpp"
#include "MarketCrypto.hpp"
#include "MarketNetwork.hpp"
#include "MarketSemVer.hpp"
#include "MarketStaging.hpp"
#include "MarketTypes.hpp"
#include "MarketUtils.hpp"
#include "MarketWebPanel.hpp"
#include "MarketZip.hpp"

#include <nlohmann/json.hpp>

#include <cassert>
#include <cstdio>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <map>
#include <sstream>
#include <string>
#include <vector>

using json = nlohmann::json;

namespace {

int g_passed = 0;
int g_failed = 0;

#define CHECK(cond)                                                                      \
    do {                                                                                 \
        if (!(cond)) {                                                                   \
            std::cerr << "[FAIL] " << __FILE__ << ":" << __LINE__ << " -> " #cond "\n"; \
            ++g_failed;                                                                  \
            return;                                                                      \
        }                                                                                \
    } while (0)

#define RUN_TEST(fn)                                  \
    do {                                              \
        const int beforeFail = g_failed;              \
        fn();                                         \
        if (g_failed == beforeFail) {                 \
            ++g_passed;                               \
            std::cout << "[PASS] " #fn "\n";          \
        }                                             \
    } while (0)

std::filesystem::path MakeTempDir(const std::string& name) {
    const auto p = std::filesystem::temp_directory_path() / L"gakumarket_tests" / GakuMarket::Utils::Utf8ToWide(name);
    std::error_code ec;
    std::filesystem::remove_all(p, ec);
    std::filesystem::create_directories(p, ec);
    return p;
}

void PushLe16(std::vector<uint8_t>& out, uint16_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xff));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
}
void PushLe32(std::vector<uint8_t>& out, uint32_t v) {
    out.push_back(static_cast<uint8_t>(v & 0xff));
    out.push_back(static_cast<uint8_t>((v >> 8) & 0xff));
    out.push_back(static_cast<uint8_t>((v >> 16) & 0xff));
    out.push_back(static_cast<uint8_t>((v >> 24) & 0xff));
}

struct ZipBuildEntry {
    std::string name;
    std::vector<uint8_t> rawData;
    std::vector<uint8_t> compressedData;
    uint16_t method{0}; // 0=stored, 8=deflate
    uint32_t externalAttr{0};
};

std::vector<uint8_t> BuildZipBytes(const std::vector<ZipBuildEntry>& entries) {
    std::vector<uint8_t> zip;
    struct CdRec {
        ZipBuildEntry e;
        uint32_t crc;
        uint32_t offset;
    };
    std::vector<CdRec> cds;

    for (const auto& e : entries) {
        const uint32_t offset = static_cast<uint32_t>(zip.size());
        const uint32_t crc = GakuMarket::Zip::ComputeCrc32(e.rawData.data(), e.rawData.size());
        const auto& payload = (e.method == 8) ? e.compressedData : e.rawData;

        PushLe32(zip, 0x04034b50u);
        PushLe16(zip, 20);
        PushLe16(zip, 0);
        PushLe16(zip, e.method);
        PushLe16(zip, 0);
        PushLe16(zip, 0);
        PushLe32(zip, crc);
        PushLe32(zip, static_cast<uint32_t>(payload.size()));
        PushLe32(zip, static_cast<uint32_t>(e.rawData.size()));
        PushLe16(zip, static_cast<uint16_t>(e.name.size()));
        PushLe16(zip, 0);
        zip.insert(zip.end(), e.name.begin(), e.name.end());
        zip.insert(zip.end(), payload.begin(), payload.end());
        cds.push_back({e, crc, offset});
    }

    const uint32_t cdOffset = static_cast<uint32_t>(zip.size());
    for (const auto& cd : cds) {
        const auto& payload = (cd.e.method == 8) ? cd.e.compressedData : cd.e.rawData;
        PushLe32(zip, 0x02014b50u);
        PushLe16(zip, 0x031eu);
        PushLe16(zip, 20);
        PushLe16(zip, 0);
        PushLe16(zip, cd.e.method);
        PushLe16(zip, 0);
        PushLe16(zip, 0);
        PushLe32(zip, cd.crc);
        PushLe32(zip, static_cast<uint32_t>(payload.size()));
        PushLe32(zip, static_cast<uint32_t>(cd.e.rawData.size()));
        PushLe16(zip, static_cast<uint16_t>(cd.e.name.size()));
        PushLe16(zip, 0);
        PushLe16(zip, 0);
        PushLe16(zip, 0);
        PushLe16(zip, 0);
        PushLe32(zip, cd.e.externalAttr);
        PushLe32(zip, cd.offset);
        zip.insert(zip.end(), cd.e.name.begin(), cd.e.name.end());
    }
    const uint32_t cdSize = static_cast<uint32_t>(zip.size()) - cdOffset;

    PushLe32(zip, 0x06054b50u);
    PushLe16(zip, 0);
    PushLe16(zip, 0);
    PushLe16(zip, static_cast<uint16_t>(cds.size()));
    PushLe16(zip, static_cast<uint16_t>(cds.size()));
    PushLe32(zip, cdSize);
    PushLe32(zip, cdOffset);
    PushLe16(zip, 0);
    return zip;
}

std::vector<uint8_t> HexToBytes(std::string_view hex) {
    std::vector<uint8_t> out;
    for (size_t i = 0; i + 1 < hex.size(); i += 2) {
        auto val = [](char c) -> uint8_t {
            if (c >= '0' && c <= '9') return static_cast<uint8_t>(c - '0');
            if (c >= 'a' && c <= 'f') return static_cast<uint8_t>(c - 'a' + 10);
            if (c >= 'A' && c <= 'F') return static_cast<uint8_t>(c - 'A' + 10);
            return 0;
        };
        out.push_back(static_cast<uint8_t>((val(hex[i]) << 4) | val(hex[i + 1])));
    }
    return out;
}

class MockHttpTransport final : public GakuMarket::Network::IHttpTransport {
public:
    struct Route {
        int status{200};
        std::string body;
        std::string etag;
    };

    std::map<std::string, Route> routes;
    std::vector<std::pair<std::string, std::vector<std::pair<std::string, std::string>>>> recordedRequests;
    std::function<void(const std::string&, const GakuMarket::Network::HttpRequestOptions&)> onRequest;

    GakuMarket::Network::HttpResponse Request(
        const std::string& url,
        const GakuMarket::MarketConfig& config,
        const GakuMarket::Network::HttpRequestOptions& options) override {
        if (options.cancelToken && options.cancelToken->IsCancelled()) {
            GakuMarket::Network::HttpResponse cancelled;
            cancelled.cancelled = true;
            cancelled.error = "Request cancelled";
            return cancelled;
        }
        const auto rewritten = options.allowMirror
            ? GakuMarket::Network::RewriteUrlForMirror(url, config.chinaMirrorEnabled, config.mirrorPrefix)
            : GakuMarket::Network::MirrorRewriteResult{url, false};
        const auto hdrs = GakuMarket::Network::BuildRequestHeaders(
            url, rewritten.effectiveUrl, rewritten.usedMirror, config, options);
        recordedRequests.emplace_back(rewritten.effectiveUrl, hdrs);
        if (onRequest) {
            onRequest(rewritten.effectiveUrl, options);
            if (options.cancelToken && options.cancelToken->IsCancelled()) {
                GakuMarket::Network::HttpResponse cancelled;
                cancelled.cancelled = true;
                cancelled.error = "Request cancelled";
                return cancelled;
            }
        }

        GakuMarket::Network::HttpResponse resp;
        resp.effectiveUrl = rewritten.effectiveUrl;
        resp.usedMirror = rewritten.usedMirror;

        auto it = routes.find(rewritten.effectiveUrl);
        if (it == routes.end()) it = routes.find(url);
        if (it == routes.end()) {
            resp.ok = false;
            resp.statusCode = 404;
            resp.error = "Mock 404 Not Found: " + url;
            return resp;
        }
        resp.statusCode = it->second.status;
        resp.etag = it->second.etag;
        if (!options.etag.empty() && !it->second.etag.empty() && options.etag == it->second.etag) {
            resp.ok = true;
            resp.notModified = true;
            resp.statusCode = 304;
            return resp;
        }
        resp.body = it->second.body;
        resp.ok = (resp.statusCode >= 200 && resp.statusCode < 300);
        return resp;
    }

    bool DownloadToFile(
        const std::string& url,
        const GakuMarket::MarketConfig& config,
        const std::filesystem::path& destPath,
        std::string& outSha256Hex,
        uint64_t& outBytes,
        std::string& outError,
        const GakuMarket::Network::HttpRequestOptions& options = {}) override {
        const auto resp = Request(url, config, options);
        if (!resp.ok) {
            outError = resp.error;
            return false;
        }
        std::error_code ec;
        std::filesystem::create_directories(destPath.parent_path(), ec);
        std::ofstream out(destPath, std::ios::binary | std::ios::trunc);
        out.write(resp.body.data(), static_cast<std::streamsize>(resp.body.size()));
        out.flush();
        outBytes = resp.body.size();
        outSha256Hex = GakuMarket::Crypto::ComputeSha256Hex(
            reinterpret_cast<const uint8_t*>(resp.body.data()), resp.body.size());
        return true;
    }
};

void TestSemVer() {
    using namespace GakuMarket::SemVer;
    CHECK(Parse("1.2.0").valid);
    CHECK(Parse("v0.4.0-beta.1").valid);
    CHECK(!Parse("1.2").valid);
    CHECK(Compare(Parse("1.2.0"), Parse("1.2.0-beta.1")) > 0);
    CHECK(Compare(Parse("1.2.0-alpha.2"), Parse("1.2.0-alpha.10")) < 0);
    CHECK(Satisfies("1.2.0", ">=1.2.0"));
    CHECK(Satisfies("1.2.0", "1.2.0")); // bare version means >=
    CHECK(!Satisfies("1.1.9", ">=1.2.0"));
    CHECK(Satisfies("1.5.0", "^1.2.0"));
    CHECK(!Satisfies("2.0.0", "^1.2.0"));
    CHECK(Satisfies("0.2.5", "~0.2.1"));
    CHECK(!Satisfies("0.3.0", "~0.2.1"));
    CHECK(Satisfies("1.5.0", ">=1.0.0 <2.0.0"));
    CHECK(Satisfies("2.1.0", "<1.0.0 || >=2.0.0"));
}

void TestCryptoSha256AndSumsParsing() {
    using namespace GakuMarket::Crypto;
    const std::string emptyHash = ComputeSha256Hex(nullptr, 0);
    CHECK(emptyHash == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

    const std::string sumsText =
        "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855  GakuMarket.dll\n"
        "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad *GakuLoader/tools/GakuUpdater.exe\r\n";

    std::unordered_map<std::string, std::string> parsed;
    CHECK(ParseSha256Sums(sumsText, parsed));
    CHECK(parsed.at("GakuMarket.dll") == emptyHash);
    CHECK(parsed.at("GakuLoader/tools/GakuUpdater.exe") ==
          "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(!ParseSha256Sums("not-hex GakuMarket.dll\n", parsed));
}

void TestMirrorRoutingAndPatNonLeak() {
    using namespace GakuMarket::Network;
    GakuMarket::MarketConfig cfg;
    cfg.githubPat = "ghp_super_secret_pat_12345";
    cfg.chinaMirrorEnabled = true;
    cfg.mirrorPrefix = "https://gh-proxy.com/";

    // Raw GitHub URL rewritten to jsDelivr when China mirror enabled
    const auto r1 = RewriteUrlForMirror(
        "https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/official.json",
        cfg.chinaMirrorEnabled, cfg.mirrorPrefix);
    CHECK(r1.usedMirror);
    CHECK(r1.effectiveUrl == "https://cdn.jsdelivr.net/gh/Gaku-Mod-Tools/GakuLoader-Registry@main/official.json");
    CHECK(!ShouldSendAuthHeader(
        "https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/official.json",
        r1.effectiveUrl, r1.usedMirror));

    HttpRequestOptions opts;
    const auto hdrsMirror = BuildRequestHeaders(
        "https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/official.json",
        r1.effectiveUrl, r1.usedMirror, cfg, opts);
    for (const auto& [k, v] : hdrsMirror) {
        CHECK(!GakuMarket::Utils::IEqualsAscii(k, "Authorization"));
        CHECK(v.find("ghp_super_secret_pat") == std::string::npos);
    }

    // Release ZIP URL rewritten to mirrorPrefix -> PAT must NEVER be sent
    const auto r2 = RewriteUrlForMirror(
        "https://github.com/Gaku-Mod-Tools/GakuMotion/releases/download/v1.0.0/GakuMotion.zip",
        cfg.chinaMirrorEnabled, cfg.mirrorPrefix);
    CHECK(r2.usedMirror);
    CHECK(r2.effectiveUrl == "https://gh-proxy.com/https://github.com/Gaku-Mod-Tools/GakuMotion/releases/download/v1.0.0/GakuMotion.zip");
    CHECK(!ShouldSendAuthHeader("https://github.com/...", r2.effectiveUrl, r2.usedMirror));

    // Direct GitHub API host DOES receive PAT
    const auto hdrsApi = BuildRequestHeaders(
        "https://api.github.com/search/repositories?q=topic:gakumas",
        "https://api.github.com/search/repositories?q=topic:gakumas",
        false, cfg, opts);
    bool foundAuth = false;
    for (const auto& [k, v] : hdrsApi) {
        if (k == "Authorization" && v == "Bearer ghp_super_secret_pat_12345") foundAuth = true;
    }
    CHECK(foundAuth);

    // Redirect to objects.githubusercontent.com must strip PAT
    CHECK(!ShouldSendAuthHeader(
        "https://github.com/foo/bar/releases/download/v1/a.zip",
        "https://objects.githubusercontent.com/github-production-release-asset/foo.zip",
        false));
}

void TestZipSecurityAndDeflate() {
    using namespace GakuMarket::Zip;
    std::string norm, err;

    // Traversal & illegal paths rejected
    CHECK(!ValidateZipEntryPath("../evil.dll", false, 0, norm, err));
    CHECK(!ValidateZipEntryPath("plugins/../../evil.dll", false, 0, norm, err));
    CHECK(!ValidateZipEntryPath("/abs.dll", false, 0, norm, err));
    CHECK(!ValidateZipEntryPath("\\unc\\share\\evil.dll", false, 0, norm, err));
    CHECK(!ValidateZipEntryPath("C:\\evil.dll", false, 0, norm, err));
    CHECK(!ValidateZipEntryPath("CON.dll", false, 0, norm, err));
    CHECK(!ValidateZipEntryPath("NUL", false, 0, norm, err));
    CHECK(!ValidateZipEntryPath("foo. ", false, 0, norm, err));
    CHECK(!ValidateZipEntryPath("symlink.dll", false, 0xA000u << 16, norm, err));
    CHECK(ValidateZipEntryPath("plugins/Sample.dll", false, 0, norm, err));
    CHECK(norm == "plugins/Sample.dll");

    // Allowlist enforcement
    std::string tRoot, tRel;
    CHECK(!MapArchivePathToTarget("plugin", "version.dll", tRoot, tRel, err));
    CHECK(!MapArchivePathToTarget("plugin", "GakuLoader/tools/GakuUpdater.exe", tRoot, tRel, err));
    CHECK(MapArchivePathToTarget("plugin", "GakuLoader/plugins/Sample.dll", tRoot, tRel, err));
    CHECK(tRoot == "plugins" && tRel == "Sample.dll");

    CHECK(!MapArchivePathToTarget("loader", "plugins/Random.dll", tRoot, tRel, err));
    CHECK(MapArchivePathToTarget("loader", "version.dll", tRoot, tRel, err));
    CHECK(tRoot == "game-root" && tRel == "version.dll");
    CHECK(MapArchivePathToTarget("loader", "GakuLoader/tools/GakuUpdater.exe", tRoot, tRel, err));
    CHECK(tRoot == "local-root" && tRel == "tools/GakuUpdater.exe");

    // Test real DEFLATE + Stored ZIP extraction
    const std::string expectedDeflateStr = "Hello GakuMarket DEFLATE test payload repeated repeated repeated! 1234567890";
    const std::vector<uint8_t> deflatedBytes = HexToBytes(
        "f348cdc9c957704fcc2ef54d2cca4e2d51707175f3710c715528492d2e512848acccc94f4c51284a2d484d2c49c5c2505430343236313533b7b0340000");

    ZipBuildEntry dllEntry;
    dllEntry.name = "SamplePlugin.dll";
    dllEntry.rawData = {'M', 'Z', 'O', 'K'};
    dllEntry.method = 0;

    ZipBuildEntry cfgEntry;
    cfgEntry.name = "assets/readme.txt";
    cfgEntry.rawData.assign(expectedDeflateStr.begin(), expectedDeflateStr.end());
    cfgEntry.compressedData = deflatedBytes;
    cfgEntry.method = 8;

    const auto zipData = BuildZipBytes({dllEntry, cfgEntry});
    const auto tempDir = MakeTempDir("zip_ok");
    const auto zipPath = tempDir / L"sample.zip";
    const auto payloadDir = tempDir / L"payload";
    {
        std::ofstream out(zipPath, std::ios::binary);
        out.write(reinterpret_cast<const char*>(zipData.data()), static_cast<std::streamsize>(zipData.size()));
    }

    std::vector<ExtractedFile> extracted;
    CHECK(ExtractAndVerifyPackageZip(zipPath, payloadDir, "plugin", "SamplePlugin.dll", extracted, err));
    CHECK(extracted.size() == 2);
    std::string readDeflate;
    CHECK(GakuMarket::Utils::ReadTextFile(payloadDir / L"plugins" / L"assets" / L"readme.txt", readDeflate, err));
    CHECK(readDeflate == expectedDeflateStr);

    // Traversal ZIP must fail extraction
    ZipBuildEntry evilEntry;
    evilEntry.name = "../pwn.dll";
    evilEntry.rawData = {'M', 'Z'};
    const auto badZipData = BuildZipBytes({evilEntry});
    const auto badZipPath = tempDir / L"evil.zip";
    {
        std::ofstream out(badZipPath, std::ios::binary);
        out.write(reinterpret_cast<const char*>(badZipData.data()), static_cast<std::streamsize>(badZipData.size()));
    }
    CHECK(!ExtractAndVerifyPackageZip(badZipPath, payloadDir, "plugin", "", extracted, err));
}

void TestTrustClampingDedupWithdrawnAndOriginPinning() {
    using namespace GakuMarket;
    using namespace GakuMarket::Catalog;

    // Custom feed tries to claim trustTier="official" -> must be clamped to CustomFeed!
    const std::string customFeedJson = R"({
      "packages": [
        {
          "trustTier": "official",
          "manifest": {
            "schema": "gakuloader-plugin/1",
            "id": "gaku.sample",
            "kind": "plugin",
            "name": "Sample From Custom",
            "install": { "layout": "plugins-root", "entryDll": "Sample.dll" }
          },
          "releases": [
            { "version": "1.2.0", "downloadUrl": "https://example.com/sample-custom.zip" }
          ]
        }
      ]
    })";

    const std::string curatedFeedJson = R"({
      "packages": [
        {
          "manifest": {
            "schema": "gakuloader-plugin/1",
            "id": "gaku.sample",
            "kind": "plugin",
            "name": "Sample Curated",
            "install": { "layout": "plugins-root", "entryDll": "Sample.dll" }
          },
          "releases": [
            { "version": "1.1.0", "downloadUrl": "https://github.com/org/sample/releases/download/v1.1.0/Sample.zip" }
          ]
        },
        {
          "manifest": {
            "schema": "gakuloader-plugin/1",
            "id": "gaku.deprecated",
            "kind": "plugin",
            "name": "Old Plugin",
            "install": { "layout": "plugins-root", "entryDll": "Old.dll" }
          },
          "releases": [
            { "version": "0.9.0", "downloadUrl": "https://github.com/org/old/releases/download/v0.9.0/Old.zip" }
          ]
        }
      ]
    })";

    std::vector<ProvenanceSource> cSrcs, curSrcs;
    std::map<std::string, PluginManifest> cMans, curMans;
    std::string genAt, err;

    CHECK(ParseFeedJsonText(customFeedJson, TrustTier::CustomFeed, "my-feed", "My Feed", "https://feed.example.com/index.json",
        cSrcs, cMans, genAt, err));
    CHECK(cSrcs.size() == 1);
    CHECK(cSrcs[0].tier == TrustTier::CustomFeed); // Clamped!

    CHECK(ParseFeedJsonText(curatedFeedJson, TrustTier::Curated, "curated", "Curated", kCuratedFeedUrl,
        curSrcs, curMans, genAt, err));
    CHECK(curSrcs.size() == 2);

    std::vector<std::pair<PluginManifest, ProvenanceSource>> items;
    items.emplace_back(cMans.at("gaku.sample"), cSrcs[0]);
    items.emplace_back(curMans.at("gaku.sample"), curSrcs[0]);
    items.emplace_back(curMans.at("gaku.deprecated"), curSrcs[1]);

    // GitHub-discovered repo with valid manifest and NO release
    PluginManifest noRelMan;
    CHECK(ParseManifestJsonText(R"({
      "schema": "gakuloader-plugin/1",
      "id": "gaku.norelease",
      "kind": "plugin",
      "name": "No Release Yet",
      "install": { "layout": "plugins-root", "entryDll": "NoRel.dll" }
    })", noRelMan, err));
    ProvenanceSource noRelSrc;
    noRelSrc.tier = TrustTier::GithubDiscovered;
    noRelSrc.feedId = "github-live";
    noRelSrc.hasRelease = false;
    items.emplace_back(noRelMan, noRelSrc);

    std::unordered_map<std::string, WithdrawnInfo> withdrawn;
    CHECK(ParseWithdrawnJsonText(R"({
      "withdrawn": [
        { "id": "gaku.deprecated", "reason": "Security issue", "replacementId": "gaku.sample" }
      ]
    })", withdrawn, err));

    const auto merged = MergeCatalogSources(items, withdrawn);
    CHECK(merged.size() == 3);

    // gaku.sample deduped to Curated (highest trust) while preserving BOTH sources
    const CatalogEntry* sample = nullptr;
    const CatalogEntry* dep = nullptr;
    const CatalogEntry* noRel = nullptr;
    for (const auto& e : merged) {
        if (e.manifest.id == "gaku.sample") sample = &e;
        if (e.manifest.id == "gaku.deprecated") dep = &e;
        if (e.manifest.id == "gaku.norelease") noRel = &e;
    }
    CHECK(sample != nullptr);
    CHECK(sample->primaryTier == TrustTier::Curated);
    CHECK(sample->allSources.size() == 2);
    CHECK(dep != nullptr && dep->withdrawn.withdrawn);
    CHECK(dep->withdrawn.replacementId == "gaku.sample");
    CHECK(noRel != nullptr && !noRel->hasRelease && noRel->unreviewed);

    // Origin Pinning: installed from custom-feed "my-feed", candidate is curated -> blocked unless confirmed
    InstallReceipt rec;
    rec.packageId = "gaku.sample";
    rec.version = "1.0.0";
    rec.originTier = TrustTier::CustomFeed;
    rec.originFeedId = "my-feed";
    rec.originUrl = "https://feed.example.com/index.json";
    rec.ownedFiles = {"plugins/Sample.dll"};

    std::map<std::string, InstallReceipt> receipts{{"gaku.sample", rec}};
    HostBuildSnapshot host;
    host.loaderVersion = "1.2.0";
    MarketConfig cfg;

    // Without overrideFeedId, ResolveInstallPlan uses pinned origin ("my-feed") -> allowed
    const auto planPinned = ResolveInstallPlan("gaku.sample", merged, receipts, {}, host, cfg);
    CHECK(planPinned.allowed);
    CHECK(planPinned.steps[0].feedId == "my-feed");

    // Explicitly targeting "curated" without confirmation -> blocked by Origin Pinning
    const auto planSwitchBlocked = ResolveInstallPlan(
        "gaku.sample", merged, receipts, {}, host, cfg, "", std::nullopt, false, "curated");
    CHECK(!planSwitchBlocked.allowed);
    CHECK(planSwitchBlocked.originPin.requiresUserConfirmation);

    // Confirming origin switch -> allowed
    const auto planSwitchOk = ResolveInstallPlan(
        "gaku.sample", merged, receipts, {}, host, cfg, "", std::nullopt, true, "curated");
    CHECK(planSwitchOk.allowed);
    CHECK(planSwitchOk.steps[0].feedId == "curated");

    // Withdrawn package blocked
    const auto planWithdrawn = ResolveInstallPlan("gaku.deprecated", merged, {}, {}, host, cfg);
    CHECK(!planWithdrawn.allowed);
}

void TestOnlyNewerVersionsAreUpdates() {
    using namespace GakuMarket;
    using namespace GakuMarket::Catalog;

    CatalogEntry motion;
    motion.manifest.id = "gakumotion";
    motion.manifest.install.entryDll = "GakuMotion.dll";
    ReleaseAssetInfo installedRc;
    installedRc.version = "0.2.0-rc.2";
    installedRc.prerelease = true;
    ReleaseAssetInfo oldStable;
    oldStable.version = "0.1.1";
    motion.releases = {oldStable, installedRc};

    InstallReceipt receipt;
    receipt.packageId = motion.manifest.id;
    receipt.version = installedRc.version;
    receipt.channel = ReleaseChannel::Prerelease;
    std::map<std::string, InstallReceipt> receipts{{receipt.packageId, receipt}};
    MarketConfig config;
    HostBuildSnapshot host;
    host.loaderVersion = "1.2.1";

    auto noUpdate = ResolveInstallPlan(receipt.packageId, {motion}, receipts, {}, host, config);
    CHECK(!noUpdate.allowed && noUpdate.steps.empty());
    CHECK(noUpdate.blockReason.starts_with("No newer release"));

    auto stable = ResolveInstallPlan(receipt.packageId, {motion}, receipts, {}, host, config,
        "", ReleaseChannel::Stable);
    CHECK(!stable.allowed && stable.steps.empty());
    CHECK(stable.blockReason.find("older than the installed version") != std::string::npos);

    config.packagePrefs[receipt.packageId] = {ReleaseChannel::Stable, oldStable.version};
    CHECK(!ResolveInstallPlan(receipt.packageId, {motion}, receipts, {}, host, config).allowed);
    auto explicitDowngrade = ResolveInstallPlan(receipt.packageId, {motion}, receipts, {}, host, config,
        oldStable.version);
    CHECK(explicitDowngrade.allowed && explicitDowngrade.steps.size() == 1);
    CHECK(explicitDowngrade.steps[0].isDowngrade && !explicitDowngrade.steps[0].isUpdate);
    config.packagePrefs.clear();

    auto nextRc = installedRc;
    nextRc.version = "0.2.0-rc.3";
    motion.releases.push_back(nextRc);
    auto update = ResolveInstallPlan(receipt.packageId, {motion}, receipts, {}, host, config);
    CHECK(update.allowed && update.steps.size() == 1);
    CHECK(update.steps[0].isUpdate && update.steps[0].targetVersion == nextRc.version);

    LocalPluginInfo loadedMotion;
    loadedMotion.pluginId = receipt.packageId;
    loadedMotion.version = "0.2.0";
    CHECK(!ResolveInstallPlan(receipt.packageId, {motion}, receipts, {loadedMotion}, host, config).allowed);

    CatalogEntry loader;
    loader.manifest.id = "gakuloader.core";
    loader.manifest.kind = "loader";
    ReleaseAssetInfo loaderRelease;
    loaderRelease.version = "v" + host.loaderVersion;
    loader.releases = {loaderRelease};
    CHECK(!ResolveInstallPlan(loader.manifest.id, {loader}, {}, {}, host, config).allowed);

    LocalPluginInfo manualMotion;
    manualMotion.dllFilename = "gakumotion.dll";
    manualMotion.version = oldStable.version;
    config.defaultChannel = ReleaseChannel::Prerelease;
    auto takeover = ResolveInstallPlan(receipt.packageId, {motion}, {}, {manualMotion}, host, config);
    CHECK(!takeover.allowed && takeover.requiresReplacement);
    auto confirmed = ResolveInstallPlan(receipt.packageId, {motion}, {}, {manualMotion}, host, config,
        "", std::nullopt, false, "", "", true);
    CHECK(confirmed.allowed && confirmed.steps[0].isReplacement && confirmed.steps[0].isUpdate);
    manualMotion.version = nextRc.version;
    auto lowerTakeover = ResolveInstallPlan(receipt.packageId, {motion}, {}, {manualMotion}, host, config,
        "", ReleaseChannel::Stable, false, "", "", true);
    CHECK(!lowerTakeover.allowed && !lowerTakeover.requiresReplacement);
}

void TestDependencyConflictAndOwnershipResolver() {
    using namespace GakuMarket;
    using namespace GakuMarket::Catalog;

    PluginManifest depM, appM, conflictM;
    std::string err;
    CHECK(ParseManifestJsonText(R"({
      "schema": "gakuloader-plugin/1",
      "id": "gaku.bridge",
      "kind": "plugin",
      "name": "Bridge",
      "compatibility": { "minLoaderVersion": ">=1.2.0" },
      "install": { "layout": "plugins-root", "entryDll": "Bridge.dll" }
    })", depM, err));
    CHECK(ParseManifestJsonText(R"({
      "schema": "gakuloader-plugin/1",
      "id": "gaku.app",
      "kind": "plugin",
      "name": "App",
      "dependencies": [{ "id": "gaku.bridge", "versionRange": ">=0.4.0", "kind": "required" }],
      "conflicts": [{ "id": "gaku.rival", "versionRange": "*", "reason": "Hook clash" }],
      "install": { "layout": "plugins-root", "entryDll": "App.dll" }
    })", appM, err));
    CHECK(ParseManifestJsonText(R"({
      "schema": "gakuloader-plugin/1",
      "id": "gaku.rival",
      "kind": "plugin",
      "name": "Rival",
      "install": { "layout": "plugins-root", "entryDll": "Rival.dll" }
    })", conflictM, err));

    auto makeSrc = [](const std::string& ver) {
        ProvenanceSource s;
        s.tier = TrustTier::Curated;
        s.feedId = "curated";
        s.hasRelease = true;
        s.releases.push_back({ver, false, "", "https://example.com/" + ver + ".zip", "pkg.zip", "", "", "", 10});
        return s;
    };

    const auto catalog = MergeCatalogSources({
        {depM, makeSrc("0.5.0")},
        {appM, makeSrc("1.0.0")},
        {conflictM, makeSrc("1.0.0")},
    }, {});

    HostBuildSnapshot host;
    host.loaderVersion = "1.2.0";
    MarketConfig cfg;

    // Topological plan: gaku.bridge first, then gaku.app
    const auto planOk = ResolveInstallPlan("gaku.app", catalog, {}, {}, host, cfg);
    CHECK(planOk.allowed);
    CHECK(planOk.steps.size() == 2);
    CHECK(planOk.steps[0].packageId == "gaku.bridge" && planOk.steps[0].isDependency);
    CHECK(planOk.steps[1].packageId == "gaku.app" && !planOk.steps[1].isDependency);

    // Incompatible minLoaderVersion
    HostBuildSnapshot oldHost;
    oldHost.loaderVersion = "1.1.0";
    const auto planOldLoader = ResolveInstallPlan("gaku.app", catalog, {}, {}, oldHost, cfg);
    CHECK(!planOldLoader.allowed);

    // Conflict with installed rival
    InstallReceipt rivalRec;
    rivalRec.packageId = "gaku.rival";
    rivalRec.version = "1.0.0";
    rivalRec.ownedFiles = {"plugins/Rival.dll"};
    const auto planConflict = ResolveInstallPlan("gaku.app", catalog, {{"gaku.rival", rivalRec}}, {}, host, cfg);
    CHECK(!planConflict.allowed);
    CHECK(!planConflict.conflicts.empty());

    // File ownership conflict
    InstallReceipt thiefRec;
    thiefRec.packageId = "gaku.other";
    thiefRec.version = "1.0.0";
    thiefRec.ownedFiles = {"plugins/App.dll"};
    const auto planFileClash = ResolveInstallPlan("gaku.app", catalog, {{"gaku.other", thiefRec}}, {}, host, cfg);
    CHECK(!planFileClash.allowed);
    CHECK(!planFileClash.fileOwnershipConflicts.empty());
}

void TestBridgeAndStagingEndToEnd() {
    const auto root = MakeTempDir("bridge_e2e");
    const auto localRoot = root / L"GakuLoader";
    const auto dataRoot = localRoot / L"PluginData" / L"gaku.market";
    std::filesystem::create_directories(dataRoot / L"receipts");

    // 1. Verify host language hook + OnUiTick emits language.changed, ignores settings.update language,
    //    and initial seed catalog manifests are synced to manifests/
    std::string hostLang = "zh-TW";
    std::vector<std::pair<std::string, json>> emittedEvents;
    struct SinkState {
        std::vector<std::pair<std::string, json>>* events;
    } sinkState{&emittedEvents};

    {
        MockHttpTransport langMockHttp;
        GakuMarket::WebPanel::HostHooks langHooks;
        langHooks.localRoot = localRoot;
        langHooks.dataRoot = dataRoot;
        langHooks.assetsDir = []() { return std::wstring(L"C:\\fake\\GakuMarket.UI"); };
        langHooks.language = [&]() { return hostLang; };
        GakuMarket::WebPanel::Bridge langBridge(langMockHttp, std::move(langHooks), true);
        // Manifest 3-state isolation: Bridge startup MUST NOT write catalog manifests into manifests/
        CHECK(!std::filesystem::exists(dataRoot / L"manifests" / L"gakuloader.core.json"));
        CHECK(!std::filesystem::exists(dataRoot / L"manifests" / L"gaku.market.json"));
        langBridge.SetEventSink([](void* ud, const char* evtJson) {
            auto* st = static_cast<SinkState*>(ud);
            const auto doc = json::parse(evtJson);
            st->events->emplace_back(doc.value("name", ""), doc["payload"]);
        }, &sinkState);
        langBridge.OnShow();
        langBridge.OnUiTick();

        const auto st0 = json::parse(langBridge.HandleMessageForTest(
            R"({"v":1,"type":"request","id":100,"method":"state.get","params":{}})"));
        CHECK(st0["result"]["settings"]["language"] == "zh-TW");

        // settings.update attempting to mutate language must NOT override host language
        langBridge.HandleMessageForTest(
            R"({"v":1,"type":"request","id":101,"method":"settings.update","params":{"language":"en"}})");
        const auto st1 = json::parse(langBridge.HandleMessageForTest(
            R"({"v":1,"type":"request","id":102,"method":"state.get","params":{}})"));
        CHECK(st1["result"]["settings"]["language"] == "zh-TW");

        emittedEvents.clear();
        hostLang = "ja";
        langBridge.OnUiTick();
        bool sawLangChanged = false;
        bool sawStateChanged = false;
        for (const auto& [name, payload] : emittedEvents) {
            if (name == "language.changed" && payload.value("language", "") == "ja") sawLangChanged = true;
            if (name == "state.changed" && payload["settings"]["language"] == "ja") sawStateChanged = true;
        }
        CHECK(sawLangChanged);
        CHECK(sawStateChanged);
    }

    // 3. Build a signed official plugin ZIP and curated ZIP (with embedded gakuloader-plugin.json)
    ZipBuildEntry dll;
    dll.name = "GakuTestOfficial.dll";
    dll.rawData = {'M', 'Z', 'P', 'L', 'U', 'G', 'I', 'N'};
    ZipBuildEntry embeddedManifest;
    embeddedManifest.name = "gakuloader-plugin.json";
    const std::string embeddedManifestStr =
        R"({"schema":"gakuloader-plugin/1","id":"gaku.curated-test","kind":"plugin","systemPlugin":false,"name":"Curated Test","summary":"Embedded summary","authors":["chihya72"],"maintainers":["crested-ezios"],"license":"MIT","links":{"repository":"https://github.com/org/curated"},"install":{"layout":"plugins-root","entryDll":"GakuTestOfficial.dll"}})";
    embeddedManifest.rawData.assign(embeddedManifestStr.begin(), embeddedManifestStr.end());

    const auto zipBytes = BuildZipBytes({dll});
    const auto curatedZipBytes = BuildZipBytes({dll, embeddedManifest});
    const std::string dllSha = GakuMarket::Crypto::ComputeSha256Hex(dll.rawData.data(), dll.rawData.size());
    const std::string zipSha = GakuMarket::Crypto::ComputeSha256Hex(zipBytes.data(), zipBytes.size());
    const std::string curatedZipSha = GakuMarket::Crypto::ComputeSha256Hex(curatedZipBytes.data(), curatedZipBytes.size());

    // Verify Official system-plugin staging checks SHA256SUMS.txt integrity (tampered checksum MUST FAIL,
    // and Curated plugin staging succeeds without requiring Ed25519 signature).
    MockHttpTransport mockHttp;
    mockHttp.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/official.json"] = {
        200,
        R"({
          "packages": [{
            "manifest": {
              "schema": "gakuloader-plugin/1",
              "id": "gaku.official-test",
              "kind": "system-plugin",
              "systemPlugin": true,
              "name": "Official Test",
              "install": { "layout": "plugins-root", "entryDll": "GakuTestOfficial.dll" }
            },
            "releases": [{
              "version": "1.0.0",
              "downloadUrl": "https://github.com/org/official/releases/download/v1.0.0/Official.zip",
              "sha256": ")" + zipSha + R"(",
              "checksumUrl": "https://github.com/org/official/releases/download/v1.0.0/SHA256SUMS.txt"
            }]
          }]
        })",
        "etag-off-1"
    };
    mockHttp.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/curated.json"] = {
        200,
        R"({
          "packages": [{
            "manifest": {
              "schema": "gakuloader-plugin/1",
              "id": "gaku.curated-test",
              "kind": "plugin",
              "name": "Curated Test",
              "install": { "layout": "plugins-root", "entryDll": "GakuTestOfficial.dll" }
            },
            "releases": [{
              "version": "1.0.0",
              "downloadUrl": "https://github.com/org/curated/releases/download/v1.0.0/Curated.zip",
              "sha256": ")" + curatedZipSha + R"("
            }]
          }]
        })",
        "etag-cur-1"
    };
    mockHttp.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/withdrawn.json"] = {
        200, R"({"withdrawn":[]})", "etag-w-1"
    };
    // Stale >48h snapshot -> triggers live GitHub scan
    mockHttp.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/dist/tagged.json"] = {
        200, R"({"generatedAtUtc":"2020-01-01T00:00:00Z","packages":[]})", "etag-snap-1"
    };
    mockHttp.routes["https://api.github.com/search/repositories?q=topic:gakumas&sort=updated&per_page=30"] = {
        200, R"({"items":[{"full_name":"someone/cool-plugin","default_branch":"main"}]})", ""
    };
    mockHttp.routes["https://api.github.com/search/repositories?q=topic:gakumas-plugin&sort=updated&per_page=30"] = {
        200, R"({"items":[]})", ""
    };
    mockHttp.routes["https://api.github.com/search/repositories?q=topic:gakuloader-plugin&sort=updated&per_page=30"] = {
        200, R"({"items":[]})", ""
    };
    mockHttp.routes["https://raw.githubusercontent.com/someone/cool-plugin/main/gakuloader-plugin.json"] = {
        200,
        R"({"schema":"gakuloader-plugin/1","id":"someone.cool","kind":"plugin","name":"Cool","install":{"layout":"plugins-root","entryDll":"Cool.dll"}})",
        ""
    };
    mockHttp.routes["https://api.github.com/repos/someone/cool-plugin/releases?per_page=10"] = {
        200, R"([])", ""
    };
    mockHttp.routes["https://github.com/org/official/releases/download/v1.0.0/Official.zip"] = {
        200, std::string(zipBytes.begin(), zipBytes.end()), ""
    };
    mockHttp.routes["https://github.com/org/official/releases/download/v1.0.0/SHA256SUMS.txt"] = {
        200, "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff  GakuTestOfficial.dll\n", ""
    };
    mockHttp.routes["https://github.com/org/curated/releases/download/v1.0.0/Curated.zip"] = {
        200, std::string(curatedZipBytes.begin(), curatedZipBytes.end()), ""
    };

    uint32_t bannerPending = 0;
    bool armedState = false;
    bool exitRequested = false;

    GakuMarket::WebPanel::HostHooks hooks;
    hooks.localRoot = localRoot;
    hooks.dataRoot = dataRoot;
    hooks.assetsDir = []() { return std::wstring(L"C:\\fake\\GakuMarket.UI"); };
    hooks.getHostBuildInfo = [&]() {
        GakuMarket::HostBuildSnapshot s;
        s.loaderVersion = "1.2.0";
        s.updaterPresent = true;
        return s;
    };
    hooks.setPendingUpdateBanner = [&](uint32_t pending, bool, const std::string&) {
        bannerPending = pending;
    };
    hooks.armUpdaterOnExit = [&](bool armed) {
        armedState = armed;
        return true;
    };
    hooks.requestExitAndApplyUpdates = [&](bool launch) {
        exitRequested = launch;
        return true;
    };

    GakuMarket::WebPanel::Bridge bridge(mockHttp, std::move(hooks), true);
    bridge.OnShow();

    // 1. bridge.hello
    const auto helloResp = json::parse(bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":1,"method":"bridge.hello","params":{}})"));
    CHECK(helloResp["ok"] == true);

    // 2. catalog.refresh (triggers stale snapshot -> live GitHub scan)
    const auto refResp = json::parse(bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":2,"method":"catalog.refresh","params":{}})"));
    CHECK(refResp["ok"] == true);

    const auto state1 = json::parse(bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":3,"method":"state.get","params":{}})"));
    CHECK(state1["ok"] == true);
    CHECK(state1["result"]["discovery"]["snapshotStale"] == true);
    CHECK(state1["result"]["discovery"]["usedLiveGithubScan"] == true);
    bool sawNoRelGithub = false;
    for (const auto& c : state1["result"]["catalog"]) {
        if (c["id"] == "someone.cool" && c["hasRelease"] == false && c["unreviewed"] == true) {
            sawNoRelGithub = true;
        }
    }
    CHECK(sawNoRelGithub);

    // 3. Official system-plugin with mismatched SHA256SUMS.txt MUST FAIL staging
    bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":4,"method":"package.install","params":{"packageId":"gaku.official-test"}})");
    CHECK(!std::filesystem::exists(localRoot / L"Staging" / L"pending-updates.json"));

    // 4. Curated plugin staging succeeds and produces valid gakuloader-staging/1 + receipt
    bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":5,"method":"package.install","params":{"packageId":"gaku.curated-test"}})");
    CHECK(std::filesystem::exists(localRoot / L"Staging" / L"pending-updates.json"));
    CHECK(bannerPending == 1);

    std::string pendingText, err;
    CHECK(GakuMarket::Utils::ReadTextFile(localRoot / L"Staging" / L"pending-updates.json", pendingText, err));
    const json pendingDoc = json::parse(pendingText);
    CHECK(pendingDoc["schema"] == "gakuloader-staging/1");
    CHECK(pendingDoc["operations"].size() == 1);
    const auto& op = pendingDoc["operations"][0];
    CHECK(op["packageId"] == "gaku.curated-test");
    CHECK(op["action"] == "install");
    CHECK(op["receiptTargetRelPath"] == "PluginData/gaku.market/receipts/gaku.curated-test.json");
    CHECK(op["receiptPayloadRelPath"] == "receipt.json");
    CHECK(op["manifestTargetRelPath"] == "PluginData/gaku.market/manifests/gaku.curated-test.json");
    CHECK(op["manifestPayloadRelPath"] == "manifest.json");
    CHECK(op["iniPluginEnable"]["dllFilename"] == "GakuTestOfficial.dll");

    // Verify embedded gakuloader-plugin.json was staged in payloadDir/manifest.json and NOT written directly to dataRoot/manifests/
    CHECK(!std::filesystem::exists(dataRoot / L"manifests" / L"gaku.curated-test.json"));
    CHECK(!std::filesystem::exists(dataRoot / L"manifests" / L"someone.cool.json"));
    std::string stagedManifestText;
    const auto stagedPayloadDir = localRoot / L"Staging" / L"payloads" / GakuMarket::Utils::Utf8ToWide(op["payloadDir"].get<std::string>());
    CHECK(GakuMarket::Utils::ReadTextFile(stagedPayloadDir / L"manifest.json", stagedManifestText, err));
    const json stagedManifest = json::parse(stagedManifestText);
    CHECK(stagedManifest["schema"] == "gakuloader-plugin/1");
    CHECK(stagedManifest["authors"] == json::array({"chihya72"}));
    CHECK(stagedManifest["maintainers"] == json::array({"crested-ezios"}));

    // 5. Feed CRUD + settings + arm + applyNow
    CHECK(json::parse(bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":6,"method":"feeds.add","params":{"id":"team.feed","name":"Team","url":"https://team.example.com/feed.json"}})"))["ok"] == true);
    CHECK(json::parse(bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":7,"method":"updates.armOnExit","params":{"armed":true}})")).at("ok") == true);
    CHECK(armedState == true);
    CHECK(json::parse(bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":8,"method":"updates.applyNow","params":{"launchUpdaterOnExit":true}})")).at("ok") == true);
    CHECK(exitRequested == true);

    // 6. Uninstall stages removal + manifest removal and never touches UserData/Configs
    const auto uninst = json::parse(bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":9,"method":"package.uninstall","params":{"packageId":"gaku.curated-test","dllFilename":"GakuTestOfficial.dll"}})"));
    CHECK(uninst["ok"] == true);
    CHECK(GakuMarket::Utils::ReadTextFile(localRoot / L"Staging" / L"pending-updates.json", pendingText, err));
    const json uninstDoc = json::parse(pendingText);
    CHECK(uninstDoc["operations"].size() == 1);
    CHECK(uninstDoc["operations"][0]["manifestTargetRelPath"] == "PluginData/gaku.market/manifests/gaku.curated-test.json");
    CHECK(uninstDoc["operations"][0]["manifestPayloadRelPath"] == "");
}

void TestForkIdentityChannelSortingAndReplacement() {
    using namespace GakuMarket;
    using namespace GakuMarket::Catalog;

    // 1. Same plugin ID from two different repositories -> preserved as two distinct entries!
    // 2. Custom feed defaults to author + unreviewed, honors explicit distributionChannel, clamps reviewStatus.
    // 3. Sorting: max(pushedAt, latestRelease.publishedAt) -> manifest updatedAt fallback -> addedAt tiebreaker.
    const std::string curatedJson = R"({
      "packages": [
        {
          "addedAt": "2026-11-10T00:00:00Z",
          "distributionChannel": "author",
          "reviewStatus": "reviewed",
          "pushedAt": "2026-11-29T08:00:00Z",
          "manifest": {
            "schema": "gakuloader-plugin/1",
            "id": "gakumotion",
            "kind": "plugin",
            "name": "GakuMotion",
            "authors": ["crested-ezios"],
            "maintainers": ["crested-ezios"],
            "links": { "repository": "https://github.com/crested-ezios/GakuMotion" },
            "install": { "layout": "plugins-root", "entryDll": "GakuMotion.dll" }
          },
          "releases": [
            { "version": "0.8.0", "publishedAtUtc": "2026-11-28T08:00:00Z", "downloadUrl": "https://github.com/crested-ezios/GakuMotion/releases/download/v0.8.0/GakuMotion.zip" }
          ]
        }
      ]
    })";

    const std::string taggedJson = R"({
      "generatedAt": "2026-12-02T00:00:00Z",
      "repositories": [
        {
          "fullName": "54yq/GakuMotion",
          "repositoryUrl": "https://github.com/54yq/GakuMotion",
          "defaultBranch": "main",
          "stars": 15,
          "pushedAt": "2026-12-01T12:00:00Z",
          "addedAt": "2026-12-01T12:00:00Z",
          "owner": { "login": "54yq", "displayName": "54yq", "profileUrl": "https://github.com/54yq" },
          "manifest": {
            "schema": "gakuloader-plugin/1",
            "id": "gakumotion",
            "kind": "plugin",
            "name": "GakuMotion",
            "authors": ["crested-ezios"],
            "maintainers": ["54yq"],
            "upstream": {
              "repository": "https://github.com/crested-ezios/GakuMotion",
              "relationship": "fork",
              "authors": ["crested-ezios"]
            },
            "links": { "repository": "https://github.com/54yq/GakuMotion" },
            "install": { "layout": "plugins-root", "entryDll": "GakuMotion.dll" }
          },
          "latestRelease": {
            "tag": "v0.8.0+gaku1",
            "version": "0.8.0+gaku1",
            "publishedAt": "2026-12-01T10:00:00Z",
            "downloadUrl": "https://github.com/54yq/GakuMotion/releases/download/v0.8.0+gaku1/GakuMotion.zip"
          }
        }
      ]
    })";

    const std::string customFeedJson = R"({
      "packages": [
        {
          "distributionChannel": "community",
          "reviewStatus": "reviewed",
          "manifest": {
            "schema": "gakuloader-plugin/1",
            "id": "custom.community-claim",
            "kind": "plugin",
            "name": "Custom Community Claim",
            "updatedAt": "2026-11-25T00:00:00Z",
            "links": { "repository": "https://github.com/someone/custom-comm" },
            "install": { "layout": "plugins-root", "entryDll": "CustomComm.dll" }
          }
        },
        {
          "manifest": {
            "schema": "gakuloader-plugin/1",
            "id": "custom.author-default",
            "kind": "plugin",
            "name": "Custom Author Default",
            "updatedAt": "2026-11-20T00:00:00Z",
            "links": { "repository": "https://github.com/someone/custom-auth" },
            "install": { "layout": "plugins-root", "entryDll": "CustomAuth.dll" }
          }
        }
      ]
    })";

    std::vector<ProvenanceSource> curSrcs, tagSrcs, custSrcs;
    std::map<std::string, PluginManifest> curMans, tagMans, custMans;
    std::string genAt, err;
    CHECK(ParseFeedJsonText(curatedJson, TrustTier::Curated, "curated", "Curated", kCuratedFeedUrl,
        curSrcs, curMans, genAt, err));
    CHECK(ParseFeedJsonText(taggedJson, TrustTier::GithubDiscovered, "github-snapshot", "Snapshot", kTaggedSnapshotUrl,
        tagSrcs, tagMans, genAt, err));
    CHECK(ParseFeedJsonText(customFeedJson, TrustTier::CustomFeed, "my-feed", "My Feed", "https://feed.example.com/feed.json",
        custSrcs, custMans, genAt, err));

    std::vector<std::pair<PluginManifest, ProvenanceSource>> items;
    items.emplace_back(curMans.at("gakumotion"), curSrcs[0]);
    items.emplace_back(tagMans.at("gakumotion"), tagSrcs[0]);
    items.emplace_back(custMans.at("custom.community-claim"), custSrcs[0]);
    items.emplace_back(custMans.at("custom.author-default"), custSrcs[1]);

    const auto catalog = MergeCatalogSources(items, {});
    CHECK(catalog.size() == 4);

    // Default sort order: 54yq/GakuMotion (2026-12-01T12:00:00Z pushedAt) > crested-ezios/GakuMotion (2026-11-29T08:00:00Z)
    // > custom.community-claim (manifest updatedAt 2026-11-25) > custom.author-default (2026-11-20)
    CHECK(catalog[0].repoFullName == "54yq/GakuMotion");
    CHECK(catalog[0].effectiveUpdatedAtUtc == "2026-12-01T12:00:00Z");
    CHECK(catalog[0].releases[0].version == "0.8.0+gaku1");
    CHECK(catalog[0].distributionChannel == DistributionChannel::Author);
    CHECK(catalog[0].reviewStatus == ReviewStatus::Unreviewed);

    CHECK(catalog[1].repoFullName == "crested-ezios/GakuMotion");
    CHECK(catalog[1].distributionChannel == DistributionChannel::Author);
    CHECK(catalog[1].reviewStatus == ReviewStatus::Reviewed);

    // custom-feed: clamps both distributionChannel (ONLY Gaku-Mod-Tools/* gets Community) and reviewStatus to Unreviewed!
    CHECK(catalog[2].manifest.id == "custom.community-claim");
    CHECK(catalog[2].primaryTier == TrustTier::CustomFeed);
    CHECK(catalog[2].distributionChannel == DistributionChannel::Author);
    CHECK(catalog[2].reviewStatus == ReviewStatus::Unreviewed);
    CHECK(catalog[2].unreviewed == true);
    CHECK(catalog[2].effectiveUpdatedAtUtc == "2026-11-25T00:00:00Z");

    CHECK(catalog[3].manifest.id == "custom.author-default");
    CHECK(catalog[3].primaryTier == TrustTier::CustomFeed);
    CHECK(catalog[3].distributionChannel == DistributionChannel::Author);
    CHECK(catalog[3].reviewStatus == ReviewStatus::Unreviewed);

    // Cross-repo Fork conflict: installed from crested-ezios/GakuMotion -> planning 54yq/GakuMotion requires replacement!
    InstallReceipt installedRec;
    installedRec.packageId = "gakumotion";
    installedRec.version = "0.7.9";
    installedRec.originTier = TrustTier::Curated;
    installedRec.originFeedId = "curated";
    installedRec.repoFullName = "crested-ezios/GakuMotion";
    installedRec.repositoryUrl = "https://github.com/crested-ezios/GakuMotion";
    installedRec.ownedFiles = {"plugins/GakuMotion.dll"};

    HostBuildSnapshot host;
    host.loaderVersion = "1.2.0";
    MarketConfig cfg;

    // Updating same repo succeeds without replacement prompt
    const auto sameRepoPlan = ResolveInstallPlan(
        "gakumotion", catalog, {{"gakumotion", installedRec}}, {}, host, cfg,
        "", std::nullopt, false, "", "crested-ezios/GakuMotion", false);
    CHECK(sameRepoPlan.allowed);
    CHECK(!sameRepoPlan.requiresReplacement);
    CHECK(sameRepoPlan.steps[0].isUpdate);

    // Installing different Fork without confirmReplace is blocked with requiresReplacement
    const auto forkBlockedPlan = ResolveInstallPlan(
        "gakumotion", catalog, {{"gakumotion", installedRec}}, {}, host, cfg,
        "", std::nullopt, false, "", "54yq/GakuMotion", false);
    CHECK(!forkBlockedPlan.allowed);
    CHECK(forkBlockedPlan.requiresReplacement);
    CHECK(forkBlockedPlan.conflictingRepo == "crested-ezios/GakuMotion");

    // Confirming replacement allows staging the Fork
    const auto forkReplacePlan = ResolveInstallPlan(
        "gakumotion", catalog, {{"gakumotion", installedRec}}, {}, host, cfg,
        "", std::nullopt, false, "", "54yq/GakuMotion", true);
    CHECK(forkReplacePlan.allowed);
    CHECK(forkReplacePlan.steps.size() == 1);
    CHECK(forkReplacePlan.steps[0].repoFullName == "54yq/GakuMotion");
    CHECK(forkReplacePlan.steps[0].targetVersion == "0.8.0+gaku1");
    CHECK(forkReplacePlan.steps[0].isReplacement);
    CHECK(!forkReplacePlan.steps[0].isUpdate);

    // Verify icon / iconDark resolution and China mirror rewrite in Bridge snapshot
    PluginManifest iconMan;
    CHECK(ParseManifestJsonText(R"({
      "schema": "gakuloader-plugin/1",
      "id": "gaku.icon-test",
      "kind": "plugin",
      "name": "Icon Test",
      "icon": "assets/icon-light.svg",
      "iconDark": "assets/icon-dark.svg",
      "links": { "repository": "https://github.com/crested-ezios/IconTest" },
      "install": { "layout": "plugins-root", "entryDll": "IconTest.dll" }
    })", iconMan, err));
    ProvenanceSource iconSrc;
    iconSrc.tier = TrustTier::Curated;
    iconSrc.feedId = "curated";
    iconSrc.repoFullName = "crested-ezios/IconTest";
    iconSrc.defaultBranch = "main";
    const auto iconCat = MergeCatalogSources({{iconMan, iconSrc}}, {});
    CHECK(iconCat.size() == 1);
    CHECK(iconCat[0].iconUrl == "https://raw.githubusercontent.com/crested-ezios/IconTest/main/assets/icon-light.svg");
    CHECK(iconCat[0].iconDarkUrl == "https://raw.githubusercontent.com/crested-ezios/IconTest/main/assets/icon-dark.svg");
    const auto mirIcon = GakuMarket::Network::RewriteUrlForMirror(iconCat[0].iconUrl, true, "https://gh-proxy.com/");
    CHECK(mirIcon.usedMirror);
    CHECK(mirIcon.effectiveUrl == "https://cdn.jsdelivr.net/gh/crested-ezios/IconTest@main/assets/icon-light.svg");
}

void TestStartupCatalogCacheAndAsyncMultiLangDetail() {
    using namespace GakuMarket;
    using namespace GakuMarket::Catalog;

    const auto root = MakeTempDir("cache_and_docs");
    const auto localRoot = root / L"GakuLoader";
    const auto dataRoot = localRoot / L"PluginData" / L"gaku.market";
    std::filesystem::create_directories(dataRoot);

    MockHttpTransport http;
    http.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/official.json"] = {
        200,
        R"({"packages":[]})",
        "etag-off"
    };
    http.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/curated.json"] = {
        200,
        R"({
          "packages": [{
            "addedAt": "2026-12-01T00:00:00Z",
            "distributionChannel": "author",
            "reviewStatus": "reviewed",
            "manifest": {
              "schema": "gakuloader-plugin/1",
              "id": "gaku.docs-test",
              "kind": "plugin",
              "name": "Docs Test",
              "authors": ["crested-ezios"],
              "localizedReadmes": {
                "en": "README.md",
                "zh-CN": "README.zh-CN.md",
                "default": "README.md"
              },
              "links": { "repository": "https://github.com/crested-ezios/DocsTest" },
              "install": { "layout": "plugins-root", "entryDll": "DocsTest.dll" }
            }
          }]
        })",
        "etag-cur"
    };
    http.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/withdrawn.json"] = {
        200, R"({"withdrawn":[]})", "etag-w"
    };
    http.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/compatibility.json"] = {
        200,
        R"({
          "schema": "gakuloader-compatibility/1",
          "updatedAt": "2026-12-03T10:00:00Z",
          "entries": [
            {
              "id": "gaku.docs-test",
              "status": "compatible",
              "abiVersion": 1,
              "conflicts": [],
              "note": "Registry compatibility verified"
            }
          ]
        })",
        "etag-compat"
    };
    http.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/dist/tagged.json"] = {
        200, R"({"generatedAt":"2099-01-01T00:00:00Z","repositories":[]})", "etag-snap"
    };
    http.routes["https://raw.githubusercontent.com/crested-ezios/DocsTest/main/README.md"] = {
        200, "English Default README", ""
    };
    http.routes["https://raw.githubusercontent.com/crested-ezios/DocsTest/main/README.zh-CN.md"] = {
        200, "简体中文 README", ""
    };
    http.routes["https://raw.githubusercontent.com/crested-ezios/DocsTest/main/CHANGELOG.md"] = {
        200, "## v1.0.0\nInitial release", ""
    };

    // 1. Refresh populates catalog-cache.json on disk.
    {
        GakuMarket::WebPanel::HostHooks hooks;
        hooks.localRoot = localRoot;
        hooks.dataRoot = dataRoot;
        GakuMarket::WebPanel::Bridge b1(http, std::move(hooks), true);
        const auto ref = json::parse(b1.HandleMessageForTest(
            R"({"v":1,"type":"request","id":1,"method":"catalog.refresh","params":{}})"));
        CHECK(ref["ok"] == true);
        CHECK(std::filesystem::exists(dataRoot / L"catalog-cache.json"));
    }

    // 2. Restarting Bridge with zero network calls immediately restores gaku.docs-test from catalog-cache.json!
    http.recordedRequests.clear();
    {
        std::vector<std::pair<std::string, json>> events;
        GakuMarket::WebPanel::HostHooks hooks;
        hooks.localRoot = localRoot;
        hooks.dataRoot = dataRoot;
        GakuMarket::WebPanel::Bridge b2(http, std::move(hooks), true);
        b2.SetEventSink([](void* ud, const char* evtJson) {
            auto* ev = static_cast<std::vector<std::pair<std::string, json>>*>(ud);
            const auto doc = json::parse(evtJson);
            ev->emplace_back(doc.value("name", ""), doc["payload"]);
        }, &events);
        b2.OnShow();
        b2.OnUiTick();

        CHECK(http.recordedRequests.empty()); // Zero network I/O on startup!
        const auto st = json::parse(b2.HandleMessageForTest(
            R"({"v":1,"type":"request","id":2,"method":"state.get","params":{}})"));
        bool foundDocsTest = false;
        for (const auto& c : st["result"]["catalog"]) {
            if (c["id"] == "gaku.docs-test") {
                foundDocsTest = true;
                CHECK(c["localizedReadmes"]["zh-CN"] == "README.zh-CN.md");
                CHECK(c["compatibility"]["source"] == "registry");
                CHECK(c["compatibility"]["status"] == "compatible");
            }
            if (c["id"] == "gaku.market") {
                CHECK(c["compatibility"]["source"] == "manifest");
            }
        }
        CHECK(foundDocsTest);

        // 3. Request detail in "en" -> fetches ONLY README.md + CHANGELOG.md (NOT README.zh-CN.md!).
        events.clear();
        http.recordedRequests.clear();
        const auto detEn = json::parse(b2.HandleMessageForTest(
            R"({"v":1,"type":"request","id":3,"method":"catalog.getDetail","params":{"packageId":"gaku.docs-test","lang":"en","requestId":"req-en"}})"));
        CHECK(detEn["ok"] == true);
        CHECK(detEn["result"]["loading"] == true);
        bool sawLoadedEn = false;
        for (const auto& [name, payload] : events) {
            if (name == "detail.loaded" && payload.value("requestId", "") == "req-en") {
                sawLoadedEn = true;
                CHECK(payload["entry"]["readmeByLang"]["en"] == "English Default README");
                CHECK(payload["entry"]["readmeByLang"]["default"] == "English Default README");
                CHECK(!payload["entry"]["readmeByLang"].contains("zh-CN"));
            }
        }
        CHECK(sawLoadedEn);
        for (const auto& [url, _] : http.recordedRequests) {
            CHECK(url.find("README.zh-CN.md") == std::string::npos);
        }

        // Repeating "en" returns immediately with loading=false and 0 HTTP calls.
        http.recordedRequests.clear();
        const auto detEnCached = json::parse(b2.HandleMessageForTest(
            R"({"v":1,"type":"request","id":4,"method":"catalog.getDetail","params":{"packageId":"gaku.docs-test","lang":"en","requestId":"req-en-2"}})"));
        CHECK(detEnCached["result"]["loading"] == false);
        CHECK(http.recordedRequests.empty());

        // Switching to "zh-CN" fetches ONLY README.zh-CN.md on demand.
        events.clear();
        http.recordedRequests.clear();
        const auto detZh = json::parse(b2.HandleMessageForTest(
            R"({"v":1,"type":"request","id":5,"method":"catalog.getDetail","params":{"packageId":"gaku.docs-test","lang":"zh-CN","requestId":"req-zh"}})"));
        CHECK(detZh["result"]["loading"] == true);
        CHECK(http.recordedRequests.size() == 1);
        CHECK(http.recordedRequests[0].first.find("README.zh-CN.md") != std::string::npos);
        bool sawLoadedZh = false;
        for (const auto& [name, payload] : events) {
            if (name == "detail.loaded" && payload.value("requestId", "") == "req-zh") {
                sawLoadedZh = true;
                CHECK(payload["entry"]["readmeByLang"]["zh-CN"] == "简体中文 README");
            }
        }
        CHECK(sawLoadedZh);

        // Switching to "ja" (missing on repo) records attemptedReadmeLangs and avoids re-fetching 404.
        http.recordedRequests.clear();
        events.clear();
        const auto detJa = json::parse(b2.HandleMessageForTest(
            R"({"v":1,"type":"request","id":6,"method":"catalog.getDetail","params":{"packageId":"gaku.docs-test","lang":"ja","requestId":"req-ja"}})"));
        CHECK(detJa["result"]["loading"] == true);
        http.recordedRequests.clear();
        const auto detJaAgain = json::parse(b2.HandleMessageForTest(
            R"({"v":1,"type":"request","id":7,"method":"catalog.getDetail","params":{"packageId":"gaku.docs-test","lang":"ja","requestId":"req-ja-2"}})"));
        CHECK(detJaAgain["result"]["loading"] == false);
        CHECK(http.recordedRequests.empty());

        // 4. CancelToken aborts mid-fetch without mutating entry or emitting detail.loaded.
        CatalogEntry cancelEntry;
        cancelEntry.manifest.id = "gaku.cancel-test";
        cancelEntry.repoFullName = "crested-ezios/CancelTest";
        cancelEntry.defaultBranch = "main";
        auto cancelToken = std::make_shared<GakuMarket::Network::CancelToken>();
        http.onRequest = [&](const std::string&, const GakuMarket::Network::HttpRequestOptions&) {
            cancelToken->Cancel();
        };
        const bool completed = FetchEntryDocs(http, MarketConfig{}, dataRoot, cancelEntry, "en", cancelToken);
        http.onRequest = nullptr;
        CHECK(!completed);
        CHECK(cancelEntry.readmeByLang.empty());
        CHECK(cancelEntry.attemptedReadmeLangs.empty());
    }
}

void TestPhase1ManifestThreeStateAndConsistency() {
    using namespace GakuMarket;
    using namespace GakuMarket::Catalog;

    const auto root = MakeTempDir("phase1_manifest_3state");
    const auto localRoot = root / L"GakuLoader";
    const auto dataRoot = localRoot / L"PluginData" / L"gaku.market";
    std::filesystem::create_directories(dataRoot / L"manifests");

    // Pre-existing installed manifest at v0.1.0 must NOT be overwritten by catalog refresh!
    const std::string installedManifestStr = R"({
      "schema": "gakuloader-plugin/1",
      "id": "gaku.reltest",
      "kind": "plugin",
      "name": "Installed RelTest",
      "version": "0.1.0",
      "compatibility": { "minLoaderVersion": ">=1.0.0", "abiVersion": 1 },
      "install": { "layout": "plugins-root", "entryDll": "RelTest.dll" }
    })";
    std::string err;
    CHECK(Utils::WriteTextAtomic(dataRoot / L"manifests" / L"gaku.reltest.json", installedManifestStr, err));

    MockHttpTransport http;
    http.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/official.json"] = {
        200, R"({"packages":[]})", ""
    };
    http.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/curated.json"] = {
        200, R"({"packages":[]})", ""
    };
    http.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/withdrawn.json"] = {
        200, R"({"withdrawn":[]})", ""
    };
    http.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/dist/tagged.json"] = {
        200,
        R"({
          "generatedAt": "2099-01-01T00:00:00Z",
          "repositories": [
            {
              "fullName": "dev/RelTest",
              "repositoryUrl": "https://github.com/dev/RelTest",
              "manifest": {
                "schema": "gakuloader-plugin/1",
                "id": "gaku.reltest",
                "kind": "plugin",
                "name": "Catalog RelTest",
                "version": "0.2.0",
                "compatibility": { "minLoaderVersion": ">=1.2.0", "abiVersion": 1 },
                "install": { "layout": "plugins-root", "entryDll": "RelTest.dll" }
              },
              "releases": [
                {
                  "tag_name": "v0.2.0",
                  "version": "0.2.0",
                  "downloadUrl": "https://github.com/dev/RelTest/releases/download/v0.2.0/RelTest.zip"
                },
                {
                  "tag_name": "v0.1.0",
                  "version": "0.1.0",
                  "downloadUrl": "https://github.com/dev/RelTest/releases/download/v0.1.0/RelTest.zip"
                }
              ]
            }
          ]
        })",
        ""
    };
    // Tag v0.1.0 has its own historical manifest allowing >=1.1.0; tag v0.2.0 returns 404 (fallback to catalog).
    http.routes["https://raw.githubusercontent.com/dev/RelTest/v0.1.0/gakuloader-plugin.json"] = {
        200,
        R"({
          "schema": "gakuloader-plugin/1",
          "id": "gaku.reltest",
          "kind": "plugin",
          "name": "Historical RelTest 0.1.0",
          "version": "0.1.0",
          "compatibility": { "minLoaderVersion": ">=1.1.0", "abiVersion": 1 },
          "install": { "layout": "plugins-root", "entryDll": "RelTest.dll" }
        })",
        ""
    };

    MarketConfig cfg;
    const auto refreshed = RefreshCatalogFromNetwork(http, cfg, dataRoot, false, true);

    // Installed manifest on disk was NOT overwritten by catalog refresh!
    std::string afterRefreshManifest;
    CHECK(Utils::ReadTextFile(dataRoot / L"manifests" / L"gaku.reltest.json", afterRefreshManifest, err));
    CHECK(afterRefreshManifest == installedManifestStr);

    // Old host 1.1.0: v0.2.0 (falls back to catalog >=1.2.0) is blocked, but v0.1.0 (tag manifest >=1.1.0) succeeds and caches under release-manifests!
    HostBuildSnapshot oldHost;
    oldHost.loaderVersion = "1.1.0";
    const auto plan020 = ResolveInstallPlan(
        "gaku.reltest", refreshed.entries, {}, {}, oldHost, cfg, "0.2.0",
        std::nullopt, false, "", "dev/RelTest", false, &http, dataRoot);
    CHECK(!plan020.allowed);

    const auto plan010 = ResolveInstallPlan(
        "gaku.reltest", refreshed.entries, {}, {}, oldHost, cfg, "0.1.0",
        std::nullopt, false, "", "dev/RelTest", false, &http, dataRoot);
    CHECK(plan010.allowed);
    CHECK(plan010.steps.size() == 1);
    CHECK(plan010.steps[0].releaseTag == "v0.1.0");
    CHECK(std::filesystem::exists(dataRoot / L"feeds-cache" / L"release-manifests"));

    // Package-internal consistency check in StagePackageInstallOrUpdate:
    // Embedded manifest with mismatched entryDll must fail and clean up payloadDir!
    ZipBuildEntry dll;
    dll.name = "RelTest.dll";
    dll.rawData = {'M', 'Z', 'O', 'K'};
    ZipBuildEntry badManifest;
    badManifest.name = "gakuloader-plugin.json";
    const std::string badManStr = R"({"schema":"gakuloader-plugin/1","id":"gaku.reltest","kind":"plugin","name":"Bad","install":{"layout":"plugins-root","entryDll":"WrongName.dll"}})";
    badManifest.rawData.assign(badManStr.begin(), badManStr.end());
    const auto badZip = BuildZipBytes({dll, badManifest});
    http.routes["https://github.com/dev/RelTest/releases/download/v0.1.0/RelTest.zip"] = {
        200, std::string(badZip.begin(), badZip.end()), ""
    };

    const CatalogEntry* relEntry = nullptr;
    for (const auto& e : refreshed.entries) {
        if (e.manifest.id == "gaku.reltest") relEntry = &e;
    }
    CHECK(relEntry != nullptr);
    Staging::StagedOpSummary staged;
    CHECK(!Staging::StagePackageInstallOrUpdate(
        http, cfg, localRoot, dataRoot, *relEntry, relEntry->allSources.front(),
        relEntry->releases[1], std::nullopt, false, staged, err, oldHost));
    CHECK(err.find("entryDll mismatch") != std::string::npos);
    CHECK(!std::filesystem::exists(localRoot / L"Staging" / L"pending-updates.json"));
}

void TestPhase1DependencyBindingAndOriginPinning() {
    using namespace GakuMarket;
    using namespace GakuMarket::Catalog;

    // 1. CheckOriginPinning: unknown source MUST NOT match known repo, and LocalManual must not match remote!
    InstallReceipt knownRepoRec;
    knownRepoRec.packageId = "gaku.x";
    knownRepoRec.originTier = TrustTier::Curated;
    knownRepoRec.originFeedId = "curated";
    knownRepoRec.repoFullName = "owner/repo";
    CHECK(!CheckOriginPinning(knownRepoRec, TrustTier::Curated, "curated", "", "").originMatches);

    InstallReceipt unknownRepoRec;
    unknownRepoRec.packageId = "gaku.x";
    unknownRepoRec.originTier = TrustTier::LocalManual;
    unknownRepoRec.originFeedId = "";
    unknownRepoRec.originUrl = "";
    CHECK(!CheckOriginPinning(unknownRepoRec, TrustTier::Curated, "curated", kCuratedFeedUrl, "owner/repo").originMatches);
    CHECK(!CheckOriginPinning(unknownRepoRec, TrustTier::Curated, "curated", "", "").originMatches);

    InstallReceipt customEmptyRepoRec;
    customEmptyRepoRec.packageId = "gaku.x";
    customEmptyRepoRec.originTier = TrustTier::CustomFeed;
    customEmptyRepoRec.originFeedId = "f1";
    customEmptyRepoRec.originUrl = "https://a.example/feed.json";
    CHECK(!CheckOriginPinning(customEmptyRepoRec, TrustTier::CustomFeed, "f1", "https://b.example/feed.json", "").originMatches);
    CHECK(CheckOriginPinning(customEmptyRepoRec, TrustTier::CustomFeed, "f1", "https://a.example/feed.json", "").originMatches);

    // 2. Recursive dependency selection:
    //    (a) Multiple unreviewed GithubDiscovered forks at highest tier -> blocked with ambiguity!
    PluginManifest appM, depFork1, depFork2;
    std::string err;
    CHECK(ParseManifestJsonText(R"({
      "schema": "gakuloader-plugin/1",
      "id": "gaku.consumer",
      "kind": "plugin",
      "name": "Consumer",
      "dependencies": [{ "id": "gaku.shareddep", "versionRange": ">=1.0.0", "kind": "required" }],
      "install": { "layout": "plugins-root", "entryDll": "Consumer.dll" }
    })", appM, err));
    CHECK(ParseManifestJsonText(R"({
      "schema": "gakuloader-plugin/1",
      "id": "gaku.shareddep",
      "kind": "plugin",
      "name": "Dep Fork 1",
      "links": { "repository": "https://github.com/fork1/SharedDep" },
      "install": { "layout": "plugins-root", "entryDll": "SharedDep.dll" }
    })", depFork1, err));
    CHECK(ParseManifestJsonText(R"({
      "schema": "gakuloader-plugin/1",
      "id": "gaku.shareddep",
      "kind": "plugin",
      "name": "Dep Fork 2",
      "links": { "repository": "https://github.com/fork2/SharedDep" },
      "install": { "layout": "plugins-root", "entryDll": "SharedDep.dll" }
    })", depFork2, err));

    auto mkSrc = [](TrustTier tier, const std::string& feedId, const std::string& repo, const std::string& ver, const std::string& ts) {
        ProvenanceSource s;
        s.tier = tier;
        s.feedId = feedId;
        s.repoFullName = repo;
        s.pushedAtUtc = ts;
        s.hasRelease = true;
        s.releases.push_back({ver, false, ts, "https://example.com/" + repo + ".zip", "pkg.zip", "", "", "", 10});
        return s;
    };

    const auto ambigCatalog = MergeCatalogSources({
        {appM, mkSrc(TrustTier::Curated, "curated", "org/Consumer", "1.0.0", "2026-12-01T00:00:00Z")},
        {depFork1, mkSrc(TrustTier::GithubDiscovered, "github-live", "fork1/SharedDep", "1.0.0", "2026-12-01T00:00:00Z")},
        {depFork2, mkSrc(TrustTier::GithubDiscovered, "github-live", "fork2/SharedDep", "1.1.0", "2026-12-02T00:00:00Z")},
    }, {});

    HostBuildSnapshot host;
    host.loaderVersion = "1.2.0";
    MarketConfig cfg;

    const auto planAmbig = ResolveInstallPlan("gaku.consumer", ambigCatalog, {}, {}, host, cfg);
    CHECK(!planAmbig.allowed);
    CHECK(planAmbig.blockReason.find("Ambiguous dependency sources") != std::string::npos);

    //    (b) Adding a Curated source for gaku.shareddep resolves ambiguity in favor of Curated even though fork2 pushed later!
    PluginManifest depCurated = depFork1;
    depCurated.repositoryUrl = "https://github.com/official/SharedDep";
    const auto resolvedCatalog = MergeCatalogSources({
        {appM, mkSrc(TrustTier::Curated, "curated", "org/Consumer", "1.0.0", "2026-12-01T00:00:00Z")},
        {depCurated, mkSrc(TrustTier::Curated, "curated", "official/SharedDep", "1.0.0", "2026-11-01T00:00:00Z")},
        {depFork2, mkSrc(TrustTier::GithubDiscovered, "github-live", "fork2/SharedDep", "1.1.0", "2026-12-02T00:00:00Z")},
    }, {});

    const auto planCuratedDep = ResolveInstallPlan("gaku.consumer", resolvedCatalog, {}, {}, host, cfg);
    CHECK(planCuratedDep.allowed);
    CHECK(planCuratedDep.steps.size() == 2);
    CHECK(planCuratedDep.steps[0].packageId == "gaku.shareddep");
    CHECK(planCuratedDep.steps[0].repoFullName == "official/SharedDep");

    //    (c) If gaku.shareddep is installed from fork1/SharedDep at 0.9.0 (needs update for >=1.0.0),
    //        ResolveInstallPlan binds to fork1/SharedDep, or blocks cross-repo if fork1 is gone!
    InstallReceipt depRec;
    depRec.packageId = "gaku.shareddep";
    depRec.version = "0.9.0";
    depRec.originTier = TrustTier::GithubDiscovered;
    depRec.originFeedId = "github-live";
    depRec.repoFullName = "fork1/SharedDep";
    depRec.ownedFiles = {"plugins/SharedDep.dll"};

    const auto planCrossDepBlocked = ResolveInstallPlan(
        "gaku.consumer", resolvedCatalog, {{"gaku.shareddep", depRec}}, {}, host, cfg);
    CHECK(!planCrossDepBlocked.allowed);
    CHECK(planCrossDepBlocked.requiresReplacement);
    CHECK(planCrossDepBlocked.conflictingPackageId == "gaku.shareddep");
    CHECK(planCrossDepBlocked.conflictingRepo == "fork1/SharedDep");
}

void TestPhase1FullFileOwnershipInPlanConflictsAndRollback() {
    using namespace GakuMarket;

    const auto root = MakeTempDir("phase1_ownership_rollback");
    const auto localRoot = root / L"GakuLoader";
    const auto dataRoot = localRoot / L"PluginData" / L"gaku.market";
    const auto pluginsDir = localRoot / L"plugins";
    std::filesystem::create_directories(dataRoot / L"receipts");
    std::filesystem::create_directories(pluginsDir / L"libs");

    // Build two ZIPs sharing "plugins/libs/shared.dll" to test in-plan conflict + atomic rollback!
    ZipBuildEntry depDll{"DepA.dll", {'M', 'Z', 'D', 'A'}, {}, 0, 0};
    ZipBuildEntry sharedLib{"libs/shared.dll", {'M', 'Z', 'S', '1'}, {}, 0, 0};
    const auto depZip = BuildZipBytes({depDll, sharedLib});

    ZipBuildEntry appDll{"AppB.dll", {'M', 'Z', 'A', 'B'}, {}, 0, 0};
    ZipBuildEntry sharedLib2{"libs/shared.dll", {'M', 'Z', 'S', '2'}, {}, 0, 0};
    const auto appZip = BuildZipBytes({appDll, sharedLib2});

    // Build replacement fork ZIP with new entryDll ("AppBNew.dll")
    ZipBuildEntry newAppDll{"AppBNew.dll", {'M', 'Z', 'N', 'W'}, {}, 0, 0};
    const auto newForkZip = BuildZipBytes({newAppDll});

    MockHttpTransport http;
    http.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/official.json"] = {200, R"({"packages":[]})", ""};
    http.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/curated.json"] = {
        200,
        R"({
          "packages": [
            {
              "manifest": {
                "schema": "gakuloader-plugin/1",
                "id": "gaku.depa",
                "kind": "plugin",
                "name": "DepA",
                "links": { "repository": "https://github.com/org/DepA" },
                "install": { "layout": "plugins-root", "entryDll": "DepA.dll" }
              },
              "releases": [{ "version": "1.0.0", "downloadUrl": "https://example.com/DepA.zip" }]
            },
            {
              "manifest": {
                "schema": "gakuloader-plugin/1",
                "id": "gaku.appb",
                "kind": "plugin",
                "name": "AppB",
                "dependencies": [{ "id": "gaku.depa", "versionRange": ">=1.0.0", "kind": "required" }],
                "links": { "repository": "https://github.com/org/AppB" },
                "install": { "layout": "plugins-root", "entryDll": "AppB.dll" }
              },
              "releases": [{ "version": "1.0.0", "downloadUrl": "https://example.com/AppB.zip" }]
            },
            {
              "manifest": {
                "schema": "gakuloader-plugin/1",
                "id": "gaku.appb",
                "kind": "plugin",
                "name": "AppB Fork",
                "links": { "repository": "https://github.com/fork/AppB" },
                "install": { "layout": "plugins-root", "entryDll": "AppBNew.dll" }
              },
              "releases": [{ "version": "1.0.0", "downloadUrl": "https://example.com/AppBNew.zip" }]
            }
          ]
        })",
        ""
    };
    http.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/withdrawn.json"] = {200, R"({"withdrawn":[]})", ""};
    http.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/dist/tagged.json"] = {
        200, R"({"generatedAt":"2099-01-01T00:00:00Z","repositories":[]})", ""
    };
    http.routes["https://example.com/DepA.zip"] = {200, std::string(depZip.begin(), depZip.end()), ""};
    http.routes["https://example.com/AppB.zip"] = {200, std::string(appZip.begin(), appZip.end()), ""};
    http.routes["https://example.com/AppBNew.zip"] = {200, std::string(newForkZip.begin(), newForkZip.end()), ""};

    WebPanel::HostHooks hooks;
    hooks.localRoot = localRoot;
    hooks.dataRoot = dataRoot;
    hooks.getHostBuildInfo = [&]() {
        HostBuildSnapshot s;
        s.loaderVersion = "1.2.0";
        s.localRoot = Utils::WideToUtf8(localRoot.wstring());
        s.pluginsRoot = Utils::WideToUtf8(pluginsDir.wstring());
        return s;
    };

    WebPanel::Bridge bridge(http, std::move(hooks), true);
    bridge.HandleMessageForTest(R"({"v":1,"type":"request","id":1,"method":"catalog.refresh","params":{}})");

    // 1. In-plan conflict on libs/shared.dll -> fails and rolls back DepA payloadDir + leaves pending-updates.json absent!
    std::vector<std::pair<std::string, json>> events;
    bridge.SetEventSink([](void* ud, const char* evtJson) {
        auto* ev = static_cast<std::vector<std::pair<std::string, json>>*>(ud);
        const auto d = json::parse(evtJson);
        ev->emplace_back(d.value("name", ""), d["payload"]);
    }, &events);
    bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":2,"method":"package.install","params":{"packageId":"gaku.appb","repoFullName":"org/AppB"}})");
    bool sawJobFail = false;
    for (const auto& [name, payload] : events) {
        if (name == "job.completed" && payload.value("kind", "") == "package.install") {
            CHECK(payload["ok"] == false);
            CHECK(payload["message"].get<std::string>().find("libs/shared.dll") != std::string::npos);
            sawJobFail = true;
        }
    }
    CHECK(sawJobFail);
    CHECK(!std::filesystem::exists(localRoot / L"Staging" / L"pending-updates.json"));
    // Verify DepA's temporary payloadDir was cleaned up on rollback
    size_t remainingPayloads = 0;
    if (std::filesystem::exists(localRoot / L"Staging" / L"payloads")) {
        for (const auto& _ : std::filesystem::directory_iterator(localRoot / L"Staging" / L"payloads")) {
            (void)_;
            ++remainingPayloads;
        }
    }
    CHECK(remainingPayloads == 0);

    // 2. Unmanaged file already on disk (plugins/libs/shared.dll) blocks gaku.depa unless confirmReplace=true
    std::string err;
    CHECK(Utils::WriteTextAtomic(pluginsDir / L"libs" / L"shared.dll", "unmanaged", err));
    events.clear();
    bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":3,"method":"package.install","params":{"packageId":"gaku.depa","repoFullName":"org/DepA"}})");
    CHECK(!std::filesystem::exists(localRoot / L"Staging" / L"pending-updates.json"));

    events.clear();
    bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":4,"method":"package.install","params":{"packageId":"gaku.depa","repoFullName":"org/DepA","confirmReplace":true}})");
    CHECK(std::filesystem::exists(localRoot / L"Staging" / L"pending-updates.json"));

    // 3. Replacing installed fork with different entryDll writes iniPluginCleanup: ["AppB.dll"]!
    InstallReceipt oldForkRec;
    oldForkRec.packageId = "gaku.appb";
    oldForkRec.kind = "plugin";
    oldForkRec.version = "0.9.0";
    oldForkRec.originTier = TrustTier::Curated;
    oldForkRec.originFeedId = "curated";
    oldForkRec.repoFullName = "org/AppB";
    oldForkRec.entryDll = "AppB.dll";
    oldForkRec.ownedFiles = {"plugins/AppB.dll"};
    CHECK(Catalog::SaveReceipt(dataRoot, oldForkRec, err));

    bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":5,"method":"package.install","params":{"packageId":"gaku.appb","repoFullName":"fork/AppB","confirmReplace":true}})");
    std::string pendingText;
    CHECK(Utils::ReadTextFile(localRoot / L"Staging" / L"pending-updates.json", pendingText, err));
    const json pendingDoc = json::parse(pendingText);
    bool foundCleanup = false;
    for (const auto& op : pendingDoc["operations"]) {
        if (op["packageId"] == "gaku.appb") {
            CHECK(op["iniPluginCleanup"] == json::array({"AppB.dll"}));
            CHECK(op["iniPluginEnable"]["dllFilename"] == "AppBNew.dll");
            foundCleanup = true;
        }
    }
    CHECK(foundCleanup);
}

void TestPhase1UninstallReverseDepsAndForce() {
    using namespace GakuMarket;

    const auto root = MakeTempDir("phase1_reverse_deps");
    const auto localRoot = root / L"GakuLoader";
    const auto dataRoot = localRoot / L"PluginData" / L"gaku.market";
    std::filesystem::create_directories(dataRoot / L"receipts");
    std::filesystem::create_directories(dataRoot / L"manifests");

    std::string err;
    InstallReceipt libRec;
    libRec.packageId = "gaku.lib";
    libRec.kind = "plugin";
    libRec.version = "1.0.0";
    libRec.entryDll = "Lib.dll";
    libRec.ownedFiles = {"plugins/Lib.dll"};
    CHECK(Catalog::SaveReceipt(dataRoot, libRec, err));

    InstallReceipt appRec;
    appRec.packageId = "gaku.app";
    appRec.kind = "plugin";
    appRec.version = "1.0.0";
    appRec.entryDll = "App.dll";
    appRec.ownedFiles = {"plugins/App.dll"};
    CHECK(Catalog::SaveReceipt(dataRoot, appRec, err));

    CHECK(Utils::WriteTextAtomic(dataRoot / L"manifests" / L"gaku.app.json", R"({
      "schema": "gakuloader-plugin/1",
      "id": "gaku.app",
      "kind": "plugin",
      "name": "App",
      "dependencies": [{ "id": "gaku.lib", "versionRange": ">=1.0.0", "kind": "required" }],
      "install": { "layout": "plugins-root", "entryDll": "App.dll" }
    })", err));

    MockHttpTransport http;
    WebPanel::HostHooks hooks;
    hooks.localRoot = localRoot;
    hooks.dataRoot = dataRoot;
    WebPanel::Bridge bridge(http, std::move(hooks), true);

    const auto blocked = json::parse(bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":1,"method":"package.uninstall","params":{"packageId":"gaku.lib"}})"));
    CHECK(blocked["ok"] == false);
    CHECK(blocked["error"]["message"].get<std::string>().find("gaku.app") != std::string::npos);

    const auto forced = json::parse(bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":2,"method":"package.uninstall","params":{"packageId":"gaku.lib","force":true}})"));
    CHECK(forced["ok"] == true);
}

void TestPhase2RevisionContractAndAbi() {
    using namespace GakuMarket;
    using namespace GakuMarket::Catalog;

    // 1. C ABI layout & base-size checks
    static_assert(GAKU_METADATA_V1_BASE_SIZE == offsetof(GakuPluginMetadataV1, hasRevision),
                  "GAKU_METADATA_V1_BASE_SIZE mismatch");
    static_assert(GAKU_PLUGINS_SUMMARY_V1_BASE_SIZE == offsetof(GakuPluginSummaryV1, hasRevision),
                  "GAKU_PLUGINS_SUMMARY_V1_BASE_SIZE mismatch");
    static_assert(GAKU_PLUGIN_FILE_ENTRY_V1_BASE_SIZE == offsetof(GakuPluginFileEntryV1, hasRevision),
                  "GAKU_PLUGIN_FILE_ENTRY_V1_BASE_SIZE mismatch");
    static_assert(sizeof(GakuPluginMetadataV1) == GAKU_METADATA_V1_BASE_SIZE + 8,
                  "GakuPluginMetadataV1 tail extension size mismatch");
    static_assert(sizeof(GakuPluginSummaryV1) == GAKU_PLUGINS_SUMMARY_V1_BASE_SIZE + 8,
                  "GakuPluginSummaryV1 tail extension size mismatch");
    static_assert(sizeof(GakuPluginFileEntryV1) == GAKU_PLUGIN_FILE_ENTRY_V1_BASE_SIZE + 8,
                  "GakuPluginFileEntryV1 tail extension size mismatch");

    // 2. ComparePackageReleaseVersion contract
    CHECK(ComparePackageReleaseVersion("1.0.0", 1, "1.1.0", 0) < 0);
    CHECK(ComparePackageReleaseVersion("1.1.0", 0, "1.0.0", 99) > 0);
    CHECK(ComparePackageReleaseVersion("1.0.0", 1, "1.0.0", 2) < 0);
    CHECK(ComparePackageReleaseVersion("1.0.0", 2, "1.0.0", 1) > 0);
    CHECK(ComparePackageReleaseVersion("1.0.0", 2, "1.0.0", 2) == 0);
    CHECK(ComparePackageReleaseVersion("1.0.0", std::nullopt, "1.0.0", 2) == 0);
    CHECK(ComparePackageReleaseVersion("1.0.0", 1, "1.0.0", std::nullopt) == 0);
    CHECK(ComparePackageReleaseVersion("1.0.0", std::nullopt, "1.0.0", std::nullopt) == 0);

    // 3. Revision parsing (missing/null -> nullopt, 0 -> 0) + RunAutoStageOfficial
    const auto root = MakeTempDir("phase2_revision");
    const auto localRoot = root / L"GakuLoader";
    const auto dataRoot = localRoot / L"PluginData" / L"gaku.market";
    std::filesystem::create_directories(dataRoot / L"receipts");

    std::string err;
    PluginManifest m0, mNull;
    CHECK(ParseManifestJsonText(R"({
      "schema": "gakuloader-plugin/1",
      "id": "gaku.rev0",
      "kind": "plugin",
      "name": "Rev0",
      "version": "1.0.0",
      "revision": 0,
      "install": { "layout": "plugins-root", "entryDll": "Rev0.dll" }
    })", m0, err));
    CHECK(m0.revision.has_value() && *m0.revision == 0);

    CHECK(ParseManifestJsonText(R"({
      "schema": "gakuloader-plugin/1",
      "id": "gaku.revnull",
      "kind": "plugin",
      "name": "RevNull",
      "version": "1.0.0",
      "revision": null,
      "install": { "layout": "plugins-root", "entryDll": "RevNull.dll" }
    })", mNull, err));
    CHECK(!mNull.revision.has_value());

    // Auto-stage on same SemVer 1.0.0: rev 1 -> rev 2 stages; nullopt -> rev 2 does NOT stage!
    ZipBuildEntry dllRev{"OfficialRev.dll", {'M', 'Z', 'R', 'V'}, {}, 0, 0};
    const auto revZip = BuildZipBytes({dllRev});
    const std::string revZipSha = Crypto::ComputeSha256Hex(revZip.data(), revZip.size());

    PluginManifest offMan;
    CHECK(ParseManifestJsonText(R"({
      "schema": "gakuloader-plugin/1",
      "id": "gaku.offrev",
      "kind": "plugin",
      "name": "Official Rev",
      "links": { "repository": "https://github.com/Gaku-Mod-Tools/OffRev" },
      "install": { "layout": "plugins-root", "entryDll": "OfficialRev.dll" }
    })", offMan, err));

    ProvenanceSource offSrc;
    offSrc.tier = TrustTier::Official;
    offSrc.feedId = "official";
    offSrc.sourceUrl = kOfficialFeedUrl;
    offSrc.repoFullName = "Gaku-Mod-Tools/OffRev";
    offSrc.hasRelease = true;
    ReleaseAssetInfo rel;
    rel.version = "1.0.0";
    rel.releaseTag = "v1.0.0-r2";
    rel.revision = 2u;
    rel.assetName = "OffRev-1.0.0.zip";
    rel.downloadUrl = "https://github.com/Gaku-Mod-Tools/OffRev/releases/download/v1.0.0-r2/OffRev-1.0.0.zip";
    rel.sha256 = revZipSha;
    offSrc.releases.push_back(rel);

    const auto cat = MergeCatalogSources({{offMan, offSrc}}, {});
    MockHttpTransport http;
    http.routes[rel.downloadUrl] = {200, std::string(revZip.begin(), revZip.end()), ""};

    InstallReceipt recUnknownRev;
    recUnknownRev.packageId = "gaku.offrev";
    recUnknownRev.kind = "plugin";
    recUnknownRev.version = "1.0.0";
    recUnknownRev.revision = std::nullopt;
    recUnknownRev.originTier = TrustTier::Official;
    recUnknownRev.originFeedId = "official";
    recUnknownRev.repoFullName = "Gaku-Mod-Tools/OffRev";
    recUnknownRev.ownedFiles = {"plugins/OfficialRev.dll"};

    MarketConfig cfg;
    HostBuildSnapshot host;
    host.loaderVersion = "1.2.0";

    const auto noLoopRes = Staging::RunAutoStageOfficial(
        http, cfg, localRoot, dataRoot, cat, {{"gaku.offrev", recUnknownRev}}, host);
    CHECK(noLoopRes.newlyStaged.empty());

    InstallReceipt recRev1 = recUnknownRev;
    recRev1.revision = 1u;
    LocalPluginInfo loaded;
    loaded.pluginId = recRev1.packageId;
    loaded.version = "1.1.0";
    const auto staleReceiptRes = Staging::RunAutoStageOfficial(
        http, cfg, localRoot, dataRoot, cat, {{"gaku.offrev", recRev1}}, host, {loaded});
    CHECK(staleReceiptRes.newlyStaged.empty());
    const auto revUpdateRes = Staging::RunAutoStageOfficial(
        http, cfg, localRoot, dataRoot, cat, {{"gaku.offrev", recRev1}}, host);
    CHECK(revUpdateRes.newlyStaged.size() == 1);
    CHECK(revUpdateRes.newlyStaged[0].targetRevision == 2u);

    const auto hist = LoadAutoStageHistory(dataRoot);
    CHECK(!hist.empty());
    CHECK(hist[0].fromRevision == 1u);
    CHECK(hist[0].toRevision == 2u);
}

void TestPhase3CompanionComponent() {
    using namespace GakuMarket;
    using namespace GakuMarket::Catalog;

    // 1. ValidateManifestObj + MapArchivePathToTarget for kind == "component"
    PluginManifest compMan;
    std::string err;
    CHECK(ParseManifestJsonText(R"({
      "schema": "gakuloader-plugin/1",
      "id": "gaku.ffmpeg-comp",
      "kind": "component",
      "systemPlugin": true,
      "name": "FFmpeg Companion",
      "version": "1.0.0",
      "revision": 3,
      "install": { "layout": "plugins-root", "entryDll": "" }
    })", compMan, err));
    CHECK(compMan.kind == "component");
    CHECK(!compMan.systemPlugin); // Forced false!

    PluginManifest badComp;
    CHECK(!ParseManifestJsonText(R"({
      "schema": "gakuloader-plugin/1",
      "id": "gaku.bad-comp",
      "kind": "component",
      "name": "Bad Comp",
      "install": { "layout": "game-root-allowlist", "entryDll": "" }
    })", badComp, err));

    std::string tRoot, tRel;
    CHECK(Zip::MapArchivePathToTarget("component", "libs/avcodec-61.dll", tRoot, tRel, err));
    CHECK(tRoot == "plugins" && tRel == "libs/avcodec-61.dll");
    CHECK(!Zip::MapArchivePathToTarget("component", "version.dll", tRoot, tRel, err));
    CHECK(!Zip::MapArchivePathToTarget("component", "GakuLoader/tools/GakuUpdater.exe", tRoot, tRel, err));

    // 2. End-to-end install & uninstall for component via Bridge:
    //    No GakuPlugin_Query required, NO iniPluginEnable written on install OR uninstall!
    const auto root = MakeTempDir("phase3_component");
    const auto localRoot = root / L"GakuLoader";
    const auto dataRoot = localRoot / L"PluginData" / L"gaku.market";
    std::filesystem::create_directories(dataRoot / L"receipts");

    ZipBuildEntry codecDll{"libs/avcodec-61.dll", {'M', 'Z', 'A', 'V'}, {}, 0, 0};
    ZipBuildEntry compDll{"CompHelper.dll", {'M', 'Z', 'C', 'H'}, {}, 0, 0};
    const auto compZip = BuildZipBytes({codecDll, compDll});

    MockHttpTransport http;
    http.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/official.json"] = {200, R"({"packages":[]})", ""};
    http.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/curated.json"] = {
        200,
        R"({
          "packages": [{
            "manifest": {
              "schema": "gakuloader-plugin/1",
              "id": "gaku.ffmpeg-comp",
              "kind": "component",
              "name": "FFmpeg Companion",
              "version": "1.0.0",
              "revision": 3,
              "links": { "repository": "https://github.com/org/ffmpeg-comp" },
              "install": { "layout": "plugins-root", "entryDll": "" }
            },
            "releases": [{
              "tag_name": "v1.0.0-r3",
              "version": "1.0.0",
              "revision": 3,
              "assetName": "ffmpeg-comp.zip",
              "downloadUrl": "https://github.com/org/ffmpeg-comp/releases/download/v1.0.0-r3/ffmpeg-comp.zip"
            }]
          }]
        })",
        ""
    };
    http.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/main/withdrawn.json"] = {200, R"({"withdrawn":[]})", ""};
    http.routes["https://raw.githubusercontent.com/Gaku-Mod-Tools/GakuLoader-Registry/dist/tagged.json"] = {
        200, R"({"generatedAt":"2099-01-01T00:00:00Z","repositories":[]})", ""
    };
    http.routes["https://github.com/org/ffmpeg-comp/releases/download/v1.0.0-r3/ffmpeg-comp.zip"] = {
        200, std::string(compZip.begin(), compZip.end()), ""
    };

    WebPanel::HostHooks hooks;
    hooks.localRoot = localRoot;
    hooks.dataRoot = dataRoot;
    hooks.getHostBuildInfo = []() {
        HostBuildSnapshot s;
        s.loaderVersion = "1.2.0";
        return s;
    };
    hooks.getLocalPlugins = []() {
        // Simulate GakuLoader reporting CompHelper.dll as an auxiliary DLL without pluginId,
        // and NOT reporting libs/avcodec-61.dll.
        LocalPluginInfo lp;
        lp.dllFilename = "CompHelper.dll";
        lp.isAuxiliary = true;
        lp.configuredEnabled = false;
        return std::vector<LocalPluginInfo>{lp};
    };

    WebPanel::Bridge bridge(http, std::move(hooks), true);
    bridge.HandleMessageForTest(R"({"v":1,"type":"request","id":1,"method":"catalog.refresh","params":{}})");

    const auto planResp = json::parse(bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":2,"method":"package.planInstall","params":{"packageId":"gaku.ffmpeg-comp"}})"));
    CHECK(planResp["ok"] == true);
    CHECK(planResp["result"]["allowed"] == true);
    CHECK(planResp["result"]["steps"][0]["kind"] == "component");
    CHECK(planResp["result"]["steps"][0]["targetRevision"] == 3);
    CHECK(planResp["result"]["steps"][0]["releaseTag"] == "v1.0.0-r3");

    bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":3,"method":"package.install","params":{"packageId":"gaku.ffmpeg-comp"}})");
    std::string pendingText;
    CHECK(Utils::ReadTextFile(localRoot / L"Staging" / L"pending-updates.json", pendingText, err));
    const json installDoc = json::parse(pendingText);
    CHECK(installDoc["operations"].size() == 1);
    const auto& instOp = installDoc["operations"][0];
    CHECK(instOp["kind"] == "component");
    CHECK(instOp["targetRevision"] == 3);
    CHECK(!instOp.contains("iniPluginEnable"));

    // Simulate committed receipt and verify BuildSnapshotJson associates localPlugins & receipts cleanly
    std::string stagedRecText;
    const auto stagedPayload = localRoot / L"Staging" / L"payloads" / Utils::Utf8ToWide(instOp["payloadDir"].get<std::string>());
    CHECK(Utils::ReadTextFile(stagedPayload / L"receipt.json", stagedRecText, err));
    InstallReceipt committedRec;
    CHECK(ParseReceiptJsonText(stagedRecText, committedRec, err));
    CHECK(committedRec.revision == 3u);
    CHECK(committedRec.releaseTag == "v1.0.0-r3");
    CHECK(committedRec.assetName == "ffmpeg-comp.zip");
    CHECK(SaveReceipt(dataRoot, committedRec, err));

    const auto snap = json::parse(bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":4,"method":"state.get","params":{}})")).at("result");
    CHECK(snap["receipts"]["gaku.ffmpeg-comp"]["kind"] == "component");
    CHECK(snap["receipts"]["gaku.ffmpeg-comp"]["revision"] == 3);
    CHECK(snap["localPlugins"].size() == 1);
    CHECK(snap["localPlugins"][0]["isComponent"] == true);
    CHECK(snap["localPlugins"][0]["associatedPackageId"] == "gaku.ffmpeg-comp");
    CHECK(snap["localPlugins"][0]["receipt"]["packageId"] == "gaku.ffmpeg-comp");

    // Uninstall component -> NO iniPluginEnable written!
    const auto uninstResp = json::parse(bridge.HandleMessageForTest(
        R"({"v":1,"type":"request","id":5,"method":"package.uninstall","params":{"packageId":"gaku.ffmpeg-comp"}})"));
    CHECK(uninstResp["ok"] == true);
    CHECK(Utils::ReadTextFile(localRoot / L"Staging" / L"pending-updates.json", pendingText, err));
    const json uninstDoc = json::parse(pendingText);
    CHECK(uninstDoc["operations"].size() == 1);
    CHECK(uninstDoc["operations"][0]["kind"] == "component");
    CHECK(!uninstDoc["operations"][0].contains("iniPluginEnable"));
}


void TestModDirectoryParsingAndFiltering() {
    using namespace GakuMarket::Catalog;

    const std::string readmeMd = R"(
# Gaku-Mod-Tools 模组目录

## 项目索引

### 加载器与运行时

| 项目 | 定位与关系 | 详情 | 最新更新时间 |
| :--- | :--- | :--- | :--- |
| [GakuLoader-API](https://github.com/Gaku-Mod-Tools/GakuLoader-API) | 从 `GakuLoader` 独立提取的 MIT 许可 C11/C++ 插件 ABI 头文件契约仓库。 | — | 2026-12-02 |
| [GakuLoader-Registry](https://github.com/Gaku-Mod-Tools/GakuLoader-Registry) | `GakuLoader` 插件市场的官方与精选插件注册表，含校验工具与 GitHub Topic 发现快照。 | — | 2026-12-03 |
| [Gakumas Localify RE](https://github.com/chihya72/gkms-localify-dmm-RE) / [crested-ezios Fork](https://github.com/crested-ezios/gkms-localify-dmm-RE) | 面向 PC DMM 版的插件框架（`version.dll`），提供 `Ctrl+U` 游戏内面板。 | — | 2026-12-01 |
| [GakuFSR4](https://github.com/otokuso/GakuFSR4) | 基于 GakuLoader 的 AMD FSR 4 超分与帧生成实验插件。（依赖 `GakuLoader`） | — | 2026-11-20 |

### 动作与演出

| 项目 | 定位与关系 | 详情 | 最新更新时间 |
| :--- | :--- | :--- | :--- |
| [GakuMotion](https://github.com/crested-ezios/GakuMotion) / [54yq Fork](https://github.com/54yq/GakuMotion) / [MyuriKanao Fork](https://github.com/MyuriKanao/GakuMotion) | 基于 GakuLoader 的游戏原生演出扩展。 | [详情页](projects/gakumotion.md) | 2026-12-02 |
| [KineTexture](https://github.com/crested-ezios/KineTexture) | 仅头文件 C++20 运动学与动作采样核心 SDK。 | — | 2026-11-08 |
| [Gakumas Player](https://github.com/a1415102876-alt/Gakumas-Player) | 运行在浏览器中的 WebGL 3D 剧情播放器。 | — | 2026-12-03 |

### 角色、服装与资产工具

| 项目 | 定位与关系 | 详情 | 最新更新时间 |
| :--- | :--- | :--- | :--- |
| [GakumasMI](https://github.com/chihya72/gakumas-modding) | 基于 Blender 的视觉 Mod 制作流水线。 | — | 2026-09-10 |
| [GakuActors](https://github.com/54yq/GakuActors) / [crested-ezios Fork](https://github.com/crested-ezios/GakuActors) | 独立的 GakuLoader 场景人物管理插件。（依赖 `GakuLoader`） | — | 2026-12-01 |

### 解包、解密与逆向工具

| 项目 | 定位与关系 | 详情 | 最新更新时间 |
| :--- | :--- | :--- | :--- |
| [GkmasObjectManager](https://github.com/AllenHeartcore/GkmasObjectManager) | 基于 Python 的资源库 CLI/GUI 工具。 | — | 2026-11-26 |
| [GakumasAssetExplorer](https://github.com/shun-god/GakumasAssetExplorer) | 资源浏览与角色语音批量导出工具。（衍生自 `GkmasObjectManager`） | — | 2026-11-27 |

### VR 与沉浸式体验

| 项目 | 定位与关系 | 详情 | 最新更新时间 |
| :--- | :--- | :--- | :--- |
| [gakumas-VRify](https://github.com/KagaminTheMirror/gakumas-VRify) / [crested-ezios Plugin Fork](https://github.com/crested-ezios/gakumas-VRify) | 非官方 VR 模组。（衍生自 `gkms-localify-dmm`） | — | 2026-12-01 |

### 本地化与底层兼容

| 项目 | 定位与关系 | 详情 | 最新更新时间 |
| :--- | :--- | :--- | :--- |
| [gkms-localify-dmm](https://git.chinosk6.cn/chinosk/gkms-localify-dmm) | PC DMM 本地化模组。 | — | 2026-12-01 |
| [GakuLocalifyReHost](https://github.com/crested-ezios/GakuLocalifyReHost) | 标准 `GakuLoader` ABI v1 宿主插件。（依赖 `GakuLoader`） | — | 2026-12-03 |
| [GakuMas-TL](https://github.com/ImaterialC/GakuMas-TL) | 面向 PC DMM 版的贴图翻译资源仓库。 | — | 2025-03-20 |
| [gakumas-translator](https://github.com/Samuei2000/gakumas-translator) | 零侵入实时日转中悬浮窗翻译工具。 | — | 2026-11-22 |
| [GKMSLauncher](https://github.com/DragonheartLX/GKMSLauncher) | 基于 Slint 构建的 PC 版启动器。 | — | 2026-11-29 |
| [Gakumas-RPC-DMM](https://github.com/sino87/Gakumas-RPC-DMM) | 实时 Discord Rich Presence 状态展示工具。 | — | 2026-12-03 |

### 自动化与辅助脚本

| 项目 | 定位与关系 | 详情 | 最新更新时间 |
| :--- | :--- | :--- | :--- |
| [MaaGakumasu](https://github.com/SuperWaterGod/MaaGakumasu) | 基于 MaaFramework 的自动化助手。 | — | 2026-12-02 |
| [GakuAutoTools](https://github.com/crested-ezios/GakuAutoTools) | 基于 GakuLoader ABI v1 的后台自动化。（依赖 `GakuLoader`） | — | 2026-12-03 |
)";

    std::vector<ModDirectoryEntry> mdEntries;
    std::string err;
    CHECK(ParseModDirectoryReadmeText(readmeMd, mdEntries, err));

    std::map<std::string, ModDirectoryEntry> byRepo;
    std::vector<std::string> nonGithubNames;
    for (const auto& e : mdEntries) {
        if (e.repoFullName.empty()) {
            nonGithubNames.push_back(e.name);
        } else {
            byRepo[e.repoFullName] = e;
        }
    }
    CHECK(nonGithubNames.size() == 1 && nonGithubNames[0] == "gkms-localify-dmm");
    CHECK(byRepo.count("MyuriKanao/GakuMotion") == 1);
    CHECK(byRepo["MyuriKanao/GakuMotion"].isForkEntry == true);
    CHECK(byRepo["MyuriKanao/GakuMotion"].upstreamRepoFullName == "crested-ezios/GakuMotion");
    CHECK(byRepo["MyuriKanao/GakuMotion"].updatedDate == "2026-12-02");
    CHECK(byRepo["otokuso/GakuFSR4"].hasGakuLoaderHint == true);
    CHECK(byRepo["otokuso/GakuFSR4"].relationHint.find("GakuLoader") != std::string::npos);

    // Kept GakuLoader ecosystem candidates
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("chihya72/gkms-localify-dmm-RE")));
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("crested-ezios/gkms-localify-dmm-RE")));
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("otokuso/GakuFSR4")));
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("crested-ezios/GakuMotion")));
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("54yq/GakuMotion")));
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("MyuriKanao/GakuMotion")));
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("54yq/GakuActors")));
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("crested-ezios/GakuActors")));
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("KagaminTheMirror/gakumas-VRify")));
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("crested-ezios/gakumas-VRify")));
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("crested-ezios/GakuLocalifyReHost")));
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("crested-ezios/GakuAutoTools")));

    // Excluded non-plugin infra tools, SDKs, asset packs, launchers, RPC
    CHECK(!IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("Gaku-Mod-Tools/GakuLoader-API")));
    CHECK(!IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("Gaku-Mod-Tools/GakuLoader-Registry")));
    CHECK(!IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("crested-ezios/KineTexture")));
    CHECK(!IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("a1415102876-alt/Gakumas-Player")));
    CHECK(!IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("chihya72/gakumas-modding")));
    CHECK(!IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("ImaterialC/GakuMas-TL")));
    CHECK(!IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("Samuei2000/gakumas-translator")));
    CHECK(!IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("DragonheartLX/GKMSLauncher")));
    CHECK(!IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("sino87/Gakumas-RPC-DMM")));
    // Game tools / scripts without GakuLoader mention remain eligible ONLY as ResultCategory::OtherMod
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("AllenHeartcore/GkmasObjectManager")));
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("shun-god/GakumasAssetExplorer")));
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(byRepo.at("SuperWaterGod/MaaGakumasu")));

    // Test catalog.json parser
    const std::string catJson = R"({
      "projects": [
        {
          "section": "动作与演出",
          "name": "GakuMotion",
          "repository": "https://github.com/crested-ezios/GakuMotion",
          "description": "基于 GakuLoader 的演出扩展",
          "dependencies": ["gakuloader.core"],
          "updatedAt": "2026-12-02",
          "forks": [
            {
              "name": "MyuriKanao Fork",
              "fullName": "MyuriKanao/GakuMotion",
              "updatedAt": "2026-12-03"
            }
          ]
        },
        {
          "section": "解包、解密与逆向工具",
          "name": "GkmasObjectManager",
          "fullName": "AllenHeartcore/GkmasObjectManager",
          "description": "Python 资源工具",
          "updatedAt": "2026-11-26"
        }
      ]
    })";
    std::vector<ModDirectoryEntry> catEntries;
    CHECK(ParseModDirectoryCatalogJsonText(catJson, catEntries, err));
    CHECK(catEntries.size() == 3);
    CHECK(catEntries[0].repoFullName == "crested-ezios/GakuMotion");
    CHECK(catEntries[0].hasGakuLoaderHint == true);
    CHECK(catEntries[1].isForkEntry == true);
    CHECK(catEntries[1].upstreamRepoFullName == "crested-ezios/GakuMotion");
    CHECK(catEntries[1].updatedDate == "2026-12-03");
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(catEntries[0]));
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(catEntries[1]));
    CHECK(catEntries[1].name == "GakuMotion");
    CHECK(IsModDirectoryGakuLoaderPluginCandidate(catEntries[2]));
}


void TestLenientManifestAndStrictBoundary() {
    using namespace GakuMarket;
    using namespace GakuMarket::Catalog;

    PluginManifest strictM;
    std::string err;
    // Strict ParseManifestJsonText requires schema and valid id
    CHECK(!ParseManifestJsonText(R"({"name":"NoSchema","install":{"layout":"plugins-root"}})", strictM, err));

    // Lenient ParseLenientManifestJsonText allows missing schema/id and infers from repo
    PluginManifest lenM;
    CHECK(ParseLenientManifestJsonText(
        R"({"name":"Helper","localizedNames":{"zh-Hans":"Helper 插件版"},"install":{"layout":"plugins-root","entryDll":"Helper.dll"}})",
        "someone/my-helper", lenM, err));
    CHECK(lenM.id == "someone.my-helper");
    CHECK(lenM.name == "Helper");
    CHECK(lenM.localizedNames.empty());
}

void TestModDirectorySynthesisDedupAndForkAlignment() {
    using namespace GakuMarket;
    using namespace GakuMarket::Catalog;

    const auto root = MakeTempDir("moddir_synthesis");
    const auto dataRoot = root / L"PluginData" / L"gaku.market";
    std::filesystem::create_directories(dataRoot);

    MockHttpTransport http;
    http.routes[kOfficialFeedUrl] = {200, R"({"packages":[]})", ""};
    // Curated already contains crested-ezios/GakuMotion with empty summary -> must NOT be overwritten/downgraded,
    // must NOT trigger /repos/crested-ezios/GakuMotion, and should get zh-CN summary supplemented!
    http.routes[kCuratedFeedUrl] = {
        200,
        R"({
          "packages": [{
            "manifest": {
              "schema": "gakuloader-plugin/1",
              "id": "gakumotion",
              "kind": "plugin",
              "name": "GakuMotion",
              "links": { "repository": "https://github.com/crested-ezios/GakuMotion" },
              "install": { "layout": "plugins-root", "entryDll": "GakuMotion.dll" }
            },
            "releases": [{
              "version": "0.8.0",
              "downloadUrl": "https://github.com/crested-ezios/GakuMotion/releases/download/v0.8.0/GakuMotion.zip"
            }]
          }]
        })",
        ""
    };
    http.routes[kWithdrawnFeedUrl] = {200, R"({"withdrawn":[]})", ""};
    http.routes[kTaggedSnapshotUrl] = {
        200, R"({"generatedAt":"2099-01-01T00:00:00Z","repositories":[]})", ""
    };

    http.routes[kModDirectoryReadmeUrl] = {
        200,
        R"(
### 动作与演出

| 项目 | 定位与关系 | 详情 | 最新更新时间 |
| :--- | :--- | :--- | :--- |
| [GakuMotion](https://github.com/crested-ezios/GakuMotion) / [MyuriKanao Fork](https://github.com/MyuriKanao/GakuMotion) | 基于 GakuLoader 的游戏原生演出扩展。 | — | 2026-12-02 |
| [Assetless](https://github.com/sample/AssetlessGaku) | GakuLoader plugin with a non-ZIP release. | — | 2026-12-02 |
| [Unreleased](https://github.com/sample/UnreleasedGaku) | GakuLoader plugin with no published release. | — | 2026-12-02 |

### VR 与沉浸式体验

| 项目 | 定位与关系 | 详情 | 最新更新时间 |
| :--- | :--- | :--- | :--- |
| [gakumas-VRify](https://github.com/KagaminTheMirror/gakumas-VRify) / [crested-ezios Plugin Fork](https://github.com/crested-ezios/gakumas-VRify) | 非官方 VR 模组。（衍生自 `gkms-localify-dmm`） | — | 2026-12-01 |

### 加载器与运行时

| 项目 | 定位与关系 | 详情 | 最新更新时间 |
| :--- | :--- | :--- | :--- |
| [GakuFSR4](https://github.com/otokuso/GakuFSR4) | 基于 GakuLoader 的 AMD FSR 4 插件。（依赖 `GakuLoader`） | — | 2026-11-20 |

### 自动化与辅助脚本

| 项目 | 定位与关系 | 详情 | 最新更新时间 |
| :--- | :--- | :--- | :--- |
| [MaaGakumasu](https://github.com/SuperWaterGod/MaaGakumasu) | 基于 MaaFramework 的自动化助手。 | — | 2026-12-02 |
)",
        ""
    };

    // MyuriKanao/GakuMotion has NO gakuloader-plugin.json, returns fork/parent + release!
    http.routes["https://api.github.com/repos/MyuriKanao/GakuMotion"] = {
        200,
        R"({
          "full_name": "MyuriKanao/GakuMotion",
          "default_branch": "main",
          "description": "GakuMotion fork with extra features",
          "pushed_at": "2026-12-02T10:00:00Z",
          "stargazers_count": 7,
          "fork": true,
          "parent": {
            "full_name": "crested-ezios/GakuMotion",
            "html_url": "https://github.com/crested-ezios/GakuMotion",
            "owner": { "login": "crested-ezios" }
          },
          "owner": { "login": "MyuriKanao", "html_url": "https://github.com/MyuriKanao" }
        })",
        ""
    };
    http.routes["https://api.github.com/repos/MyuriKanao/GakuMotion/releases?per_page=10"] = {
        200,
        R"([{
          "tag_name": "v0.9.1",
          "prerelease": false,
          "published_at": "2026-12-02T09:00:00Z",
          "assets": [{
            "name": "GakuMotion-MyuriKanao.zip",
            "browser_download_url": "https://github.com/MyuriKanao/GakuMotion/releases/download/v0.9.1/GakuMotion-MyuriKanao.zip",
            "size": 1234
          }]
        }])",
        ""
    };

    http.routes["https://api.github.com/repos/sample/AssetlessGaku/releases?per_page=10"] = {
        200, R"([{"tag_name":"v1.0.0","assets":[{"name":"Plugin.7z","browser_download_url":"https://github.com/sample/AssetlessGaku/releases/download/v1.0.0/Plugin.7z"}]}])", ""
    };
    http.routes["https://api.github.com/repos/sample/UnreleasedGaku/releases?per_page=10"] = {
        200, R"([{"tag_name":"v1.0.0","draft":true,"assets":[]}])", ""
    };

    // otokuso/GakuFSR4 hits 403 rate limit -> must STILL be retained using Mod-Directory fallback!
    http.routes["https://api.github.com/repos/otokuso/GakuFSR4"] = {403, R"({"message":"rate limit"})", ""};
    http.routes["https://raw.githubusercontent.com/otokuso/GakuFSR4/main/README.md"] = {
        200, "# GakuFSR4\n\nExperimental FSR 4 plugin for GakuLoader.\n", ""
    };
    http.routes["https://github.com/otokuso/GakuFSR4/releases.atom"] = {
        200, R"(<feed xmlns="http://www.w3.org/2005/Atom"><entry><title>v0.1.0</title></entry></feed>)", ""
    };

    MarketConfig cfg;
    const auto res = RefreshCatalogFromNetwork(http, cfg, dataRoot, false, true);

    // Ensure crested-ezios/GakuMotion did NOT trigger redundant GitHub API requests
    for (const auto& [url, _] : http.recordedRequests) {
        CHECK(url.find("repos/crested-ezios/GakuMotion") == std::string::npos);
        CHECK(url.find("crested-ezios/GakuMotion/main/gakuloader-plugin.json") == std::string::npos);
    }

    const CatalogEntry* gmOrig = nullptr;
    const CatalogEntry* gmFork = nullptr;
    const CatalogEntry* fsr4 = nullptr;
    const CatalogEntry* vrOrig = nullptr;
    const CatalogEntry* vrFork = nullptr;
    const CatalogEntry* maa = nullptr;
    const CatalogEntry* assetless = nullptr;
    const CatalogEntry* unreleased = nullptr;

    for (const auto& e : res.entries) {
        if (e.repoFullName == "crested-ezios/GakuMotion") gmOrig = &e;
        if (e.repoFullName == "MyuriKanao/GakuMotion") gmFork = &e;
        if (e.repoFullName == "otokuso/GakuFSR4") fsr4 = &e;
        if (e.repoFullName == "KagaminTheMirror/gakumas-VRify") vrOrig = &e;
        if (e.repoFullName == "crested-ezios/gakumas-VRify") vrFork = &e;
        if (e.repoFullName == "SuperWaterGod/MaaGakumasu") maa = &e;
        if (e.repoFullName == "sample/AssetlessGaku") assetless = &e;
        if (e.repoFullName == "sample/UnreleasedGaku") unreleased = &e;
    }

    CHECK(assetless != nullptr);
    CHECK(assetless->hasPublishedRelease == true && !assetless->hasRelease && assetless->releases.empty());
    CHECK(unreleased != nullptr);
    CHECK(unreleased->hasPublishedRelease == false && !unreleased->hasRelease);
    CHECK(fsr4 != nullptr);
    CHECK(fsr4->hasPublishedRelease == true && !fsr4->hasRelease && fsr4->releases.empty());

    CachedCatalogSnapshot cached;
    CHECK(LoadCatalogCache(dataRoot, cached));
    const auto cachedFsr4 = std::ranges::find(cached.entries, std::string("otokuso/GakuFSR4"), &CatalogEntry::repoFullName);
    CHECK(cachedFsr4 != cached.entries.end());
    CHECK(cachedFsr4->hasPublishedRelease == true && !cachedFsr4->hasRelease);

    CHECK(maa != nullptr);
    CHECK(maa->resultCategory == ResultCategory::OtherMod);
    CHECK(maa->unconfirmedCompatibility == true);
    CHECK(gmOrig != nullptr);
    CHECK(gmOrig->primaryTier == TrustTier::Curated);
    // Mod-Directory MUST NOT inject or overwrite summaries on known entries
    CHECK(gmOrig->manifest.localizedSummaries.find("zh-CN") == gmOrig->manifest.localizedSummaries.end());

    CHECK(gmFork != nullptr);
    CHECK(gmFork->manifest.name == "GakuMotion"); // No "(MyuriKanao Fork)" suffix!
    CHECK(gmFork->manifest.id == "gakumotion"); // Aligned with upstream canonical ID!
    CHECK(gmFork->primaryTier == TrustTier::GithubDiscovered);
    CHECK(gmFork->reviewStatus == ReviewStatus::Unreviewed);
    CHECK(gmFork->unreviewed == true);
    CHECK(gmFork->resultCategory == ResultCategory::PotentialCompatible);
    CHECK(gmFork->unconfirmedCompatibility == true);
    CHECK(gmFork->hasRelease == true);
    CHECK(gmFork->manifest.upstream.has_value());
    CHECK(gmFork->manifest.upstream->relationship == "fork");
    CHECK(gmFork->manifest.upstream->repositoryUrl == "https://github.com/crested-ezios/GakuMotion");
    CHECK(!gmFork->compatibility.note.empty());
    CHECK(!gmFork->compatibility.localizedNotes.at("zh-CN").empty());
    CHECK(!gmFork->compatibility.localizedNotes.at("zh-TW").empty());
    CHECK(!gmFork->compatibility.localizedNotes.at("en").empty());
    CHECK(!gmFork->compatibility.localizedNotes.at("ja").empty());

    // Cross-fork replacement triggered because MyuriKanao/GakuMotion aligned to "gakumotion"!
    InstallReceipt installedGm;
    installedGm.packageId = "gakumotion";
    installedGm.version = "0.8.0";
    installedGm.originTier = TrustTier::Curated;
    installedGm.originFeedId = "curated";
    installedGm.repoFullName = "crested-ezios/GakuMotion";
    installedGm.ownedFiles = {"plugins/GakuMotion.dll"};
    HostBuildSnapshot host;
    host.loaderVersion = "1.2.0";
    const auto forkPlan = ResolveInstallPlan(
        "gakumotion", res.entries, {{"gakumotion", installedGm}}, {}, host, cfg,
        "", std::nullopt, false, "", "MyuriKanao/GakuMotion", false);
    CHECK(!forkPlan.allowed);
    CHECK(forkPlan.requiresReplacement);

    // Rate-limited otokuso/GakuFSR4 is NOT dropped, and summary comes from README.md instead of Mod-Directory!
    CHECK(fsr4 != nullptr);
    CHECK(fsr4->primaryTier == TrustTier::GithubDiscovered);
    CHECK(fsr4->unreviewed == true);
    CHECK(fsr4->resultCategory == ResultCategory::PotentialCompatible);
    CHECK(fsr4->manifest.summary == "Experimental FSR 4 plugin for GakuLoader.");
    CHECK(!fsr4->compatibility.localizedNotes.at("zh-CN").empty());

    // Upstream standalone VRify must NOT collide with gaku.vrify or leak into GakuLoader results
    CHECK(vrOrig != nullptr && vrOrig->manifest.id == "kagaminthemirror.gakumas-vrify");
    CHECK(vrOrig->resultCategory == ResultCategory::OtherMod);
    CHECK(vrFork != nullptr && vrFork->manifest.id == "gaku.vrify");
    CHECK(vrFork->manifest.upstream.has_value());
    CHECK(vrFork->manifest.upstream->repositoryUrl == "https://github.com/KagaminTheMirror/gakumas-VRify");

    // Persistence round-trip via SaveCatalogCache / LoadCatalogCache keeps empty-entryDll GithubDiscovered items!
    CachedCatalogSnapshot reloaded;
    CHECK(LoadCatalogCache(dataRoot, reloaded));
    bool reloadedHasFork = false;
    bool reloadedHasFsr4 = false;
    for (const auto& e : reloaded.entries) {
        if (e.repoFullName == "MyuriKanao/GakuMotion") reloadedHasFork = true;
        if (e.repoFullName == "otokuso/GakuFSR4") reloadedHasFsr4 = true;
    }
    CHECK(reloadedHasFork);
    CHECK(reloadedHasFsr4);

    // Live GitHub scan (`topic:gakuloader` + `topic:gakumas`) synthesizes manifest-less GakuLoader plugin
    // while filtering non-plugin Python scripts.
    MockHttpTransport liveHttp;
    liveHttp.routes[kOfficialFeedUrl] = {200, R"({"packages":[]})", ""};
    liveHttp.routes[kCuratedFeedUrl] = {200, R"({"packages":[]})", ""};
    liveHttp.routes[kWithdrawnFeedUrl] = {200, R"({"withdrawn":[]})", ""};
    liveHttp.routes[kTaggedSnapshotUrl] = {200, R"({"generatedAt":"2020-01-01T00:00:00Z","repositories":[]})", ""};
    liveHttp.routes["https://api.github.com/search/repositories?q=topic:gakumas&sort=updated&per_page=30"] = {
        200,
        R"({"items":[{"full_name":"py/Unpacker","default_branch":"main","description":"AssetBundle decrypt script","language":"Python"}]})",
        ""
    };
    liveHttp.routes["https://api.github.com/search/repositories?q=topic:gakumas-plugin&sort=updated&per_page=30"] = {200, R"({"items":[]})", ""};
    liveHttp.routes["https://api.github.com/search/repositories?q=topic:gakuloader-plugin&sort=updated&per_page=30"] = {200, R"({"items":[]})", ""};
    liveHttp.routes["https://api.github.com/search/repositories?q=topic:gakuloader&sort=updated&per_page=30"] = {
        200,
        R"({"items":[{"full_name":"someone/OldPlugin","html_url":"https://github.com/someone/OldPlugin","default_branch":"main","description":"Helper for GakuLoader","topics":["gakuloader"],"stargazers_count":5,"owner":{"login":"someone"}}]})",
        ""
    };
    const auto liveRoot = MakeTempDir("moddir_live_scan");
    std::filesystem::create_directories(liveRoot / L"PluginData" / L"gaku.market");
    const auto liveRes = RefreshCatalogFromNetwork(liveHttp, cfg, liveRoot / L"PluginData" / L"gaku.market", true, false);
    bool hasLiveGaku = false;
    bool hasPyUnpacker = false;
    for (const auto& e : liveRes.entries) {
        if (e.repoFullName == "someone/OldPlugin") hasLiveGaku = true;
        if (e.repoFullName == "py/Unpacker") hasPyUnpacker = true;
    }
    CHECK(hasLiveGaku);
    CHECK(!hasPyUnpacker);
}


void TestEmptyEntryDllStagingInferenceAndBlocking() {
    using namespace GakuMarket;
    using namespace GakuMarket::Catalog;

    const auto tempDir = MakeTempDir("empty_entry_dll");
    const auto localRoot = tempDir / L"GakuLoader";
    const auto dataRoot = localRoot / L"PluginData" / L"gaku.market";
    std::filesystem::create_directories(localRoot / L"plugins");
    std::filesystem::create_directories(dataRoot);

    auto zipStr = [](const std::vector<uint8_t>& bytes) {
        return std::string(reinterpret_cast<const char*>(bytes.data()), bytes.size());
    };
    MockHttpTransport http;
    http.routes["https://example.com/empty.zip"] = {200, zipStr(BuildZipBytes({
        {"README.md", {'h', 'i'}, {}, 0, 0},
    })), ""};
    http.routes["https://example.com/multi.zip"] = {200, zipStr(BuildZipBytes({
        {"A.dll", {'M', 'Z', 'A'}, {}, 0, 0},
        {"B.dll", {'M', 'Z', 'B'}, {}, 0, 0},
    })), ""};
    http.routes["https://example.com/evil.zip"] = {200, zipStr(BuildZipBytes({
        {"../evil.dll", {'M', 'Z', 'E'}, {}, 0, 0},
    })), ""};
    http.routes["https://example.com/single.zip"] = {200, zipStr(BuildZipBytes({
        {"GakuSampleMod.dll", {'M', 'Z', 'S'}, {}, 0, 0},
    })), ""};

    auto makeCatalogEntry = [](const std::string& dlUrl) {
        CatalogEntry ce;
        ce.repoFullName = "someone/SampleMod";
        ce.manifest.id = "someone.sample-mod";
        ce.manifest.kind = "plugin";
        ce.manifest.name = "SampleMod";
        ce.manifest.repositoryUrl = "https://github.com/someone/SampleMod";
        ce.manifest.install.layout = "plugins-root";
        ce.manifest.install.entryDll = "";
        ce.primaryTier = TrustTier::GithubDiscovered;
        ce.primaryFeedId = "github-live";
        ce.primarySourceUrl = ce.manifest.repositoryUrl;
        ReleaseAssetInfo rel;
        rel.version = "0.1.0";
        rel.releaseTag = "v0.1.0";
        rel.assetName = "mod.zip";
        rel.downloadUrl = dlUrl;
        ProvenanceSource src;
        src.tier = TrustTier::GithubDiscovered;
        src.feedId = "github-live";
        src.repoFullName = ce.repoFullName;
        src.sourceUrl = ce.manifest.repositoryUrl;
        src.releases.push_back(rel);
        src.hasRelease = true;
        ce.allSources.push_back(src);
        ce.releases.push_back(rel);
        ce.hasRelease = true;
        return ce;
    };

    HostBuildSnapshot host;
    host.loaderVersion = "1.2.0";
    MarketConfig cfg;

    // Case 2: 0 DLLs -> blocked cleanly
    {
        const auto ent = makeCatalogEntry("https://example.com/empty.zip");
        Staging::StagedOpSummary staged;
        std::string err;
        CHECK(!Staging::StagePackageInstallOrUpdate(
            http, cfg, localRoot, dataRoot, ent, ent.allSources.front(), ent.releases.front(),
            std::nullopt, false, staged, err, host));
        CHECK(err.find("GitHub Release") != std::string::npos);
        CHECK(!std::filesystem::exists(localRoot / L"Staging" / L"pending-updates.json"));
    }

    // Case 3: Multiple top-level DLLs -> blocked
    {
        const auto ent = makeCatalogEntry("https://example.com/multi.zip");
        Staging::StagedOpSummary staged;
        std::string err;
        CHECK(!Staging::StagePackageInstallOrUpdate(
            http, cfg, localRoot, dataRoot, ent, ent.allSources.front(), ent.releases.front(),
            std::nullopt, false, staged, err, host));
        CHECK(err.find("GitHub Release") != std::string::npos);
        CHECK(!std::filesystem::exists(localRoot / L"Staging" / L"pending-updates.json"));
    }

    // Case 4: Zip-Slip -> strictly rejected
    {
        const auto ent = makeCatalogEntry("https://example.com/evil.zip");
        Staging::StagedOpSummary staged;
        std::string err;
        CHECK(!Staging::StagePackageInstallOrUpdate(
            http, cfg, localRoot, dataRoot, ent, ent.allSources.front(), ent.releases.front(),
            std::nullopt, false, staged, err, host));
        CHECK(!std::filesystem::exists(localRoot / L"Staging" / L"pending-updates.json"));
    }

    // Case 1: Single top-level DLL -> auto-inferred into receipt.entryDll, manifest.json, and iniPluginEnable
    {
        const auto ent = makeCatalogEntry("https://example.com/single.zip");
        Staging::StagedOpSummary staged;
        std::string err;
        CHECK(Staging::StagePackageInstallOrUpdate(
            http, cfg, localRoot, dataRoot, ent, ent.allSources.front(), ent.releases.front(),
            std::nullopt, false, staged, err, host));

        std::string pendingText;
        CHECK(Utils::ReadTextFile(localRoot / L"Staging" / L"pending-updates.json", pendingText, err));
        const json pendingDoc = json::parse(pendingText);
        CHECK(pendingDoc["operations"].size() == 1);
        const auto& op = pendingDoc["operations"][0];
        CHECK(op["iniPluginEnable"]["dllFilename"] == "GakuSampleMod.dll");
        CHECK(op["iniPluginEnable"]["enabled"] == true);

        const auto payloadDir = localRoot / L"Staging" / L"payloads" / Utils::Utf8ToWide(op["payloadDir"].get<std::string>());
        std::string recText, manText;
        CHECK(Utils::ReadTextFile(payloadDir / L"receipt.json", recText, err));
        CHECK(Utils::ReadTextFile(payloadDir / L"manifest.json", manText, err));

        InstallReceipt rec;
        CHECK(ParseReceiptJsonText(recText, rec, err));
        CHECK(rec.entryDll == "GakuSampleMod.dll");
        CHECK(rec.originTier == TrustTier::GithubDiscovered);

        PluginManifest committedMan;
        CHECK(ParseManifestJsonText(manText, committedMan, err));
        CHECK(committedMan.install.entryDll == "GakuSampleMod.dll");
    }
}

void TestCrossRepoRegistryNormalizationAndDiagnostics() {
    using namespace GakuMarket;
    using namespace GakuMarket::Catalog;

    // 1. Standalone manifest MUST still strictly require schema == "gakuloader-plugin/1"
    PluginManifest strictM;
    std::string err;
    CHECK(!ParseManifestJsonText(R"({
      "id": "no.schema.pkg",
      "kind": "plugin",
      "name": "Missing Schema",
      "install": { "layout": "plugins-root", "entryDll": "Missing.dll" }
    })", strictM, err));

    // 2. Real cross-repo contract test consuming GakuLoader-Registry/official.json & curated.json
    const auto registryDir = std::filesystem::path(__FILE__).parent_path().parent_path().parent_path() / L"GakuLoader-Registry";
    CHECK(std::filesystem::exists(registryDir / L"official.json"));
    CHECK(std::filesystem::exists(registryDir / L"curated.json"));

    std::string officialJson, curatedJson, compatJson;
    CHECK(Utils::ReadTextFile(registryDir / L"official.json", officialJson, err));
    CHECK(Utils::ReadTextFile(registryDir / L"curated.json", curatedJson, err));
    CHECK(Utils::ReadTextFile(registryDir / L"compatibility.json", compatJson, err));

    std::vector<ProvenanceSource> offSources, curSources;
    std::map<std::string, PluginManifest> offManifests, curManifests;
    std::string offGen, curGen;
    std::vector<std::string> offWarnings, curWarnings;
    CHECK(ParseFeedJsonText(
        officialJson, TrustTier::Official, "official", "Community Registry",
        kOfficialFeedUrl, offSources, offManifests, offGen, err, &offWarnings));
    CHECK(offWarnings.empty());
    CHECK(offManifests.count("gakuloader.core") == 1);
    CHECK(offManifests.count("gaku.market") == 1);
    CHECK(offManifests["gakuloader.core"].kind == "loader");

    CHECK(ParseFeedJsonText(
        curatedJson, TrustTier::Curated, "curated", "Curated Registry",
        kCuratedFeedUrl, curSources, curManifests, curGen, err, &curWarnings));
    CHECK(curWarnings.empty());
    CHECK(curManifests.count("gakumotion") == 1);
    CHECK(curManifests.count("gaku.autotools") == 1);
    CHECK(curManifests.count("gaku.burst-bridge") == 1);
    CHECK(curManifests["gaku.burst-bridge"].kind == "component");
    CHECK(curManifests.count("gaku.vrify") == 0);
    CHECK(curManifests.count("gakumas.localify") == 1);
    CHECK(curManifests["gakumas.localify"].repositoryUrl == "https://gitee.com/Abstergo_Ezios/gkms-localify-dmm");

    std::unordered_map<std::string, CompatibilityInfo> compatMap;
    CHECK(ParseCompatibilityJsonText(compatJson, compatMap, err));
    CHECK(compatMap.count("gakuloader.core") == 1);
    CHECK(compatMap.count("gaku.market") == 1);
    CHECK(compatMap.count("gaku.autotools") == 1);
    CHECK(compatMap.count("gakumotion") == 0);

    // 3. Invalid registry entry emits rejection warning instead of silent drop
    std::vector<ProvenanceSource> badSources;
    std::map<std::string, PluginManifest> badManifests;
    std::vector<std::string> badWarnings;
    CHECK(ParseFeedJsonText(R"({
      "schema": "gakuloader-registry/1",
      "feed": "curated",
      "packages": [
        { "id": "BAD ID WITH SPACES", "kind": "plugin", "name": "Bad", "install": { "layout": "plugins-root", "entryDll": "Bad.dll" } }
      ]
    })", TrustTier::Curated, "curated", "Curated Registry", "https://example.com/curated.json", badSources, badManifests, offGen, err, &badWarnings));
    CHECK(badManifests.empty());
    CHECK(badWarnings.size() == 1);
    CHECK(badWarnings[0].find("Rejected item #0") != std::string::npos);
}

void TestGakuRevisionDerivationAndGiteeProvider() {
    using namespace GakuMarket;
    using namespace GakuMarket::Catalog;

    // Generic SemVer precedence MUST remain unchanged (+build ignored)
    CHECK(SemVer::Compare(SemVer::Parse("1.2.1"), SemVer::Parse("1.2.1+gaku.1")) == 0);

    // Non-Gaku source does NOT auto-derive +gaku.N revision; explicit revision mismatches warn while keeping explicit revision
    const std::string feedJson = R"({
      "schema": "gakuloader-registry/1",
      "feed": "curated",
      "packages": [
        {
          "id": "gaku.vrify",
          "kind": "plugin",
          "name": "GakuVRify",
          "authors": ["KagaminTheMirror"],
          "maintainers": ["crested-ezios"],
          "repository": "https://github.com/crested-ezios/gakumas-VRify",
          "install": { "layout": "plugins-root", "entryDll": "GakuVRify.dll" },
          "releases": [
            { "tag_name": "v1.2.1+gaku.1", "browser_download_url": "https://github.com/crested-ezios/gakumas-VRify/releases/download/v1.2.1%2Bgaku.1/GakuVRify-v1.2.1-win-x64.zip" },
            { "tag_name": "v1.2.1+gaku.2", "revision": 5, "browser_download_url": "https://github.com/crested-ezios/gakumas-VRify/releases/download/v1.2.1%2Bgaku.2/GakuVRify-v1.2.1-win-x64.zip" }
          ]
        },
        {
          "id": "plain.upstream",
          "kind": "plugin",
          "name": "Plain",
          "authors": ["upstream"],
          "maintainers": [],
          "repository": "https://github.com/upstream/plain",
          "install": { "layout": "plugins-root", "entryDll": "Plain.dll" },
          "releases": [
            { "tag_name": "v1.2.1+gaku.1", "browser_download_url": "https://github.com/upstream/plain/releases/download/v1.2.1/Plain.zip" }
          ]
        }
      ]
    })";
    std::vector<ProvenanceSource> srcs;
    std::map<std::string, PluginManifest> mans;
    std::string genAt, err;
    std::vector<std::string> warnings;
    CHECK(ParseFeedJsonText(feedJson, TrustTier::Curated, "curated", "Curated", kCuratedFeedUrl, srcs, mans, genAt, err, &warnings));
    CHECK(srcs[0].releases.size() == 2);
    CHECK(srcs[0].releases[0].revision == 5u); // Explicit revision wins!
    CHECK(srcs[0].releases[1].revision == 1u); // Derived from +gaku.1!
    CHECK(warnings.size() == 1);
    CHECK(warnings[0].find("revision mismatch") != std::string::npos);
    CHECK(!srcs[1].releases[0].revision.has_value()); // Plain non-derived source did not auto-derive

    // Gitee Releases hydration + UTF-8 BOM + archive/refs filtering + Gitee raw README/manifest
    const auto root = MakeTempDir("gitee_provider");
    const auto localRoot = root / L"GakuLoader";
    const auto dataRoot = localRoot / L"PluginData" / L"gaku.market";
    std::filesystem::create_directories(dataRoot);

    ZipBuildEntry locDll{"GakuLocalify.dll", {'M', 'Z', 'L', 'C'}, {}, 0, 0};
    const auto locZip = BuildZipBytes({locDll});
    const std::string locSha = Crypto::ComputeSha256Hex(locZip.data(), locZip.size());

    MockHttpTransport http;
    http.routes[kOfficialFeedUrl] = {200, R"({"schema":"gakuloader-registry/1","feed":"official","packages":[]})", ""};
    http.routes[kCuratedFeedUrl] = {
        200,
        R"({
          "schema": "gakuloader-registry/1",
          "feed": "curated",
          "packages": [{
            "id": "gakumas.localify",
            "kind": "plugin",
            "name": "Gakumas Localify",
            "authors": ["chinosk"],
            "maintainers": ["crested-ezios"],
            "repository": "https://gitee.com/Abstergo_Ezios/gkms-localify-dmm",
            "defaultBranch": "main",
            "release": { "provider": "gitee-releases", "assetPattern": "GakuLocalify-*-win-x64.zip", "checksumAsset": "SHA256SUMS.txt" },
            "install": { "layout": "plugins-root", "entryDll": "GakuLocalify.dll" },
            "latest": null
          }]
        })",
        ""
    };
    http.routes[kWithdrawnFeedUrl] = {200, R"({"entries":[]})", ""};
    http.routes[kCompatibilityFeedUrl] = {200, R"({"entries":[]})", ""};
    // Gitee v5 releases response prefixed with UTF-8 BOM and containing auto /archive/refs/ zip
    http.routes["https://gitee.com/api/v5/repos/Abstergo_Ezios/gkms-localify-dmm/releases?per_page=10"] = {
        200,
        std::string("\xEF\xBB\xBF") + R"([{
          "tag_name": "v3.6.2+gaku.2",
          "prerelease": false,
          "created_at": "2026-12-04T09:00:00Z",
          "body": "### Gitee Release Notes\n- Fixed font",
          "assets": [
            { "name": "v3.6.2+gaku.2.zip", "browser_download_url": "https://gitee.com/Abstergo_Ezios/gkms-localify-dmm/archive/refs/tags/v3.6.2+gaku.2.zip" },
            { "name": "GakuLocalify-3.6.2+gaku.2-win-x64.zip", "browser_download_url": "https://gitee.com/Abstergo_Ezios/gkms-localify-dmm/releases/download/v3.6.2+gaku.2/GakuLocalify-3.6.2+gaku.2-win-x64.zip" },
            { "name": "SHA256SUMS.txt", "browser_download_url": "https://gitee.com/Abstergo_Ezios/gkms-localify-dmm/releases/download/v3.6.2+gaku.2/SHA256SUMS.txt" }
          ]
        }])",
        ""
    };
    http.routes["https://gitee.com/Abstergo_Ezios/gkms-localify-dmm/releases/download/v3.6.2+gaku.2/GakuLocalify-3.6.2+gaku.2-win-x64.zip"] = {
        200, std::string(locZip.begin(), locZip.end()), ""
    };
    http.routes["https://gitee.com/Abstergo_Ezios/gkms-localify-dmm/releases/download/v3.6.2+gaku.2/SHA256SUMS.txt"] = {
        200, locSha + "  GakuLocalify-3.6.2+gaku.2-win-x64.zip\n", ""
    };
    http.routes["https://gitee.com/Abstergo_Ezios/gkms-localify-dmm/raw/main/README.md"] = {
        200, "# Gakumas Localify README\nGitee hosted.", ""
    };

    MarketConfig cfg;
    cfg.includeGithubDiscovered = false;
    cfg.chinaMirrorEnabled = true;
    cfg.githubPat = "ghp_should_not_leak";
    const auto refreshed = RefreshCatalogFromNetwork(http, cfg, dataRoot, false, true);
    const CatalogEntry* locEntry = nullptr;
    for (const auto& e : refreshed.entries) {
        if (e.manifest.id == "gakumas.localify") {
            locEntry = &e;
            break;
        }
    }
    CHECK(locEntry != nullptr);
    CHECK(locEntry->releases.size() == 1);
    CHECK(locEntry->releases[0].assetName == "GakuLocalify-3.6.2+gaku.2-win-x64.zip");
    CHECK(locEntry->releases[0].revision == 2u);
    CHECK(locEntry->releases[0].publishedAtUtc == "2026-12-04T09:00:00Z");

    CatalogEntry detailEntry = *locEntry;
    CHECK(FetchEntryDocs(http, cfg, dataRoot, detailEntry, "zh-CN"));
    CHECK(detailEntry.readmeByLang["default"].find("Gitee hosted") != std::string::npos);

    // Stage from Gitee with SHA256SUMS.txt
    HostBuildSnapshot host;
    host.loaderVersion = "1.2.0";
    Staging::StagedOpSummary staged;
    CHECK(Staging::StagePackageInstallOrUpdate(
        http, cfg, localRoot, dataRoot, *locEntry, locEntry->allSources.front(),
        locEntry->releases.front(), std::nullopt, false, staged, err, host));
    CHECK(staged.targetRevision == 2u);
}

void TestUnmanagedOriginAndLoaderArchiveDocs() {
    using namespace GakuMarket;
    using namespace GakuMarket::Catalog;

    // 1. Unmanaged Component matched by entryDll filename (no pluginId) & cross-origin runtimeRepositoryUrl
    PluginManifest compM;
    compM.schema = "gakuloader-plugin/1";
    compM.id = "gaku.burst-bridge";
    compM.kind = "component";
    compM.name = "GakuBurstBridge";
    compM.repositoryUrl = "https://github.com/crested-ezios/GakuBurstBridge";
    compM.install.layout = "plugins-root";
    compM.install.entryDll = "GakuBurstBridge.dll";
    ProvenanceSource compSrc{TrustTier::Curated, "curated", "Curated", kCuratedFeedUrl, "crested-ezios/GakuBurstBridge"};
    ReleaseAssetInfo compRel;
    compRel.version = "0.2.1";
    compRel.releaseTag = "v0.2.1";
    compRel.downloadUrl = "https://github.com/crested-ezios/GakuBurstBridge/releases/download/v0.2.1/bb.zip";
    compSrc.releases.push_back(compRel);
    compSrc.hasRelease = true;

    PluginManifest vrM;
    vrM.schema = "gakuloader-plugin/1";
    vrM.id = "gaku.vrify";
    vrM.kind = "plugin";
    vrM.name = "GakuVRify";
    vrM.maintainers = {"crested-ezios"};
    vrM.repositoryUrl = "https://github.com/crested-ezios/gakumas-VRify";
    vrM.install.layout = "plugins-root";
    vrM.install.entryDll = "GakuVRify.dll";
    ProvenanceSource vrSrc{TrustTier::Curated, "curated", "Curated", kCuratedFeedUrl, "crested-ezios/gakumas-VRify"};
    ReleaseAssetInfo vrRel;
    vrRel.version = "1.2.1+gaku.1";
    vrRel.releaseTag = "v1.2.1+gaku.1";
    vrRel.revision = 1u;
    vrRel.downloadUrl = "https://github.com/crested-ezios/gakumas-VRify/releases/download/v1.2.1%2Bgaku.1/vr.zip";
    vrSrc.releases.push_back(vrRel);
    vrSrc.hasRelease = true;

    const auto cat = MergeCatalogSources({{compM, compSrc}, {vrM, vrSrc}}, {});

    LocalPluginInfo compLocal;
    compLocal.dllFilename = "GakuBurstBridge.dll";
    compLocal.isAuxiliary = true;
    compLocal.peFileVersion = "0.2.0";
    compLocal.version = "0.2.0";
    compLocal.versionSource = "pe-resource";

    LocalPluginInfo vrCrossLocal;
    vrCrossLocal.dllFilename = "GakuVRify.dll";
    vrCrossLocal.pluginId = "gaku.vrify";
    vrCrossLocal.version = "1.2.1";
    vrCrossLocal.runtimeRepositoryUrl = "https://github.com/KagaminTheMirror/gakumas-VRify";

    MarketConfig cfg;
    HostBuildSnapshot host;
    host.loaderVersion = "1.2.0";

    const auto compPlanBlocked = ResolveInstallPlan(
        "gaku.burst-bridge", cat, {}, {compLocal}, host, cfg, "", std::nullopt, false, "", "", false);
    CHECK(!compPlanBlocked.allowed);
    CHECK(compPlanBlocked.requiresReplacement);
    CHECK(compPlanBlocked.conflictingRepo == "local-manual");
    CHECK(compPlanBlocked.conflictingVersion == "0.2.0");

    const auto compPlanConfirmed = ResolveInstallPlan(
        "gaku.burst-bridge", cat, {}, {compLocal}, host, cfg, "", std::nullopt, false, "", "", true);
    CHECK(compPlanConfirmed.allowed);

    const auto vrPlanBlocked = ResolveInstallPlan(
        "gaku.vrify", cat, {}, {vrCrossLocal}, host, cfg, "", std::nullopt, false, "", "", false);
    CHECK(!vrPlanBlocked.allowed);
    CHECK(vrPlanBlocked.requiresReplacement);
    CHECK(vrPlanBlocked.conflictingRepo == "KagaminTheMirror/gakumas-VRify");

    // 2. Loader ZIP skips INSTALL.txt & package-manifest.json while MapArchivePathToTarget allowlist stays strict
    std::string tRoot, tRel, err;
    CHECK(!Zip::MapArchivePathToTarget("loader", "INSTALL.txt", tRoot, tRel, err));
    CHECK(!Zip::MapArchivePathToTarget("loader", "package-manifest.json", tRoot, tRel, err));

    const auto tempDir = MakeTempDir("loader_docs_skip");
    const auto zipPath = tempDir / L"loader.zip";
    const auto payloadDir = tempDir / L"payload";
    const auto loaderZip = BuildZipBytes({
        {"version.dll", {'M', 'Z', 'V', 'E'}, {}, 0, 0},
        {"WebView2Loader.dll", {'M', 'Z', 'W', 'V'}, {}, 0, 0},
        {"GakuLoader/tools/GakuUpdater.exe", {'M', 'Z', 'U', 'P'}, {}, 0, 0},
        {"INSTALL.txt", {'I', 'N', 'S', 'T'}, {}, 0, 0},
        {"package-manifest.json", {'{', '}'}, {}, 0, 0},
        {"SHA256SUMS.txt", {'0'}, {}, 0, 0},
    });
    {
        std::ofstream out(zipPath, std::ios::binary);
        out.write(reinterpret_cast<const char*>(loaderZip.data()), static_cast<std::streamsize>(loaderZip.size()));
    }
    std::vector<Zip::ExtractedFile> extracted;
    CHECK(Zip::ExtractAndVerifyPackageZip(zipPath, payloadDir, "loader", "", extracted, err));
    CHECK(extracted.size() == 3);
    CHECK(!std::filesystem::exists(payloadDir / L"game-root" / L"INSTALL.txt"));
    CHECK(!std::filesystem::exists(payloadDir / L"game-root" / L"package-manifest.json"));
}

void TestSummaryPriorityIconsAndClassification() {
    using namespace GakuMarket;
    using namespace GakuMarket::Catalog;

    // 1. Verify README first body line extraction skips headings, badges, HTML, code fences
    const std::string sampleReadme = R"(
<!-- comment -->
# Project Title
<p align="center"><img src="banner.png"/></p>
[![Build](https://img.shields.io/badge/build-pass-green)](https://example.com)

Native **VR** extension for [Gakumas](https://example.com) with `OpenXR`.
)";
    CHECK(ExtractFirstReadmeBodyLine(sampleReadme) == "Native VR extension for Gakumas with OpenXR.");

    // 2. Verify 4-tier summary priority:
    //    (lang GitHub About) > (lang README line) > (any GitHub About) > (default README line)
    const std::map<std::string, std::string> readmeLines = {
        {"zh-CN", "中文说明第一行正文"},
        {"ja", "日本語の最初の本文"},
        {"default", "Default English README line"},
    };
    CHECK(ResolvePreferredUnreviewedSummary("zh-CN", "English About description", readmeLines) ==
          "中文说明第一行正文");
    CHECK(ResolvePreferredUnreviewedSummary("en", "English About description", readmeLines) ==
          "English About description");
    CHECK(ResolvePreferredUnreviewedSummary("zh-TW", "English About description", readmeLines) ==
          "English About description");
    CHECK(ResolvePreferredUnreviewedSummary("en", "", readmeLines) ==
          "Default English README line");

    // 3. Verify RefreshCatalogFromNetwork icon data: caching, community badge restriction, and 4 result categories
    const auto root = MakeTempDir("summary_icon_class");
    const auto dataRoot = root / L"PluginData" / L"gaku.market";
    std::filesystem::create_directories(dataRoot);

    MockHttpTransport http;
    http.routes[kOfficialFeedUrl] = {200, R"({"schema":"gakuloader-registry/1","feed":"official","packages":[]})", ""};
    http.routes[kCuratedFeedUrl] = {
        200,
        R"({
          "schema": "gakuloader-registry/1",
          "feed": "curated",
          "packages": [
            {
              "id": "gaku.autotools",
              "kind": "plugin",
              "name": "GakuAutoTools",
              "summary": "Automation plugin",
              "authors": ["crested-ezios"],
              "license": "MIT",
              "icon": "assets/icon.svg",
              "repository": "https://github.com/crested-ezios/GakuAutoTools",
              "distributionChannel": "community",
              "reviewStatus": "reviewed",
              "install": { "layout": "plugins-root", "entryDll": "GakuAutoTools.dll" }
            }
          ]
        })",
        ""
    };
    http.routes[kWithdrawnFeedUrl] = {200, R"({"schema":"gakuloader-registry/1","feed":"withdrawn","entries":[]})", ""};
    http.routes[kCompatibilityFeedUrl] = {200, R"({"schema":"gakuloader-compatibility/1","entries":[]})", ""};
    http.routes[kTaggedSnapshotUrl] = {
        200,
        R"({
          "schema": "gakuloader-tagged/1",
          "generatedAt": "2099-01-01T00:00:00Z",
          "topics": ["gakuloader-plugin"],
          "repositories": [
            {
              "fullName": "someone/TopicPlugin",
              "repositoryUrl": "https://github.com/someone/TopicPlugin",
              "defaultBranch": "main",
              "topics": ["gakuloader-plugin"],
              "stars": 3,
              "pushedAt": "2099-01-01T00:00:00Z",
              "manifest": {
                "schema": "gakuloader-plugin/1",
                "id": "someone.topic-plugin",
                "kind": "plugin",
                "systemPlugin": false,
                "name": "TopicPlugin",
                "summary": "Author manifest summary",
                "authors": ["someone"],
                "license": "MIT",
                "links": { "repository": "https://github.com/someone/TopicPlugin" },
                "compatibility": { "abiVersion": 1 },
                "install": { "layout": "plugins-root", "entryDll": "TopicPlugin.dll" }
              }
            }
          ]
        })",
        ""
    };
    http.routes["https://raw.githubusercontent.com/crested-ezios/GakuAutoTools/main/assets/icon.svg"] = {
        200, "<svg xmlns=\"http://www.w3.org/2000/svg\"></svg>", ""
    };
    http.routes[kModDirectoryCatalogUrl] = {
        200,
        R"({
          "projects": [
            {
              "name": "OldGakuHelper",
              "fullName": "legacy/OldGakuHelper",
              "description": "Mentions GakuLoader compatibility in legacy builds"
            },
            {
              "name": "PlainMod",
              "fullName": "other/PlainMod",
              "description": "Standalone mod"
            }
          ]
        })",
        ""
    };
    http.routes[kModDirectoryReadmeUrl] = {200, "", ""};

    MarketConfig cfg;
    const auto res = RefreshCatalogFromNetwork(http, cfg, dataRoot, false, true);
    const CatalogEntry* autoTools = nullptr;
    const CatalogEntry* topicPkg = nullptr;
    const CatalogEntry* oldHelper = nullptr;
    const CatalogEntry* plainMod = nullptr;
    for (const auto& e : res.entries) {
        if (e.manifest.id == "gaku.autotools") autoTools = &e;
        if (e.manifest.id == "someone.topic-plugin") topicPkg = &e;
        if (e.repoFullName == "legacy/OldGakuHelper") oldHelper = &e;
        if (e.repoFullName == "other/PlainMod") plainMod = &e;
    }

    CHECK(autoTools != nullptr);
    // Even if curated entry tried distributionChannel="community", only Gaku-Mod-Tools/* gets Community!
    CHECK(autoTools->distributionChannel == DistributionChannel::Author);
    CHECK(autoTools->resultCategory == ResultCategory::Reviewed);
    CHECK(autoTools->cachedIconDataUrl.rfind("data:image/svg+xml;base64,", 0) == 0);

    CHECK(topicPkg != nullptr);
    CHECK(topicPkg->resultCategory == ResultCategory::UnreviewedPlugin);
    CHECK(topicPkg->unconfirmedCompatibility == false);

    CHECK(oldHelper != nullptr);
    CHECK(oldHelper->resultCategory == ResultCategory::PotentialCompatible);
    CHECK(oldHelper->unconfirmedCompatibility == true);

    CHECK(plainMod != nullptr);
    CHECK(plainMod->resultCategory == ResultCategory::OtherMod);
    CHECK(plainMod->unconfirmedCompatibility == true);

    // 4. Config persistence keeps resultTypes defaults and custom toggles
    cfg.showOtherMods = true;
    cfg.showUnreviewedPlugins = false;
    std::string cfgErr;
    CHECK(SaveConfig(dataRoot, cfg, cfgErr));
    MarketConfig reloadedCfg;
    CHECK(LoadConfig(dataRoot, reloadedCfg));
    CHECK(reloadedCfg.showReviewedPlugins == true);
    CHECK(reloadedCfg.showUnreviewedPlugins == false);
    CHECK(reloadedCfg.showPotentialCompatible == true);
    CHECK(reloadedCfg.showOtherMods == true);

    // 5. Verify official seed titles have no localized suffixes, multi-link Mod-Directory keeps Gitee URL & repo names,
    //    and lenient VRify/Localify manifests preserve repository names cleanly.
    const auto seedItems = BuildOfficialSeedItems();
    for (const auto& [sm, ssrc] : seedItems) {
        CHECK(sm.localizedNames.empty());
        if (sm.id == "gakuloader.core") CHECK(sm.name == "GakuLoader");
        if (sm.id == "gaku.market") CHECK(sm.name == "GakuMarket");
    }

    const std::string vrLangBarReadme = R"(
**English** | [简体中文](README.zh-CN.md) | [繁體中文](README.zh-TW.md) | [日本語](README.ja.md)

# gakumas-VRify

An unofficial VR mod for Gakuen IDOLM@STER.
)";
    CHECK(ExtractFirstReadmeBodyLine(vrLangBarReadme) == "An unofficial VR mod for Gakuen IDOLM@STER.");

    const std::string localifyMd = R"(
## 项目索引

### 本地化与增强
| [gkms-localify-dmm](https://git.chinosk6.cn/chinosk/gkms-localify-dmm) / [GakuLoader 插件版 (hosted)](https://gitee.com/Abstergo_Ezios/gkms-localify-dmm) | 本地化与增强模组（含 GakuLoader 插件版分支）。 | — | 2026-12-01 |
| [gakumas-VRify](https://github.com/KagaminTheMirror/gakumas-VRify) / [crested-ezios Plugin Fork](https://github.com/crested-ezios/gakumas-VRify) | 非官方 VR 模组（含 GakuLoader 插件集成复刻）。 | — | 2026-12-01 |
)";
    std::vector<ModDirectoryEntry> localifyEntries;
    std::string localifyErr;
    CHECK(ParseModDirectoryReadmeText(localifyMd, localifyEntries, localifyErr));
    const ModDirectoryEntry* giteeLocalify = nullptr;
    const ModDirectoryEntry* upstreamVr = nullptr;
    for (const auto& e : localifyEntries) {
        if (e.repoFullName == "Abstergo_Ezios/gkms-localify-dmm") giteeLocalify = &e;
        if (e.repoFullName == "KagaminTheMirror/gakumas-VRify") upstreamVr = &e;
    }
    CHECK(giteeLocalify != nullptr);
    CHECK(giteeLocalify->name == "gkms-localify-dmm");
    CHECK(giteeLocalify->repositoryUrl == "https://gitee.com/Abstergo_Ezios/gkms-localify-dmm");
    CHECK(upstreamVr != nullptr);
    CHECK(upstreamVr->hasGakuLoaderHint == false);

    PluginManifest vrLenient;
    std::string vrLenErr;
    CHECK(ParseLenientManifestJsonText(
        R"json({"id":"gaku.vrify","name":"GakuVRify","localizedNames":{"zh-Hans":"GakuVRify (OpenXR VR)"},"install":{"layout":"plugins-root","entryDll":"GakuVRify.dll"}})json",
        "crested-ezios/gakumas-VRify", vrLenient, vrLenErr));
    CHECK(vrLenient.name == "gakumas-VRify");
    CHECK(vrLenient.localizedNames.empty());
}

static void TestBundleAdmissionAndOverlay() {
    namespace fs = std::filesystem;
    using namespace GakuMarket;
    const auto root = fs::temp_directory_path() / (L"gaku-bundle-receipts-" + std::to_wstring(GetCurrentProcessId()));
    const auto local = root / L"GakuLoader";
    const auto data = local / L"PluginData/gaku.market";
    std::string error;
    auto hash = [](const std::string& text) {
        return Crypto::ComputeSha256Hex(reinterpret_cast<const uint8_t*>(text.data()), text.size());
    };
    auto package = [&](const char* id, const char* dll, const char* expected) {
        const auto repo = std::string("author/") + id;
        const auto filename = std::string("GakuLoader/plugins/") + dll;
        return nlohmann::json{
            {"receipt", {{"packageId", id}, {"kind", "plugin"}, {"version", "0.1.0"},
                {"releaseTag", "v0.1.0"}, {"assetName", "package.zip"}, {"entryDll", dll},
                {"repoFullName", repo}, {"repositoryUrl", "https://github.com/" + repo},
                {"originTier", "curated"}, {"originFeedId", "curated"}, {"originUrl", Catalog::kCuratedFeedUrl}}},
            {"files", {{filename, hash(expected)}}}
        };
    };
    for (const auto* dll : {"Fresh.dll", "Pinned.dll", "Changed.dll", "Invalid.dll"}) {
        CHECK(Utils::WriteTextAtomic(local / "plugins" / dll, "installed bytes", error));
    }
    const auto document = nlohmann::json{
        {"schema", "gaku.market.bundle/1"}, {"packages", nlohmann::json::array({
            package("gaku.fresh", "Fresh.dll", "installed bytes"),
            package("gaku.pinned", "Pinned.dll", "installed bytes"),
            package("gaku.changed", "Changed.dll", "old bytes"),
            package("gaku.invalid", "Invalid.dll", "installed bytes")})}
    };
    CHECK(Utils::WriteTextAtomic(local / L"docs/All-in-One/market-bundle.json", document.dump(), error));
    const std::string pinned = R"({"schema":"gakuloader-receipt/1","packageId":"gaku.pinned","version":"0.0.9","originTier":"custom-feed","originFeedId":"my-fork","originUrl":"https://custom.example/feed.json","repoFullName":"fork/pinned","repositoryUrl":"https://github.com/fork/pinned","pinnedVersion":"0.0.9","ownedFiles":["plugins/Pinned.dll"]})";
    CHECK(Utils::WriteTextAtomic(data / L"receipts/gaku.pinned.json", pinned, error));
    CHECK(Utils::WriteTextAtomic(data / L"receipts/gaku.invalid.json", "{invalid", error));
    auto receipts = Catalog::LoadAllReceipts(data);
    Catalog::AdoptBundledPackages(local, root, data, receipts);
    CHECK(receipts.size() == 2);
    CHECK(receipts.at("gaku.pinned").originFeedId == "my-fork");
    CHECK(receipts.at("gaku.pinned").pinnedVersion == "0.0.9");
    CHECK(receipts.at("gaku.fresh").ownedFiles == std::vector<std::string>{"plugins/Fresh.dll"});
    CHECK(!Catalog::CheckOriginPinning(receipts.at("gaku.fresh"), TrustTier::Curated, "curated",
        Catalog::kCuratedFeedUrl, "author/gaku.fresh").requiresUserConfirmation);
    std::string preserved;
    CHECK(Utils::ReadTextFile(data / L"receipts/gaku.pinned.json", preserved, error) && preserved == pinned);
    CHECK(Utils::ReadTextFile(data / L"receipts/gaku.invalid.json", preserved, error) && preserved == "{invalid");
    CHECK(Utils::ReadTextFile(data / L"receipts/gaku.fresh.json", preserved, error));
    const auto original = preserved;
    Catalog::AdoptBundledPackages(local, root, data, receipts);
    CHECK(Utils::ReadTextFile(data / L"receipts/gaku.fresh.json", preserved, error) && preserved == original);
    std::error_code ec;
    fs::remove_all(root, ec);
}

static int ExportBundleCatalog(const std::filesystem::path& input, const std::filesystem::path& output,
    const std::filesystem::path& previousCache) {
    using namespace GakuMarket;
    MockHttpTransport transport;
    std::string error;
    const std::pair<const char*, const char*> feeds[] = {
        {Catalog::kOfficialFeedUrl, "official.json"}, {Catalog::kCuratedFeedUrl, "curated.json"},
        {Catalog::kTaggedSnapshotUrl, "tagged.json"}, {Catalog::kWithdrawnFeedUrl, "withdrawn.json"},
        {Catalog::kCompatibilityFeedUrl, "compatibility.json"}
    };
    for (const auto& [url, file] : feeds) {
        std::string text;
        if (!Utils::ReadTextFile(input / file, text, error)) {
            std::cerr << error << '\n';
            return 1;
        }
        transport.routes[url] = {200, std::move(text), ""};
    }
    MarketConfig config;
    auto result = Catalog::RefreshCatalogFromNetwork(transport, config, output, false, true);
    if (result.snapshotGeneratedAtUtc.empty() || result.entries.empty()) return 1;
    Catalog::CachedCatalogSnapshot older;
    if (Catalog::LoadCatalogCache(previousCache, older)) {
        for (auto& entry : older.entries) {
            if (entry.primaryFeedId == "mod-directory" && std::none_of(result.entries.begin(), result.entries.end(),
                [&](const auto& current) { return current.entryKey == entry.entryKey; })) {
                result.entries.push_back(std::move(entry));
            }
        }
    }
    std::cout << "Bundled " << result.entries.size() << " catalog entries from snapshot "
              << result.snapshotGeneratedAtUtc << '\n';
    if (Catalog::SaveCatalogCache(output,
        {std::move(result.entries), result.snapshotGeneratedAtUtc, result.snapshotStale, result.usedLiveGithubScan}, error)) return 0;
    std::cerr << error << '\n';
    return 1;
}

} // namespace

int main(int argc, char** argv) {
    if (argc == 5 && std::string_view(argv[1]) == "--export-bundle-catalog") {
        return ExportBundleCatalog(argv[2], argv[3], argv[4]);
    }
    RUN_TEST(TestSemVer);
    RUN_TEST(TestCryptoSha256AndSumsParsing);
    RUN_TEST(TestMirrorRoutingAndPatNonLeak);
    RUN_TEST(TestZipSecurityAndDeflate);
    RUN_TEST(TestTrustClampingDedupWithdrawnAndOriginPinning);
    RUN_TEST(TestOnlyNewerVersionsAreUpdates);
    RUN_TEST(TestDependencyConflictAndOwnershipResolver);
    RUN_TEST(TestBridgeAndStagingEndToEnd);
    RUN_TEST(TestForkIdentityChannelSortingAndReplacement);
    RUN_TEST(TestStartupCatalogCacheAndAsyncMultiLangDetail);
    RUN_TEST(TestPhase1ManifestThreeStateAndConsistency);
    RUN_TEST(TestPhase1DependencyBindingAndOriginPinning);
    RUN_TEST(TestPhase1FullFileOwnershipInPlanConflictsAndRollback);
    RUN_TEST(TestPhase1UninstallReverseDepsAndForce);
    RUN_TEST(TestPhase2RevisionContractAndAbi);
    RUN_TEST(TestPhase3CompanionComponent);
    RUN_TEST(TestModDirectoryParsingAndFiltering);
    RUN_TEST(TestLenientManifestAndStrictBoundary);
    RUN_TEST(TestModDirectorySynthesisDedupAndForkAlignment);
    RUN_TEST(TestEmptyEntryDllStagingInferenceAndBlocking);
    RUN_TEST(TestCrossRepoRegistryNormalizationAndDiagnostics);
    RUN_TEST(TestGakuRevisionDerivationAndGiteeProvider);
    RUN_TEST(TestUnmanagedOriginAndLoaderArchiveDocs);
    RUN_TEST(TestSummaryPriorityIconsAndClassification);
    RUN_TEST(TestBundleAdmissionAndOverlay);

    std::cout << "GakuMarket native tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return g_failed == 0 ? 0 : 1;
}
