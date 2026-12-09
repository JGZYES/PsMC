#include "net.h"
#include "util.h"
#include <windows.h>
#include <winhttp.h>
#include <vector>

#pragma comment(lib, "winhttp.lib")

namespace pmc {

namespace {

struct UrlParts {
    std::wstring host;
    std::wstring path;
    INTERNET_PORT port = 443;
    bool secure = true;
    bool ok = false;
};

UrlParts CrackUrl(const std::wstring& url) {
    UrlParts r;
    URL_COMPONENTS uc;
    ZeroMemory(&uc, sizeof(uc));
    uc.dwStructSize = sizeof(uc);
    uc.dwSchemeLength = (DWORD)-1;
    uc.dwHostNameLength = (DWORD)-1;
    uc.dwUrlPathLength = (DWORD)-1;
    uc.dwExtraInfoLength = (DWORD)-1;
    if (!WinHttpCrackUrl(url.c_str(), (DWORD)url.size(), 0, &uc)) return r;
    r.host.assign(uc.lpszHostName, uc.dwHostNameLength);
    r.path.assign(uc.lpszUrlPath, uc.dwUrlPathLength);
    if (uc.dwExtraInfoLength > 0) r.path.append(uc.lpszExtraInfo, uc.dwExtraInfoLength);
    if (r.path.empty()) r.path = L"/";
    r.port = uc.nPort;
    r.secure = uc.nScheme == INTERNET_SCHEME_HTTPS;
    r.ok = !r.host.empty();
    return r;
}

struct Req {
    HINTERNET session = nullptr;
    HINTERNET connect = nullptr;
    HINTERNET request = nullptr;
    ~Req() {
        if (request) WinHttpCloseHandle(request);
        if (connect) WinHttpCloseHandle(connect);
        if (session) WinHttpCloseHandle(session);
    }
};

bool OpenRequest(Req& r, const std::wstring& method, const std::wstring& url,
                 const std::string& body, const std::wstring& contentType,
                 const std::wstring& extraHeaders, std::wstring& err) {
    UrlParts u = CrackUrl(url);
    if (!u.ok) { err = L"无效的 URL: " + url; return false; }

    bool noProxy = GetEnvironmentVariableW(L"PSMC_NOPROXY", nullptr, 0) > 0;
    if (noProxy) {
        r.session = WinHttpOpen(L"PsMC/1.0 (Minecraft Launcher)", WINHTTP_ACCESS_TYPE_NO_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    } else {
        r.session = WinHttpOpen(L"PsMC/1.0 (Minecraft Launcher)", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY,
                                WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
        if (!r.session)
            r.session = WinHttpOpen(L"PsMC/1.0 (Minecraft Launcher)", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                                    WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    }
    if (!r.session) { err = L"网络初始化失败"; return false; }

    WinHttpSetTimeouts(r.session, 15000, 15000, 30000, 30000);

    r.connect = WinHttpConnect(r.session, u.host.c_str(), u.port, 0);
    if (!r.connect) { err = L"无法连接 " + u.host; return false; }

    r.request = WinHttpOpenRequest(r.connect, method.c_str(), u.path.c_str(), nullptr,
                                   WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                   u.secure ? WINHTTP_FLAG_SECURE : 0);
    if (!r.request) { err = L"创建请求失败"; return false; }

    DWORD redirect = WINHTTP_OPTION_REDIRECT_POLICY_ALWAYS;
    WinHttpSetOption(r.request, WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect));

    DWORD decompress = WINHTTP_DECOMPRESSION_FLAG_ALL;
    WinHttpSetOption(r.request, WINHTTP_OPTION_DECOMPRESSION, &decompress, sizeof(decompress));

    std::wstring hdrs = L"Accept: */*\r\n";
    if (!contentType.empty()) hdrs += L"Content-Type: " + contentType + L"\r\n";
    if (!extraHeaders.empty()) hdrs += extraHeaders;

    DWORD bodyLen = (DWORD)body.size();
    if (!WinHttpSendRequest(r.request, hdrs.c_str(), (DWORD)hdrs.size(),
                            bodyLen ? (LPVOID)body.data() : WINHTTP_NO_REQUEST_DATA,
                            bodyLen, bodyLen, 0)) {
        err = L"发送请求失败 (" + std::to_wstring(GetLastError()) + L")";
        return false;
    }
    if (!WinHttpReceiveResponse(r.request, nullptr)) {
        err = L"接收响应失败 (" + std::to_wstring(GetLastError()) + L")";
        return false;
    }
    return true;
}

int QueryStatus(HINTERNET req) {
    DWORD code = 0, len = sizeof(code);
    WinHttpQueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
                        WINHTTP_HEADER_NAME_BY_INDEX, &code, &len, WINHTTP_NO_HEADER_INDEX);
    return (int)code;
}

uint64_t QueryLength(HINTERNET req) {
    wchar_t buf[64];
    DWORD len = sizeof(buf);
    if (!WinHttpQueryHeaders(req, WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
                             buf, &len, WINHTTP_NO_HEADER_INDEX))
        return 0;
    return _wcstoui64(buf, nullptr, 10);
}

std::string ReadAllBody(HINTERNET req, bool& ok) {
    std::string body;
    std::vector<char> buf(64 * 1024);
    for (;;) {
        DWORD got = 0;
        if (!WinHttpReadData(req, buf.data(), (DWORD)buf.size(), &got)) { ok = false; return body; }
        if (got == 0) break;
        body.append(buf.data(), got);
        if (body.size() > (size_t)256 << 20) { ok = false; return body; }
    }
    ok = true;
    return body;
}

} // namespace

HttpResponse HttpRequest(const std::wstring& method, const std::wstring& url,
                         const std::string& body, const std::wstring& contentType,
                         const std::wstring& extraHeaders) {
    HttpResponse res;
    Req r;
    if (!OpenRequest(r, method, url, body, contentType, extraHeaders, res.error)) return res;

    res.status = QueryStatus(r.request);
    bool readOk = true;
    res.body = ReadAllBody(r.request, readOk);
    res.ok = readOk && res.status >= 200 && res.status < 300;
    if (!res.ok && res.error.empty())
        res.error = L"HTTP " + std::to_wstring(res.status);
    return res;
}

HttpResponse HttpGet(const std::wstring& url, const std::wstring& extraHeaders) {
    return HttpRequest(L"GET", url, "", L"", extraHeaders);
}

HttpResponse HttpPost(const std::wstring& url, const std::string& body,
                      const std::wstring& contentType, const std::wstring& extraHeaders) {
    return HttpRequest(L"POST", url, body, contentType, extraHeaders);
}

bool HttpDownload(const std::wstring& url, const std::wstring& filePath,
                  const std::function<bool(uint64_t, uint64_t)>& progress,
                  std::wstring* err) {
    Req r;
    std::wstring e;
    if (!OpenRequest(r, L"GET", url, "", L"", L"", e)) { if (err) *err = e; return false; }

    int status = QueryStatus(r.request);
    if (status < 200 || status >= 300) {
        if (err) *err = L"HTTP " + std::to_wstring(status);
        return false;
    }
    uint64_t total = QueryLength(r.request);

    MakeDirs(DirNameOf(filePath));
    HANDLE h = CreateFileW(filePath.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) { if (err) *err = L"无法写入文件"; return false; }

    std::vector<char> buf(64 * 1024);
    uint64_t doneTotal = 0;
    bool ok = true;
    for (;;) {
        DWORD got = 0;
        if (!WinHttpReadData(r.request, buf.data(), (DWORD)buf.size(), &got)) {
            if (err) *err = L"下载中断";
            ok = false;
            break;
        }
        if (got == 0) break;
        DWORD wr = 0;
        if (!WriteFile(h, buf.data(), got, &wr, nullptr) || wr != got) {
            if (err) *err = L"写入磁盘失败";
            ok = false;
            break;
        }
        doneTotal += got;
        if (progress && !progress(doneTotal, total)) {
            if (err) *err = L"已取消";
            ok = false;
            break;
        }
    }
    CloseHandle(h);
    if (!ok) { DeleteFileW(filePath.c_str()); return false; }
    return true;
}

} // namespace pmc
