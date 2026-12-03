// SPDX-License-Identifier: MIT
#pragma once

#include "MarketTypes.hpp"

#include <atomic>
#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <vector>

namespace GakuMarket::Network {

class CancelToken {
public:
    void Cancel() noexcept;
    bool IsCancelled() const noexcept { return cancelled_.load(std::memory_order_acquire); }
    bool AttachRequestHandle(void* handle) noexcept;
    bool DetachRequestHandle(void* handle) noexcept;

private:
    std::atomic<bool> cancelled_{false};
    std::mutex mutex_;
    void* activeRequest_{nullptr};
};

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
    std::shared_ptr<CancelToken> cancelToken;
};

struct HttpResponse {
    bool ok{false};
    int statusCode{0};
    bool notModified{false};
    bool cancelled{false};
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
