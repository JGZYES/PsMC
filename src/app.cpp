// app.cpp —— PsMC 启动器主程序：窗口、页面、任务调度
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shobjidl.h>
#include <dwmapi.h>
#include <thread>
#include <mutex>
#include <vector>
#include <string>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cwctype>

#include "ui.h"
#include "util.h"
#include "json.h"
#include "mc.h"
#include "auth.h"
#include "modrinth.h"

#pragma comment(lib, "dwmapi.lib")
#pragma comment(lib, "shell32.lib")
#pragma comment(lib, "comdlg32.lib")

using namespace pmc;

// ---------------- 主题色 ----------------
static const D2D1_COLOR_F kTitle = Col(244, 247, 253);
static const D2D1_COLOR_F kBody = Col(214, 222, 235);
static const D2D1_COLOR_F kDim = Col(138, 150, 171);
static const D2D1_COLOR_F kMuted = Col(106, 116, 136);
static const D2D1_COLOR_F kAccent = Col(78, 139, 255);
static const D2D1_COLOR_F kAccent2 = Col(132, 96, 255);
static const D2D1_COLOR_F kSuccess = Col(55, 211, 155);
static const D2D1_COLOR_F kWarn = Col(255, 184, 77);
static const D2D1_COLOR_F kDanger = Col(255, 107, 107);

enum { PAGE_HOME = 0, PAGE_VERSIONS = 1, PAGE_MODS = 2, PAGE_SETTINGS = 3 };

struct App {
    Ui ui;
    HWND hwnd = nullptr;
    Settings cfg;
    McAccount account;
    Config conf;
    std::wstring confPath;

    Job installJob, launchJob, loginJob, modJob;
    Log log;

    int page = PAGE_HOME;
    int hoverNav = -1;

    std::mutex mx;
    std::vector<VersionInfo> remote;
    std::wstring remoteErr;
    bool remoteLoading = false;
    bool remoteLoaded = false;

    std::vector<std::string> installed;
    std::wstring verQuery;

    std::vector<ModHit> modHits;
    std::wstring modQuery;
    std::wstring modErr;
    bool modLoading = false;
    bool modSearched = false;

    std::wstring gameDirEdit, gameDirShown;
    std::wstring javaExe;
    int javaMajor = 0;
    bool javaProbing = false;

    std::wstring toasts;   // 一次性提示
    double toastTime = 0;
    bool loginDismissed = false;
    std::wstring lastJobError;

    // 离线登录
    bool showOffline = false;      // 离线登录浮层
    bool firstRun = false;         // 首次运行（没有配置文件）
    std::wstring offNameEdit;      // 正在输入的名字
    std::wstring offError;         // 校验错误

    // ---------- 生命周期 ----------
    bool Init(HWND h);
    void SaveCfg();
    void LoadCfg();
    void RefreshInstalled();
    void Run(std::function<void()> fn);
    void Toast(const std::wstring& t);
    void Render();
    void DrawSidebar(float W, float H);
    void DrawHome(Rect content);
    void DrawVersions(Rect content);
    void DrawMods(Rect content);
    void DrawSettings(Rect content);
    void DrawWindowControls(float W);
    void DrawLoginOverlay(float W, float H);
    void DrawOfflineOverlay(float W, float H);
    void OpenOfflineLogin();
    void ApplyOfflineLogin();
    void InstallAsync(const std::string& id);
    void LaunchAsync();
    void LoginAsync();
    void SearchModsAsync();
    void DownloadModAsync(const std::string& projectId, const std::wstring& title);
    void LoadVersionsAsync();
};

static App g_app;

// ---------------- 工具 ----------------
static std::wstring HumanDate(const std::string& iso) {
    if (iso.size() < 10) return ToWide(iso);
    return ToWide(iso.substr(0, 4)) + L"年" + ToWide(iso.substr(5, 2)) + L"月" + ToWide(iso.substr(8, 2)) + L"日";
}

static std::wstring TypeLabel(const std::string& t) {
    if (t == "release") return L"正式版";
    if (t == "snapshot") return L"快照";
    if (t == "old_beta") return L"远古 Beta";
    if (t == "old_alpha") return L"远古 Alpha";
    return ToWide(t);
}

static D2D1_COLOR_F TypeColor(const std::string& t) {
    if (t == "release") return kSuccess;
    if (t == "snapshot") return kAccent;
    return kMuted;
}

static int CountFiles(const std::wstring& dir, const std::wstring& ext) {
    int n = 0;
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW((JoinPath(dir, L"*" + ext)).c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do { if (!(fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)) n++; } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    return n;
}

static std::wstring PickFolder(HWND owner) {
    std::wstring r;
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER,
                                __uuidof(IFileOpenDialog), (void**)&dlg)))
        return r;
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM);
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item))) {
            PWSTR path = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &path)) && path) {
                r = path;
                CoTaskMemFree(path);
            }
            item->Release();
        }
    }
    dlg->Release();
    return r;
}

// ---------------- 配置 ----------------
void App::LoadCfg() {
    confPath = JoinPath(ExeDir(), L"config.ini");
    firstRun = !FileExists(confPath);
    conf.Load(confPath);

    std::wstring defDir = JoinPath(ExeDir(), L".minecraft");
    cfg.gameDir = conf.Get("gameDir", defDir);
    cfg.javaPath = conf.Get("javaPath", L"");
    cfg.version = ToUtf8(conf.Get("version", L""));
    cfg.player = ToUtf8(conf.Get("player", L"Player"));
    cfg.ramMB = _wtoi(conf.Get("ram", L"4096").c_str());
    if (cfg.ramMB < 1024) cfg.ramMB = 4096;
    cfg.extraJvm = ToUtf8(conf.Get("extraJvm", L""));
    cfg.useMirror = conf.Get("mirror", L"1") == L"1";
    cfg.loader = ToUtf8(conf.Get("loader", L"fabric"));
    if (cfg.player.empty()) cfg.player = "Player";

    account.name = ToUtf8(conf.Get("accName", L""));
    account.uuid = ToUtf8(conf.Get("accUuid", L""));
    account.refreshToken = ToUtf8(conf.Get("accRefresh", L""));
    account.accessToken = ToUtf8(conf.Get("accToken", L""));
    account.userType = ToUtf8(conf.Get("accType", L"legacy"));
    if (account.name.empty()) {
        account.name = cfg.player;
        account.userType = "legacy";
    }
    // 离线账户的 UUID 由名字推导，保证每次一致
    if (account.userType != "msa" && account.uuid.empty())
        account.uuid = OfflineUuidOf(account.name);

    conf.Set("version", ToWide(cfg.version));
    MakeDirs(cfg.gameDir);
}

void App::SaveCfg() {
    conf.Set("gameDir", cfg.gameDir);
    conf.Set("javaPath", cfg.javaPath);
    conf.Set("version", ToWide(cfg.version));
    conf.Set("player", ToWide(cfg.player));
    conf.Set("ram", std::to_wstring(cfg.ramMB));
    conf.Set("extraJvm", ToWide(cfg.extraJvm));
    conf.Set("mirror", cfg.useMirror ? L"1" : L"0");
    conf.Set("loader", ToWide(cfg.loader));
    conf.Set("accName", ToWide(account.name));
    conf.Set("accUuid", ToWide(account.uuid));
    conf.Set("accRefresh", ToWide(account.refreshToken));
    conf.Set("accToken", ToWide(account.accessToken));
    conf.Set("accType", ToWide(account.userType));
    conf.Save(confPath);
}

void App::RefreshInstalled() {
    std::vector<std::string> list = ListInstalled(cfg.gameDir);
    std::lock_guard<std::mutex> lk(mx);
    installed = list;
    if (conf.Get("version").empty() && !list.empty()) {
        cfg.version = list[0];
        conf.Set("version", ToWide(cfg.version));
    }
}

void App::Run(std::function<void()> fn) {
    HWND h = hwnd;
    std::thread([h, fn]() {
        fn();
        if (h) PostMessageW(h, WM_APP + 1, 0, 0);
    }).detach();
}

void App::Toast(const std::wstring& t) {
    toasts = t;
    toastTime = ui.Now();
}

// ---------------- 异步任务 ----------------
void App::LoadVersionsAsync() {
    if (remoteLoading) return;
    remoteLoading = true;
    remoteErr.clear();
    bool mirror = cfg.useMirror;
    Run([this, mirror]() {
        std::wstring err;
        std::vector<VersionInfo> list = FetchVersionList(mirror, err);
        std::lock_guard<std::mutex> lk(mx);
        remote = list;
        remoteErr = err;
        remoteLoaded = true;
        remoteLoading = false;
    });
}

void App::InstallAsync(const std::string& id) {
    if (installJob.IsRunning() || launchJob.IsRunning()) { Toast(L"已有任务在进行中"); return; }
    std::string vid = id;
    std::wstring dir = cfg.gameDir;
    bool mirror = cfg.useMirror;
    log.Add(L"开始下载 " + ToWide(vid));
    Run([this, vid, dir, mirror]() {
        InstallVersion(vid, dir, mirror, installJob, log);
        RefreshInstalled();
    });
}

void App::LaunchAsync() {
    if (installJob.IsRunning()) { Toast(L"正在下载，请稍候"); return; }
    if (launchJob.IsRunning()) { Toast(L"游戏已在运行"); return; }
    std::string ver = cfg.version;
    if (ver.empty()) { Toast(L"请先在「版本」页选择或下载一个版本"); return; }
    if (!IsInstalled(cfg.gameDir, ver)) { Toast(L"该版本尚未下载完成"); return; }

    McAccount acc = account;
    if (acc.userType == "msa") {
        // 正版账户：启动前刷新令牌（见下）
    } else {
        if (acc.name.empty()) acc.name = cfg.player;
        acc.uuid = OfflineUuidOf(acc.name);   // 离线 UUID 始终由名字推导
        acc.accessToken.clear();
        acc.userType = "legacy";
    }
    std::wstring dir = cfg.gameDir;
    std::wstring javaPath = cfg.javaPath;
    int ram = cfg.ramMB;
    std::string extra = cfg.extraJvm;
    bool mirror = cfg.useMirror;

    log.Add(L"— 启动 " + ToWide(ver) + L" —");
    Run([this, ver, acc, dir, javaPath, ram, extra, mirror]() mutable {
        if (acc.IsMs() && !acc.refreshToken.empty()) {
            std::wstring err;
            McAccount fresh = acc;
            if (msauth::RefreshAccount(msauth::kDefaultClientId, fresh, err)) {
                acc = fresh;
                account.accessToken = fresh.accessToken;
                account.refreshToken = fresh.refreshToken;
                account.name = fresh.name;
                account.uuid = fresh.uuid;
                SaveCfg();
            } else {
                log.Add(L"[警告] 令牌刷新失败，尝试直接启动: " + err);
            }
        }
        LaunchGame(ver, dir, acc, ram, javaPath, extra, mirror, launchJob, log);
    });
}

void App::LoginAsync() {
    if (loginJob.IsRunning()) return;
    loginDismissed = false;
    Run([this]() {
        McAccount acc;
        if (msauth::LoginInteractive(msauth::kDefaultClientId, acc, loginJob, log)) {
            account = acc;
            cfg.player = acc.name;
            SaveCfg();
        }
    });
}

void App::SearchModsAsync() {
    if (modLoading) return;
    modLoading = true;
    modSearched = true;
    modErr.clear();
    std::string q = ToUtf8(modQuery);
    std::string ver = cfg.version;
    std::string loader = cfg.loader;
    Run([this, q, ver, loader]() {
        std::vector<ModHit> hits;
        std::wstring err;
        bool ok = ModSearch(q, ver, loader, hits, err);
        std::lock_guard<std::mutex> lk(mx);
        if (ok) modHits = hits;
        else modErr = err;
        modLoading = false;
    });
}

void App::DownloadModAsync(const std::string& projectId, const std::wstring& title) {
    std::string ver = cfg.version;
    std::string loader = cfg.loader;
    std::wstring modsDir = JoinPath(cfg.gameDir, L"mods");
    log.Add(L"下载模组: " + title);
    Run([this, projectId, ver, loader, modsDir]() {
        std::wstring file;
        ModDownload(projectId, ver, loader, modsDir, modJob, log, file);
    });
}

bool App::Init(HWND h) {
    hwnd = h;
    UINT dpi = GetDpiForWindow(h);
    if (!ui.Init(h, dpi)) return false;
    log.Add(FormatW(L"[界面] 缩放 %.2fx · 逻辑尺寸 %dx%d", ui.S(), (int)ui.W(), (int)ui.H()));
    LoadCfg();
    RefreshInstalled();
    {
        std::wstring cmd = GetCommandLineW();
        size_t p = cmd.find(L"--page ");
        if (p != std::wstring::npos) {
            int n = _wtoi(cmd.c_str() + p + 7);
            if (n >= 0 && n <= 3) page = n;
        }
        // 调试：直接弹出离线登录浮层
        if (cmd.find(L"--offline") != std::wstring::npos) {
            showOffline = true;
            offNameEdit = ToWide(account.name);
        }
    }
    // 首次运行：引导用户设置离线名字
    if (firstRun) {
        showOffline = true;
        offNameEdit.clear();
    }
    log.Add(L"PsMC 启动器已就绪");
    LoadVersionsAsync();
    Run([this]() {
        int major = 0;
        std::wstring exe = FindJava(&major);
        if (!exe.empty()) {
            javaExe = exe;
            javaMajor = major;
            if (cfg.javaPath.empty()) cfg.javaPath = exe;
            log.Add(L"[Java] 检测到 " + exe + FormatW(L"（%d）", major));
        }
    });
    return true;
}

// ============================ 绘制 ============================
void App::DrawSidebar(float W, float H) {
    float pad = 18.f;
    Rect sb{pad, pad, pad + 232.f, H - pad};
    ui.Glass(sb, 22.f, 0.045f, true, true);

    // Logo
    Rect logo{sb.l + 22.f, sb.t + 22.f, sb.l + 60.f, sb.t + 60.f};
    ui.HGradient(logo, 13.f, Col(86, 152, 255), Col(140, 96, 255));
    ui.StrokeRRect(logo, 13.f, ColF(1.f, 1.f, 1.f, 0.25f), 1.f);
    TextStyle lt;
    lt.size = 20.f;
    lt.weight = 600;
    lt.align = 1;
    lt.color = Col(255, 255, 255);
    ui.Text(L"P", logo, lt);

    TextStyle nt;
    nt.size = 16.f;
    nt.weight = 600;
    nt.color = kTitle;
    ui.Text(L"PsMC", Rect{logo.r + 12.f, sb.t + 21.f, sb.r - 16.f, sb.t + 43.f}, nt);
    TextStyle st;
    st.size = 11.f;
    st.color = kMuted;
    ui.Text(L"Minecraft 启动器", Rect{logo.r + 12.f, sb.t + 41.f, sb.r - 16.f, sb.t + 58.f}, st);

    // 导航
    const wchar_t* icons[4] = {L"\uE768", L"\uE896", L"\uE8F1", L"\uE713"};
    const wchar_t* names[4] = {L"启动", L"版本", L"模组", L"设置"};
    float y = sb.t + 96.f;
    for (int i = 0; i < 4; i++) {
        Rect row{sb.l + 12.f, y, sb.r - 12.f, y + 44.f};
        bool hot = row.Hit(ui.Mx(), ui.My());
        if (hot) ui.WantHand();
        std::string hk = "navh" + std::to_string(i);
        float h = ui.Anim(hk.c_str(), hot ? 1.f : 0.f, 16.f);
        if (i == page) {
            ui.FillRRect(row, 12.f, ColF(1.f, 1.f, 1.f, 0.085f));
            ui.StrokeRRect(row, 12.f, ColF(1.f, 1.f, 1.f, 0.10f), 1.f);
            ui.FillRRect(Rect{row.l + 2.f, row.t + 13.f, row.l + 5.f, row.b - 13.f}, 2.f, kAccent);
        } else if (hot) {
            ui.FillRRect(row, 12.f, ColF(1.f, 1.f, 1.f, 0.04f + 0.03f * h));
        }
        D2D1_COLOR_F fg = (i == page) ? Col(236, 244, 255) : Mix(kDim, kBody, h);
        ui.Icon(icons[i], Rect{row.l + 16.f, row.t, row.l + 40.f, row.b}, 15.f, fg, 1);
        TextStyle it;
        it.size = 14.f;
        it.weight = (i == page) ? 600 : 400;
        it.color = fg;
        ui.Text(names[i], Rect{row.l + 46.f, row.t, row.r - 12.f, row.b}, it);
        if (ui.Interactive((std::string("nav") + std::to_string(i)).c_str(), row)) page = i;
        y += 48.f;
    }

    // 底部账户卡
    Rect acc{sb.l + 12.f, sb.b - 152.f, sb.r - 12.f, sb.b - 12.f};
    ui.FillRRect(acc, 16.f, ColF(1.f, 1.f, 1.f, 0.05f));
    ui.StrokeRRect(acc, 16.f, ColF(1.f, 1.f, 1.f, 0.09f), 1.f);

    Rect av{acc.l + 16.f, acc.t + 16.f, acc.l + 16.f + 44.f, acc.t + 16.f + 44.f};
    ui.HGradient(av, 22.f, Col(92, 148, 255), Col(150, 104, 255));
    {
        std::wstring n0 = ToWide(account.name);
        std::wstring initial = n0.empty() ? L"?" : std::wstring(1, towupper(n0[0]));
        TextStyle at;
        at.size = 17.f;
        at.weight = 600;
        at.align = 1;
        at.color = Col(255, 255, 255);
        ui.Text(initial, av, at);
    }
    TextStyle an;
    an.size = 13.f;
    an.weight = 600;
    an.color = kTitle;
    ui.Text(ui.Ellipsize(ToWide(account.name), acc.W() - 84.f, 13.f, 600),
            Rect{av.r + 12.f, acc.t + 20.f, acc.r - 12.f, acc.t + 40.f}, an);
    TextStyle asub;
    asub.size = 10.5f;
    asub.color = account.IsMs() ? kSuccess : kAccent;
    ui.Text(account.IsMs() ? L"微软正版" : L"离线账户", Rect{av.r + 12.f, acc.t + 38.f, acc.r - 12.f, acc.t + 54.f}, asub);

    Rect accBtn{acc.l + 14.f, acc.b - 46.f, acc.r - 14.f, acc.b - 14.f};
    if (account.IsMs()) {
        if (ui.Button("logoutbtn", accBtn, L"退出登录", 2)) {
            account = McAccount();
            account.userType = "legacy";
            account.name = cfg.player;
            account.uuid = OfflineUuidOf(account.name);
            SaveCfg();
        }
    } else {
        if (ui.Button("loginbtn", accBtn, L"切换离线账户", 1, true, L"\uE77B")) {
            OpenOfflineLogin();
        }
    }
}

void App::DrawWindowControls(float W) {
    float pad = 18.f;
    float bw = 36.f, bh = 30.f;
    bool maximized = IsZoomed(hwnd) != 0;
    Rect close{W - pad - bw, pad, W - pad, pad + bh};
    Rect maxr = close.Offset(-(bw + 4.f), 0);
    Rect minr = maxr.Offset(-(bw + 4.f), 0);

    auto wbtn = [&](const char* id, const Rect& r, const wchar_t* glyph, bool danger) {
        bool hot = r.Hit(ui.Mx(), ui.My());
        if (hot) ui.WantHand();
        float h = ui.Anim(id, hot ? 1.f : 0.f, 18.f);
        if (h > 0.01f)
            ui.FillRRect(r, 8.f, danger ? ColF(0.9f, 0.25f, 0.28f, 0.85f * h)
                                       : ColF(1.f, 1.f, 1.f, 0.09f * h));
        ui.Icon(glyph, r, 10.f, Mix(kDim, danger && hot ? Col(255, 250, 250) : kTitle, hot ? 1.f : 0.6f), 1);
        return ui.Interactive(id, r);
    };

    if (wbtn("wc_min", minr, L"\uE921", false)) ShowWindow(hwnd, SW_MINIMIZE);
    if (wbtn("wc_max", maxr, maximized ? L"\uE923" : L"\uE922", false)) {
        ShowWindow(hwnd, maximized ? SW_RESTORE : SW_MAXIMIZE);
    }
    if (wbtn("wc_close", close, L"\uE8BB", true)) PostMessageW(hwnd, WM_CLOSE, 0, 0);
}

// 登录浮层：显示设备码、链接与错误原因
static void CopyTextToClipboard(const std::wstring& t) {
    if (!OpenClipboard(nullptr)) return;
    EmptyClipboard();
    size_t bytes = (t.size() + 1) * sizeof(wchar_t);
    HGLOBAL mem = GlobalAlloc(GMEM_MOVEABLE, bytes);
    if (mem) {
        void* dst = GlobalLock(mem);
        if (dst) memcpy(dst, t.c_str(), bytes);
        GlobalUnlock(mem);
        SetClipboardData(CF_UNICODETEXT, mem);
    }
    CloseClipboard();
}

// ---------------- 离线登录 ----------------
// 离线名字校验：1–16 个字符，允许中文，不允许空白/控制字符
static bool ValidOfflineName(const std::wstring& raw, std::wstring& out, std::wstring& err) {
    out = TrimW(raw);
    if (out.empty()) { err = L"请输入游戏内名字"; return false; }
    if (out.size() > 16) { err = L"名字最多 16 个字符"; return false; }
    for (wchar_t c : out) {
        if (c <= 0x20 || c == 0x7F) { err = L"名字不能包含空格或控制字符"; return false; }
        if (c >= 0xD800 && c <= 0xDFFF) { err = L"名字含无法识别的字符"; return false; }
    }
    err.clear();
    return true;
}

void App::OpenOfflineLogin() {
    offNameEdit = account.IsMs() ? ToWide(cfg.player) : ToWide(account.name);
    offError.clear();
    showOffline = true;
    ui.ClearFocus();
}

void App::ApplyOfflineLogin() {
    std::wstring name, err;
    if (!ValidOfflineName(offNameEdit, name, err)) {
        offError = err;
        return;
    }
    std::string u8 = ToUtf8(name);
    account = McAccount();
    account.name = u8;
    account.userType = "legacy";
    account.uuid = OfflineUuidOf(u8);
    cfg.player = u8;
    SaveCfg();
    log.Add(FormatW(L"[账户] 离线账户已切换为「%s」，UUID %s", name.c_str(), ToWide(account.uuid).c_str()));
    Toast(FormatW(L"离线账户：%s", name.c_str()));
    offError.clear();
    showOffline = false;
    ui.ClearFocus();
}

void App::DrawOfflineOverlay(float W, float H) {
    // 背景遮罩
    ui.FillRect(Rect{0.f, 0.f, W, H}, ColF(0.02f, 0.03f, 0.05f, 0.62f));

    float cw = 480.f, ch = 276.f;
    float cl = (W - cw) / 2.f, ct = (H - ch) / 2.f - 24.f;
    Rect card{cl, ct, cl + cw, ct + ch};
    ui.SoftShadow(card, 22.f, 0.45f);
    ui.Glass(card, 22.f, 0.08f, false, false);

    // 图标 + 标题
    Rect ic{card.l + 28.f, card.t + 26.f, card.l + 28.f + 42.f, card.t + 26.f + 42.f};
    ui.FillRRect(ic, 12.f, Alpha(kAccent, 0.18f));
    ui.StrokeRRect(ic, 12.f, Alpha(kAccent, 0.28f), 1.f);
    ui.Icon(L"\uE77B", ic, 17.f, kAccent, 1);

    TextStyle hd;
    hd.size = 18.f;
    hd.weight = 600;
    hd.color = kTitle;
    ui.Text(L"离线登录", Rect{ic.r + 14.f, ic.t, card.r - 28.f, ic.t + 26.f}, hd);

    TextStyle sg;
    sg.size = 11.5f;
    sg.color = kMuted;
    ui.Text(L"仅本地存档，不需要微软账号，也不联网校验",
            Rect{ic.r + 14.f, ic.t + 22.f, card.r - 28.f, ic.t + 42.f}, sg);

    // 输入区
    float fx = card.l + 28.f, fw = card.W() - 56.f;
    TextStyle lb;
    lb.size = 11.f;
    lb.color = kDim;
    ui.Text(L"游戏名字", Rect{fx, card.t + 88.f, card.r - 28.f, card.t + 106.f}, lb);

    Rect field{fx, card.t + 110.f, fx + fw, card.t + 152.f};
    ui.TextField("offname", field, offNameEdit, L"例如 Steve");

    TextStyle hint;
    hint.size = 10.5f;
    hint.color = offError.empty() ? kMuted : kDanger;
    std::wstring hintText = offError.empty() ? L"1–16 个字符，可用中文；名字决定游戏 UUID" : offError;
    ui.Text(ui.Ellipsize(hintText, fw, 10.5f, 400), Rect{fx, card.t + 158.f, fx + fw, card.t + 176.f}, hint);

    // 按钮
    float bh2 = 40.f, by2 = card.b - 26.f;
    Rect okBtn{card.r - 28.f - 176.f, by2 - bh2, card.r - 28.f, by2};
    Rect cancelBtn{okBtn.l - 10.f - 104.f, by2 - bh2, okBtn.l - 10.f, by2};
    if (ui.Button("off_cancel", cancelBtn, L"取消", 1)) {
        showOffline = false;
        offError.clear();
        ui.ClearFocus();
    }
    if (ui.Button("off_ok", okBtn, L"进入游戏", 0, true, L"\uE768")) ApplyOfflineLogin();

    if (ui.ConsumeEnter()) ApplyOfflineLogin();
}

void App::DrawLoginOverlay(float W, float H) {
    if (loginDismissed) return;
    std::wstring code, url;
    bool hasHint = msauth::g_loginHint.Get(code, url);

    std::wstring st, de, er;
    float pr = 0.f;
    bool run = false, fail = false;
    loginJob.Read(st, de, pr, run, fail, er);
    bool failed = fail && !er.empty();
    if (!hasHint && !run && !failed) return;

    float cw = 430.f;
    float chh = failed ? 196.f : 226.f;
    Rect card{W - 40.f - cw, H - 40.f - chh, W - 40.f, H - 40.f};
    ui.Glass(card, 20.f, 0.075f, true, false);

    TextStyle hd;
    hd.size = 13.5f;
    hd.weight = 600;
    hd.color = kTitle;
    ui.Text(failed ? L"登录失败" : L"微软账号登录",
            Rect{card.l + 22.f, card.t + 18.f, card.r - 50.f, card.t + 40.f}, hd);

    Rect close{card.r - 40.f, card.t + 12.f, card.r - 14.f, card.t + 38.f};
    bool chot = close.Hit(ui.Mx(), ui.My());
    if (chot) ui.WantHand();
    ui.Icon(L"\uE8BB", close, 10.f, chot ? kTitle : kDim, 1);
    if (ui.Interactive("logclose", close)) loginDismissed = true;

    if (failed) {
        TextStyle et;
        et.size = 11.5f;
        et.color = kDanger;
        et.wrap = true;
        et.maxLines = 3;
        ui.Text(er, Rect{card.l + 22.f, card.t + 44.f, card.r - 22.f, card.t + 110.f}, et);

        Rect again{card.l + 22.f, card.b - 48.f, card.l + 22.f + 118.f, card.b - 16.f};
        if (ui.Button("logagain", again, L"重新登录", 0)) LoginAsync();
        Rect open2{again.r + 10.f, again.t, again.r + 10.f + 118.f, again.b};
        if (ui.Button("logopen2", open2, L"打开链接", 1)) msauth::OpenUrl("https://www.microsoft.com/link");
        return;
    }

    TextStyle tip;
    tip.size = 11.f;
    tip.color = kDim;
    ui.Text(L"在浏览器打开以下链接，输入此代码完成授权", Rect{card.l + 22.f, card.t + 46.f, card.r - 22.f, card.t + 64.f}, tip);

    TextStyle big;
    big.size = 26.f;
    big.weight = 600;
    big.color = kAccent;
    ui.Text(code.empty() ? L"———" : code, Rect{card.l + 22.f, card.t + 68.f, card.r - 22.f, card.t + 104.f}, big);

    TextStyle ut;
    ut.size = 10.5f;
    ut.color = kMuted;
    ui.Text(ui.Ellipsize(url, card.W() - 44.f, 10.5f, 400),
            Rect{card.l + 22.f, card.t + 106.f, card.r - 22.f, card.t + 124.f}, ut);

    Rect b1{card.l + 22.f, card.b - 48.f, card.l + 22.f + 118.f, card.b - 16.f};
    Rect b2{b1.r + 10.f, b1.t, b1.r + 10.f + 118.f, b1.b};
    if (ui.Button("logopen", b1, L"打开链接", 0, true, L"\uE774")) msauth::OpenUrl(ToUtf8(url));
    if (ui.Button("logcopy", b2, L"复制代码", 1, !code.empty(), L"\uE8C8")) {
        CopyTextToClipboard(code);
        Toast(L"验证码已复制");
    }
}

// ---------------- 首页 ----------------
void App::DrawHome(Rect content) {
    float pad = 0.f;
    (void)pad;
    std::vector<std::string> inst;
    {
        std::lock_guard<std::mutex> lk(mx);
        inst = installed;
    }

    bool installed = !cfg.version.empty() && IsInstalled(cfg.gameDir, cfg.version);

    // 主卡片
    Rect hero{content.l, content.t + 74.f, content.r, content.t + 74.f + 236.f};
    ui.Glass(hero, 24.f, 0.05f, true, true);

    TextStyle label;
    label.size = 11.5f;
    label.color = kMuted;
    ui.Text(L"当前版本", Rect{hero.l + 34.f, hero.t + 30.f, hero.r, hero.t + 48.f}, label);

    TextStyle big;
    big.size = 34.f;
    big.weight = 600;
    big.color = kTitle;
    std::wstring vname = cfg.version.empty() ? L"未选择版本" : ToWide(cfg.version);
    ui.Text(ui.Ellipsize(vname, hero.W() - 400.f, 34.f, 600),
            Rect{hero.l + 34.f, hero.t + 50.f, hero.r - 340.f, hero.t + 96.f}, big);

    TextStyle sub;
    sub.size = 12.5f;
    sub.color = kDim;
    std::wstring subline = installed ? L"已安装 · 可以直接启动游戏"
                                     : (cfg.version.empty() ? L"请先在左侧「版本」页下载游戏" : L"尚未下载完整文件");
    ui.Text(subline, Rect{hero.l + 34.f, hero.t + 100.f, hero.r - 340.f, hero.t + 122.f}, sub);

    // 状态标签
    Rect pill{hero.l + 34.f, hero.t + 132.f, hero.l + 34.f + 96.f, hero.t + 158.f};
    ui.FillRRect(pill, 12.f, installed ? Alpha(kSuccess, 0.16f) : Alpha(kWarn, 0.16f));
    TextStyle pt;
    pt.size = 11.5f;
    pt.align = 1;
    pt.color = installed ? kSuccess : kWarn;
    ui.Text(installed ? L"可启动" : L"未就绪", pill, pt);

    // 主按钮：按状态变形（启动 / 下载此版本 / 选择版本 / 停止）
    Rect launch{hero.r - 34.f - 264.f, hero.t + 84.f, hero.r - 34.f, hero.t + 84.f + 62.f};
    bool launching = launchJob.IsRunning();
    bool installing = installJob.IsRunning();
    std::wstring btnLabel;
    const wchar_t* btnIcon = L"\uE768";
    int btnStyle = 0;
    if (launching) { btnLabel = L"停止游戏"; btnIcon = L"\uE71A"; btnStyle = 1; }
    else if (installing) { btnLabel = L"停止下载"; btnIcon = L"\uE71A"; btnStyle = 1; }
    else if (cfg.version.empty()) { btnLabel = L"选择版本"; btnIcon = nullptr; }
    else if (!installed) { btnLabel = L"下载此版本"; btnIcon = L"\uE896"; }
    else btnLabel = L"启动游戏";

    if (ui.Button("launch", launch, btnLabel, btnStyle, true, btnIcon)) {
        if (launching) launchJob.cancel = true;
        else if (installing) installJob.cancel = true;
        else if (cfg.version.empty()) page = PAGE_VERSIONS;
        else if (!installed) InstallAsync(cfg.version);
        else LaunchAsync();
    }

    // 进度 / 状态
    std::wstring st, de, er;
    float prog = 0;
    bool running = false, failed = false;
    Job* act = nullptr;
    if (installJob.IsRunning()) { installJob.Read(st, de, prog, running, failed, er); act = &installJob; }
    else if (launchJob.IsRunning()) { launchJob.Read(st, de, prog, running, failed, er); act = &launchJob; }
    else if (loginJob.IsRunning()) { loginJob.Read(st, de, prog, running, failed, er); act = &loginJob; }

    float infoY = hero.t + 168.f;
    if (act) {
        TextStyle stl;
        stl.size = 12.f;
        stl.color = kBody;
        ui.Text(ui.Ellipsize(st, hero.W() - 100.f, 12.f, 400),
                Rect{hero.l + 34.f, infoY, hero.r - 380.f, infoY + 20.f}, stl);
        if (prog >= 0.f) {
            Rect pb{hero.l + 34.f, infoY + 26.f, hero.r - 34.f, infoY + 32.f};
            ui.ProgressBar(pb, prog, kAccent, kAccent2);
            if (!de.empty()) {
                TextStyle dt;
                dt.size = 11.f;
                dt.color = kMuted;
                ui.Text(de, Rect{hero.l + 34.f, infoY + 34.f, hero.r - 34.f, infoY + 52.f}, dt);
            }
        } else if (!de.empty()) {
            TextStyle dt;
            dt.size = 11.5f;
            dt.color = kMuted;
            ui.Text(ui.Ellipsize(de, hero.W() - 100.f, 11.5f, 400),
                    Rect{hero.l + 34.f, infoY + 24.f, hero.r - 380.f, infoY + 44.f}, dt);
        }
    } else {
        TextStyle hint;
        hint.size = 12.f;
        hint.color = kMuted;
        std::wstring hintText;
        if (cfg.version.empty()) hintText = L"先在「版本」页选择一个版本，再下载并启动";
        else if (!installed) hintText = L"该版本还没下载完，点击右侧按钮开始下载";
        else if (launchJob.finished) hintText = L"上次游戏已结束，可以再次启动";
        else {
            std::wstring uname = ToWide(account.name);
            hintText = FormatW(L"账户 %s  ·  内存 %d MB  ·  %s", uname.c_str(), cfg.ramMB,
                               account.IsMs() ? L"微软正版" : L"离线模式");
        }
        ui.Text(hintText, Rect{hero.l + 34.f, infoY, hero.r - 34.f, infoY + 20.f}, hint);
    }

    // 统计卡
    float sy = hero.b + 18.f;
    float sw = (content.W() - 36.f) / 3.f;
    int modCount = CountFiles(JoinPath(cfg.gameDir, L"mods"), L".jar");
    struct Stat { const wchar_t* label; std::wstring value; const wchar_t* icon; D2D1_COLOR_F color; };
    Stat stats[3] = {
        {L"已安装版本", std::to_wstring(inst.size()), L"\uE896", kAccent},
        {L"模组数量", std::to_wstring(modCount), L"\uE8F1", kAccent2},
        {L"运行环境", javaMajor > 0 ? (L"Java " + std::to_wstring(javaMajor)) : L"未检测", L"\uE943", kSuccess}};
    for (int i = 0; i < 3; i++) {
        Rect card{content.l + i * (sw + 18.f), sy, content.l + i * (sw + 18.f) + sw, sy + 92.f};
        ui.Glass(card, 20.f, 0.045f, true, true);
        Rect ic{card.l + 18.f, card.t + 26.f, card.l + 58.f, card.t + 66.f};
        ui.FillRRect(ic, 12.f, Alpha(stats[i].color, 0.16f));
        ui.Icon(stats[i].icon, ic, 15.f, stats[i].color, 1);
        TextStyle vl;
        vl.size = 20.f;
        vl.weight = 600;
        vl.color = kTitle;
        ui.Text(stats[i].value, Rect{ic.r + 14.f, card.t + 20.f, card.r - 16.f, card.t + 48.f}, vl);
        TextStyle ll;
        ll.size = 11.f;
        ll.color = kMuted;
        ui.Text(stats[i].label, Rect{ic.r + 14.f, card.t + 46.f, card.r - 16.f, card.t + 66.f}, ll);
    }

    // 日志卡片
    float ly = sy + 110.f;
    Rect logc{content.l, ly, content.r, content.b};
    if (logc.H() > 80.f) {
        ui.Glass(logc, 20.f, 0.04f, true, true);
        TextStyle hd;
        hd.size = 12.f;
        hd.weight = 600;
        hd.color = kDim;
        ui.Text(L"启动日志", Rect{logc.l + 22.f, logc.t + 14.f, logc.r - 22.f, logc.t + 34.f}, hd);

        std::vector<std::wstring> lines = log.Snapshot(200);
        float lineH = 17.f;
        float top = logc.t + 42.f;
        int maxLines = (int)((logc.b - top - 12.f) / lineH);
        if (maxLines > 0) {
            int start = std::max(0, (int)lines.size() - maxLines);
            ui.PushClip(Rect{logc.l + 20.f, top - 2.f, logc.r - 18.f, logc.b - 6.f});
            for (int i = start; i < (int)lines.size(); i++) {
                TextStyle lf;
                lf.size = 11.5f;
                lf.color = (i == (int)lines.size() - 1) ? kBody : Col(122, 134, 154);
                float yy = top + (float)(i - start) * lineH;
                ui.Text(ui.Ellipsize(lines[i], logc.W() - 48.f, 11.5f, 400),
                        Rect{logc.l + 22.f, yy, logc.r - 26.f, yy + lineH}, lf);
            }
            ui.PopClip();
        }
    }
}

// ---------------- 版本页 ----------------
void App::DrawVersions(Rect content) {
    std::vector<VersionInfo> vers;
    std::vector<std::string> inst;
    std::wstring rerr;
    {
        std::lock_guard<std::mutex> lk(mx);
        vers = remote;
        inst = installed;
        rerr = remoteErr;
    }

    // 搜索 / 刷新（放在标题行下方，避开窗口按钮）
    Rect search{content.r - 372.f, content.t + 66.f, content.r - 60.f, content.t + 104.f};
    ui.TextField("verq", search, verQuery, L"搜索版本号，如 1.20.1");
    Rect refr{content.r - 48.f, content.t + 66.f, content.r, content.t + 104.f};
    if (ui.Button("verrefresh", refr, L"", 1, !remoteLoading, L"\uE72C")) LoadVersionsAsync();

    // 列表
    Rect panel{content.l, content.t + 122.f, content.r, content.b};
    ui.Glass(panel, 22.f, 0.035f, true, true);

    std::wstring q = verQuery;
    for (auto& c : q) c = towlower(c);
    std::vector<VersionInfo> filtered;
    for (auto& v : vers) {
        if (q.empty()) { filtered.push_back(v); continue; }
        std::wstring id = ToWide(v.id);
        for (auto& c : id) c = towlower(c);
        if (id.find(q) != std::wstring::npos) filtered.push_back(v);
    }

    Rect view{panel.l + 10.f, panel.t + 10.f, panel.r - 10.f, panel.b - 10.f};
    float rowH = 64.f;
    float contentH = (float)filtered.size() * rowH + 8.f;
    float off = ui.ScrollArea("verlist", view, contentH);

    ui.PushClip(view);
    float y = view.t + 4.f - off;
    int first = (int)(off / rowH);
    int last = std::min((int)filtered.size(), first + (int)(view.H() / rowH) + 2);
    for (int i = first; i < last && i < (int)filtered.size(); i++) {
        VersionInfo& v = filtered[i];
        Rect row{view.l + 6.f, y + i * rowH, view.r - 6.f, y + i * rowH + rowH - 6.f};
        bool isInst = std::find(inst.begin(), inst.end(), v.id) != inst.end();
        bool selected = (!cfg.version.empty() && cfg.version == v.id);
        bool hot = row.Hit(ui.Mx(), ui.My());
        if (hot) ui.WantHand();
        float h = ui.Anim((std::string("vrow") + v.id).c_str(), hot ? 1.f : 0.f, 16.f);
        if (selected) {
            ui.FillRRect(row, 14.f, Alpha(kAccent, 0.14f));
            ui.StrokeRRect(row, 14.f, Alpha(kAccent, 0.35f), 1.f);
        } else {
            ui.FillRRect(row, 14.f, ColF(1.f, 1.f, 1.f, 0.025f + 0.035f * h));
        }

        // 版本号
        TextStyle nt;
        nt.size = 15.f;
        nt.weight = 600;
        nt.color = kTitle;
        ui.Text(ToWide(v.id), Rect{row.l + 18.f, row.t + 10.f, row.r - 260.f, row.t + 34.f}, nt);

        // 类型 + 日期
        Rect badge{row.l + 18.f, row.t + 34.f, row.l + 18.f + 62.f, row.t + 54.f};
        ui.FillRRect(badge, 8.f, Alpha(TypeColor(v.type), 0.15f));
        TextStyle bt;
        bt.size = 10.f;
        bt.align = 1;
        bt.color = TypeColor(v.type);
        ui.Text(TypeLabel(v.type), badge, bt);

        TextStyle dt;
        dt.size = 11.f;
        dt.color = kMuted;
        ui.Text(HumanDate(v.releaseTime), Rect{badge.r + 10.f, row.t + 34.f, row.r - 240.f, row.t + 54.f}, dt);

        // 右侧
        float bw = 96.f, bh = 34.f;
        Rect btn{row.r - bw - 14.f, row.t + (row.H() - bh) / 2.f, row.r - 14.f, row.t + (row.H() - bh) / 2.f + bh};

        std::wstring st, de, er;
        float prog = 0;
        bool jr = false, jf = false;
        installJob.Read(st, de, prog, jr, jf, er);
        bool installingThis = installJob.IsRunning() && st.find(ToWide(v.id)) != std::wstring::npos;

        if (isInst) {
            if (selected) {
                ui.FillRRect(btn, 10.f, Alpha(kSuccess, 0.16f));
                ui.StrokeRRect(btn, 10.f, Alpha(kSuccess, 0.45f), 1.f);
                TextStyle btl;
                btl.size = 12.f;
                btl.align = 1;
                btl.color = kSuccess;
                ui.Text(L"已选择", btn, btl);
            } else {
                if (ui.Button((std::string("sel") + v.id).c_str(), btn, L"选择", 1)) {
                    cfg.version = v.id;
                    conf.Set("version", ToWide(v.id));
                    SaveCfg();
                    Toast(L"已切换到 " + ToWide(v.id));
                }
            }
        } else if (installingThis) {
            ui.FillRRect(btn, 10.f, ColF(1.f, 1.f, 1.f, 0.06f));
            ui.ProgressBar(btn, prog, kAccent, kAccent2);
            TextStyle btl;
            btl.size = 11.f;
            btl.align = 1;
            btl.color = kTitle;
            wchar_t pb[32];
            swprintf(pb, 32, L"%d%%", (int)(prog * 100));
            ui.Text(pb, btn, btl);
        } else {
            if (ui.Button((std::string("dl") + v.id).c_str(), btn, L"下载", 0)) InstallAsync(v.id);
        }

        if (ui.Interactive((std::string("vrowclick") + v.id).c_str(), row) && isInst) {
            cfg.version = v.id;
            conf.Set("version", ToWide(v.id));
            SaveCfg();
            Toast(L"已切换到 " + ToWide(v.id));
        }
        y += 0;
    }
    ui.PopClip();
    ui.ScrollBarDraw(view, off, contentH);

    if (filtered.empty()) {
        TextStyle et;
        et.size = 13.f;
        et.align = 1;
        et.color = kMuted;
        std::wstring msg = remoteLoading ? L"正在加载版本清单…"
                                        : (rerr.empty() ? L"没有匹配的版本" : (L"版本清单获取失败：" + rerr));
        ui.Text(msg, Rect{view.l, view.t + view.H() / 2.f - 20.f, view.r, view.t + view.H() / 2.f + 20.f}, et);
    }
}

// ---------------- 模组页 ----------------
void App::DrawMods(Rect content) {
    std::vector<ModHit> hits;
    std::wstring merr;
    bool loading = false;
    {
        std::lock_guard<std::mutex> lk(mx);
        hits = modHits;
        merr = modErr;
        loading = modLoading;
    }

    Rect search{content.l, content.t + 70.f, content.l + 380.f, content.t + 108.f};
    ui.TextField("modq", search, modQuery, L"搜索 Modrinth 模组…");
    Rect sbtn{search.r + 10.f, content.t + 70.f, search.r + 10.f + 92.f, content.t + 108.f};
    if (ui.Button("modsearch", sbtn, L"搜索", 0, !loading, L"\uE721")) SearchModsAsync();

    // 加载器筛选
    const char* loaders[4] = {"any", "fabric", "forge", "neoforge"};
    const wchar_t* lnames[4] = {L"全部", L"Fabric", L"Forge", L"NeoForge"};
    float cx = sbtn.r + 18.f;
    for (int i = 0; i < 4; i++) {
        float w = ui.TextWidth(lnames[i], 12.5f, 400) + 28.f;
        Rect chip{cx, content.t + 74.f, cx + w, content.t + 104.f};
        if (ui.Chip((std::string("ld") + loaders[i]).c_str(), chip, lnames[i], cfg.loader == loaders[i])) {
            cfg.loader = loaders[i];
            SaveCfg();
        }
        cx += w + 8.f;
    }

    Rect panel{content.l, content.t + 124.f, content.r, content.b};
    ui.Glass(panel, 22.f, 0.035f, true, true);

    Rect view{panel.l + 10.f, panel.t + 10.f, panel.r - 10.f, panel.b - 10.f};
    float rowH = 86.f;
    float contentH = (float)hits.size() * rowH + 10.f;
    float off = ui.ScrollArea("modlist", view, contentH);

    if (hits.empty()) {
        TextStyle et;
        et.size = 13.f;
        et.align = 1;
        et.color = kMuted;
        std::wstring msg;
        if (loading) msg = L"正在搜索 Modrinth…";
        else if (!merr.empty()) msg = L"搜索失败：" + merr;
        else if (modSearched) msg = L"没有找到匹配的模组";
        else if (cfg.version.empty())
            msg = L"输入关键词搜索模组；请先在「版本」页选择游戏版本以获得精确匹配";
        else
            msg = L"输入关键词搜索模组，下载后自动放入 mods 目录（匹配 " + ToWide(cfg.version) + L"）";
        ui.Text(msg, Rect{view.l, view.t + view.H() / 2.f - 20.f, view.r, view.t + view.H() / 2.f + 20.f}, et);
        ui.ScrollBarDraw(view, off, contentH);
        return;
    }

    ui.PushClip(view);
    int first = (int)(off / rowH);
    int last = std::min((int)hits.size(), first + (int)(view.H() / rowH) + 2);
    for (int i = first; i < last; i++) {
        ModHit& m = hits[i];
        Rect row{view.l + 6.f, view.t + 4.f + i * rowH - off, view.r - 6.f, view.t + 4.f + i * rowH - off + rowH - 8.f};
        bool hot = row.Hit(ui.Mx(), ui.My());
        if (hot) ui.WantHand();
        float h = ui.Anim((std::string("mrow") + m.projectId).c_str(), hot ? 1.f : 0.f, 16.f);
        ui.FillRRect(row, 14.f, ColF(1.f, 1.f, 1.f, 0.025f + 0.035f * h));

        // 图标（首字母方块）
        Rect ic{row.l + 16.f, row.t + 16.f, row.l + 16.f + 48.f, row.t + 16.f + 48.f};
        D2D1_COLOR_F c1 = Col(70, 120, 235), c2 = Col(140, 96, 250);
        if (!m.title.empty()) {
            unsigned seed = 0;
            for (char ch : m.title) seed = seed * 131 + (unsigned char)ch;
            c1 = Col(60 + (int)(seed % 70), 110 + (int)((seed >> 3) % 80), 200 + (int)((seed >> 6) % 55));
            c2 = Col(120 + (int)((seed >> 2) % 80), 80 + (int)((seed >> 5) % 70), 230);
        }
        ui.HGradient(ic, 12.f, c1, c2);
        std::wstring init = L"?";
        {
            std::wstring t = ToWide(m.title);
            if (!t.empty()) init = std::wstring(1, towupper(t[0]));
        }
        TextStyle it;
        it.size = 19.f;
        it.weight = 600;
        it.align = 1;
        it.color = Col(255, 255, 255);
        ui.Text(init, ic, it);

        TextStyle tt;
        tt.size = 14.5f;
        tt.weight = 600;
        tt.color = kTitle;
        float tw = row.W() - 48.f - 130.f - 60.f;
        ui.Text(ui.Ellipsize(ToWide(m.title), tw, 14.5f, 600),
                Rect{ic.r + 14.f, row.t + 12.f, ic.r + 14.f + tw, row.t + 34.f}, tt);

        TextStyle ds;
        ds.size = 11.5f;
        ds.color = kDim;
        ui.Text(ui.Ellipsize(ToWide(m.description), tw + 120.f, 11.5f, 400),
                Rect{ic.r + 14.f, row.t + 34.f, ic.r + 14.f + tw + 130.f, row.t + 53.f}, ds);

        TextStyle mt;
        mt.size = 10.5f;
        mt.color = kMuted;
        ui.Text(ToWide(m.author) + L"  ·  " + FormatCount(m.downloads) + L" 次下载",
                Rect{ic.r + 14.f, row.t + 53.f, row.r - 120.f, row.t + 72.f}, mt);

        Rect btn{row.r - 108.f, row.t + 20.f, row.r - 16.f, row.t + 20.f + 36.f};
        bool busy = modJob.IsRunning();
        if (ui.Button((std::string("mget") + m.projectId).c_str(), btn, L"下载", 0, !busy, L"\uE896")) {
            DownloadModAsync(m.projectId, ToWide(m.title));
        }
    }
    ui.PopClip();
    ui.ScrollBarDraw(view, off, contentH);

    if (modJob.IsRunning()) {
        std::wstring st, de, er;
        float prog = 0;
        bool jr = false, jf = false;
        modJob.Read(st, de, prog, jr, jf, er);
        Rect bar{panel.l + 24.f, panel.b - 46.f, panel.r - 24.f, panel.b - 12.f};
        ui.Glass(bar, 14.f, 0.09f, true, false);
        TextStyle bt;
        bt.size = 11.5f;
        bt.color = kBody;
        ui.Text(ui.Ellipsize(st + L"  " + de, bar.W() - 40.f, 11.5f, 400),
                Rect{bar.l + 14.f, bar.t + 4.f, bar.r - 14.f, bar.b - 6.f}, bt);
        ui.ProgressBar(Rect{bar.l + 14.f, bar.b - 8.f, bar.r - 14.f, bar.b - 4.f}, prog, kAccent, kAccent2);
    }
}

// ---------------- 设置页 ----------------
void App::DrawSettings(Rect content) {
    float y = content.t + 72.f;
    float w = content.W();
    float half = (w - 18.f) / 2.f;

    // 账户卡
    Rect acc{content.l, y, content.l + half, y + 168.f};
    ui.Glass(acc, 20.f, 0.045f, true, true);
    TextStyle hd;
    hd.size = 13.f;
    hd.weight = 600;
    hd.color = kTitle;
    ui.Text(L"账户", Rect{acc.l + 22.f, acc.t + 18.f, acc.r - 22.f, acc.t + 40.f}, hd);

    Rect av{acc.l + 22.f, acc.t + 52.f, acc.l + 22.f + 54.f, acc.t + 52.f + 54.f};
    ui.HGradient(av, 27.f, Col(92, 148, 255), Col(150, 104, 255));
    {
        std::wstring t = ToWide(account.name);
        std::wstring init = t.empty() ? L"?" : std::wstring(1, towupper(t[0]));
        TextStyle at;
        at.size = 22.f;
        at.weight = 600;
        at.align = 1;
        at.color = Col(255, 255, 255);
        ui.Text(init, Rect{av.l, av.t, av.r, av.b}, at);
    }
    TextStyle nm;
    nm.size = 16.f;
    nm.weight = 600;
    nm.color = kTitle;
    ui.Text(account.name.empty() ? L"未登录" : ToWide(account.name),
            Rect{av.r + 16.f, acc.t + 56.f, acc.r - 20.f, acc.t + 80.f}, nm);
    TextStyle tg;
    tg.size = 11.5f;
    tg.color = account.IsMs() ? kSuccess : kMuted;
    ui.Text(account.IsMs() ? L"微软正版账户（Xbox Live 已验证）" : L"离线账户，仅本地游戏",
            Rect{av.r + 16.f, acc.t + 78.f, acc.r - 20.f, acc.t + 98.f}, tg);

    Rect lbtn{acc.l + 22.f, acc.b - 50.f, acc.l + 22.f + 148.f, acc.b - 16.f};
    if (account.IsMs()) {
        if (ui.Button("logout2", lbtn, L"退出登录", 1)) {
            account = McAccount();
            account.userType = "legacy";
            account.name = cfg.player;
            account.uuid = OfflineUuidOf(account.name);
            SaveCfg();
        }
    } else {
        if (ui.Button("login3", lbtn, L"离线登录", 0, true, L"\uE77B")) OpenOfflineLogin();
        Rect mbtn{lbtn.r + 10.f, acc.b - 50.f, lbtn.r + 10.f + 156.f, acc.b - 16.f};
        ui.Button("mslogin", mbtn, L"微软登录 · 审核中", 1, false, L"\uEBBB");
    }

    // 目录 / Java
    Rect dir{content.l + half + 18.f, y, content.r, y + 168.f};
    ui.Glass(dir, 20.f, 0.045f, true, true);
    ui.Text(L"游戏目录", Rect{dir.l + 22.f, dir.t + 18.f, dir.r - 22.f, dir.t + 40.f}, hd);
    Rect dirField{dir.l + 22.f, dir.t + 52.f, dir.r - 100.f, dir.t + 88.f};
    if (!ui.IsFocused("gamedir") && cfg.gameDir != gameDirShown) gameDirShown = cfg.gameDir;
    ui.TextField("gamedir", dirField, gameDirEdit, L"D:\\Games\\.minecraft");
    Rect browse{dir.r - 92.f, dir.t + 52.f, dir.r - 22.f, dir.t + 88.f};
    if (ui.Button("browse", browse, L"浏览", 1)) {
        std::wstring p = PickFolder(hwnd);
        if (!p.empty()) {
            cfg.gameDir = p;
            gameDirEdit = p;
            gameDirShown = p;
            MakeDirs(cfg.gameDir);
            SaveCfg();
            RefreshInstalled();
        }
    }
    // 目录变更
    if (gameDirEdit != gameDirShown) {
        cfg.gameDir = gameDirEdit;
        gameDirShown = gameDirEdit;
        MakeDirs(cfg.gameDir);
        SaveCfg();
        RefreshInstalled();
    }

    ui.Text(L"Java 运行时", Rect{dir.l + 22.f, dir.t + 100.f, dir.r - 22.f, dir.t + 118.f}, hd);
    Rect jf{dir.l + 22.f, dir.t + 124.f, dir.r - 100.f, dir.t + 160.f};
    ui.TextField("javapath", jf, cfg.javaPath, L"留空 = 自动检测");
    Rect jdet{dir.r - 92.f, dir.t + 124.f, dir.r - 22.f, dir.t + 160.f};
    if (ui.Button("javadetect", jdet, javaProbing ? L"检测中" : L"检测", 1, !javaProbing)) {
        if (!javaProbing) {
            javaProbing = true;
            Run([this]() {
                int major = 0;
                std::wstring exe = FindJava(&major);
                javaExe = exe;
                javaMajor = major;
                javaProbing = false;
                if (!exe.empty()) {
                    cfg.javaPath = exe;
                    SaveCfg();
                    log.Add(L"[Java] 检测到 " + exe);
                } else {
                    log.Add(L"[Java] 未检测到 Java");
                }
            });
        }
    }

    // 内存
    y += 186.f;
    Rect mem{content.l, y, content.l + half, y + 148.f};
    ui.Glass(mem, 20.f, 0.045f, true, true);
    ui.Text(L"内存分配", Rect{mem.l + 22.f, mem.t + 16.f, mem.r - 22.f, mem.t + 38.f}, hd);
    TextStyle mh;
    mh.size = 11.f;
    mh.color = kMuted;
    ui.Text(FormatW(L"当前 %d MB", cfg.ramMB), Rect{mem.l + 22.f, mem.t + 38.f, mem.r - 22.f, mem.t + 56.f}, mh);
    int memOpts[5] = {2048, 4096, 6144, 8192, 12288};
    float cx2 = mem.l + 22.f;
    for (int i = 0; i < 5; i++) {
        std::wstring lbl = FormatW(L"%dG", memOpts[i] / 1024);
        float cw = ui.TextWidth(lbl, 12.5f, 400) + 26.f;
        Rect chip{cx2, mem.t + 72.f, cx2 + cw, mem.t + 102.f};
        if (ui.Chip((std::string("mem") + std::to_string(i)).c_str(), chip, lbl, cfg.ramMB == memOpts[i])) {
            cfg.ramMB = memOpts[i];
            SaveCfg();
        }
        cx2 += cw + 8.f;
    }

    // 下载源
    Rect src{content.l + half + 18.f, y, content.r, y + 148.f};
    ui.Glass(src, 20.f, 0.045f, true, true);
    ui.Text(L"下载源", Rect{src.l + 22.f, src.t + 16.f, src.r - 22.f, src.t + 38.f}, hd);
    ui.Text(L"国内网络建议使用 BMCLAPI 镜像，下载更快", Rect{src.l + 22.f, src.t + 38.f, src.r - 22.f, src.t + 58.f}, mh);
    Rect c1{src.l + 22.f, src.t + 72.f, src.l + 22.f + 108.f, src.t + 104.f};
    Rect c2{src.l + 140.f, src.t + 72.f, src.l + 140.f + 108.f, src.t + 104.f};
    if (ui.Chip("src_bmcl", c1, L"BMCLAPI 镜像", cfg.useMirror)) { cfg.useMirror = true; SaveCfg(); LoadVersionsAsync(); }
    if (ui.Chip("src_official", c2, L"官方源", !cfg.useMirror)) { cfg.useMirror = false; SaveCfg(); LoadVersionsAsync(); }

    // 额外 JVM 参数 + 离线名
    y += 166.f;
    if (y + 120.f < content.b) {
        Rect adv{content.l, y, content.r, std::min(content.b, y + 116.f)};
        ui.Glass(adv, 20.f, 0.04f, true, true);
        ui.Text(L"高级", Rect{adv.l + 22.f, adv.t + 14.f, adv.r - 22.f, adv.t + 34.f}, hd);
        TextStyle lh;
        lh.size = 11.f;
        lh.color = kMuted;
        ui.Text(L"额外 JVM 参数", Rect{adv.l + 22.f, adv.t + 40.f, adv.r - 22.f, adv.t + 58.f}, lh);
        Rect jv{adv.l + 22.f, adv.t + 60.f, adv.l + adv.W() * 0.55f, adv.t + 96.f};
        static std::wstring jvmEdit;
        if (!ui.IsFocused("jvm")) jvmEdit = ToWide(cfg.extraJvm);
        ui.TextField("jvm", jv, jvmEdit, L"-XX:+UseG1GC …");
        if (jvmEdit != ToWide(cfg.extraJvm)) { cfg.extraJvm = ToUtf8(jvmEdit); SaveCfg(); }

        TextStyle oh;
        oh.size = 11.f;
        oh.color = kMuted;
        ui.Text(L"账户切换", Rect{jv.r + 22.f, adv.t + 40.f, adv.r - 22.f, adv.t + 58.f}, oh);
        TextStyle oc;
        oc.size = 11.5f;
        oc.color = kDim;
        ui.Text(ui.Ellipsize(L"左下角账户卡里可切换离线名字", adv.r - 22.f - (jv.r + 22.f), 11.5f, 400),
                Rect{jv.r + 22.f, adv.t + 62.f, adv.r - 22.f, adv.t + 82.f}, oc);
    }
}

// ---------------- 主渲染 ----------------
void App::Render() {
    ui.Begin();
    float W = ui.W(), H = ui.H();
    float pad = 18.f;

    // 顶部标题（按页面）
    Rect content{pad + 232.f + 20.f, pad, W - pad, H - pad};

    // 离线登录浮层打开时，先屏蔽底层交互
    ui.BlockInput(showOffline);

    DrawSidebar(W, H);

    // 页头
    const wchar_t* titles[4] = {L"开始游戏", L"游戏版本", L"模组仓库", L"设置"};
    const wchar_t* subs[4] = {L"选择版本，一键启动你的世界", L"下载与管理 Minecraft 版本",
                              L"从 Modrinth 获取模组，自动放入 mods 目录", L"路径、内存与账户配置"};
    TextStyle tt;
    tt.size = 25.f;
    tt.weight = 600;
    tt.color = kTitle;
    ui.Text(titles[page], Rect{content.l, content.t + 8.f, content.r - 200.f, content.t + 44.f}, tt);
    TextStyle ts;
    ts.size = 12.f;
    ts.color = kDim;
    ui.Text(subs[page], Rect{content.l, content.t + 40.f, content.r - 200.f, content.t + 62.f}, ts);

    switch (page) {
        case PAGE_HOME: DrawHome(content); break;
        case PAGE_VERSIONS: DrawVersions(content); break;
        case PAGE_MODS: DrawMods(content); break;
        case PAGE_SETTINGS: DrawSettings(content); break;
    }

    ui.BlockInput(false);
    if (showOffline) DrawOfflineOverlay(W, H);

    DrawLoginOverlay(W, H);
    DrawWindowControls(W);

    // 任务失败提示
    {
        Job* jobs[4] = {&installJob, &launchJob, &loginJob, &modJob};
        for (int i = 0; i < 4; i++) {
            std::wstring st, de, er;
            float pr = 0;
            bool run = false, fail = false;
            jobs[i]->Read(st, de, pr, run, fail, er);
            if (fail && !er.empty() && er != lastJobError) {
                lastJobError = er;
                Toast(er);
            }
        }
    }

    // toast
    if (!toasts.empty() && ui.Now() - toastTime < 2.6) {
        float a = (float)std::min(1.0, (2.6 - (ui.Now() - toastTime)) / 0.4);
        float tw = ui.TextWidth(toasts, 12.5f, 400) + 48.f;
        Rect t{W / 2.f - tw / 2.f, H - 84.f, W / 2.f + tw / 2.f, H - 44.f};
        ui.PushOpacity(a);
        ui.FillRRect(t, 20.f, ColF(0.08f, 0.10f, 0.16f, 0.92f));
        ui.StrokeRRect(t, 20.f, ColF(1.f, 1.f, 1.f, 0.14f), 1.f);
        TextStyle ttx;
        ttx.size = 12.5f;
        ttx.align = 1;
        ttx.color = kTitle;
        ui.Text(toasts, t, ttx);
        ui.PopOpacity();
    }

    ui.End();
}

// ============================ 窗口 ============================
static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM w, LPARAM l) {
    App& a = g_app;
    switch (msg) {
        case WM_CREATE: {
            if (!a.Init(hwnd)) {
                MessageBoxW(hwnd, L"Direct2D 初始化失败，请更新显卡驱动后重试。", L"PsMC", MB_ICONERROR);
                return -1;
            }
            SetTimer(hwnd, 1, 15, nullptr);
            return 0;
        }
        case WM_TIMER:
            if (w == 1) {
                InvalidateRect(hwnd, nullptr, FALSE);
            }
            return 0;
        case WM_PAINT: {
            PAINTSTRUCT ps;
            BeginPaint(hwnd, &ps);
            a.Render();
            EndPaint(hwnd, &ps);
            return 0;
        }
        case WM_APP + 1:
            InvalidateRect(hwnd, nullptr, FALSE);
            return 0;
        case WM_SIZE: {
            if (w != SIZE_MINIMIZED) a.ui.Resize(LOWORD(l), HIWORD(l));
            return 0;
        }
        case WM_DPICHANGED: {
            UINT dpi = HIWORD(w);
            a.ui.Shutdown();
            HWND hh = hwnd;
            if (!a.ui.Init(hh, dpi)) return 0;
            RECT* r = (RECT*)l;
            SetWindowPos(hwnd, nullptr, r->left, r->top, r->right - r->left, r->bottom - r->top,
                         SWP_NOZORDER | SWP_NOACTIVATE);
            return 0;
        }
        case WM_NCCALCSIZE:
            if (w) return 0;
            break;
        case WM_GETMINMAXINFO: {
            MINMAXINFO* mmi = (MINMAXINFO*)l;
            float s = a.ui.S();
            mmi->ptMinTrackSize.x = (LONG)(1020 * s);
            mmi->ptMinTrackSize.y = (LONG)(660 * s);
            MONITORINFO mi;
            mi.cbSize = sizeof(mi);
            if (GetMonitorInfoW(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), &mi)) {
                mmi->ptMaxPosition.x = mi.rcWork.left - mi.rcMonitor.left;
                mmi->ptMaxPosition.y = mi.rcWork.top - mi.rcMonitor.top;
                mmi->ptMaxSize.x = mi.rcWork.right - mi.rcWork.left;
                mmi->ptMaxSize.y = mi.rcWork.bottom - mi.rcWork.top;
            }
            return 0;
        }
        case WM_NCHITTEST: {
            LRESULT def = DefWindowProcW(hwnd, msg, w, l);
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ScreenToClient(hwnd, &p);
            RECT rc;
            GetClientRect(hwnd, &rc);
            float s = a.ui.S();
            int b = (int)(6 * s);
            if (p.y < b && p.x < b) return HTTOPLEFT;
            if (p.y < b && p.x > rc.right - b) return HTTOPRIGHT;
            if (p.y > rc.bottom - b && p.x < b) return HTBOTTOMLEFT;
            if (p.y > rc.bottom - b && p.x > rc.right - b) return HTBOTTOMRIGHT;
            if (p.y < b) return HTTOP;
            if (p.y > rc.bottom - b) return HTBOTTOM;
            if (p.x < b) return HTLEFT;
            if (p.x > rc.right - b) return HTRIGHT;
            // 拖动区域（顶部，避开窗口控制按钮）
            float dipX = p.x * 96.f / (float)GetDpiForWindow(hwnd);
            float dipY = p.y * 96.f / (float)GetDpiForWindow(hwnd);
            if (dipY < 52.f && dipX < a.ui.W() - 160.f) return HTCAPTION;
            return HTCLIENT;
        }
        case WM_MOUSEMOVE: {
            a.ui.OnMouseMove(GET_X_LPARAM(l), GET_Y_LPARAM(l));
            // 跟踪离开
            TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
            TrackMouseEvent(&tme);
            return 0;
        }
        case WM_CAPTURECHANGED: {
            // 捕获丢失（含我们自己 ReleaseCapture）按“松开”处理。
            // 注意：不能在这里清 pressActive_，否则同一帧内“按下 -> 松开”的正常点击会被吞掉。
            a.ui.OnMouseUp();
            return 0;
        }
        case WM_MOUSELEAVE:
            a.ui.OnMouseMove(-1000, -1000);
            return 0;
        case WM_LBUTTONDOWN: {
            SetCapture(hwnd);
            a.ui.OnMouseDown();
            return 0;
        }
        case WM_LBUTTONUP: {
            ReleaseCapture();
            a.ui.OnMouseUp();
            return 0;
        }
        case WM_MOUSEWHEEL: {
            POINT p{GET_X_LPARAM(l), GET_Y_LPARAM(l)};
            ScreenToClient(hwnd, &p);
            a.ui.OnMouseMove(p.x, p.y);
            a.ui.OnWheel(GET_WHEEL_DELTA_WPARAM(w));
            return 0;
        }
        case WM_CHAR:
            a.ui.OnChar((wchar_t)w);
            return 0;
        case WM_KEYDOWN:
            a.ui.OnKeyDown((int)w);
            return 0;
        case WM_SETCURSOR:
            if (LOWORD(l) == HTCLIENT) {
                SetCursor(a.ui.WantHand() ? LoadCursorW(nullptr, IDC_HAND) : LoadCursorW(nullptr, IDC_ARROW));
                return TRUE;
            }
            break;
        case WM_ERASEBKGND:
            return 1;
        case WM_CLOSE:
            a.SaveCfg();
            DestroyWindow(hwnd);
            return 0;
        case WM_DESTROY:
            KillTimer(hwnd, 1);
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, w, l);
}

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    srand((unsigned)GetTickCount64());

    WNDCLASSEXW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = nullptr;
    wc.lpszClassName = L"PsMCWindow";
    wc.hIcon = LoadIconW(hInst, L"MAINICON");
    RegisterClassExW(&wc);

    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    float s = (float)GetDpiForSystem() / 96.f;
    int w = (int)(1180 * s), h = (int)(760 * s);
    if (w > sw) w = sw;
    if (h > sh) h = sh;
    int x = (sw - w) / 2, y = (sh - h) / 2;

    HWND hwnd = CreateWindowExW(0, L"PsMCWindow", L"PsMC", WS_POPUP | WS_THICKFRAME | WS_MINIMIZEBOX | WS_MAXIMIZEBOX,
                                x, y, w, h, nullptr, nullptr, hInst, nullptr);
    if (!hwnd) return 0;

    BOOL dark = TRUE;
    DwmSetWindowAttribute(hwnd, 20 /*USE_IMMERSIVE_DARK_MODE*/, &dark, sizeof(dark));
    int corner = 2; // DWMWCP_ROUND
    DwmSetWindowAttribute(hwnd, 33 /*WINDOW_CORNER_PREFERENCE*/, &corner, sizeof(corner));

    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    g_app.SaveCfg();
    CoUninitialize();
    return 0;
}
