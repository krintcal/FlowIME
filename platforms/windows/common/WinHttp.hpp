#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>

#include <algorithm>
#include <iterator>
#include <string>
#include <string_view>
#include <tuple>

#include "WinShared.hpp"

namespace flowwin {

struct WinHttpHandle {
    HINTERNET h = nullptr;
    WinHttpHandle() = default;
    explicit WinHttpHandle(HINTERNET handle) : h(handle) {}
    ~WinHttpHandle() { if (h) WinHttpCloseHandle(h); }
    WinHttpHandle(const WinHttpHandle&) = delete;
    WinHttpHandle& operator=(const WinHttpHandle&) = delete;
    explicit operator bool() const { return h != nullptr; }
};

inline bool is_loopback_host(std::wstring_view host) {
    std::wstring lower(host);
    for (wchar_t& ch : lower) {
        if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
    }
    return lower == L"localhost" || lower == L"127.0.0.1" || lower == L"::1" || lower == L"[::1]";
}

inline bool winhttp_request(const std::wstring& method,
                            const std::string& url_utf8,
                            const std::wstring& extra_headers,
                            const std::string& body,
                            int& out_status,
                            std::string& out_body,
                            std::string& out_error,
                            size_t max_resp_bytes = 512 * 1024,
                            int timeout_ms = 10000) {
    out_status = 0;
    out_body.clear();
    out_error.clear();

    const std::wstring url_w = utf8_to_wide(url_utf8);
    if (url_w.empty()) { out_error = "URL 为空"; return false; }

    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[256] = {};
    wchar_t path[2048] = {};
    uc.lpszHostName = host;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(host));
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(path));
    if (!WinHttpCrackUrl(url_w.c_str(), static_cast<DWORD>(url_w.size()), 0, &uc)) {
        out_error = "URL 格式无效";
        return false;
    }
    if (uc.nScheme != INTERNET_SCHEME_HTTP && uc.nScheme != INTERNET_SCHEME_HTTPS) {
        out_error = "仅支持 http / https 协议";
        return false;
    }
    if (uc.nScheme == INTERNET_SCHEME_HTTP && !is_loopback_host(host)) {
        out_error = "远程地址必须使用 HTTPS（仅本机回环地址允许 HTTP）";
        return false;
    }

    WinHttpHandle session(WinHttpOpen(L"FlowIME-Windows/0.22.0",
                                      WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                      WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0));
    if (!session) { out_error = "无法初始化 WinHTTP"; return false; }
    WinHttpSetTimeouts(session.h, timeout_ms, timeout_ms, timeout_ms, timeout_ms);

    WinHttpHandle connect(WinHttpConnect(session.h, host, uc.nPort, 0));
    if (!connect) { out_error = "无法连接目标主机"; return false; }

    const DWORD flags = (uc.nScheme == INTERNET_SCHEME_HTTPS) ? WINHTTP_FLAG_SECURE : 0;
    const wchar_t* req_path = path[0] ? path : L"/";
    WinHttpHandle request(WinHttpOpenRequest(connect.h, method.c_str(), req_path, nullptr,
                                             WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags));
    if (!request) { out_error = "创建请求失败"; return false; }

    // Prevent Authorization / Bearer token leakage across cross-origin redirects or HTTPS->HTTP downgrades
    const bool has_auth = extra_headers.find(L"Authorization:") != std::wstring::npos ||
                          extra_headers.find(L"authorization:") != std::wstring::npos;
    DWORD redirect_policy = has_auth ? WINHTTP_OPTION_REDIRECT_POLICY_NEVER
                                     : WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP;
    WinHttpSetOption(request.h, WINHTTP_OPTION_REDIRECT_POLICY, &redirect_policy, sizeof(redirect_policy));

    if (!extra_headers.empty()) {
        WinHttpAddRequestHeaders(request.h, extra_headers.c_str(), static_cast<DWORD>(extra_headers.size()),
                                 WINHTTP_ADDREQ_FLAG_ADD | WINHTTP_ADDREQ_FLAG_REPLACE);
    }

    const BOOL sent = WinHttpSendRequest(
        request.h,
        WINHTTP_NO_ADDITIONAL_HEADERS, 0,
        body.empty() ? WINHTTP_NO_REQUEST_DATA : const_cast<char*>(body.data()),
        static_cast<DWORD>(body.size()),
        static_cast<DWORD>(body.size()),
        0);
    if (!sent || !WinHttpReceiveResponse(request.h, nullptr)) {
        out_error = "网络请求失败 (err " + std::to_string(GetLastError()) + ")";
        return false;
    }

    DWORD status = 0;
    DWORD status_sz = sizeof(status);
    WinHttpQueryHeaders(request.h, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &status, &status_sz, WINHTTP_NO_HEADER_INDEX);
    out_status = static_cast<int>(status);

    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(request.h, &avail) || avail == 0) break;
        const DWORD chunk = static_cast<DWORD>(std::min<size_t>(avail, 8192));
        std::string buf(chunk, '\0');
        DWORD read = 0;
        if (!WinHttpReadData(request.h, buf.data(), chunk, &read) || read == 0) break;
        if (out_body.size() + read > max_resp_bytes) {
            out_body.append(buf.data(), max_resp_bytes - out_body.size());
            break;
        }
        out_body.append(buf.data(), read);
    }
    return true;
}

inline bool is_semver_newer(const std::string& latest_tag, const std::string& current_ver) {
    auto parse = [](std::string s) {
        if (!s.empty() && (s[0] == 'v' || s[0] == 'V')) s.erase(0, 1);
        int nums[3] = {0, 0, 0};
        size_t pos = 0;
        for (int i = 0; i < 3 && pos < s.size(); ++i) {
            int val = 0;
            while (pos < s.size() && s[pos] >= '0' && s[pos] <= '9') {
                val = val * 10 + (s[pos] - '0');
                ++pos;
            }
            nums[i] = val;
            if (pos < s.size() && s[pos] == '.') ++pos;
        }
        return std::tuple<int, int, int>(nums[0], nums[1], nums[2]);
    };
    return parse(latest_tag) > parse(current_ver);
}

} // namespace flowwin
