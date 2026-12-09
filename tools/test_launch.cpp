#include "../src/mc.h"
#include <cstdio>
int wmain(int argc, wchar_t** argv) {
    using namespace pmc;
    std::wstring dir = argc > 1 ? argv[1] : L"C://Users//JGZ_YES//AppData//Roaming//.minecraft";
    std::string ver = argc > 2 ? ToUtf8(argv[2]) : "26.2";
    McAccount acc;
    acc.name = "TestPlayer";
    acc.userType = "legacy";
    Job job; Log log;
    bool ok = LaunchGame(ver, dir, acc, 4096, L"", "", true, job, log);
    printf("launch ok=%d\n", (int)ok);
    std::string out;
    for (auto& l : log.Snapshot(30)) out += ToUtf8(l) + "\n";
    WriteFileAll(L"D:////PsMC////cmd.txt", out);
    return 0;
}
