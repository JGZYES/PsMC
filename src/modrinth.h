// modrinth.h —— Modrinth 模组搜索与下载
#pragma once
#include "util.h"
#include <string>
#include <vector>

namespace pmc {

struct ModHit {
    std::string projectId;
    std::string slug;
    std::string title;
    std::string description;
    std::string author;
    uint64_t downloads = 0;
    std::string versionLabel;   // 最近版本号
};

bool ModSearch(const std::string& query, const std::string& mcVersion, const std::string& loader,
               std::vector<ModHit>& out, std::wstring& err);

// 下载 mods 目录，返回保存的文件名
bool ModDownload(const std::string& projectId, const std::string& mcVersion, const std::string& loader,
                 const std::wstring& modsDir, Job& job, Log& log, std::wstring& outFile);

} // namespace pmc
