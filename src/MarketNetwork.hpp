// SPDX-License-Identifier: MIT
#pragma once

#include "MarketTypes.hpp"

#include <cstdint>
#include <filesystem>
#include <functional>
#include <string>
#include <string_view>
#include <vector>

namespace GakuMarket::Network {

struct MirrorRewriteResult {
    std::string effectiveUrl;
    bool usedMirror{false};
};

struct HttpRequestOptions {
    std::string method{"GET"};
    std::string accept{"application/json"};
    std::string etag;
    bool allowMirror{true};
    bool allowAuth{true};
    uint32_t timeoutMs{15000};
};

struct HttpResponse {
    bool ok{false};
    int statusCode{0};
    bool notModified{false};
    std::string body;
    std::string etag;
    std::string effectiveUrl;
    bool usedMirror{false};
    std::string error;
};

struct IHttpTransport {
    virtual ~IHttpTransport() = default;
    virtual HttpResponse Request(
        const std::string& url,
        const MarketConfig& config,
        const HttpRequestOptions& options) = 0;

    virtual bool DownloadToFile(
        const std::string& url,
        const MarketConfig& config,
        const std::filesystem::path& destPath,
        std::string& outSha256Hex,
        uint64_t& outBytes,
        std::string& outError,
        const HttpRequestOptions& options = {}) = 0;
};

// Pure URL & security routing helpers (unit-tested directly).
std::string ExtractUrlHostLower(std::string_view url);
bool IsDirectGitHubAuthHost(std::string_view hostLower);
MirrorRewriteResult RewriteUrlForMirror(
    std::string_view originalUrl,
    bool chinaMirrorEnabled,
    std::string_view mirrorPrefix);
bool ShouldSendAuthHeader(
    std::string_view originalUrl,
    std::string_view effectiveUrl,
    bool usedMirror);
std::vector<std::pair<std::string, std::string>> BuildRequestHeaders(
    std::string_view originalUrl,
    std::string_view effectiveUrl,
    bool usedMirror,
    const MarketConfig& config,
    const HttpRequestOptions& options);

// Cached GET helper storing ETag + body under PluginData/gaku.market/feeds-cache/.
HttpResponse FetchWithCache(
    IHttpTransport& transport,
    const std::string& url,
    const MarketConfig& config,
    const std::filesystem::path& cacheDir,
    bool forceRefresh = false,
    const HttpRequestOptions& options = {});

class WinHttpTransport final : public IHttpTransport {
public:
    HttpResponse Request(
        const std::string& url,
        const MarketConfig& config,
        const HttpRequestOptions& options) override;

    bool DownloadToFile(
        const std::string& url,
        const MarketConfig& config,
        const std::filesystem::path& destPath,
        std::string& outSha256Hex,
        uint64_t& outBytes,
        std::string& outError,
        const HttpRequestOptions& options = {}) override;
};

} // namespace GakuMarket::Network
