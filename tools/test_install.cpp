#include "../src/mc.h"
#include <cstdio>
#include <thread>
#include <chrono>

int wmain(int argc, wchar_t** argv) {
    using namespace pmc;
    std::string ver = argc > 1 ? ToUtf8(argv[1]) : "1.20.1";
    std::wstring dir = argc > 2 ? argv[2] : L"D://PsMC//testgame";
    Job job; Log log;
    std::thread mon([&]() {
        for (;;) {
            std::this_thread::sleep_for(std::chrono::seconds(3));
            std::wstring st, de, er; float p = 0; bool run = false, fail = false;
            job.Read(st, de, p, run, fail, er);
            if (!run && !fail) break;
            char buf[512];
            sprintf_s(buf, "%s  %.0f%%  %s", ToUtf8(st).c_str(), p * 100, ToUtf8(de).c_str());
            FILE* f = nullptr; fopen_s(&f, "D://PsMC//install_progress.txt", "w");
            if (f) { fwrite(buf, 1, strlen(buf), f); fclose(f); }
        }
    });
    bool ok = InstallVersion(ver, dir, true, job, log);
    mon.detach();
    std::string out;
    for (auto& l : log.Snapshot(60)) out += ToUtf8(l) + "\n";
    out += ok ? "RESULT OK\n" : "RESULT FAIL\n";
    WriteFileAll(L"D://PsMC//install_log.txt", out);
    return ok ? 0 : 1;
}
