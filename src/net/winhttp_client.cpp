#include "winhttp_client.h"

#include <Windows.h>
#include <winhttp.h>
#include <string>
#include <vector>

#pragma comment(lib, "winhttp.lib")

namespace net {

static std::wstring Utf8ToWide(const std::string& s) {
    if (s.empty()) return {};
    int n = MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), nullptr, 0);
    std::wstring r(n, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.c_str(), (int)s.size(), r.data(), n);
    return r;
}

static std::string WideToUtf8(const std::wstring& w) {
    if (w.empty()) return {};
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string r(n, '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), (int)w.size(), r.data(), n, nullptr, nullptr);
    return r;
}

static bool ParseUrl(const std::string& url, bool& secure, std::wstring& host,
                     int& port, std::wstring& path) {
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    uc.dwSchemeLength    = (DWORD)-1;
    uc.dwHostNameLength  = (DWORD)-1;
    uc.dwUrlPathLength   = (DWORD)-1;
    uc.dwExtraInfoLength = (DWORD)-1;

    std::wstring wurl = Utf8ToWide(url);
    if (!WinHttpCrackUrl(wurl.c_str(), (DWORD)wurl.size(), 0, &uc)) return false;

    secure = (uc.nScheme == INTERNET_SCHEME_HTTPS);
    host.assign(uc.lpszHostName, uc.dwHostNameLength);
    port = uc.nPort ? uc.nPort : (secure ? 443 : 80);
    path.assign(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (uc.dwExtraInfoLength) path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    if (path.empty()) path = L"/";
    return true;
}

bool HttpGet(const std::string& url,
             const std::string& headers,
             std::string& out_body,
             int& out_status) {
    out_body.clear();
    out_status = 0;

    bool secure = false;
    std::wstring host, path;
    int port = 0;
    if (!ParseUrl(url, secure, host, port, path)) return false;

    // DEFAULT_PROXY 会用 Windows 系统代理配置(IE/Edge 那栏 / `netsh winhttp set proxy`)。
    // 用户开 Clash/v2ray 且设了系统代理时,GitHub 这种被墙的 URL 走代理就通了。
    // 没设代理就跟 NO_PROXY 一样直连,不会破坏既有行为。
    HINTERNET hSession = WinHttpOpen(L"vrc-lyrics/3.6",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;

    // resolve / connect / send / receive timeouts in ms.
    WinHttpSetTimeouts(hSession, 4000, 4000, 4000, 6000);

    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), (INTERNET_PORT)port, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); return false; }

    DWORD flags = secure ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path.c_str(),
        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); return false; }

    DWORD decompress=WINHTTP_DECOMPRESSION_FLAG_GZIP | WINHTTP_DECOMPRESSION_FLAG_DEFLATE;
    WinHttpSetOption(hRequest,WINHTTP_OPTION_DECOMPRESSION,&decompress,sizeof(decompress));

    std::wstring whdr = Utf8ToWide(headers);
    BOOL sent = WinHttpSendRequest(hRequest,
        whdr.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : whdr.c_str(),
        (DWORD)(whdr.empty() ? 0 : -1),
        WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (sent) sent = WinHttpReceiveResponse(hRequest, nullptr);

    bool ok = false;
    if (sent) {
        DWORD code = 0, code_size = sizeof(code);
        WinHttpQueryHeaders(hRequest,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &code, &code_size, WINHTTP_NO_HEADER_INDEX);
        out_status = (int)code;

        DWORD avail = 0;
        bool complete=false;
        do {
            avail = 0;
            if (!WinHttpQueryDataAvailable(hRequest, &avail)) break;
            if (avail == 0) { complete=true; break; }
            if(out_body.size()+avail>16*1024*1024)break;
            std::vector<char> buf(avail);
            DWORD read = 0;
            if (!WinHttpReadData(hRequest, buf.data(), avail, &read)) break;
            if(read==0)break;
            out_body.append(buf.data(), read);
        } while (avail > 0);

        ok = complete && (code >= 200 && code < 300);
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

bool HttpPost(const std::string& url,
              const std::string& headers,
              const std::string& body,
              std::string& out_body,
              int& out_status,
              int timeout_ms) {
    out_body.clear();
    out_status = 0;

    bool secure = false;
    std::wstring host, path;
    int port = 0;
    if (!ParseUrl(url, secure, host, port, path)) return false;

    // DEFAULT_PROXY 会用 Windows 系统代理配置(IE/Edge 那栏 / `netsh winhttp set proxy`)。
    // 用户开 Clash/v2ray 且设了系统代理时,GitHub 这种被墙的 URL 走代理就通了。
    // 没设代理就跟 NO_PROXY 一样直连,不会破坏既有行为。
    HINTERNET hSession = WinHttpOpen(L"vrc-lyrics/0.1",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;

    // LLM 推理慢,接收超时单独放宽;其它和 GET 保持一致。
    WinHttpSetTimeouts(hSession, 4000, 4000, 4000, timeout_ms);

    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), (INTERNET_PORT)port, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); return false; }

    DWORD flags = secure ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"POST", path.c_str(),
        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); return false; }

    std::wstring whdr = Utf8ToWide(headers);
    BOOL sent = WinHttpSendRequest(hRequest,
        whdr.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : whdr.c_str(),
        (DWORD)(whdr.empty() ? 0 : -1),
        body.empty() ? WINHTTP_NO_REQUEST_DATA : (LPVOID)body.data(),
        (DWORD)body.size(),
        (DWORD)body.size(), 0);
    if (sent) sent = WinHttpReceiveResponse(hRequest, nullptr);

    bool ok = false;
    if (sent) {
        DWORD code = 0, code_size = sizeof(code);
        WinHttpQueryHeaders(hRequest,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &code, &code_size, WINHTTP_NO_HEADER_INDEX);
        out_status = (int)code;

        DWORD avail = 0;
        do {
            avail = 0;
            if (!WinHttpQueryDataAvailable(hRequest, &avail)) break;
            if (avail == 0) break;
            std::vector<char> buf(avail);
            DWORD read = 0;
            if (!WinHttpReadData(hRequest, buf.data(), avail, &read)) break;
            out_body.append(buf.data(), read);
        } while (avail > 0);

        ok = (code >= 200 && code < 300);
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

bool HttpGetRaw(const std::string& url,
                const std::string& headers,
                std::string& out_body,
                int& out_status,
                std::vector<std::string>& out_set_cookies,
                std::string& out_location) {
    out_body.clear();
    out_status = 0;
    out_set_cookies.clear();
    out_location.clear();

    bool secure = false;
    std::wstring host, path;
    int port = 0;
    if (!ParseUrl(url, secure, host, port, path)) return false;

    HINTERNET hSession = WinHttpOpen(L"vrc-lyrics/3.6",
        WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;
    WinHttpSetTimeouts(hSession, 4000, 4000, 4000, 6000);

    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), (INTERNET_PORT)port, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); return false; }

    DWORD flags = secure ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path.c_str(),
        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); return false; }

    // 不自动跳转、不进 WinHTTP 自带的 cookie 罐:每一跳的 Set-Cookie 都原样交给调用方。
    DWORD disable = WINHTTP_DISABLE_REDIRECTS | WINHTTP_DISABLE_COOKIES;
    WinHttpSetOption(hRequest, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof(disable));
    DWORD decompress = WINHTTP_DECOMPRESSION_FLAG_GZIP | WINHTTP_DECOMPRESSION_FLAG_DEFLATE;
    WinHttpSetOption(hRequest, WINHTTP_OPTION_DECOMPRESSION, &decompress, sizeof(decompress));

    std::wstring whdr = Utf8ToWide(headers);
    BOOL sent = WinHttpSendRequest(hRequest,
        whdr.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : whdr.c_str(),
        (DWORD)(whdr.empty() ? 0 : -1),
        WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (sent) sent = WinHttpReceiveResponse(hRequest, nullptr);

    bool complete = false;
    if (sent) {
        DWORD code = 0, code_size = sizeof(code);
        WinHttpQueryHeaders(hRequest,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &code, &code_size, WINHTTP_NO_HEADER_INDEX);
        out_status = (int)code;

        // Multiple Set-Cookie headers: the index advances after each successful read.
        for (DWORD index = 0; out_set_cookies.size() < 64;) {
            DWORD size = 0;
            WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_SET_COOKIE,
                WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &size, &index);
            if (GetLastError() != ERROR_INSUFFICIENT_BUFFER || size == 0) break;
            std::wstring value(size / sizeof(wchar_t) + 1, L'\0');
            if (!WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_SET_COOKIE,
                    WINHTTP_HEADER_NAME_BY_INDEX, value.data(), &size, &index)) break;
            value.resize(size / sizeof(wchar_t));
            out_set_cookies.push_back(WideToUtf8(value));
        }
        DWORD loc_size = 0;
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_LOCATION,
            WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &loc_size, WINHTTP_NO_HEADER_INDEX);
        if (GetLastError() == ERROR_INSUFFICIENT_BUFFER && loc_size > 0) {
            std::wstring loc(loc_size / sizeof(wchar_t) + 1, L'\0');
            if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_LOCATION,
                    WINHTTP_HEADER_NAME_BY_INDEX, loc.data(), &loc_size, WINHTTP_NO_HEADER_INDEX)) {
                loc.resize(loc_size / sizeof(wchar_t));
                out_location = WideToUtf8(loc);
            }
        }

        DWORD avail = 0;
        do {
            avail = 0;
            if (!WinHttpQueryDataAvailable(hRequest, &avail)) break;
            if (avail == 0) { complete = true; break; }
            if (out_body.size() + avail > 4 * 1024 * 1024) break;
            std::vector<char> buf(avail);
            DWORD read = 0;
            if (!WinHttpReadData(hRequest, buf.data(), avail, &read)) break;
            if (read == 0) break;
            out_body.append(buf.data(), read);
        } while (avail > 0);
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return complete;
}

bool ResolveRedirect(const std::string& url,
                     const std::string& headers,
                     std::string& out_location,
                     int& out_status) {
    out_location.clear();
    out_status = 0;

    bool secure = false;
    std::wstring host, path;
    int port = 0;
    if (!ParseUrl(url, secure, host, port, path)) return false;

    // DEFAULT_PROXY 会用 Windows 系统代理配置(IE/Edge 那栏 / `netsh winhttp set proxy`)。
    // 用户开 Clash/v2ray 且设了系统代理时,GitHub 这种被墙的 URL 走代理就通了。
    // 没设代理就跟 NO_PROXY 一样直连,不会破坏既有行为。
    HINTERNET hSession = WinHttpOpen(L"vrc-lyrics/0.1",
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
        WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!hSession) return false;

    WinHttpSetTimeouts(hSession, 4000, 4000, 4000, 6000);

    HINTERNET hConnect = WinHttpConnect(hSession, host.c_str(), (INTERNET_PORT)port, 0);
    if (!hConnect) { WinHttpCloseHandle(hSession); return false; }

    DWORD flags = secure ? WINHTTP_FLAG_SECURE : 0;
    HINTERNET hRequest = WinHttpOpenRequest(hConnect, L"GET", path.c_str(),
        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
    if (!hRequest) { WinHttpCloseHandle(hConnect); WinHttpCloseHandle(hSession); return false; }

    // 关掉自动重定向跟随,这样 3xx 响应才会原样回来,Location 头能直接拿到。
    DWORD disable = WINHTTP_DISABLE_REDIRECTS;
    WinHttpSetOption(hRequest, WINHTTP_OPTION_DISABLE_FEATURE, &disable, sizeof(disable));

    std::wstring whdr = Utf8ToWide(headers);
    BOOL sent = WinHttpSendRequest(hRequest,
        whdr.empty() ? WINHTTP_NO_ADDITIONAL_HEADERS : whdr.c_str(),
        (DWORD)(whdr.empty() ? 0 : -1),
        WINHTTP_NO_REQUEST_DATA, 0, 0, 0);
    if (sent) sent = WinHttpReceiveResponse(hRequest, nullptr);

    bool ok = false;
    if (sent) {
        DWORD code = 0, code_size = sizeof(code);
        WinHttpQueryHeaders(hRequest,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &code, &code_size, WINHTTP_NO_HEADER_INDEX);
        out_status = (int)code;

        DWORD loc_size = 0;
        WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_LOCATION,
            WINHTTP_HEADER_NAME_BY_INDEX, nullptr, &loc_size, WINHTTP_NO_HEADER_INDEX);
        if (loc_size > 0) {
            std::wstring loc(loc_size / sizeof(wchar_t), L'\0');
            if (WinHttpQueryHeaders(hRequest, WINHTTP_QUERY_LOCATION,
                    WINHTTP_HEADER_NAME_BY_INDEX, loc.data(), &loc_size,
                    WINHTTP_NO_HEADER_INDEX)) {
                while (!loc.empty() && loc.back() == L'\0') loc.pop_back();
                int n = WideCharToMultiByte(CP_UTF8, 0, loc.c_str(), (int)loc.size(),
                                            nullptr, 0, nullptr, nullptr);
                out_location.assign(n, '\0');
                WideCharToMultiByte(CP_UTF8, 0, loc.c_str(), (int)loc.size(),
                                    out_location.data(), n, nullptr, nullptr);
                ok = true;
            }
        }
    }

    WinHttpCloseHandle(hRequest);
    WinHttpCloseHandle(hConnect);
    WinHttpCloseHandle(hSession);
    return ok;
}

}
