#include "../src/net.h"
#include "../src/util.h"
#include <cstdio>
#include <chrono>

int wmain(int argc, wchar_t** argv) {
    std::wstring url = argc > 1 ? argv[1]
        : L"https://bmclapi2.bangbang93.com/version/1.20.1/client";
    auto t0 = std::chrono::steady_clock::now();
    uint64_t last = 0;
    std::wstring err;
    bool ok = pmc::HttpDownload(url, L"D://PsMC//speed.bin",
        [&](uint64_t done, uint64_t total) {
            last = done;
            auto sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
            if (sec > 12.0) return false;
            return true;
        }, &err);
    auto sec = std::chrono::duration<double>(std::chrono::steady_clock::now() - t0).count();
    printf("ok=%d bytes=%llu sec=%.1f speed=%.0f B/s err=%ls\n", (int)ok,
           (unsigned long long)last, sec, last / (sec > 0 ? sec : 1), err.c_str());
    return 0;
}
