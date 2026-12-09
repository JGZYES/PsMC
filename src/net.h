// net.h —— 基于 WinHTTP 的 HTTPS 请求 / 文件下载
#pragma once
#include <string>
#include <functional>
#include <cstdint>

namespace pmc {

struct HttpResponse {
    bool ok = false;
    int status = 0;
    std::string body;     // UTF-8
    std::wstring error;
};

HttpResponse HttpRequest(const std::wstring& method, const std::wstring& url,
                         const std::string& body, const std::wstring& contentType,
                         const std::wstring& extraHeaders = L"");

HttpResponse HttpGet(const std::wstring& url, const std::wstring& extraHeaders = L"");
HttpResponse HttpPost(const std::wstring& url, const std::string& body,
                      const std::wstring& contentType, const std::wstring& extraHeaders = L"");

// 下载到文件，progress 返回 false 表示取消
bool HttpDownload(const std::wstring& url, const std::wstring& filePath,
                  const std::function<bool(uint64_t done, uint64_t total)>& progress,
                  std::wstring* err = nullptr);

} // namespace pmc
