// tools/click.cpp —— 开发期自测：用真实光标/键盘事件操作 PsMC 窗口
// 用法:
//   click.exe <x> <y>                 客户端坐标单击
//   click.exe <x> <y> <文本> [enter]  单击后用 WM_CHAR 输入文本，可选回车
//   click.exe <x> <y> enter           单击后回车
//   click.exe -k enter                不点击，只发回车
#include <windows.h>
#include <string>
#include <cstdio>

static HWND FindPsMc() {
    HWND h = FindWindowW(L"PsMCWindow", nullptr);
    if (h) return h;
    HWND found = nullptr;
    EnumWindows([](HWND w, LPARAM lp) -> BOOL {
        if (!IsWindowVisible(w)) return TRUE;
        wchar_t cls[64] = {0};
        GetClassNameW(w, cls, 64);
        if (wcsstr(cls, L"PsMC")) {
            *(HWND*)lp = w;
            return FALSE;
        }
        return TRUE;
    }, (LPARAM)&found);
    return found;
}

static void SendVk(HWND h, int vk) {
    PostMessageW(h, WM_KEYDOWN, (WPARAM)vk, 0x001C0001);
    PostMessageW(h, WM_KEYUP, (WPARAM)vk, 0xC01C0001);
    Sleep(40);
}

// 真实鼠标移动到客户端坐标并点击（会产生真正的 WM_MOUSEMOVE，不会误触发 MOUSELEAVE）
static void RealClick(HWND h, int cx, int cy) {
    POINT p{cx, cy};
    ClientToScreen(h, &p);
    POINT before{};
    GetCursorPos(&before);
    SetCursorPos(p.x, p.y);
    POINT after{};
    GetCursorPos(&after);
    printf("cursor %ld,%ld -> want %ld,%ld got %ld,%ld\n", before.x, before.y, p.x, p.y, after.x, after.y);
    Sleep(180);
    mouse_event(MOUSEEVENTF_LEFTDOWN, 0, 0, 0, 0);
    Sleep(90);
    mouse_event(MOUSEEVENTF_LEFTUP, 0, 0, 0, 0);
    Sleep(200);
}

int main(int argc, char** argv) {
    if (argc < 2) { printf("usage: click.exe <x> <y> [text] [enter]\n"); return 2; }
    bool keyboardOnly = std::string(argv[1]) == "-k";
    int x = 0, y = 0;
    int ai = 1;
    if (!keyboardOnly) {
        x = atoi(argv[1]);
        y = argc > 2 ? atoi(argv[2]) : 0;
        ai = 3;
    }
    std::wstring text;
    bool enter = false;
    if (argc > ai) {
        std::string a = argv[ai];
        if (a == "enter") {
            enter = true;
        } else {
            for (const char* p = argv[ai]; *p; p++) text.push_back((wchar_t)(unsigned char)*p);
            if (argc > ai + 1 && std::string(argv[ai + 1]) == "enter") enter = true;
        }
    }

    HWND h = FindPsMc();
    if (!h) { printf("PsMC window not found\n"); return 1; }
    ShowWindow(h, SW_RESTORE);
    SetWindowPos(h, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_SHOWWINDOW);
    SetForegroundWindow(h);
    BringWindowToTop(h);
    Sleep(400);

    if (!keyboardOnly) RealClick(h, x, y);

    if (!text.empty()) {
        for (int i = 0; i < 24; i++) SendVk(h, VK_BACK);
        for (wchar_t c : text) { PostMessageW(h, WM_CHAR, (WPARAM)c, 1); Sleep(30); }
    }
    if (enter) SendVk(h, VK_RETURN);

    printf("done %s(%d,%d) text=%ls enter=%d\n", keyboardOnly ? "keys" : "click", x, y, text.c_str(), enter ? 1 : 0);
    return 0;
}
