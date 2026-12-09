// zip.h —— 内置 DEFLATE 解压 + ZIP 读取（无第三方库）
#pragma once
#include <string>
#include <vector>
#include <functional>
#include <cstdint>

namespace pmc {

// 原始 deflate 流解压
bool InflateRaw(const uint8_t* in, size_t inLen, std::string& out, std::string* err = nullptr);

struct ZipEntry {
    std::string name;
    uint16_t method = 0;
    uint64_t compSize = 0;
    uint64_t uncompSize = 0;
    uint32_t localOffset = 0;
};

bool ZipList(const std::wstring& zipPath, std::vector<ZipEntry>& out, std::string* err = nullptr);

// destDir: 解压目录；extFilter: 允许的扩展名（如 ".dll"），为空表示全部
bool ZipExtract(const std::wstring& zipPath, const std::wstring& destDir,
                const std::wstring& extFilter,
                const std::function<void(size_t, size_t)>& prog = nullptr,
                std::string* err = nullptr);

} // namespace pmc
