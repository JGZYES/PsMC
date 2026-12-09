// tools/shot.cpp —— 开发用截图工具（抓取 PsMC 窗口并保存 BMP）
#include <windows.h>
#include <cstdio>
#include <vector>

int wmain(int argc, wchar_t** argv) {
    const wchar_t* outPath = argc > 1 ? argv[1] : L"shot.bmp";
    HWND h = FindWindowW(L"PsMCWindow", nullptr);
    if (!h) { printf("window not found\n"); return 1; }
    ShowWindow(h, SW_RESTORE);
    SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(h);
    BringWindowToTop(h);
    Sleep(800);

    RECT r;
    if (!GetWindowRect(h, &r)) return 1;
    int w = r.right - r.left, ht = r.bottom - r.top;
    if (w <= 0 || ht <= 0) return 1;

    HDC sdc = GetDC(nullptr);
    HDC mdc = CreateCompatibleDC(sdc);
    HBITMAP bmp = CreateCompatibleBitmap(sdc, w, ht);
    HGDIOBJ old = SelectObject(mdc, bmp);
    BitBlt(mdc, 0, 0, w, ht, sdc, r.left, r.top, SRCCOPY);
    SelectObject(mdc, old);

    BITMAPINFOHEADER bi;
    ZeroMemory(&bi, sizeof(bi));
    bi.biSize = sizeof(bi);
    bi.biWidth = w;
    bi.biHeight = -ht;   // top-down
    bi.biPlanes = 1;
    bi.biBitCount = 32;
    bi.biCompression = BI_RGB;

    std::vector<BYTE> pixels((size_t)w * ht * 4);
    GetDIBits(mdc, bmp, 0, (UINT)ht, pixels.data(), (BITMAPINFO*)&bi, DIB_RGB_COLORS);

    BITMAPFILEHEADER fh;
    ZeroMemory(&fh, sizeof(fh));
    fh.bfType = 0x4D42;
    fh.bfOffBits = sizeof(fh) + sizeof(bi);
    fh.bfSize = fh.bfOffBits + (DWORD)pixels.size();

    FILE* f = nullptr;
    _wfopen_s(&f, outPath, L"wb");
    if (!f) return 1;
    fwrite(&fh, sizeof(fh), 1, f);
    fwrite(&bi, sizeof(bi), 1, f);
    fwrite(pixels.data(), 1, pixels.size(), f);
    fclose(f);

    DeleteObject(bmp);
    DeleteDC(mdc);
    ReleaseDC(nullptr, sdc);
    SetWindowPos(h, HWND_NOTOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE);
    printf("saved %ls  %dx%d\n", outPath, w, ht);
    return 0;
}
