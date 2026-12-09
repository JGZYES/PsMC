// ui.h —— Direct2D 液态玻璃界面（自绘、无第三方 UI 库）
#pragma once
#include <windows.h>
#include <d3d11.h>
#include <dxgi1_3.h>
#include <d2d1_1.h>
#include <d2d1effects.h>
#include <dwrite.h>
#include <string>
#include <vector>
#include <map>
#include <unordered_map>
#include <functional>
#include <cstdint>

namespace pmc {

D2D1_COLOR_F Col(int r, int g, int b, int a = 255);
D2D1_COLOR_F ColF(float r, float g, float b, float a = 1.f);
D2D1_COLOR_F Mix(const D2D1_COLOR_F& a, const D2D1_COLOR_F& b, float t);
inline D2D1_COLOR_F Alpha(const D2D1_COLOR_F& c, float a) { return D2D1::ColorF(c.r, c.g, c.b, a); }

struct Rect {
    float l = 0, t = 0, r = 0, b = 0;
    float W() const { return r - l; }
    float H() const { return b - t; }
    bool Hit(float x, float y) const { return x >= l && x < r && y >= t && y < b; }
    bool Hit(const Rect& o) const { return l < o.r && r > o.l && t < o.b && b > o.t; }
    Rect Inflate(float d) const { return Rect{l - d, t - d, r + d, b + d}; }
    Rect Offset(float dx, float dy) const { return Rect{l + dx, t + dy, r + dx, b + dy}; }
    bool Empty() const { return r <= l || b <= t; }
};
inline Rect Rc(float l, float t, float w, float h) { return Rect{l, t, l + w, t + h}; }

struct TextStyle {
    float size = 14.f;
    D2D1_COLOR_F color = Col(232, 238, 248);
    int align = 0;      // 0 左 1 中 2 右
    int weight = 400;   // 400 / 600
    int maxLines = 1;
    bool wrap = false;
};

template <class T>
struct Com {
    T* p = nullptr;
    Com() {}
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
    Com(Com&& o) noexcept : p(o.p) { o.p = nullptr; }
    Com& operator=(Com&& o) noexcept { if (this != &o) { Reset(); p = o.p; o.p = nullptr; } return *this; }
    ~Com() { if (p) p->Release(); }
    T** operator&() { return &p; }
    T* operator->() const { return p; }
    operator T*() const { return p; }
    void Reset() { if (p) { p->Release(); p = nullptr; } }
    void Attach(T* t) { Reset(); p = t; }
    T* Detach() { T* t = p; p = nullptr; return t; }
};

class Ui {
public:
    bool Init(HWND hwnd, UINT dpi);
    void Shutdown();
    bool Resize(UINT px, UINT py);
    void Begin();
    void End();

    float S() const { return dpi_ / 96.f; }
    float W() const { return wDip_; }
    float H() const { return hDip_; }
    double Now() const { return now_; }

    HWND Handle() const { return hwnd_; }

    // ---- 输入 ----
    void OnMouseMove(int px, int py);
    void OnMouseDown();
    void OnMouseUp();
    void OnWheel(int delta);
    void OnChar(wchar_t c);
    void OnKeyDown(int vk);
    float Mx() const { return mx_; }
    float My() const { return my_; }
    bool Hover(const Rect& r) const { return r.Hit(mx_, my_); }
    bool WantHand() const { return wantHand_; }
    bool IsFocused(const char* id) const { return focusId_ == id; }
    void ClearFocus();
    void CancelPress();
    // 本帧是否按下了回车（读取后自动清除）
    bool ConsumeEnter();
    // 屏蔽交互（弹层打开时，底层控件不再响应点击）
    void BlockInput(bool b) { inputBlocked_ = b; }

    // ---- 基础绘制 ----
    void FillRect(const Rect& r, const D2D1_COLOR_F& c);
    void FillRRect(const Rect& r, float rad, const D2D1_COLOR_F& c);
    void FillCircle(float cx, float cy, float rad, const D2D1_COLOR_F& c);
    void StrokeRRect(const Rect& r, float rad, const D2D1_COLOR_F& c, float width = 1.f);
    void VGradient(const Rect& r, float rad, const D2D1_COLOR_F& top, const D2D1_COLOR_F& bottom);
    void HGradient(const Rect& r, float rad, const D2D1_COLOR_F& left, const D2D1_COLOR_F& right);
    // blur=true 使用背景高斯模糊（真液态玻璃），false 仅半透明
    void Glass(const Rect& r, float rad, float tint = 0.055f, bool shadow = true, bool blur = true);
    void SoftShadow(const Rect& r, float rad, float alpha = 0.28f);

    void Text(const std::wstring& t, const Rect& box, const TextStyle& st);
    void TextAt(const std::wstring& t, float x, float y, const TextStyle& st);
    float TextWidth(const std::wstring& t, float size, int weight = 400);
    std::wstring Ellipsize(const std::wstring& t, float maxW, float size, int weight = 400);
    void Icon(const wchar_t* glyph, const Rect& box, float size, const D2D1_COLOR_F& c, int align = 1);

    void ProgressBar(const Rect& r, float v, const D2D1_COLOR_F& c1, const D2D1_COLOR_F& c2);

    void PushClip(const Rect& r);
    void PopClip();
    void PushOpacity(float a);
    void PopOpacity();

    // ---- 交互状态 ----
    float Anim(const char* id, float target, float speed = 12.f);
    bool Interactive(const char* id, const Rect& r, bool enabled = true);  // 返回是否被点击
    bool Pressed(const char* id, const Rect& r);                            // 本帧是否按下

    // ---- 控件 ----
    bool Button(const char* id, const Rect& r, const std::wstring& label, int style, bool enabled = true,
                const wchar_t* iconGlyph = nullptr);
    bool Chip(const char* id, const Rect& r, const std::wstring& label, bool active);
    bool TextField(const char* id, const Rect& r, std::wstring& text, const std::wstring& placeholder,
                   bool password = false);
    float ScrollArea(const char* id, const Rect& view, float contentH);
    void ScrollBarDraw(const Rect& view, float offset, float contentH);

private:
    IDWriteTextFormat* Format(float size, int weight, int align, bool wrap, int maxLines);
    IDWriteTextFormat* FormatIcon(float size);
    ID2D1SolidColorBrush* Brush(const D2D1_COLOR_F& c);
    void DrawBackground();
    D2D1_RECT_F DR(const Rect& r) const { return D2D1::RectF(r.l, r.t, r.r, r.b); }

    HWND hwnd_ = nullptr;
    UINT dpi_ = 96;
    float wDip_ = 1280, hDip_ = 800;
    UINT pxW_ = 1280, pxH_ = 800;

    Com<ID3D11Device> d3d_;
    Com<ID3D11DeviceContext> d3dCtx_;
    Com<IDXGISwapChain1> swap_;
    Com<ID2D1Factory1> d2dFactory_;
    Com<ID2D1Device> d2dDevice_;
    Com<ID2D1DeviceContext> dc_;
    Com<ID2D1Bitmap1> target_;
    Com<ID2D1Bitmap1> bgBmp_;
    Com<ID2D1Effect> blur_;
    Com<ID2D1Image> blurOut_;
    Com<ID2D1Layer> layer_;
    Com<ID2D1Layer> layer2_;
    Com<IDWriteFactory> dwrite_;
    Com<ID2D1SolidColorBrush> brush_;

    std::unordered_map<uint32_t, Com<IDWriteTextFormat>> formats_;
    std::unordered_map<uint32_t, Com<IDWriteTextFormat>> iconFmts_;
    std::map<std::string, float> anims_;
    std::map<std::string, float> scrolls_;

    float mx_ = -1, my_ = -1;
    bool mouseDown_ = false;
    bool pressedThisFrame_ = false;
    bool releasedThisFrame_ = false;
    int wheelDelta_ = 0;
    bool wantHand_ = false;
    bool pressActive_ = false;
    bool enter_ = false;
    bool inputBlocked_ = false;
    std::string pressedId_;
    std::string focusId_;
    std::wstring* focusBuf_ = nullptr;
    double now_ = 0;
    float frameDt_ = 0.016f;
    LARGE_INTEGER freq_{}, t0_{};
    bool inFrame_ = false;
    bool solidBg_ = true;   // 纯色背景（不做整屏模糊）
    float bgDpi_ = 48.f;
};

} // namespace pmc
