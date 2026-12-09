#include "mc.h"
#include "net.h"
#include "zip.h"
#include <windows.h>
#include <map>
#include <thread>
#include <chrono>
#include <atomic>
#include <algorithm>

namespace pmc {

static const wchar_t* kBMCL = L"https://bmclapi2.bangbang93.com";
static const wchar_t* kOfficial = L"https://launchermeta.mojang.com";

// ---------------- URL 组装 ----------------
static std::wstring UrlManifest(bool mirror) {
    return mirror ? std::wstring(kBMCL) + L"/mc/game/version_manifest_v2.json"
                  : std::wstring(kOfficial) + L"/mc/game/version_manifest_v2.json";
}
static std::wstring UrlVersionJson(const std::string& id, const std::string& origUrl, bool mirror) {
    if (mirror) return std::wstring(kBMCL) + L"/version/" + ToWide(id) + L"/json";
    return ToWide(origUrl);
}
static std::wstring UrlClient(const std::string& id, const Json& vjson, bool mirror) {
    if (mirror) return std::wstring(kBMCL) + L"/version/" + ToWide(id) + L"/client";
    return ToWide(vjson["downloads"]["client"].S("url"));
}
static std::wstring UrlLib(const std::string& relPath, bool mirror) {
    if (mirror) return std::wstring(kBMCL) + L"/maven/" + ToWide(relPath);
    return L"https://libraries.minecraft.net/" + ToWide(relPath);
}
static std::wstring UrlAsset(const std::string& hash, bool mirror) {
    std::string p = hash.substr(0, 2) + "/" + hash;
    if (mirror) return std::wstring(kBMCL) + L"/assets/" + ToWide(p);
    return L"https://resources.download.minecraft.net/" + ToWide(p);
}
static std::wstring UrlAssetIndex(const std::string& indexId, const Json& vjson, bool mirror) {
    if (mirror) return std::wstring(kBMCL) + L"/assets/indexes/" + ToWide(indexId) + L".json";
    return ToWide(vjson["assetIndex"].S("url"));
}

// ---------------- 路径 ----------------
std::wstring VersionJsonPath(const std::wstring& gameDir, const std::string& id) {
    return JoinPath(JoinPath(JoinPath(gameDir, L"versions"), ToWide(id)), ToWide(id) + L".json");
}
static std::wstring VersionJarPath(const std::wstring& gameDir, const std::string& id) {
    return JoinPath(JoinPath(JoinPath(gameDir, L"versions"), ToWide(id)), ToWide(id) + L".jar");
}
static std::wstring NativesDir(const std::wstring& gameDir, const std::string& id) {
    return JoinPath(JoinPath(JoinPath(gameDir, L"versions"), ToWide(id)), L"natives");
}
static std::wstring LibrariesDir(const std::wstring& gameDir) { return JoinPath(gameDir, L"libraries"); }
static std::wstring AssetsDir(const std::wstring& gameDir) { return JoinPath(gameDir, L"assets"); }

static void RemoveDirRecursive(const std::wstring& p) {
    std::wstring pat = JoinPath(p, L"*");
    WIN32_FIND_DATAW fd;
    HANDLE h = FindFirstFileW(pat.c_str(), &fd);
    if (h != INVALID_HANDLE_VALUE) {
        do {
            if (wcscmp(fd.cFileName, L".") == 0 || wcscmp(fd.cFileName, L"..") == 0) continue;
            std::wstring full = JoinPath(p, fd.cFileName);
            if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY) RemoveDirRecursive(full);
            else DeleteFileW(full.c_str());
        } while (FindNextFileW(h, &fd));
        FindClose(h);
    }
    RemoveDirectoryW(p.c_str());
}

// ---------------- 规则 ----------------
static bool RulesAllow(const Json& rules) {
    if (rules.type != Json::Arr || rules.arr.empty()) return true;
    bool allowed = false;
    for (auto& r : rules.arr) {
        bool match = true;
        const Json& os = r["os"];
        if (os.type == Json::Obj) {
            std::string name = os.S("name");
            if (!name.empty() && name != "windows") match = false;
            std::string arch = os.S("arch");
            if (!arch.empty() && arch != "x86_64" && arch != "amd64") match = false;
        }
        const Json& feat = r["features"];
        if (feat.type == Json::Obj && feat.size() > 0) match = false;  // 需要特殊特性的一律不启用
        if (match) allowed = (r.S("action") != "disallow");
    }
    return allowed;
}

// ---------------- 版本清单 ----------------
std::vector<VersionInfo> FetchVersionList(bool useMirror, std::wstring& err) {
    std::vector<VersionInfo> out;
    HttpResponse r = HttpGet(UrlManifest(useMirror));
    if (!r.ok && useMirror) r = HttpGet(UrlManifest(false));   // 镜像挂了回退官方
    if (!r.ok) { err = r.error.empty() ? L"无法获取版本清单" : r.error; return out; }

    std::string perr;
    Json j = Json::Parse(r.body, &perr);
    const Json& vs = j["versions"];
    if (!vs.IsArr()) { err = L"版本清单格式异常"; return out; }
    out.reserve(vs.size());
    for (auto& v : vs.arr) {
        VersionInfo vi;
        vi.id = v.S("id");
        vi.type = v.S("type", "release");
        vi.releaseTime = v.S("releaseTime");
        vi.url = v.S("url");
        if (!vi.id.empty()) out.push_back(vi);
    }
    // 正式版排在前面（同组内保持时间倒序）
    std::stable_sort(out.begin(), out.end(), [](const VersionInfo& a, const VersionInfo& b) {
        int ra = (a.type == "release") ? 0 : 1;
        int rb = (b.type == "release") ? 0 : 1;
        return ra < rb;
    });
    return out;
}

bool IsInstalled(const std::wstring& gameDir, const std::string& id) {
    return FileExists(VersionJsonPath(gameDir, id)) && FileExists(VersionJarPath(gameDir, id));
}

std::vector<std::string> ListInstalled(const std::wstring& gameDir) {
    std::vector<std::string> out;
    for (auto& d : ListDirs(JoinPath(gameDir, L"versions"))) {
        std::string id = ToUtf8(d);
        if (IsInstalled(gameDir, id)) out.push_back(id);
    }
    // release 优先
    std::sort(out.begin(), out.end(), [](const std::string& a, const std::string& b) {
        auto numeric = [](const std::string& s, int& a1, int& a2, int& a3) {
            a1 = a2 = a3 = 0;
            sscanf_s(s.c_str(), "%d.%d.%d", &a1, &a2, &a3);
        };
        int x1, x2, x3, y1, y2, y3;
        numeric(a, x1, x2, x3);
        numeric(b, y1, y2, y3);
        if (x1 != y1) return x1 > y1;
        if (x2 != y2) return x2 > y2;
        return x3 > y3;
    });
    return out;
}

// ---------------- 下载 ----------------
static bool FetchToFile(const std::wstring& url, const std::wstring& path, uint64_t expectSize,
                        const std::wstring& what, Log& log) {
    if (FileExists(path) && (expectSize == 0 || FileSize(path) == expectSize)) return true;
    for (int attempt = 0; attempt < 2; attempt++) {
        std::wstring err;
        if (HttpDownload(url, path, nullptr, &err)) {
            log.Add(L"[下载] " + what);
            return true;
        }
        if (attempt == 0) {
            log.Add(L"[重试] " + what + L" — " + err);
            Sleep(300);
        } else {
            log.Add(L"[失败] " + what + L" — " + err);
        }
    }
    return false;
}

static bool FetchToFileProg(const std::wstring& url, const std::wstring& path, uint64_t expectSize,
                            const std::wstring& what, Job& job, Log& log, float p0, float p1) {
    if (FileExists(path) && (expectSize == 0 || FileSize(path) == expectSize)) return true;
    for (int attempt = 0; attempt < 2; attempt++) {
        std::wstring err;
        bool ok = HttpDownload(url, path, [&](uint64_t done, uint64_t total) {
            if (job.cancel) return false;
            float f = total ? (float)((double)done / (double)total) : 0.f;
            job.Update(what, p0 + (p1 - p0) * f);
            std::wstring detail = FormatSize(done);
            if (total) detail += L" / " + FormatSize(total);
            job.SetDetail(detail);
            return true;
        }, &err);
        if (ok) {
            log.Add(L"[完成] " + what);
            return true;
        }
        if (job.cancel) return false;
        if (attempt == 0) { log.Add(L"[重试] " + what + L" — " + err); Sleep(300); }
        else { log.Add(L"[失败] " + what + L" — " + err); return false; }
    }
    return false;
}

// ---------------- 加载并合并版本 JSON（支持 inheritsFrom）----------------
static void SetKey(Json& obj, const std::string& k, const Json& v) {
    for (auto& p : obj.obj) if (p.first == k) { p.second = v; return; }
    obj.obj.push_back({k, v});
}

static bool LoadVersionMerged(const std::wstring& gameDir, const std::string& id, Json& out,
                              std::wstring& err, int depth = 0) {
    if (depth > 4) { err = L"版本继承层级过深"; return false; }
    std::string data;
    if (!ReadFileAll(VersionJsonPath(gameDir, id), data)) {
        err = L"未找到版本 JSON: " + ToWide(id);
        return false;
    }
    std::string perr;
    Json v = Json::Parse(data, &perr);
    if (!v.IsObj()) { err = L"版本 JSON 解析失败"; return false; }

    std::string parentId = v.S("inheritsFrom");
    if (parentId.empty()) { out = v; return true; }

    Json parent;
    if (!LoadVersionMerged(gameDir, parentId, parent, err, depth + 1)) return false;
    out = parent;
    for (auto& p : v.obj) {
        if (p.first == "libraries") continue;
        if (p.first == "inheritsFrom") continue;
        SetKey(out, p.first, p.second);
    }
    // libraries 合并（子版本在前，优先使用）
    Json libs;
    libs.type = Json::Arr;
    for (auto& l : v["libraries"].arr) libs.arr.push_back(l);
    for (auto& l : parent["libraries"].arr) libs.arr.push_back(l);
    SetKey(out, "libraries", libs);
    return true;
}

// ---------------- 安装 ----------------
namespace {
struct AssetTask { std::string hash; uint64_t size; };

struct LibTask {
    std::string relPath;
    std::wstring url;
    uint64_t size = 0;
    bool natives = false;
    std::wstring nativeJarUrl;
};

bool CollectLibs(const Json& vjson, std::vector<LibTask>& libs, std::vector<std::wstring>& cpPaths,
                 bool mirror, Log& log) {
    for (auto& lib : vjson["libraries"].arr) {
        if (!RulesAllow(lib["rules"])) continue;
        std::string name = lib.S("name");
        const Json& art = lib["downloads"]["artifact"];
        if (art.IsObj() && art.Has("path")) {
            std::string rel = art.S("path");
            if (!rel.empty()) {
                LibTask t;
                t.relPath = rel;
                t.size = (uint64_t)art.N("size", 0);
                t.url = UrlLib(rel, mirror);
                t.natives = rel.find("natives-windows") != std::string::npos;
                libs.push_back(t);
                cpPaths.push_back(ToWide(rel));
            }
        }
        // 旧式 natives 分类器
        const Json& nat = lib["natives"];
        if (nat.IsObj()) {
            std::string key = nat.S("windows");
            if (!key.empty()) {
                key = ReplaceAll(key, "${arch}", "64");
                const Json& cls = lib["downloads"]["classifiers"][key.c_str()];
                if (cls.IsObj() && cls.Has("path")) {
                    LibTask t;
                    t.relPath = cls.S("path");
                    t.size = (uint64_t)cls.N("size", 0);
                    t.url = UrlLib(t.relPath, mirror);
                    t.natives = true;
                    t.nativeJarUrl = t.url;
                    libs.push_back(t);
                    log.Add(L"[native] " + ToWide(name));
                }
            }
        }
    }
    return true;
}
} // namespace

bool InstallVersion(const std::string& id, const std::wstring& gameDir, bool useMirror, Job& job, Log& log) {
    try {
        job.Start(L"获取版本清单");
        log.Add(L"开始安装 " + ToWide(id));

        std::wstring err;
        std::vector<VersionInfo> list = FetchVersionList(useMirror, err);
        if (list.empty()) { job.Fail(err); return false; }
        std::string origUrl;
        for (auto& v : list) if (v.id == id) { origUrl = v.url; break; }

        MakeDirs(JoinPath(gameDir, L"versions"));
        MakeDirs(LibrariesDir(gameDir));
        MakeDirs(AssetsDir(gameDir));
        MakeDirs(JoinPath(AssetsDir(gameDir), L"indexes"));
        MakeDirs(JoinPath(AssetsDir(gameDir), L"objects"));
        if (!MakeDirs(JoinPath(JoinPath(gameDir, L"versions"), ToWide(id)))) {
            job.Fail(L"无法创建版本目录"); return false;
        }

        // 1) 版本 JSON
        job.Update(L"下载版本 JSON", 0.02f);
        if (!FetchToFileProg(UrlVersionJson(id, origUrl, useMirror), VersionJsonPath(gameDir, id), 0,
                             L"版本 JSON", job, log, 0.01f, 0.05f)) {
            job.Fail(L"版本 JSON 下载失败"); return false;
        }

        std::string raw;
        ReadFileAll(VersionJsonPath(gameDir, id), raw);
        std::string perr;
        Json vjson = Json::Parse(raw, &perr);
        if (!vjson.IsObj()) { job.Fail(L"版本 JSON 解析失败"); return false; }

        // 2) client jar
        job.Update(L"下载游戏本体", 0.06f);
        uint64_t jarSize = (uint64_t)vjson["downloads"]["client"].N("size", 0);
        if (!FetchToFileProg(UrlClient(id, vjson, useMirror), VersionJarPath(gameDir, id), jarSize,
                             L"游戏客户端 (" + FormatSize(jarSize) + L")", job, log, 0.05f, 0.20f)) {
            job.Fail(L"客户端下载失败"); return false;
        }
        if (job.cancel) { job.Fail(L"已取消"); return false; }

        // 3) libraries
        std::vector<LibTask> libs;
        std::vector<std::wstring> cpPaths;
        CollectLibs(vjson, libs, cpPaths, useMirror, log);
        job.Update(L"下载依赖库", 0.22f);
        size_t libDone = 0;
        for (auto& t : libs) {
            if (job.cancel) { job.Fail(L"已取消"); return false; }
            std::wstring p = JoinPath(LibrariesDir(gameDir), ToWide(ReplaceAll(t.relPath, "/", "\\")));
            std::string fn = t.relPath.substr(t.relPath.find_last_of('/') == std::string::npos ? 0 : t.relPath.find_last_of('/') + 1);
            FetchToFile(t.url, p, t.size, L"库 " + ToWide(fn), log);
            libDone++;
            job.Update(L"下载依赖库", 0.20f + 0.15f * (float)libDone / (float)(libs.empty() ? 1 : libs.size()));
            job.SetDetail(FormatW(L"%d / %d", (int)libDone, (int)libs.size()));
        }

        // 4) natives 解压
        if (!job.cancel) {
            job.Update(L"解压本地库", 0.36f);
            std::wstring nd = NativesDir(gameDir, id);
            RemoveDirRecursive(nd);
            MakeDirs(nd);
            for (auto& t : libs) {
                if (!t.natives) continue;
                std::wstring p = JoinPath(LibrariesDir(gameDir), ToWide(ReplaceAll(t.relPath, "/", "\\")));
                std::string zerr;
                if (!ZipExtract(p, nd, L".dll", nullptr, &zerr))
                    log.Add(L"[警告] natives 解压失败: " + ToWide(zerr));
            }
        }

        // 5) 资源索引 + 资源对象
        std::string indexId = vjson["assetIndex"].S("id");
        if (indexId.empty()) indexId = vjson.S("assets", "legacy");
        uint64_t indexSize = (uint64_t)vjson["assetIndex"].N("size", 0);
        if (!job.cancel) {
            job.Update(L"下载资源索引", 0.38f);
            std::wstring idxPath = JoinPath(JoinPath(AssetsDir(gameDir), L"indexes"), ToWide(indexId) + L".json");
            if (!FetchToFileProg(UrlAssetIndex(indexId, vjson, useMirror), idxPath, indexSize,
                                 L"资源索引 " + ToWide(indexId), job, log, 0.37f, 0.40f)) {
                log.Add(L"[警告] 资源索引下载失败，跳过资源下载");
            }
        }

        std::vector<AssetTask> assets;
        if (!job.cancel) {
            std::string idxRaw;
            std::wstring idxPath = JoinPath(JoinPath(AssetsDir(gameDir), L"indexes"), ToWide(indexId) + L".json");
            if (ReadFileAll(idxPath, idxRaw)) {
                Json idx = Json::Parse(idxRaw);
                const Json& objs = idx["objects"];
                assets.reserve(objs.size());
                for (auto& p : objs.obj) {
                    const Json& o = p.second;
                    AssetTask a;
                    a.hash = o.S("hash");
                    a.size = (uint64_t)o.N("size", 0);
                    if (!a.hash.empty()) assets.push_back(a);
                }
            }
        }

        if (!assets.empty()) {
            job.Update(L"下载游戏资源", 0.40f);
            std::atomic<size_t> cursor{0};
            std::atomic<size_t> done{0};
            std::atomic<bool> failed{false};
            std::wstring firstErr;
            std::mutex errM;

            unsigned hw = std::thread::hardware_concurrency();
            int nThreads = (int)std::max(4u, std::min(12u, hw ? hw : 6u));
            std::vector<std::thread> pool;
            std::wstring objDir = JoinPath(AssetsDir(gameDir), L"objects");
            for (int i = 0; i < nThreads; i++) {
                pool.emplace_back([&]() {
                    for (;;) {
                        if (job.cancel || failed) return;
                        size_t k = cursor++;
                        if (k >= assets.size()) return;
                        const AssetTask& a = assets[k];
                        std::wstring sub = ToWide(a.hash.substr(0, 2));
                        std::wstring p = JoinPath(JoinPath(objDir, sub), ToWide(a.hash));
                        if (FileExists(p) && FileSize(p) == a.size) {
                            done++;
                            continue;
                        }
                        std::wstring e;
                        if (!HttpDownload(UrlAsset(a.hash, useMirror), p, nullptr, &e)) {
                            std::lock_guard<std::mutex> lk(errM);
                            if (firstErr.empty()) firstErr = e;
                            failed = true;
                            return;
                        }
                        done++;
                    }
                });
            }
            for (;;) {
                std::this_thread::sleep_for(std::chrono::milliseconds(120));
                size_t d = done.load();
                job.Update(L"下载游戏资源", 0.40f + 0.58f * (float)d / (float)assets.size());
                job.SetDetail(FormatW(L"%d / %d 个文件", (int)d, (int)assets.size()));
                if (d >= assets.size() || failed || job.cancel) break;
            }
            for (auto& t : pool) t.join();
            if (failed && !job.cancel) {
                log.Add(L"[警告] 部分资源下载失败: " + firstErr);
            }
        }

        // 6) log4j 配置
        const Json& logging = vjson["logging"]["client"];
        if (logging.IsObj()) {
            std::string lid = logging["file"].S("id");
            std::string lurl = logging["file"].S("url");
            if (!lid.empty() && !lurl.empty()) {
                std::wstring p = JoinPath(JoinPath(AssetsDir(gameDir), L"log_configs"), ToWide(lid));
                FetchToFile(ToWide(lurl), p, 0, L"日志配置", log);
            }
        }

        if (job.cancel) { job.Fail(L"已取消"); return false; }

        job.Update(L"安装完成", 1.f);
        job.Done();
        log.Add(L"[完成] " + ToWide(id) + L" 安装完成");
        return true;
    } catch (const std::exception& e) {
        job.Fail(L"安装异常: " + ToWide(e.what()));
        return false;
    }
}

// ---------------- Java ----------------
int ParseJavaMajor(const std::wstring& ver) {
    if (ver.empty()) return 0;
    int a = 0, b = 0;
    if (swscanf_s(ver.c_str(), L"%d.%d", &a, &b) < 1) return 0;
    if (a == 1) return b;
    return a;
}

std::wstring RunAndCapture(const std::wstring& cmdline, const std::wstring& cwd) {
    SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
    HANDLE rPipe = nullptr, wPipe = nullptr;
    if (!CreatePipe(&rPipe, &wPipe, &sa, 0)) return L"";
    SetHandleInformation(rPipe, HANDLE_FLAG_INHERIT, 0);

    STARTUPINFOW si;
    ZeroMemory(&si, sizeof(si));
    si.cb = sizeof(si);
    si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
    si.wShowWindow = SW_HIDE;
    si.hStdOutput = wPipe;
    si.hStdError = wPipe;
    si.hStdInput = nullptr;

    PROCESS_INFORMATION pi;
    ZeroMemory(&pi, sizeof(pi));
    std::wstring cmd = cmdline;
    BOOL ok = CreateProcessW(nullptr, &cmd[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                             nullptr, cwd.empty() ? nullptr : cwd.c_str(), &si, &pi);
    CloseHandle(wPipe);
    if (!ok) { CloseHandle(rPipe); return L""; }

    std::string out;
    char buf[4096];
    DWORD got = 0;
    while (ReadFile(rPipe, buf, sizeof(buf) - 1, &got, nullptr) && got > 0) {
        buf[got] = 0;
        out += buf;
    }
    WaitForSingleObject(pi.hProcess, 5000);
    CloseHandle(pi.hProcess);
    CloseHandle(pi.hThread);
    CloseHandle(rPipe);
    return ToWide(out);
}

static std::wstring ExeUnder(const std::wstring& dir) {
    std::wstring p = JoinPath(JoinPath(dir, L"bin"), L"java.exe");
    return FileExists(p) ? p : L"";
}

std::wstring FindJava(int* majorOut) {
    std::vector<std::wstring> cands;

    wchar_t buf[MAX_PATH * 2];
    DWORD n = SearchPathW(nullptr, L"java.exe", nullptr, MAX_PATH * 2, buf, nullptr);
    if (n > 0 && n < MAX_PATH * 2) cands.push_back(buf);

    std::vector<std::wstring> roots;
    auto envPath = [](const wchar_t* name) {
        wchar_t b[MAX_PATH * 2];
        DWORD m = GetEnvironmentVariableW(name, b, MAX_PATH * 2);
        return m > 0 ? std::wstring(b, m) : std::wstring();
    };
    std::wstring pf = envPath(L"ProgramFiles");
    std::wstring pf86 = envPath(L"ProgramFiles(x86)");
    std::wstring local = envPath(L"LOCALAPPDATA");
    if (!pf.empty()) {
        roots.push_back(JoinPath(pf, L"Java"));
        roots.push_back(JoinPath(pf, L"Eclipse Adoptium"));
        roots.push_back(JoinPath(pf, L"Microsoft"));
        roots.push_back(JoinPath(pf, L"Zulu"));
        roots.push_back(JoinPath(pf, L"BellSoft"));
        roots.push_back(JoinPath(pf, L"Amazon Corretto"));
    }
    if (!pf86.empty()) roots.push_back(JoinPath(pf86, L"Java"));
    if (!local.empty()) roots.push_back(JoinPath(local, L"Programs"));

    // 常见自定义目录（含 盘符根目录下的 JDK 目录）
    for (wchar_t drive = L'C'; drive <= L'F'; drive++) {
        std::wstring base = std::wstring(1, drive) + L":\\";
        if (!DirExists(base)) continue;
        for (auto& d : ListDirs(base)) {
            if (d.size() > 3 && (d.find(L"jdk") != std::wstring::npos || d.find(L"JDK") != std::wstring::npos ||
                                 d.find(L"java") != std::wstring::npos))
                roots.push_back(JoinPath(base, d));
        }
    }

    for (auto& r : roots) {
        if (r.empty() || !DirExists(r)) continue;
        std::wstring direct = ExeUnder(r);
        if (!direct.empty()) cands.push_back(direct);
        for (auto& sub : ListDirs(r)) {
            std::wstring p = ExeUnder(JoinPath(r, sub));
            if (!p.empty()) cands.push_back(p);
        }
    }

    int bestMajor = 0;
    std::wstring best;
    for (auto& c : cands) {
        std::wstring out = RunAndCapture(L"\"" + c + L"\" -version");
        size_t q1 = out.find(L'"');
        if (q1 == std::wstring::npos) continue;
        size_t q2 = out.find(L'"', q1 + 1);
        if (q2 == std::wstring::npos) continue;
        int major = ParseJavaMajor(out.substr(q1 + 1, q2 - q1 - 1));
        if (major > bestMajor) { bestMajor = major; best = c; }
    }
    if (majorOut) *majorOut = bestMajor;
    return best;
}

// ---------------- 启动 ----------------
static std::wstring QuoteArg(const std::wstring& a) {
    if (a.empty()) return L"\"\"";
    if (a.find_first_of(L" \t\"") == std::wstring::npos) return a;
    std::wstring r = L"\"";
    for (wchar_t c : a) {
        if (c == L'"') r += L'\\';
        r += c;
    }
    r += L'"';
    return r;
}

static std::string MapVars(const std::string& s, const std::map<std::string, std::string>& vars) {
    std::string out = s;
    for (auto& kv : vars) out = ReplaceAll(out, "${" + kv.first + "}", kv.second);
    // 清掉剩余的占位符
    for (;;) {
        size_t a = out.find("${");
        if (a == std::string::npos) break;
        size_t b = out.find('}', a);
        if (b == std::string::npos) break;
        out.erase(a, b - a + 1);
    }
    return out;
}

static std::string OfflineUuid(const std::string& name) {
    std::string h = Md5Hex("OfflinePlayer:" + name);
    // 版本 3、变体 RFC4122
    h[12] = '3';
    int v = (int)strtol(h.substr(16, 1).c_str(), nullptr, 16);
    v = (v & 0x3) | 0x8;
    h[16] = "0123456789abcdef"[v];
    return h.substr(0, 8) + "-" + h.substr(8, 4) + "-" + h.substr(12, 4) + "-" +
           h.substr(16, 4) + "-" + h.substr(20, 12);
}

bool LaunchGame(const std::string& id, const std::wstring& gameDir, const McAccount& account,
                int ramMB, const std::wstring& javaPath, const std::string& extraJvm,
                bool useMirror, Job& job, Log& log) {
    try {
        job.Start(L"准备启动");
        std::wstring err;
        Json vjson;
        if (!LoadVersionMerged(gameDir, id, vjson, err)) { job.Fail(err); return false; }

        std::wstring javaExe = javaPath;
        int javaMajor = 0;
        if (javaExe.empty() || !FileExists(javaExe)) {
            job.Update(L"检测 Java", -1.f);
            javaExe = FindJava(&javaMajor);
        }
        if (javaExe.empty()) {
            job.Fail(L"未找到 Java 运行环境，请在设置中指定 java.exe");
            log.Add(L"[错误] 未找到 Java");
            return false;
        }
        log.Add(L"[Java] " + javaExe + FormatW(L" (major %d)", javaMajor));

        int need = (int)vjson["javaVersion"]["majorVersion"].N("0", 0);
        if (need > 0 && javaMajor > 0 && javaMajor < need)
            log.Add(FormatW(L"[警告] 该版本建议 Java %d，当前为 %d", need, javaMajor));

        // 依赖库
        std::vector<LibTask> libs;
        std::vector<std::wstring> cpPaths;
        CollectLibs(vjson, libs, cpPaths, useMirror, log);
        std::wstring cp = VersionJarPath(gameDir, id);
        for (auto& p : cpPaths) cp += L";" + JoinPath(LibrariesDir(gameDir), p);

        std::string indexId = vjson["assetIndex"].S("id");
        if (indexId.empty()) indexId = vjson.S("assets", "legacy");

        std::map<std::string, std::string> vars;
        vars["natives_directory"] = ToUtf8(NativesDir(gameDir, id));
        vars["launcher_name"] = "PsMC";
        vars["launcher_version"] = "1.0.0";
        vars["classpath"] = ToUtf8(cp);
        vars["classpath_separator"] = ";";
        vars["library_directory"] = ToUtf8(LibrariesDir(gameDir));
        vars["version_name"] = id;
        vars["version_type"] = vjson.S("type", "release");
        vars["game_directory"] = ToUtf8(gameDir);
        vars["assets_root"] = ToUtf8(AssetsDir(gameDir));
        vars["assets_index_name"] = indexId;
        vars["auth_player_name"] = account.name;
        vars["auth_uuid"] = account.uuid.empty() ? OfflineUuid(account.name) : account.uuid;
        vars["auth_access_token"] = account.accessToken.empty() ? "0" : account.accessToken;
        vars["auth_session"] = account.accessToken.empty() ? "0" : ("token:" + account.accessToken);
        vars["clientid"] = "PsMC";
        vars["auth_xuid"] = "0";
        vars["user_type"] = account.userType.empty() ? "legacy" : account.userType;
        vars["user_properties"] = "{}";
        vars["resolution_width"] = "854";
        vars["resolution_height"] = "480";
        vars["quickPlayPath"] = "";
        vars["quickPlaySingleplayer"] = "";
        vars["quickPlayMultiplayer"] = "";
        vars["quickPlayRealms"] = "";

        std::vector<std::wstring> jvmArgs;
        jvmArgs.push_back(FormatW(L"-Xmx%dm", ramMB));
        jvmArgs.push_back(L"-Xms512m");
        jvmArgs.push_back(L"-Dfile.encoding=UTF-8");
        jvmArgs.push_back(L"-Dstdout.encoding=UTF-8");
        jvmArgs.push_back(L"-Dstderr.encoding=UTF-8");
        jvmArgs.push_back(L"-Dminecraft.launcher.brand=PsMC");
        jvmArgs.push_back(L"-Dminecraft.launcher.version=1.0.0");

        if (!extraJvm.empty()) {
            for (auto& a : Split(extraJvm, ' ')) {
                std::string t = Trim(a);
                if (!t.empty()) jvmArgs.push_back(ToWide(t));
            }
        }

        // log4j 配置
        const Json& logging = vjson["logging"]["client"];
        if (logging.IsObj()) {
            std::string lid = logging["file"].S("id");
            std::string arg = logging.S("argument");
            if (!lid.empty() && !arg.empty()) {
                std::wstring p = JoinPath(JoinPath(AssetsDir(gameDir), L"log_configs"), ToWide(lid));
                if (FileExists(p)) {
                    std::string a2 = ReplaceAll(arg, "${path}", ToUtf8(p));
                    jvmArgs.push_back(ToWide(a2));
                }
            }
        }

        std::vector<std::wstring> gameArgs;
        const Json& mArgs = vjson["arguments"]["game"];
        const std::string legacyArgs = vjson.S("minecraftArguments");
        if (!legacyArgs.empty()) {
            for (auto& a : Split(legacyArgs, ' '))
                if (!Trim(a).empty()) gameArgs.push_back(ToWide(MapVars(Trim(a), vars)));
            jvmArgs.push_back(L"-Djava.library.path=" + NativesDir(gameDir, id));
            jvmArgs.push_back(L"-cp");
            jvmArgs.push_back(cp);
        } else if (mArgs.IsArr()) {
            for (auto& a : mArgs.arr) {
                if (a.type == Json::Str) {
                    gameArgs.push_back(ToWide(MapVars(a.str, vars)));
                } else if (a.IsObj() && RulesAllow(a["rules"])) {
                    for (auto& v : a["value"].arr) gameArgs.push_back(ToWide(MapVars(v.AsStr(), vars)));
                }
            }
            const Json& jArgs = vjson["arguments"]["jvm"];
            if (jArgs.IsArr()) {
                for (auto& a : jArgs.arr) {
                    if (a.type == Json::Str) jvmArgs.push_back(ToWide(MapVars(a.str, vars)));
                    else if (a.IsObj() && RulesAllow(a["rules"]))
                        for (auto& v : a["value"].arr) jvmArgs.push_back(ToWide(MapVars(v.AsStr(), vars)));
                }
            }
        }

        std::wstring mainClass = ToWide(vjson.S("mainClass"));

        std::wstring cmd = L"\"" + javaExe + L"\"";
        for (auto& a : jvmArgs) cmd += L" " + QuoteArg(a);
        cmd += L" " + mainClass;
        for (auto& a : gameArgs) cmd += L" " + QuoteArg(a);

        log.Add(L"[启动] " + ToWide(id) + L" / " + ToWide(account.name));

        if (GetEnvironmentVariableW(L"PSMC_DRYRUN", nullptr, 0) > 0) {
            log.Add(L"[命令行] " + cmd);
            job.Update(L"dry-run 完成", 1.f);
            job.Done();
            return true;
        }
        job.Update(L"启动游戏", -1.f);

        // 管道捕获输出
        SECURITY_ATTRIBUTES sa{sizeof(sa), nullptr, TRUE};
        HANDLE rPipe = nullptr, wPipe = nullptr;
        if (!CreatePipe(&rPipe, &wPipe, &sa, 0)) { job.Fail(L"创建管道失败"); return false; }
        SetHandleInformation(rPipe, HANDLE_FLAG_INHERIT, 0);

        STARTUPINFOW si;
        ZeroMemory(&si, sizeof(si));
        si.cb = sizeof(si);
        si.dwFlags = STARTF_USESTDHANDLES | STARTF_USESHOWWINDOW;
        si.wShowWindow = SW_HIDE;
        si.hStdOutput = wPipe;
        si.hStdError = wPipe;

        PROCESS_INFORMATION pi;
        ZeroMemory(&pi, sizeof(pi));
        std::wstring cmdBuf = cmd;
        if (!CreateProcessW(nullptr, &cmdBuf[0], nullptr, nullptr, TRUE, CREATE_NO_WINDOW,
                            nullptr, gameDir.c_str(), &si, &pi)) {
            CloseHandle(wPipe); CloseHandle(rPipe);
            job.Fail(FormatW(L"启动失败，错误码 %d", (int)GetLastError()));
            return false;
        }
        CloseHandle(wPipe);

        std::atomic<bool> running{true};
        std::thread reader([&]() {
            char buf[4096];
            DWORD got = 0;
            std::string lineBuf;
            while (running && ReadFile(rPipe, buf, sizeof(buf) - 1, &got, nullptr) && got > 0) {
                buf[got] = 0;
                lineBuf += buf;
                size_t pos;
                while ((pos = lineBuf.find('\n')) != std::string::npos) {
                    std::string one = Trim(lineBuf.substr(0, pos));
                    lineBuf.erase(0, pos + 1);
                    if (!one.empty()) log.Add(ToWide(one));
                }
            }
        });

        job.Update(L"游戏运行中", -1.f);
        job.SetDetail(L"点击停止可结束进程");
        bool killed = false;
        for (;;) {
            DWORD w = WaitForSingleObject(pi.hProcess, 200);
            if (w == WAIT_OBJECT_0) break;
            if (job.cancel) {
                TerminateProcess(pi.hProcess, 0);
                killed = true;
                break;
            }
        }
        running = false;
        CancelSynchronousIo(reader.native_handle());
        CloseHandle(rPipe);
        if (reader.joinable()) reader.join();
        CloseHandle(pi.hThread);
        CloseHandle(pi.hProcess);
        log.Add(killed ? L"[结束] 已手动停止" : L"[结束] 游戏进程退出");
        job.Done();
        return true;
    } catch (const std::exception& e) {
        job.Fail(L"启动异常: " + ToWide(e.what()));
        return false;
    }
}

} // namespace pmc
