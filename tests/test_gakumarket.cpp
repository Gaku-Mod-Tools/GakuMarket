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

void TestCryptoEd25519AndSha256() {
    using namespace GakuMarket::Crypto;
    std::vector<uint8_t> officialPub;
    CHECK(DecodeBase64(kOfficialReleasePublicKeyBase64, officialPub));
    CHECK(officialPub.size() == 32);

    const std::string emptyHash = ComputeSha256Hex(nullptr, 0);
    CHECK(emptyHash == "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");

    const std::string testPubB64 = "fkmCsFUT/azPZhhazzR11dn5qdSxt/TvXIIgb1nkWLA=";
    const std::string testSigB64 = "jXcPAvjYfempA18Rno9RJ/uHlVAPSXaaJ2IuqsWUuH3sUZL0D37zyNJiBQNifjSMqMB1+E/WMic8VziSgFFyDA==";
    const std::string sumsText = "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855  GakuMarket.dll\n";

    SignedSumsResult res;
    std::string err;
    CHECK(VerifySignedSums(testPubB64, kLoaderReleaseDomainPrefix, "1.2.3", sumsText, testSigB64, res, err));
    CHECK(res.fileSha256Lower.at("GakuMarket.dll") == emptyHash);

    // Tampered sums must fail
    const std::string tamperedSums = "ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff  GakuMarket.dll\n";
    CHECK(!VerifySignedSums(testPubB64, kLoaderReleaseDomainPrefix, "1.2.3", tamperedSums, testSigB64, res, err));
    // Wrong version must fail
    CHECK(!VerifySignedSums(testPubB64, kLoaderReleaseDomainPrefix, "1.2.4", sumsText, testSigB64, res, err));
    // Wrong domain prefix must fail
    CHECK(!VerifySignedSums(testPubB64, "other domain", "1.2.3", sumsText, testSigB64, res, err));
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
        s.releases.push_back({ver, false, "", "https://example.com/" + ver + ".zip", "pkg.zip", "", "", "", "", 10});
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

    // Note: use our test key vector? No, StagePackageInstallOrUpdate uses kOfficialReleasePublicKeyBase64 for Official system-plugin.
    // For end-to-end staging test without the private signing key of kOfficialReleasePublicKeyBase64, test Curated plugin staging
    // AND verify that Official system-plugin with an invalid signature IS REJECTED!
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
              "checksumUrl": "https://github.com/org/official/releases/download/v1.0.0/SHA256SUMS.txt",
              "signatureUrl": "https://github.com/org/official/releases/download/v1.0.0/SHA256SUMS.sig"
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
        200, dllSha + "  GakuTestOfficial.dll\n", ""
    };
    mockHttp.routes["https://github.com/org/official/releases/download/v1.0.0/SHA256SUMS.sig"] = {
        200, "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA==", ""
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

    // 3. Official system-plugin with bad Ed25519 signature MUST FAIL staging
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

    // custom-feed: honors explicit distributionChannel ("community"), clamps reviewStatus to Unreviewed, preserves CustomFeed tier!
    CHECK(catalog[2].manifest.id == "custom.community-claim");
    CHECK(catalog[2].primaryTier == TrustTier::CustomFeed);
    CHECK(catalog[2].distributionChannel == DistributionChannel::Community);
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
    installedRec.version = "0.8.0";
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
        s.releases.push_back({ver, false, ts, "https://example.com/" + repo + ".zip", "pkg.zip", "", "", "", "", 10});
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

} // namespace

int main() {
    RUN_TEST(TestSemVer);
    RUN_TEST(TestCryptoEd25519AndSha256);
    RUN_TEST(TestMirrorRoutingAndPatNonLeak);
    RUN_TEST(TestZipSecurityAndDeflate);
    RUN_TEST(TestTrustClampingDedupWithdrawnAndOriginPinning);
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

    std::cout << "GakuMarket native tests: " << g_passed << " passed, " << g_failed << " failed.\n";
    return g_failed == 0 ? 0 : 1;
}
