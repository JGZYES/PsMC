#include "auth.h"
#include "json.h"
#include "net.h"
#include <windows.h>
#include <shellapi.h>
#include <thread>
#include <chrono>

namespace pmc {
namespace msauth {

const char* kDefaultClientId = "6d4cb8ab-d702-46bb-afda-a5aa1dc62817";

LoginHint g_loginHint;

void LoginHint::Set(const std::wstring& c, const std::wstring& u) {
    std::lock_guard<std::mutex> lk(m);
    code = c; url = u; valid = true;
}
void LoginHint::Clear() {
    std::lock_guard<std::mutex> lk(m);
    code.clear(); url.clear(); valid = false;
}
bool LoginHint::Get(std::wstring& c, std::wstring& u) {
    std::lock_guard<std::mutex> lk(m);
    c = code; u = url;
    return valid;
}

static const wchar_t* kDeviceCodeUrl = L"https://login.microsoftonline.com/consumers/oauth2/v2.0/devicecode";
static const wchar_t* kTokenUrl = L"https://login.microsoftonline.com/consumers/oauth2/v2.0/token";

static std::string EscJson(const std::string& s) {
    std::string o;
    for (char c : s) {
        switch (c) {
            case '"': o += "\\\""; break;
            case '\\': o += "\\\\"; break;
            case '\n': o += "\\n"; break;
            case '\r': o += "\\r"; break;
            case '\t': o += "\\t"; break;
            default: o.push_back(c);
        }
    }
    return o;
}

static std::string Form(std::initializer_list<std::pair<std::string, std::string>> kv) {
    std::string s;
    for (auto& p : kv) {
        if (!s.empty()) s += "&";
        s += UrlEncode(p.first) + "=" + UrlEncode(p.second);
    }
    return s;
}

static std::string ErrOf(const std::string& body) {
    Json j = Json::Parse(body);
    std::string d = j.S("error_description");
    if (d.empty()) d = j.S("error");
    if (d.empty()) d = body.substr(0, 200);
    return d;
}

void OpenUrl(const std::string& url) {
    ShellExecuteW(nullptr, L"open", ToWide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
}

DeviceCode StartDeviceCode(const std::string& clientId) {
    DeviceCode dc;
    std::string body = Form({{"client_id", clientId}, {"scope", "XboxLive.signin offline_access"}});
    HttpResponse r = HttpPost(kDeviceCodeUrl, body, L"application/x-www-form-urlencoded");
    if (!r.ok) {
        dc.error = L"获取设备码失败：" + (r.error.empty() ? ToWide(ErrOf(r.body)) : r.error);
        if (!r.body.empty()) dc.error += L"\n" + ToWide(ErrOf(r.body));
        return dc;
    }
    Json j = Json::Parse(r.body);
    dc.deviceCode = j.S("device_code");
    dc.userCode = j.S("user_code");
    dc.verificationUri = j.S("verification_uri");
    dc.verificationUriComplete = j.S("verification_uri_complete");
    dc.interval = (int)j.N("interval", 5);
    dc.expiresIn = (int)j.N("expires_in", 900);
    if (dc.userCode.empty()) { dc.error = L"设备码响应异常"; return dc; }
    dc.ok = true;
    return dc;
}

int PollToken(const std::string& clientId, const DeviceCode& dc,
              std::string& accessToken, std::string& refreshToken, std::wstring& err) {
    std::string body = Form({{"grant_type", "urn:ietf:params:oauth:grant-type:device_code"},
                             {"client_id", clientId},
                             {"device_code", dc.deviceCode}});
    HttpResponse r = HttpPost(kTokenUrl, body, L"application/x-www-form-urlencoded");
    Json j = Json::Parse(r.body);
    if (r.ok && !j.S("access_token").empty()) {
        accessToken = j.S("access_token");
        refreshToken = j.S("refresh_token");
        return 1;
    }
    std::string e = j.S("error");
    if (e == "authorization_pending") return 0;
    if (e == "slow_down") return -2;
    if (e == "authorization_declined") { err = L"用户取消了授权"; return -1; }
    if (e == "expired_token") { err = L"设备码已过期，请重新登录"; return -1; }
    err = ToWide(ErrOf(r.body));
    return -1;
}

bool RefreshMsToken(const std::string& clientId, const std::string& refreshToken,
                    std::string& accessToken, std::string& newRefresh, std::wstring& err) {
    std::string body = Form({{"grant_type", "refresh_token"},
                             {"client_id", clientId},
                             {"refresh_token", refreshToken},
                             {"scope", "XboxLive.signin offline_access"}});
    HttpResponse r = HttpPost(kTokenUrl, body, L"application/x-www-form-urlencoded");
    Json j = Json::Parse(r.body);
    if (!r.ok || j.S("access_token").empty()) {
        err = ToWide(ErrOf(r.body));
        if (err.empty()) err = r.error;
        return false;
    }
    accessToken = j.S("access_token");
    newRefresh = j.S("refresh_token");
    return true;
}

// MSA token -> Xbox Live token -> XSTS token -> Minecraft token -> profile
static void Step(Log* log, const wchar_t* name, const HttpResponse& r) {
    if (!log) return;
    log->Add(FormatW(L"[登录] %s → HTTP %d%s", name, r.status, r.ok ? L"" : L"（失败）"));
}

bool ExchangeToMinecraft(const std::string& msAccessToken, McAccount& acc, std::wstring& err, Log* log) {
    // 1) Xbox Live
    std::string rps = msAccessToken;
    if (rps.rfind("d=", 0) != 0) rps = "d=" + rps;
    std::string xblBody =
        "{\"Properties\":{\"AuthMethod\":\"RPS\",\"SiteName\":\"user.auth.xboxlive.com\","
        "\"RpsTicket\":\"" + EscJson(rps) + "\"},"
        "\"RelyingParty\":\"http://auth.xboxlive.com\",\"TokenType\":\"JWT\"}";
    HttpResponse r1 = HttpPost(L"https://user.auth.xboxlive.com/user/authenticate", xblBody,
                               L"application/json", L"x-xbl-contract-version: 1\r\n");
    Step(log, L"Xbox Live", r1);
    Json j1 = Json::Parse(r1.body);
    std::string xblToken = j1.S("Token");
    if (!r1.ok && r1.body.empty() && rps.rfind("d=", 0) == 0) {
        // 少数令牌不接受 d= 前缀，去掉重试一次
        rps = rps.substr(2);
        xblBody =
            "{\"Properties\":{\"AuthMethod\":\"RPS\",\"SiteName\":\"user.auth.xboxlive.com\","
            "\"RpsTicket\":\"" + EscJson(rps) + "\"},"
            "\"RelyingParty\":\"http://auth.xboxlive.com\",\"TokenType\":\"JWT\"}";
        r1 = HttpPost(L"https://user.auth.xboxlive.com/user/authenticate", xblBody,
                      L"application/json", L"x-xbl-contract-version: 1\r\n");
        Step(log, L"Xbox Live（重试）", r1);
        j1 = Json::Parse(r1.body);
        xblToken = j1.S("Token");
    }
    if (!r1.ok || xblToken.empty()) {
        std::wstring detail = ToWide(ErrOf(r1.body));
        if (detail.empty()) {
            if (r1.status == 401 || r1.status == 400)
                detail = L"微软令牌被 Xbox 拒绝（HTTP " + std::to_wstring(r1.status) + L"）";
            else detail = L"HTTP " + std::to_wstring(r1.status) + L" " + r1.error;
        }
        err = L"Xbox Live 认证失败：" + detail;
        return false;
    }

    // 2) XSTS
    std::string xstsBody =
        "{\"Properties\":{\"SandboxId\":\"RETAIL\",\"UserTokens\":[\"" + EscJson(xblToken) + "\"]},"
        "\"RelyingParty\":\"rp://api.minecraftservices.com/\",\"TokenType\":\"JWT\"}";
    HttpResponse r2 = HttpPost(L"https://xsts.auth.xboxlive.com/xsts/authorize", xstsBody,
                               L"application/json", L"x-xbl-contract-version: 1\r\n");
    Step(log, L"XSTS", r2);
    Json j2 = Json::Parse(r2.body);
    std::string xstsToken = j2.S("Token");
    std::string uhs;
    const Json& xui = j2["DisplayClaims"]["xui"];
    if (xui.IsArr() && xui.size() > 0) uhs = xui[0].S("uhs");
    if (!r2.ok || xstsToken.empty() || uhs.empty()) {
        std::string xerr = j2.S("XErr");
        std::wstring hint;
        if (xerr == "2148916233") hint = L"该微软账号还没有 Xbox 档案，请先在 xbox.com 登录创建";
        else if (xerr == "2148916235") hint = L"该账号所在地区不支持 Xbox Live";
        else if (xerr == "2148916238") hint = L"未成年账号需要先加入家庭组";
        if (hint.empty()) {
            std::wstring d = ToWide(ErrOf(r2.body));
            if (d.empty()) d = L"HTTP " + std::to_wstring(r2.status);
            hint = L"XSTS 授权失败：" + d;
        }
        err = hint;
        return false;
    }

    // 3) Minecraft 登录
    std::string mcBody = "{\"identityToken\":\"XBL3.0 x=" + EscJson(uhs) + ";" + EscJson(xstsToken) + "\"}";
    HttpResponse r3 = HttpPost(L"https://api.minecraftservices.com/authentication/login_with_xbox", mcBody,
                               L"application/json");
    Step(log, L"Minecraft 登录", r3);
    Json j3 = Json::Parse(r3.body);
    std::string mcToken = j3.S("access_token");
    if (!r3.ok || mcToken.empty()) {
        std::wstring d = ToWide(ErrOf(r3.body));
        if (d.empty()) d = L"HTTP " + std::to_wstring(r3.status);
        err = L"Minecraft 认证失败：" + d;
        return false;
    }
    acc.accessToken = mcToken;

    // 4) 档案（显示名称）
    HttpResponse r4 = HttpGet(L"https://api.minecraftservices.com/minecraft/profile",
                              L"Authorization: Bearer " + ToWide(mcToken) + L"\r\n");
    Step(log, L"Minecraft 档案", r4);
    Json j4 = Json::Parse(r4.body);
    std::string name = j4.S("name");
    std::string id = j4.S("id");
    if (!r4.ok || name.empty()) {
        if (r4.status == 404)
            err = L"该微软账号没有 Minecraft Java 版档案（未购买或未创建角色）";
        else
            err = L"获取游戏档案失败：HTTP " + std::to_wstring(r4.status) + L" " + ToWide(ErrOf(r4.body));
        return false;
    }
    acc.name = name;
    if (!id.empty() && id.size() == 32)
        acc.uuid = id.substr(0, 8) + "-" + id.substr(8, 4) + "-" + id.substr(12, 4) + "-" +
                   id.substr(16, 4) + "-" + id.substr(20, 12);
    else acc.uuid = id;
    acc.userType = "msa";
    return true;
}

bool LoginInteractive(const std::string& clientId, McAccount& acc, Job& job, Log& log) {
    g_loginHint.Clear();
    job.Start(L"请求微软登录设备码");
    log.Add(L"[登录] 正在获取微软设备码…");

    DeviceCode dc = StartDeviceCode(clientId);
    if (!dc.ok) {
        job.Fail(dc.error);
        log.Add(L"[错误] " + dc.error);
        return false;
    }

    g_loginHint.Set(ToWide(dc.userCode), ToWide(dc.verificationUri));

    job.Update(L"等待浏览器授权", -1.f);
    job.SetDetail(L"代码 " + ToWide(dc.userCode) + L"  ·  " + ToWide(dc.verificationUri));
    log.Add(L"[登录] 打开 " + ToWide(dc.verificationUri) + L" 并输入代码: " + ToWide(dc.userCode));
    OpenUrl(dc.verificationUriComplete.empty() ? dc.verificationUri : dc.verificationUriComplete);

    int interval = dc.interval > 0 ? dc.interval : 5;
    ULONGLONG start = GetTickCount64();
    std::string msToken, refresh;
    for (;;) {
        if (job.cancel) { job.Fail(L"已取消登录"); return false; }
        std::this_thread::sleep_for(std::chrono::seconds(interval));
        if ((GetTickCount64() - start) / 1000 > (ULONGLONG)dc.expiresIn) {
            job.Fail(L"设备码已过期，请重试");
            return false;
        }
        std::wstring err;
        int r = PollToken(clientId, dc, msToken, refresh, err);
        if (r == 1) break;
        if (r == -2) { interval = std::min(interval + 5, 30); continue; }
        if (r == -1) {
            job.Fail(err);
            log.Add(L"[错误] " + err);
            return false;
        }
        job.SetDetail(L"代码 " + ToWide(dc.userCode) + L"  ·  等待授权中…");
    }

    job.Update(L"验证 Xbox 账号", -1.f);
    log.Add(L"[登录] 微软授权成功，正在验证 Xbox / Minecraft…");
    std::wstring err;
    if (!ExchangeToMinecraft(msToken, acc, err, &log)) {
        job.Fail(err);
        log.Add(L"[错误] " + err);
        return false;
    }
    acc.refreshToken = refresh;
    g_loginHint.Clear();
    job.Update(L"登录成功", 1.f);
    job.Done();
    log.Add(L"[登录] 成功：" + ToWide(acc.name));
    return true;
}

bool RefreshAccount(const std::string& clientId, McAccount& acc, std::wstring& err) {
    if (acc.refreshToken.empty()) { err = L"没有可用的刷新令牌"; return false; }
    std::string msToken, newRefresh;
    if (!RefreshMsToken(clientId, acc.refreshToken, msToken, newRefresh, err)) return false;
    if (!ExchangeToMinecraft(msToken, acc, err)) return false;
    if (!newRefresh.empty()) acc.refreshToken = newRefresh;
    return true;
}

} // namespace msauth
} // namespace pmc
