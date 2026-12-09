#include "../src/zip.h"
#include "../src/util.h"
#include <cstdio>
int wmain(int argc, wchar_t** argv) {
    if (argc < 2) { printf("usage: test_zip <jar> <outdir>\n"); return 1; }
    std::vector<pmc::ZipEntry> entries;
    std::string err;
    if (!pmc::ZipList(argv[1], entries, &err)) { printf("list fail: %s\n", err.c_str()); return 1; }
    printf("entries=%d\n", (int)entries.size());
    size_t total = 0;
    for (auto& e : entries) total += e.uncompSize;
    printf("total uncompressed=%zu\n", total);
    std::wstring out = argc > 2 ? argv[2] : L"D://PsMC//testzip";
    if (!pmc::ZipExtract(argv[1], out, L"", nullptr, &err)) { printf("extract fail: %s\n", err.c_str()); return 1; }
    printf("extracted ok -> %ls\n", out.c_str());
    return 0;
}
