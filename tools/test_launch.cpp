// tools/test_launch.cpp —— 开发期自测：打印启动命令行（配合环境变量 PSMC_DRYRUN=1）
// 用法: test_launch.exe [游戏目录] [版本] [离线名字]
#include "../src/mc.h"
#include <cstdio>
int wmain(int argc, wchar_t** argv) {
    using namespace pmc;
    std::wstring dir = argc > 1 ? argv[1] : L"C:\\Users\\JGZ_YES\\AppData\\Roaming\\.minecraft";
    std::string ver = argc > 2 ? ToUtf8(argv[2]) : "1.21.4";
    McAccount acc;
    acc.name = argc > 3 ? ToUtf8(argv[3]) : "TestPlayer";
    if (acc.name.empty()) acc.name = "TestPlayer";
    acc.userType = "legacy";
    acc.uuid = OfflineUuidOf(acc.name);
    Job job;
    Log log;
    bool ok = LaunchGame(ver, dir, acc, 4096, L"", "", true, job, log);
    printf("launch ok=%d  name=%s  uuid=%s\n", (int)ok, acc.name.c_str(), acc.uuid.c_str());
    std::string out;
    for (auto& l : log.Snapshot(40)) out += ToUtf8(l) + "\n";
    WriteFileAll(L"D:\\PsMC\\build\\cmd.txt", out);
    return 0;
}
