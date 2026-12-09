#include "modrinth.h"
#include "json.h"
#include "net.h"
#include <algorithm>

namespace pmc {

static const wchar_t* kApi = L"https://api.modrinth.com/v2";

static std::string BuildFacets(const std::string& mcVersion, const std::string& loader) {
    std::string f = "[[\"project_type:mod\"]";
    if (!mcVersion.empty()) f += ",[\"versions:" + mcVersion + "\"]";
    if (!loader.empty() && loader != "any") f += ",[\"categories:" + loader + "\"]";
    f += "]";
    return f;
}

bool ModSearch(const std::string& query, const std::string& mcVersion, const std::string& loader,
               std::vector<ModHit>& out, std::wstring& err) {
    out.clear();
    std::string url = ToUtf8(kApi) + "/search?limit=20&index=relevance";
    url += "&query=" + UrlEncode(query);
    url += "&facets=" + UrlEncode(BuildFacets(mcVersion, loader));
    url += "&client_side=true";

    HttpResponse r = HttpGet(ToWide(url), L"User-Agent: PsMC/1.0\r\n");
    if (!r.ok) { err = r.error.empty() ? L"搜索失败" : r.error; return false; }

    Json j = Json::Parse(r.body);
    const Json& hits = j["hits"];
    if (!hits.IsArr()) { err = L"返回数据异常"; return false; }
    for (auto& h : hits.arr) {
        ModHit m;
        m.projectId = h.S("project_id");
        m.slug = h.S("slug");
        m.title = h.S("title");
        m.description = h.S("description");
        m.author = h.S("author");
        m.downloads = (uint64_t)h.N("downloads", 0);
        const Json& vers = h["versions"];
        if (vers.IsArr() && vers.size() > 0) m.versionLabel = vers[vers.size() - 1].AsStr();
        if (!m.projectId.empty()) out.push_back(m);
    }
    return true;
}

bool ModDownload(const std::string& projectId, const std::string& mcVersion, const std::string& loader,
                 const std::wstring& modsDir, Job& job, Log& log, std::wstring& outFile) {
    job.Start(L"查询模组文件");
    std::string url = ToUtf8(kApi) + "/project/" + UrlEncode(projectId) + "/version";
    std::string q;
    if (!mcVersion.empty()) q += "game_versions=" + UrlEncode("[\"" + mcVersion + "\"]");
    if (!loader.empty() && loader != "any") {
        if (!q.empty()) q += "&";
        q += "loaders=" + UrlEncode("[\"" + loader + "\"]");
    }
    if (!q.empty()) url += "?" + q;

    HttpResponse r = HttpGet(ToWide(url), L"User-Agent: PsMC/1.0\r\n");
    if (!r.ok) { job.Fail(L"获取模组版本失败"); return false; }

    Json arr = Json::Parse(r.body);
    if (!arr.IsArr() || arr.size() == 0) {
        job.Fail(mcVersion.empty() ? L"该模组没有可用文件"
                                   : (L"该模组没有适配 Minecraft " + ToWide(mcVersion) + L" 的文件"));
        return false;
    }

    std::string fileUrl, fileName;
    for (auto& v : arr.arr) {
        const Json& files = v["files"];
        for (auto& f : files.arr) {
            if (f.B("primary")) {
                fileUrl = f.S("url");
                fileName = f.S("filename");
                break;
            }
        }
        if (fileUrl.empty() && files.IsArr() && files.size() > 0) {
            fileUrl = files[0].S("url");
            fileName = files[0].S("filename");
        }
        if (!fileUrl.empty()) break;
    }
    if (fileUrl.empty()) { job.Fail(L"找不到可下载文件"); return false; }

    MakeDirs(modsDir);
    std::wstring dst = JoinPath(modsDir, ToWide(fileName));
    job.Update(L"下载模组", 0.1f);
    std::wstring err;
    bool ok = HttpDownload(ToWide(fileUrl), dst, [&](uint64_t done, uint64_t total) {
        if (job.cancel) return false;
        float f = total ? (float)((double)done / (double)total) : 0.f;
        job.Update(L"下载模组 " + ToWide(fileName), 0.1f + 0.9f * f);
        std::wstring d = FormatSize(done);
        if (total) d += L" / " + FormatSize(total);
        job.SetDetail(d);
        return true;
    }, &err);
    if (!ok) { job.Fail(err); log.Add(L"[失败] 模组下载: " + err); return false; }

    outFile = ToWide(fileName);
    job.Done();
    log.Add(L"[模组] 已保存 " + ToWide(fileName));
    return true;
}

} // namespace pmc
