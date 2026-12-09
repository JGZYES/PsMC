// mc.h —— Minecraft 版本清单 / 安装 / 启动
#pragma once
#include "json.h"
#include "util.h"
#include "auth.h"
#include <string>
#include <vector>

namespace pmc {

struct VersionInfo {
    std::string id;
    std::string type;         // release / snapshot / old_beta / old_alpha
    std::string releaseTime;  // ISO8601
    std::string url;
};

struct Settings {
    std::wstring gameDir;
    std::wstring javaPath;      // 空=自动探测
    std::string  player = "Steve";
    std::string  version;       // 当前选择版本
    int          ramMB = 4096;
    std::string  extraJvm;
    bool         useMirror = true;   // BMCLAPI 国内镜像
    std::string  loader = "fabric";
};

std::vector<VersionInfo> FetchVersionList(bool useMirror, std::wstring& err);

// 离线账户 UUID：md5("OfflinePlayer:<名字>")，按 RFC4122 置版本 3 与变体位
std::string OfflineUuidOf(const std::string& name);
std::wstring VersionJsonPath(const std::wstring& gameDir, const std::string& id);
bool IsInstalled(const std::wstring& gameDir, const std::string& id);
std::vector<std::string> ListInstalled(const std::wstring& gameDir);

// 下载完整版本（client + libraries + assets + natives）
bool InstallVersion(const std::string& id, const std::wstring& gameDir, bool useMirror, Job& job, Log& log);

// 启动游戏（阻塞直到进程退出）
bool LaunchGame(const std::string& id, const std::wstring& gameDir, const McAccount& account,
                int ramMB, const std::wstring& javaPath, const std::string& extraJvm,
                bool useMirror, Job& job, Log& log);

std::wstring FindJava(int* majorOut);
int ParseJavaMajor(const std::wstring& version);
std::wstring RunAndCapture(const std::wstring& cmdline, const std::wstring& cwd = L"");

} // namespace pmc
