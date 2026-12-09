#include "../src/modrinth.h"
#include <cstdio>
int wmain() {
    using namespace pmc;
    std::vector<ModHit> hits;
    std::wstring err;
    bool ok = ModSearch("sodium", "1.20.1", "fabric", hits, err);
    printf("search ok=%d count=%d err=%ls\n", (int)ok, (int)hits.size(), err.c_str());
    for (int i = 0; i < 3 && i < (int)hits.size(); i++)
        printf("  %s | %s | %s | %llu\n", hits[i].title.c_str(), hits[i].author.c_str(),
               hits[i].projectId.c_str(), (unsigned long long)hits[i].downloads);
    if (!hits.empty()) {
        Job job; Log log;
        std::wstring file;
        bool d = ModDownload(hits[0].projectId, "1.20.1", "fabric", L"D://PsMC//testmods", job, log, file);
        printf("download ok=%d file=%ls\n", (int)d, file.c_str());
        for (auto& l : log.Snapshot(10)) printf("  log: %ls\n", l.c_str());
    }
    return 0;
}
