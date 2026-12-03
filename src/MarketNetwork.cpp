// SPDX-License-Identifier: MIT
#include "MarketNetwork.hpp"
#include "MarketCrypto.hpp"
#include "MarketUtils.hpp"

#include <nlohmann/json.hpp>
#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>

#include <algorithm>
#include <array>
#include <fstream>
#include <sstream>

namespace GakuMarket::Network {
namespace {

using json = nlohmann::json;

struct ParsedUrlParts {
    std::string scheme;
    std::string host;
    INTERNET_PORT port{0};
    std::string pathAndQuery;
    bool valid{false};
};

ParsedUrlParts ParseHttpUrl(std::string_view url) {
    ParsedUrlParts out;
    const std::wstring wideUrl = Utils::Utf8ToWide(url);
    if (wideUrl.empty()) return out;

    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t schemeBuf[16]{};
    wchar_t hostBuf[256]{};
    wchar_t pathBuf[2048]{};
    uc.lpszScheme = schemeBuf;
    uc.dwSchemeLength = static_cast<DWORD>(std::size(schemeBuf));
    uc.lpszHostName = hostBuf;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(hostBuf));
    uc.lpszUrlPath = pathBuf;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(pathBuf));

    if (!WinHttpCrackUrl(wideUrl.c_str(), static_cast<DWORD>(wideUrl.size()), 0, &uc)) {
        return out;
    }
    if (uc.nScheme != INTERNET_SCHEME_HTTP && uc.nScheme != INTERNET_SCHEME_HTTPS) {
        return out;
    }

    out.scheme = Utils::ToLowerAscii(Utils::WideToUtf8(std::wstring_view(schemeBuf, uc.dwSchemeLength)));
    out.host = Utils::WideToUtf8(std::wstring_view(hostBuf, uc.dwHostNameLength));
    out.port = uc.nPort;
    out.pathAndQuery = Utils::WideToUtf8(std::wstring_view(pathBuf, uc.dwUrlPathLength));
    if (out.pathAndQuery.empty()) out.pathAndQuery = "/";
    out.valid = !out.host.empty();
    return out;
}

bool IsValidMirrorPrefix(std::string_view prefix) {
    return Utils::StartsWithAsciiIgnoreCase(prefix, "https://") ||
           Utils::StartsWithAsciiIgnoreCase(prefix, "http://");
}

struct WinHttpHandle {
    HINTERNET h{nullptr};
    WinHttpHandle() = default;
    explicit WinHttpHandle(HINTERNET handle) : h(handle) {}
    ~WinHttpHandle() {
        if (h) WinHttpCloseHandle(h);
    }
    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;
    operator HINTERNET() const { return h; }
};

void ConfigureProxyForSession(HINTERNET session, const MarketConfig& config) {
    if (config.proxyMode == ProxyMode::Direct) return;
    if (config.proxyMode == ProxyMode::System) return;
    if (config.proxyHost.empty() || config.proxyPort == 0) return;

    std::wstring proxyStr;
    if (config.proxyMode == ProxyMode::Http) {
        const std::wstring hp = Utils::Utf8ToWide(config.proxyHost) + L":" + std::to_wstring(config.proxyPort);
        proxyStr = L"http=" + hp + L";https=" + hp;
    } else if (config.proxyMode == ProxyMode::Socks5) {
        proxyStr = L"socks=" + Utils::Utf8ToWide(config.proxyHost) + L":" + std::to_wstring(config.proxyPort);
    }
    if (!proxyStr.empty()) {
        WINHTTP_PROXY_INFO info{};
        info.dwAccessType = WINHTTP_ACCESS_TYPE_NAMED_PROXY;
        info.lpszProxy = const_cast<LPWSTR>(proxyStr.c_str());
        WinHttpSetOption(session, WINHTTP_OPTION_PROXY, &info, sizeof(info));
    }
}

HINTERNET OpenConfiguredSession(const MarketConfig& config, uint32_t timeoutMs) {
    DWORD accessType = WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY;
    if (config.proxyMode == ProxyMode::Direct) {
        accessType = WINHTTP_ACCESS_TYPE_NO_PROXY;
    } else if ((config.proxyMode == ProxyMode::Http || config.proxyMode == ProxyMode::Socks5) &&
               !config.proxyHost.empty() && config.proxyPort > 0) {
        accessType = WINHTTP_ACCESS_TYPE_NAMED_PROXY;
    }
    std::wstring proxyWide;
    LPCWSTR proxyPtr = WINHTTP_NO_PROXY_NAME;
    if (accessType == WINHTTP_ACCESS_TYPE_NAMED_PROXY) {
        const std::wstring hp = Utils::Utf8ToWide(config.proxyHost) + L":" + std::to_wstring(config.proxyPort);
        proxyWide = (config.proxyMode == ProxyMode::Socks5)
            ? (L"socks=" + hp)
            : (L"http=" + hp + L";https=" + hp);
        proxyPtr = proxyWide.c_str();
    }
    HINTERNET session = WinHttpOpen(
        L"GakuMarket/1.0 (+GakuLoader)",
        accessType,
        proxyPtr,
        WINHTTP_NO_PROXY_BYPASS,
        0);
    if (!session && accessType == WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY) {
        session = WinHttpOpen(
            L"GakuMarket/1.0 (+GakuLoader)",
            WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
            WINHTTP_NO_PROXY_NAME,
            WINHTTP_NO_PROXY_BYPASS,
            0);
    }
    if (session) {
        WinHttpSetTimeouts(session, timeoutMs, timeoutMs, timeoutMs, timeoutMs);
        ConfigureProxyForSession(session, config);
    }
    return session;
}

std::string QueryHeaderString(HINTERNET request, DWORD infoLevel) {
    DWORD len = 0;
    WinHttpQueryHeaders(request, infoLevel, WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &len, WINHTTP_NO_HEADER_INDEX);
    if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || len == 0) return {};
    std::wstring buf(len / sizeof(wchar_t), L'\0');
    if (!WinHttpQueryHeaders(request, infoLevel, WINHTTP_HEADER_NAME_BY_INDEX, buf.data(), &len, WINHTTP_NO_HEADER_INDEX)) {
        return {};
    }
    while (!buf.empty() && buf.back() == L'\0') buf.pop_back();
    return Utils::WideToUtf8(buf);
}

std::string ResolveRedirectUrl(const std::string& currentUrl, const std::string& location) {
    if (Utils::StartsWithAsciiIgnoreCase(location, "https://") ||
        Utils::StartsWithAsciiIgnoreCase(location, "http://")) {
        return location;
    }
    const ParsedUrlParts base = ParseHttpUrl(currentUrl);
    if (!base.valid) return {};
    std::string out = base.scheme + "://" + base.host;
    if (!((base.scheme == "https" && base.port == 443) || (base.scheme == "http" && base.port == 80))) {
        out += ":" + std::to_string(base.port);
    }
    if (!location.empty() && location.front() == '/') {
        out += location;
    } else {
        out += "/" + location;
    }
    return out;
}

} // namespace

void CancelToken::Cancel() noexcept {
    cancelled_.store(true, std::memory_order_release);
    void* handle = nullptr;
    {
        std::lock_guard<std::mutex> lock(mutex_);
        handle = activeRequest_;
        activeRequest_ = nullptr;
    }
    if (handle) {
        WinHttpCloseHandle(static_cast<HINTERNET>(handle));
    }
}

bool CancelToken::AttachRequestHandle(void* handle) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (cancelled_.load(std::memory_order_acquire)) {
        return false;
    }
    activeRequest_ = handle;
    return true;
}

bool CancelToken::DetachRequestHandle(void* handle) noexcept {
    std::lock_guard<std::mutex> lock(mutex_);
    if (activeRequest_ == handle) {
        activeRequest_ = nullptr;
        return true; // Caller still owns closing the handle
    }
    return false; // Cancel() already took and closed the handle
}

std::string ExtractUrlHostLower(std::string_view url) {
    const size_t schemeEnd = url.find("://");
    if (schemeEnd == std::string_view::npos) return {};
    size_t hostStart = schemeEnd + 3;
    const size_t slashPos = url.find_first_of("/?#", hostStart);
    std::string_view authority = (slashPos == std::string_view::npos)
        ? url.substr(hostStart)
        : url.substr(hostStart, slashPos - hostStart);
    const size_t atPos = authority.rfind('@');
    if (atPos != std::string_view::npos) authority = authority.substr(atPos + 1);
    const size_t colonPos = authority.find(':');
    if (colonPos != std::string_view::npos) authority = authority.substr(0, colonPos);
    return Utils::ToLowerAscii(authority);
}

bool IsDirectGitHubAuthHost(std::string_view hostLower) {
    return hostLower == "api.github.com" ||
           hostLower == "github.com" ||
           hostLower == "raw.githubusercontent.com";
}

MirrorRewriteResult RewriteUrlForMirror(
    std::string_view originalUrl,
    bool chinaMirrorEnabled,
    std::string_view mirrorPrefix) {
    MirrorRewriteResult res;
    res.effectiveUrl = std::string(originalUrl);
    res.usedMirror = false;
    if (!chinaMirrorEnabled) return res;

    // 1. raw.githubusercontent.com/<owner>/<repo>/<branch>/<path> -> jsDelivr
    static constexpr std::string_view kRawPrefix = "https://raw.githubusercontent.com/";
    if (Utils::StartsWithAsciiIgnoreCase(originalUrl, kRawPrefix)) {
        const std::string_view rest = originalUrl.substr(kRawPrefix.size());
        const size_t s1 = rest.find('/');
        const size_t s2 = (s1 == std::string_view::npos) ? std::string_view::npos : rest.find('/', s1 + 1);
        const size_t s3 = (s2 == std::string_view::npos) ? std::string_view::npos : rest.find('/', s2 + 1);
        if (s1 != std::string_view::npos && s2 != std::string_view::npos && s3 != std::string_view::npos) {
            const std::string_view owner = rest.substr(0, s1);
            const std::string_view repo = rest.substr(s1 + 1, s2 - s1 - 1);
            std::string_view branch = rest.substr(s2 + 1, s3 - s2 - 1);
            const std::string_view path = rest.substr(s3 + 1);
            // Strip refs/heads/ if present
            if (Utils::StartsWithAsciiIgnoreCase(branch, "refs/heads/")) {
                branch = branch.substr(std::string_view("refs/heads/").size());
            }
            if (!owner.empty() && !repo.empty() && !branch.empty() && !path.empty() &&
                branch.find('/') == std::string_view::npos) {
                res.effectiveUrl = "https://cdn.jsdelivr.net/gh/" +
                    std::string(owner) + "/" + std::string(repo) + "@" +
                    std::string(branch) + "/" + std::string(path);
                res.usedMirror = true;
                return res;
            }
        }
    }

    // 2. github.com/... or objects.githubusercontent.com/... release downloads -> mirrorPrefix
    if ((Utils::StartsWithAsciiIgnoreCase(originalUrl, "https://github.com/") ||
         Utils::StartsWithAsciiIgnoreCase(originalUrl, "https://objects.githubusercontent.com/")) &&
        IsValidMirrorPrefix(mirrorPrefix)) {
        std::string prefix(mirrorPrefix);
        if (prefix.back() != '/') prefix.push_back('/');
        res.effectiveUrl = prefix + std::string(originalUrl);
        res.usedMirror = true;
        return res;
    }

    return res;
}

bool ShouldSendAuthHeader(
    std::string_view originalUrl,
    std::string_view effectiveUrl,
    bool usedMirror) {
    (void)originalUrl;
    if (usedMirror) return false;
    const std::string effectiveHost = ExtractUrlHostLower(effectiveUrl);
    if (effectiveHost.empty()) return false;
    return IsDirectGitHubAuthHost(effectiveHost);
}

std::vector<std::pair<std::string, std::string>> BuildRequestHeaders(
    std::string_view originalUrl,
    std::string_view effectiveUrl,
    bool usedMirror,
    const MarketConfig& config,
    const HttpRequestOptions& options) {
    std::vector<std::pair<std::string, std::string>> headers;
    headers.emplace_back("User-Agent", "GakuMarket/1.0 (+GakuLoader)");
    if (!options.accept.empty()) {
        headers.emplace_back("Accept", options.accept);
    }
    if (!options.etag.empty()) {
        headers.emplace_back("If-None-Match", options.etag);
    }
    if (options.allowAuth && !config.githubPat.empty() &&
        ShouldSendAuthHeader(originalUrl, effectiveUrl, usedMirror)) {
        headers.emplace_back("Authorization", "Bearer " + config.githubPat);
    }
    return headers;
}

HttpResponse WinHttpTransport::Request(
    const std::string& url,
    const MarketConfig& config,
    const HttpRequestOptions& options) {
    HttpResponse res;
    if (options.cancelToken && options.cancelToken->IsCancelled()) {
        res.cancelled = true;
        res.error = "Request cancelled";
        return res;
    }

    const MirrorRewriteResult rewritten = options.allowMirror
        ? RewriteUrlForMirror(url, config.chinaMirrorEnabled, config.mirrorPrefix)
        : MirrorRewriteResult{url, false};
    res.usedMirror = rewritten.usedMirror;
    res.effectiveUrl = rewritten.effectiveUrl;

    WinHttpHandle session(OpenConfiguredSession(config, options.timeoutMs));
    if (!session) {
        res.error = "WinHttpOpen failed (Win32=" + std::to_string(GetLastError()) + ")";
        return res;
    }

    std::string currentUrl = rewritten.effectiveUrl;
    for (int hop = 0; hop < 6; ++hop) {
        if (options.cancelToken && options.cancelToken->IsCancelled()) {
            res.cancelled = true;
            res.error = "Request cancelled";
            return res;
        }
        const ParsedUrlParts parts = ParseHttpUrl(currentUrl);
        if (!parts.valid) {
            res.error = "Invalid HTTP/HTTPS URL: " + currentUrl;
            return res;
        }
        const std::wstring hostW = Utils::Utf8ToWide(parts.host);
        const std::wstring pathW = Utils::Utf8ToWide(parts.pathAndQuery);
        const std::wstring methodW = Utils::Utf8ToWide(options.method);

        WinHttpHandle conn(WinHttpConnect(session, hostW.c_str(), parts.port, 0));
        if (!conn) {
            res.error = "WinHttpConnect failed (Win32=" + std::to_string(GetLastError()) + ")";
            return res;
        }

        const DWORD flags = (parts.scheme == "https") ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET rawReq = WinHttpOpenRequest(
            conn, methodW.c_str(), pathW.c_str(), nullptr, WINHTTP_NO_REFERER,
            WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (!rawReq) {
            res.error = "WinHttpOpenRequest failed (Win32=" + std::to_string(GetLastError()) + ")";
            return res;
        }

        struct ScopedCancellableRequest {
            HINTERNET h{nullptr};
            CancelToken* token{nullptr};
            ~ScopedCancellableRequest() {
                if (!h) return;
                if (!token || token->DetachRequestHandle(h)) {
                    WinHttpCloseHandle(h);
                }
            }
        } req{rawReq, options.cancelToken.get()};

        if (options.cancelToken && !options.cancelToken->AttachRequestHandle(rawReq)) {
            WinHttpCloseHandle(rawReq);
            req.h = nullptr;
            res.cancelled = true;
            res.error = "Request cancelled";
            return res;
        }

        // Disable automatic redirects so every redirect hop re-runs ShouldSendAuthHeader!
        DWORD disableRedirects = WINHTTP_DISABLE_REDIRECTS;
        WinHttpSetOption(req.h, WINHTTP_OPTION_DISABLE_FEATURE, &disableRedirects, sizeof(disableRedirects));

        const auto hdrs = BuildRequestHeaders(url, currentUrl, rewritten.usedMirror, config, options);
        std::wstring hdrBlock;
        for (const auto& [k, v] : hdrs) {
            hdrBlock += Utils::Utf8ToWide(k) + L": " + Utils::Utf8ToWide(v) + L"\r\n";
        }
        if (!WinHttpSendRequest(
                req.h, hdrBlock.c_str(), static_cast<DWORD>(hdrBlock.size()),
                WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
            if (options.cancelToken && options.cancelToken->IsCancelled()) {
                res.cancelled = true;
                res.error = "Request cancelled";
                return res;
            }
            res.error = "WinHttpSendRequest failed (Win32=" + std::to_string(GetLastError()) + ")";
            return res;
        }
        if (!WinHttpReceiveResponse(req.h, nullptr)) {
            if (options.cancelToken && options.cancelToken->IsCancelled()) {
                res.cancelled = true;
                res.error = "Request cancelled";
                return res;
            }
            res.error = "WinHttpReceiveResponse failed (Win32=" + std::to_string(GetLastError()) + ")";
            return res;
        }

        DWORD statusCode = 0;
        DWORD statusSize = sizeof(statusCode);
        WinHttpQueryHeaders(req.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &statusCode, &statusSize, WINHTTP_NO_HEADER_INDEX);
        res.statusCode = static_cast<int>(statusCode);
        res.effectiveUrl = currentUrl;

        if (statusCode == 301 || statusCode == 302 || statusCode == 303 ||
            statusCode == 307 || statusCode == 308) {
            const std::string loc = QueryHeaderString(req.h, WINHTTP_QUERY_LOCATION);
            if (loc.empty()) {
                res.error = "HTTP redirect without Location header";
                return res;
            }
            currentUrl = ResolveRedirectUrl(currentUrl, loc);
            if (currentUrl.empty()) {
                res.error = "Invalid HTTP redirect Location";
                return res;
            }
            continue;
        }

        res.etag = QueryHeaderString(req.h, WINHTTP_QUERY_ETAG);
        if (statusCode == 304) {
            res.notModified = true;
            res.ok = true;
            return res;
        }

        std::string body;
        for (;;) {
            if (options.cancelToken && options.cancelToken->IsCancelled()) {
                res.cancelled = true;
                res.error = "Request cancelled";
                return res;
            }
            DWORD avail = 0;
            if (!WinHttpQueryDataAvailable(req.h, &avail)) {
                if (options.cancelToken && options.cancelToken->IsCancelled()) {
                    res.cancelled = true;
                    res.error = "Request cancelled";
                    return res;
                }
                res.error = "WinHttpQueryDataAvailable failed";
                return res;
            }
            if (avail == 0) break;
            std::string chunk(avail, '\0');
            DWORD readBytes = 0;
            if (!WinHttpReadData(req.h, chunk.data(), avail, &readBytes)) {
                if (options.cancelToken && options.cancelToken->IsCancelled()) {
                    res.cancelled = true;
                    res.error = "Request cancelled";
                    return res;
                }
                res.error = "WinHttpReadData failed";
                return res;
            }
            chunk.resize(readBytes);
            body.append(chunk);
        }

        res.body = std::move(body);
        res.ok = (statusCode >= 200 && statusCode < 300);
        if (!res.ok) {
            res.error = "HTTP status " + std::to_string(statusCode);
        }
        return res;
    }

    res.error = "Too many HTTP redirects";
    return res;
}

bool WinHttpTransport::DownloadToFile(
    const std::string& url,
    const MarketConfig& config,
    const std::filesystem::path& destPath,
    std::string& outSha256Hex,
    uint64_t& outBytes,
    std::string& outError,
    const HttpRequestOptions& options) {
    outSha256Hex.clear();
    outBytes = 0;
    outError.clear();

    HttpRequestOptions dlOpts = options;
    dlOpts.accept = "application/octet-stream";
    const HttpResponse resp = Request(url, config, dlOpts);
    if (!resp.ok) {
        outError = resp.error.empty() ? "HTTP download failed" : resp.error;
        return false;
    }

    std::error_code ec;
    std::filesystem::create_directories(destPath.parent_path(), ec);
    if (ec) {
        outError = "Cannot create destination directory";
        return false;
    }

    const std::filesystem::path tmp(destPath.wstring() + L".tmp");
    {
        std::ofstream out(tmp, std::ios::binary | std::ios::trunc);
        if (!out) {
            outError = "Cannot open temp download file";
            return false;
        }
        if (!resp.body.empty()) {
            out.write(resp.body.data(), static_cast<std::streamsize>(resp.body.size()));
        }
        out.flush();
        if (!out.good()) {
            outError = "Failed writing downloaded file";
            return false;
        }
    }
    if (!MoveFileExW(tmp.c_str(), destPath.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
        std::filesystem::remove(tmp, ec);
        outError = "MoveFileExW failed on downloaded file";
        return false;
    }

    outBytes = resp.body.size();
    outSha256Hex = Crypto::ComputeSha256Hex(
        reinterpret_cast<const uint8_t*>(resp.body.data()), resp.body.size());
    return !outSha256Hex.empty();
}

HttpResponse FetchWithCache(
    IHttpTransport& transport,
    const std::string& url,
    const MarketConfig& config,
    const std::filesystem::path& cacheDir,
    bool forceRefresh,
    const HttpRequestOptions& options) {
    if (options.cancelToken && options.cancelToken->IsCancelled()) {
        HttpResponse cancelled;
        cancelled.cancelled = true;
        cancelled.error = "Request cancelled";
        return cancelled;
    }

    std::error_code ec;
    std::filesystem::create_directories(cacheDir, ec);

    const std::string key = Crypto::ComputeSha256Hex(
        reinterpret_cast<const uint8_t*>(url.data()), url.size());
    const auto metaPath = cacheDir / Utils::Utf8ToWide(key + ".meta.json");
    const auto bodyPath = cacheDir / Utils::Utf8ToWide(key + ".body");

    std::string cachedEtag;
    std::string cachedBody;
    bool hasCachedBody = false;

    std::string metaText, err;
    if (!forceRefresh && Utils::ReadTextFile(metaPath, metaText, err)) {
        try {
            const json m = json::parse(metaText);
            cachedEtag = m.value("etag", "");
        } catch (...) {}
        if (Utils::ReadTextFile(bodyPath, cachedBody, err)) {
            hasCachedBody = true;
        }
    }

    HttpRequestOptions reqOpts = options;
    if (!forceRefresh && hasCachedBody && !cachedEtag.empty()) {
        reqOpts.etag = cachedEtag;
    }

    HttpResponse resp = transport.Request(url, config, reqOpts);
    if (resp.cancelled || (options.cancelToken && options.cancelToken->IsCancelled())) {
        resp.ok = false;
        resp.cancelled = true;
        if (resp.error.empty()) resp.error = "Request cancelled";
        return resp;
    }
    if (resp.notModified && hasCachedBody) {
        resp.body = std::move(cachedBody);
        resp.ok = true;
        return resp;
    }

    if (resp.ok) {
        std::string wErr;
        Utils::WriteTextAtomic(bodyPath, resp.body, wErr);
        json meta;
        meta["url"] = url;
        meta["etag"] = resp.etag;
        meta["cachedAtUtc"] = Utils::CurrentUtcIso8601();
        Utils::WriteTextAtomic(metaPath, meta.dump(2), wErr);
    } else if (hasCachedBody) {
        // Offline / rate-limited fallback to cached body
        resp.body = std::move(cachedBody);
        resp.ok = true;
        if (resp.error.empty()) resp.error = "Served from cache";
    }
    return resp;
}

} // namespace GakuMarket::Network
