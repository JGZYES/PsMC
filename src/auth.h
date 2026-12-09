// auth.h —— 微软账号（正版）登录：OAuth 设备码 -> Xbox Live -> XSTS -> Minecraft
#pragma once
#include "util.h"
#include <string>
#include <mutex>

namespace pmc {

struct McAccount {
    std::string name = "Steve";      // 游戏内显示名称
    std::string uuid;                // 带连字符
    std::string accessToken;         // Minecraft 访问令牌
    std::string refreshToken;        // MSA 刷新令牌（offline_access）
    std::string userType = "legacy"; // legacy / msa
    bool IsMs() const { return userType == "msa" && !accessToken.empty(); }
};

namespace msauth {

// 默认客户端 ID（用户在 Azure 注册的公共客户端应用）
extern const char* kDefaultClientId;

struct DeviceCode {
    bool ok = false;
    std::string deviceCode;
    std::string userCode;
    std::string verificationUri;
    std::string verificationUriComplete;
    int interval = 5;
    int expiresIn = 900;
    std::wstring error;
};

DeviceCode StartDeviceCode(const std::string& clientId);

// 0 = 待授权; 1 = 成功; -1 = 失败; -2 = 需要放慢轮询
int PollToken(const std::string& clientId, const DeviceCode& dc,
              std::string& accessToken, std::string& refreshToken, std::wstring& err);

bool RefreshMsToken(const std::string& clientId, const std::string& refreshToken,
                    std::string& accessToken, std::string& newRefresh, std::wstring& err);

// 用 MSA 令牌换取 Minecraft 令牌 + 显示名称
bool ExchangeToMinecraft(const std::string& msAccessToken, McAccount& acc, std::wstring& err,
                         Log* log = nullptr);

// 登录过程共享提示（验证码/链接），供 UI 展示
struct LoginHint {
    std::mutex m;
    bool valid = false;
    std::wstring code;
    std::wstring url;
    void Set(const std::wstring& c, const std::wstring& u);
    void Clear();
    bool Get(std::wstring& c, std::wstring& u);
};
extern LoginHint g_loginHint;

// 完整设备码登录（阻塞，可在工作线程调用）
bool LoginInteractive(const std::string& clientId, McAccount& acc, Job& job, Log& log);

// 用 refresh token 静默刷新
bool RefreshAccount(const std::string& clientId, McAccount& acc, std::wstring& err);

// 打开浏览器
void OpenUrl(const std::string& url);

} // namespace msauth
} // namespace pmc
