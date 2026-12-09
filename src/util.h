// util.h —— 基础工具：字符串、路径、文件、日志、任务进度
#pragma once
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <string>
#include <vector>
#include <deque>
#include <mutex>
#include <atomic>
#include <functional>
#include <cstdint>

namespace pmc {

// ---------- 字符串 ----------
std::wstring ToWide(const std::string& s);      // UTF-8 -> UTF-16
std::string  ToUtf8(const std::wstring& s);     // UTF-16 -> UTF-8
std::string  Trim(const std::string& s);
std::wstring TrimW(const std::wstring& s);
std::string  Lower(std::string s);
bool         StartsWith(const std::string& s, const std::string& p);
bool         EndsWith(const std::string& s, const std::string& p);
std::string  ReplaceAll(std::string s, const std::string& from, const std::string& to);
std::vector<std::string> Split(const std::string& s, char sep);
std::wstring ReplaceAllW(std::wstring s, const std::wstring& from, const std::wstring& to);

std::wstring FormatSize(uint64_t bytes);
std::wstring FormatCount(uint64_t n);
std::wstring FormatW(const wchar_t* fmt, ...);

std::string  Md5Hex(const std::string& data);
std::string  UrlEncode(const std::string& s);
std::string  RandomHex(size_t bytes);

// ---------- 路径 / 文件 ----------
std::wstring ExeDir();
std::wstring JoinPath(const std::wstring& a, const std::wstring& b);
std::wstring FileNameOf(const std::wstring& path);
std::wstring DirNameOf(const std::wstring& path);
bool  FileExists(const std::wstring& p);
bool  DirExists(const std::wstring& p);
uint64_t FileSize(const std::wstring& p);
bool  MakeDirs(const std::wstring& p);
bool  ReadFileAll(const std::wstring& p, std::string& out);
bool  WriteFileAll(const std::wstring& p, const std::string& data);
bool  RemoveFile2(const std::wstring& p);
std::vector<std::wstring> ListDirs(const std::wstring& p);

// 简易 key=value 配置
class Config {
public:
    bool Load(const std::wstring& path);
    bool Save(const std::wstring& path) const;
    std::wstring Get(const std::string& k, const std::wstring& def = L"") const;
    void Set(const std::string& k, const std::wstring& v);
private:
    std::vector<std::pair<std::string, std::wstring>> kv_;
};

// ---------- 日志（环形缓冲，线程安全）----------
class Log {
public:
    void Add(const std::wstring& line);
    void Clear();
    std::vector<std::wstring> Snapshot(size_t maxLines = 200);
private:
    std::mutex m_;
    std::deque<std::wstring> lines_;
};

// ---------- 任务进度 ----------
struct Job {
    std::mutex m;
    std::wstring status;
    std::wstring detail;
    float progress = 0.f;      // 0..1，<0 表示不确定进度
    bool running = false;
    bool finished = false;
    bool failed = false;
    std::wstring error;
    std::atomic<bool> cancel{false};

    void Start(const std::wstring& s);
    void Update(const std::wstring& s, float p);
    void SetDetail(const std::wstring& d);
    void Done();
    void Fail(const std::wstring& e);
    bool IsRunning();
    // 快照读取
    void Read(std::wstring& st, std::wstring& de, float& p, bool& run, bool& fail, std::wstring& err);
};

} // namespace pmc
