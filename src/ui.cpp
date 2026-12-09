#include "ui.h"
#include "util.h"
#include <cmath>
#include <algorithm>
#include <d3d11.h>
#include <dxgi1_3.h>

#pragma comment(lib, "d3d11.lib")
#pragma comment(lib, "dxgi.lib")
#pragma comment(lib, "d2d1.lib")
#pragma comment(lib, "dwrite.lib")

namespace pmc {

// 高斯模糊效果 CLSID（自己定义，避免依赖 d2d1effects 的导入库）
static const GUID kGaussianBlurId = {0x1feb6d69, 0x2fe6, 0x4ac9,
                                     {0x8c, 0x58, 0x1d, 0x7f, 0x93, 0xe7, 0xa6, 0xa5}};

D2D1_COLOR_F Col(int r, int g, int b, int a) {
    return D2D1::ColorF(r / 255.f, g / 255.f, b / 255.f, a / 255.f);
}
D2D1_COLOR_F ColF(float r, float g, float b, float a) {
    return D2D1::ColorF(r, g, b, a);
}
D2D1_COLOR_F Mix(const D2D1_COLOR_F& a, const D2D1_COLOR_F& b, float t) {
    return D2D1::ColorF(a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t,
                        a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t);
}

// ============================ 初始化 ============================
bool Ui::Init(HWND hwnd, UINT dpi) {
    hwnd_ = hwnd;
    dpi_ = dpi ? dpi : 96;
    QueryPerformanceFrequency(&freq_);
    QueryPerformanceCounter(&t0_);

    RECT rc;
    GetClientRect(hwnd, &rc);
    pxW_ = std::max<UINT>(1, (UINT)rc.right);
    pxH_ = std::max<UINT>(1, (UINT)rc.bottom);
    wDip_ = pxW_ * 96.f / dpi_;
    hDip_ = pxH_ * 96.f / dpi_;

    D3D_FEATURE_LEVEL levels[] = {D3D_FEATURE_LEVEL_11_1, D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_1};
    D3D_FEATURE_LEVEL got;
    HRESULT hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_HARDWARE, nullptr,
                                   D3D11_CREATE_DEVICE_BGRA_SUPPORT, levels, 3, D3D11_SDK_VERSION,
                                   &d3d_, &got, &d3dCtx_);
    if (FAILED(hr)) {
        hr = D3D11CreateDevice(nullptr, D3D_DRIVER_TYPE_WARP, nullptr, D3D11_CREATE_DEVICE_BGRA_SUPPORT,
                               levels, 3, D3D11_SDK_VERSION, &d3d_, &got, &d3dCtx_);
        if (FAILED(hr)) return false;
    }

    Com<IDXGIDevice> dxgiDev;
    if (FAILED(d3d_->QueryInterface(__uuidof(IDXGIDevice), (void**)&dxgiDev))) return false;
    Com<IDXGIAdapter> adapter;
    if (FAILED(dxgiDev->GetAdapter(&adapter))) return false;
    Com<IDXGIFactory2> factory;
    if (FAILED(adapter->GetParent(__uuidof(IDXGIFactory2), (void**)&factory))) return false;

    DXGI_SWAP_CHAIN_DESC1 sd;
    ZeroMemory(&sd, sizeof(sd));
    sd.Width = pxW_;
    sd.Height = pxH_;
    sd.Format = DXGI_FORMAT_B8G8R8A8_UNORM;
    sd.SampleDesc.Count = 1;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.BufferCount = 2;
    sd.SwapEffect = DXGI_SWAP_EFFECT_FLIP_DISCARD;
    sd.AlphaMode = DXGI_ALPHA_MODE_IGNORE;
    sd.Scaling = DXGI_SCALING_STRETCH;
    if (FAILED(factory->CreateSwapChainForHwnd(d3d_, hwnd, &sd, nullptr, nullptr, &swap_))) return false;
    factory->MakeWindowAssociation(hwnd, DXGI_MWA_NO_ALT_ENTER);

    D2D1_FACTORY_OPTIONS fopt;
    ZeroMemory(&fopt, sizeof(fopt));
    if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, __uuidof(ID2D1Factory1),
                                 &fopt, (void**)&d2dFactory_)))
        return false;

    if (FAILED(d2dFactory_->CreateDevice(dxgiDev, &d2dDevice_))) return false;
    if (FAILED(d2dDevice_->CreateDeviceContext(D2D1_DEVICE_CONTEXT_OPTIONS_NONE, &dc_))) return false;
    dc_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);

    if (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                   (IUnknown**)&dwrite_)))
        return false;

    auto makeTarget = [&]() -> bool {
        target_.Reset();
        Com<IDXGISurface> surf;
        if (FAILED(swap_->GetBuffer(0, __uuidof(IDXGISurface), (void**)&surf))) return false;
        D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), (float)dpi_, (float)dpi_);
        if (FAILED(dc_->CreateBitmapFromDxgiSurface(surf, &bp, &target_))) return false;
        return true;
    };
    if (!makeTarget()) return false;

    auto makeBg = [&]() -> bool {
        bgBmp_.Reset();
        UINT bw = std::max<UINT>(1, pxW_ / 2);
        UINT bh = std::max<UINT>(1, pxH_ / 2);
        bgDpi_ = 96.f * bw / wDip_;
        D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
            D2D1_BITMAP_OPTIONS_TARGET,
            D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
            bgDpi_, bgDpi_);
        if (FAILED(dc_->CreateBitmap(D2D1::SizeU(bw, bh), nullptr, 0, &bp, &bgBmp_))) return false;
        return true;
    };
    if (!makeBg()) return false;

    if (FAILED(dc_->CreateEffect(kGaussianBlurId, &blur_))) return false;
    blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_STANDARD_DEVIATION, 11.f);
    blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_OPTIMIZATION, D2D1_GAUSSIANBLUR_OPTIMIZATION_SPEED);
    blur_->SetValue(D2D1_GAUSSIANBLUR_PROP_BORDER_MODE, D2D1_BORDER_MODE_SOFT);
    blur_->SetInput(0, bgBmp_);
    blur_->GetOutput(&blurOut_);

    if (FAILED(dc_->CreateLayer(nullptr, &layer_))) return false;
    if (FAILED(dc_->CreateLayer(nullptr, &layer2_))) return false;

    dc_->CreateSolidColorBrush(Col(255, 255, 255), &brush_);
    dc_->SetTarget(target_);
    return true;
}

void Ui::Shutdown() {
    formats_.clear();
    iconFmts_.clear();
    brush_.Reset();
    layer_.Reset();
    layer2_.Reset();
    blur_.Reset();
    bgBmp_.Reset();
    target_.Reset();
    dc_.Reset();
    dwrite_.Reset();
    d2dDevice_.Reset();
    d2dFactory_.Reset();
    swap_.Reset();
    d3dCtx_.Reset();
    d3d_.Reset();
}

bool Ui::Resize(UINT px, UINT py) {
    if (!swap_ || px == 0 || py == 0) return false;
    pxW_ = px;
    pxH_ = py;
    wDip_ = pxW_ * 96.f / dpi_;
    hDip_ = pxH_ * 96.f / dpi_;
    dc_->SetTarget(nullptr);
    target_.Reset();
    bgBmp_.Reset();
    if (FAILED(swap_->ResizeBuffers(0, px, py, DXGI_FORMAT_UNKNOWN, 0))) return false;

    Com<IDXGISurface> surf;
    if (FAILED(swap_->GetBuffer(0, __uuidof(IDXGISurface), (void**)&surf))) return false;
    D2D1_BITMAP_PROPERTIES1 bp = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET | D2D1_BITMAP_OPTIONS_CANNOT_DRAW,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_IGNORE), (float)dpi_, (float)dpi_);
    if (FAILED(dc_->CreateBitmapFromDxgiSurface(surf, &bp, &target_))) return false;

    UINT bw = std::max<UINT>(1, px / 2);
    UINT bh = std::max<UINT>(1, py / 2);
    bgDpi_ = 96.f * bw / wDip_;
    D2D1_BITMAP_PROPERTIES1 bp2 = D2D1::BitmapProperties1(
        D2D1_BITMAP_OPTIONS_TARGET,
        D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), bgDpi_, bgDpi_);
    if (FAILED(dc_->CreateBitmap(D2D1::SizeU(bw, bh), nullptr, 0, &bp2, &bgBmp_))) return false;
    blurOut_.Reset();
    blur_->SetInput(0, bgBmp_);
    blur_->GetOutput(&blurOut_);
    dc_->SetTarget(target_);
    return true;
}

// ============================ 帧 ============================
void Ui::Begin() {
    LARGE_INTEGER t;
    QueryPerformanceCounter(&t);
    double now = (double)(t.QuadPart - t0_.QuadPart) / (double)freq_.QuadPart;
    frameDt_ = (float)std::min(0.1, now - now_);
    now_ = now;
    wantHand_ = false;
    inFrame_ = true;

    dc_->SetTarget(target_);
    dc_->SetDpi((float)dpi_, (float)dpi_);
    dc_->BeginDraw();
    dc_->Clear(Col(10, 13, 19));   // 纯色背景
}

void Ui::End() {
    HRESULT hr = dc_->EndDraw();
    if (hr == D2DERR_RECREATE_TARGET) {
        target_.Reset();
    }
    swap_->Present(0, 0);
    inFrame_ = false;

    if (pressedThisFrame_ && pressedId_.empty()) ClearFocus();
    if (releasedThisFrame_) pressActive_ = false;
    pressedThisFrame_ = false;
    releasedThisFrame_ = false;
    wheelDelta_ = 0;
    enter_ = false;
}

void Ui::DrawBackground() {
    dc_->Clear(Col(10, 13, 19));
}

// ============================ 输入 ============================
void Ui::OnMouseMove(int px, int py) {
    mx_ = px * 96.f / dpi_;
    my_ = py * 96.f / dpi_;
}
void Ui::OnMouseDown() {
    mouseDown_ = true;
    pressedThisFrame_ = true;
}
void Ui::OnMouseUp() {
    mouseDown_ = false;
    releasedThisFrame_ = true;
}
void Ui::OnWheel(int delta) { wheelDelta_ += delta > 0 ? 1 : -1; }
void Ui::OnChar(wchar_t c) {
    if (!focusBuf_) return;
    if (c >= 32 && c != 127) {
        if (focusBuf_->size() < 60) focusBuf_->push_back(c);
    }
}
void Ui::OnKeyDown(int vk) {
    if (vk == VK_RETURN) { enter_ = true; return; }
    if (!focusBuf_) return;
    if (vk == VK_BACK && !focusBuf_->empty()) focusBuf_->pop_back();
    if (vk == VK_ESCAPE) ClearFocus();
}

bool Ui::ConsumeEnter() {
    bool v = enter_;
    enter_ = false;
    return v;
}
void Ui::ClearFocus() {
    focusId_.clear();
    focusBuf_ = nullptr;
}

// ============================ 画笔 ============================
ID2D1SolidColorBrush* Ui::Brush(const D2D1_COLOR_F& c) {
    brush_->SetColor(c);
    return brush_;
}

IDWriteTextFormat* Ui::Format(float size, int weight, int align, bool wrap, int maxLines) {
    uint32_t key = (uint32_t)(size * 10.f) | ((uint32_t)(weight / 100 + 1) << 14) |
                   ((uint32_t)align << 18) | ((uint32_t)(wrap ? 1 : 0) << 21) |
                   ((uint32_t)(maxLines & 7) << 22);
    auto it = formats_.find(key);
    if (it != formats_.end()) return it->second.p;

    IDWriteTextFormat* f = nullptr;
    HRESULT hr = dwrite_->CreateTextFormat(L"Microsoft YaHei UI", nullptr,
                                           weight >= 600 ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                           DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                           size, L"zh-cn", &f);
    if (FAILED(hr)) {
        dwrite_->CreateTextFormat(L"Segoe UI", nullptr,
                                  weight >= 600 ? DWRITE_FONT_WEIGHT_SEMI_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                  DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"", &f);
    }
    if (!f) return nullptr;
    f->SetTextAlignment(align == 1 ? DWRITE_TEXT_ALIGNMENT_CENTER
                                   : (align == 2 ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING));
    f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    f->SetWordWrapping(wrap ? DWRITE_WORD_WRAPPING_WRAP : DWRITE_WORD_WRAPPING_NO_WRAP);
    formats_[key].Attach(f);
    return f;
}

IDWriteTextFormat* Ui::FormatIcon(float size) {
    uint32_t key = (uint32_t)(size * 10.f);
    auto it = iconFmts_.find(key);
    if (it != iconFmts_.end()) return it->second.p;
    IDWriteTextFormat* f = nullptr;
    if (FAILED(dwrite_->CreateTextFormat(L"Segoe MDL2 Assets", nullptr, DWRITE_FONT_WEIGHT_NORMAL,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                                         size, L"", &f)))
        return nullptr;
    f->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
    f->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
    f->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
    iconFmts_[key].Attach(f);
    return f;
}

// ============================ 绘制 ============================
void Ui::FillRect(const Rect& r, const D2D1_COLOR_F& c) {
    dc_->FillRectangle(DR(r), Brush(c));
}

void Ui::FillRRect(const Rect& r, float rad, const D2D1_COLOR_F& c) {
    if (r.Empty()) return;
    float rr = std::min(rad, std::min(r.W(), r.H()) / 2.f);
    D2D1_ROUNDED_RECT rrc = D2D1::RoundedRect(DR(r), rr, rr);
    dc_->FillRoundedRectangle(rrc, Brush(c));
}

void Ui::FillCircle(float cx, float cy, float rad, const D2D1_COLOR_F& c) {
    dc_->FillEllipse(D2D1::Ellipse(D2D1::Point2F(cx, cy), rad, rad), Brush(c));
}

void Ui::StrokeRRect(const Rect& r, float rad, const D2D1_COLOR_F& c, float width) {
    if (r.Empty()) return;
    float rr = std::min(rad, std::min(r.W(), r.H()) / 2.f);
    dc_->DrawRoundedRectangle(D2D1::RoundedRect(DR(r), rr, rr), Brush(c), width);
}

void Ui::VGradient(const Rect& r, float rad, const D2D1_COLOR_F& top, const D2D1_COLOR_F& bottom) {
    D2D1_GRADIENT_STOP stops[2] = {{0.f, top}, {1.f, bottom}};
    Com<ID2D1GradientStopCollection> coll;
    if (FAILED(dc_->CreateGradientStopCollection(stops, 2, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &coll)))
        return;
    D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES lp =
        D2D1::LinearGradientBrushProperties(D2D1::Point2F(r.l, r.t), D2D1::Point2F(r.l, r.b));
    Com<ID2D1LinearGradientBrush> b;
    if (FAILED(dc_->CreateLinearGradientBrush(&lp, nullptr, coll, &b))) return;
    float rr = std::min(rad, std::min(r.W(), r.H()) / 2.f);
    dc_->FillRoundedRectangle(D2D1::RoundedRect(DR(r), rr, rr), b);
}

void Ui::HGradient(const Rect& r, float rad, const D2D1_COLOR_F& left, const D2D1_COLOR_F& right) {
    D2D1_GRADIENT_STOP stops[2] = {{0.f, left}, {1.f, right}};
    Com<ID2D1GradientStopCollection> coll;
    if (FAILED(dc_->CreateGradientStopCollection(stops, 2, D2D1_GAMMA_2_2, D2D1_EXTEND_MODE_CLAMP, &coll)))
        return;
    D2D1_LINEAR_GRADIENT_BRUSH_PROPERTIES lp =
        D2D1::LinearGradientBrushProperties(D2D1::Point2F(r.l, r.t), D2D1::Point2F(r.r, r.t));
    Com<ID2D1LinearGradientBrush> b;
    if (FAILED(dc_->CreateLinearGradientBrush(&lp, nullptr, coll, &b))) return;
    float rr = std::min(rad, std::min(r.W(), r.H()) / 2.f);
    dc_->FillRoundedRectangle(D2D1::RoundedRect(DR(r), rr, rr), b);
}

void Ui::SoftShadow(const Rect& r, float rad, float alpha) {
    for (int i = 7; i >= 1; --i) {
        float e = i * 2.4f;
        float a = alpha * 0.22f / (float)i;
        FillRRect(r.Inflate(e).Offset(0, e * 0.35f), rad + e, ColF(0.01f, 0.015f, 0.03f, a));
    }
}

void Ui::Glass(const Rect& r, float rad, float tint, bool shadow, bool blur) {
    if (r.Empty()) return;
    if (shadow) SoftShadow(r, rad);

    if (blur && !solidBg_ && blurOut_.p) {
        Com<ID2D1RoundedRectangleGeometry> geo;
        D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(DR(r), rad, rad);
        if (SUCCEEDED(d2dFactory_->CreateRoundedRectangleGeometry(rr, &geo))) {
            D2D1_LAYER_PARAMETERS lp;
            ZeroMemory(&lp, sizeof(lp));
            lp.contentBounds = D2D1::InfiniteRect();
            lp.geometricMask = geo.p;
            lp.maskAntialiasMode = D2D1_ANTIALIAS_MODE_PER_PRIMITIVE;
            lp.maskTransform = D2D1::IdentityMatrix();
            lp.opacity = 1.f;
            lp.layerOptions = D2D1_LAYER_OPTIONS_NONE;
            dc_->PushLayer(&lp, layer_);
            dc_->DrawImage(blurOut_, D2D1::Point2F(0, 0), D2D1_INTERPOLATION_MODE_LINEAR);
            dc_->PopLayer();
        }
    }

    // 玻璃底色
    FillRRect(r, rad, ColF(0.55f, 0.62f, 0.78f, tint));
    // 顶部高光渐变
    VGradient(Rect{r.l, r.t, r.r, r.t + std::min(r.H(), 90.f)}, rad,
              ColF(1.f, 1.f, 1.f, tint * 1.35f + 0.02f), ColF(1.f, 1.f, 1.f, 0.f));
    // 描边
    StrokeRRect(r, rad, ColF(1.f, 1.f, 1.f, 0.14f), 1.f);
    StrokeRRect(r.Inflate(-0.75f), rad - 0.75f, ColF(1.f, 1.f, 1.f, 0.05f), 1.f);
    // 顶部亮边
    float inset = rad * 0.55f;
    if (r.W() > inset * 2)
        dc_->DrawLine(D2D1::Point2F(r.l + inset, r.t + 1.2f), D2D1::Point2F(r.r - inset, r.t + 1.2f),
                      Brush(ColF(1.f, 1.f, 1.f, 0.22f)), 1.f);
}

void Ui::Text(const std::wstring& t, const Rect& box, const TextStyle& st) {
    if (t.empty()) return;
    IDWriteTextFormat* f = Format(st.size, st.weight, st.align, st.wrap, st.maxLines);
    if (!f) return;
    dc_->DrawText(t.c_str(), (UINT32)t.size(), f, &DR(box), Brush(st.color), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void Ui::TextAt(const std::wstring& t, float x, float y, const TextStyle& st) {
    if (t.empty()) return;
    IDWriteTextFormat* f = Format(st.size, st.weight, 0, false, 1);
    if (!f) return;
    D2D1_RECT_F rc = D2D1::RectF(x, y - st.size * 0.9f, x + 4000.f, y + st.size * 1.1f);
    dc_->DrawText(t.c_str(), (UINT32)t.size(), f, &rc, Brush(st.color), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

float Ui::TextWidth(const std::wstring& t, float size, int weight) {
    if (t.empty()) return 0.f;
    IDWriteTextFormat* f = Format(size, weight, 0, false, 1);
    if (!f) return 0.f;
    IDWriteTextLayout* layout = nullptr;
    if (FAILED(dwrite_->CreateTextLayout(t.c_str(), (UINT32)t.size(), f, 8000.f, 200.f, &layout)))
        return 0.f;
    DWRITE_TEXT_METRICS tm;
    ZeroMemory(&tm, sizeof(tm));
    layout->GetMetrics(&tm);
    layout->Release();
    return tm.widthIncludingTrailingWhitespace;
}

std::wstring Ui::Ellipsize(const std::wstring& t, float maxW, float size, int weight) {
    if (t.empty() || TextWidth(t, size, weight) <= maxW) return t;
    std::wstring ell = L"…";
    float ew = TextWidth(ell, size, weight);
    size_t lo = 0, hi = t.size();
    while (lo < hi) {
        size_t mid = (lo + hi + 1) / 2;
        if (TextWidth(t.substr(0, mid), size, weight) + ew <= maxW) lo = mid;
        else hi = mid - 1;
    }
    return t.substr(0, lo) + ell;
}

void Ui::Icon(const wchar_t* glyph, const Rect& box, float size, const D2D1_COLOR_F& c, int align) {
    IDWriteTextFormat* f = FormatIcon(size);
    if (!f) return;
    f->SetTextAlignment(align == 1 ? DWRITE_TEXT_ALIGNMENT_CENTER
                                   : (align == 2 ? DWRITE_TEXT_ALIGNMENT_TRAILING : DWRITE_TEXT_ALIGNMENT_LEADING));
    dc_->DrawText(glyph, (UINT32)wcslen(glyph), f, &DR(box), Brush(c), D2D1_DRAW_TEXT_OPTIONS_CLIP);
}

void Ui::ProgressBar(const Rect& r, float v, const D2D1_COLOR_F& c1, const D2D1_COLOR_F& c2) {
    float rad = r.H() / 2.f;
    FillRRect(r, rad, ColF(1.f, 1.f, 1.f, 0.08f));
    v = std::max(0.f, std::min(1.f, v));
    if (v <= 0.001f) return;
    float w = r.W() * v;
    Rect fr{r.l, r.t, r.l + std::max(w, r.H()), r.b};
    if (fr.r > r.r) fr.r = r.r;
    HGradient(fr, rad, c1, c2);
}

void Ui::PushClip(const Rect& r) {
    dc_->PushAxisAlignedClip(DR(r), D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
}
void Ui::PopClip() { dc_->PopAxisAlignedClip(); }

void Ui::PushOpacity(float a) {
    D2D1_LAYER_PARAMETERS lp;
    ZeroMemory(&lp, sizeof(lp));
    lp.contentBounds = D2D1::InfiniteRect();
    lp.opacity = a;
    dc_->PushLayer(&lp, layer2_);
}
void Ui::PopOpacity() { dc_->PopLayer(); }

// ============================ 交互 ============================
float Ui::Anim(const char* id, float target, float speed) {
    float& v = anims_[id];
    if (frameDt_ <= 0.f) frameDt_ = 0.016f;
    v += (target - v) * std::min(1.f, frameDt_ * speed);
    return v;
}

bool Ui::Interactive(const char* id, const Rect& r, bool enabled) {
    if (inputBlocked_) {
        // 弹层打开：底层控件只保留悬停样式，不接收按下/点击
        if (r.Hit(mx_, my_)) wantHand_ = true;
        return false;
    }
    bool hot = enabled && r.Hit(mx_, my_);
    if (hot) {
        wantHand_ = true;
        if (pressedThisFrame_) {
            pressedId_ = id;
            pressActive_ = true;
        }
    }
    bool click = enabled && hot && releasedThisFrame_ && pressActive_ && pressedId_ == id;
    if (click) {
        pressedId_.clear();
        pressActive_ = false;
    }
    return click;
}

void Ui::CancelPress() {
    pressedId_.clear();
    pressActive_ = false;
    mouseDown_ = false;
}

bool Ui::Pressed(const char* id, const Rect& r) {
    if (!r.Hit(mx_, my_)) return false;
    if (pressedThisFrame_) pressedId_ = id;
    return pressedThisFrame_ && pressedId_ == id;
}

bool Ui::Button(const char* id, const Rect& r, const std::wstring& label, int style, bool enabled,
                const wchar_t* iconGlyph) {
    bool hot = enabled && r.Hit(mx_, my_);
    float h = Anim(id, hot ? 1.f : 0.f, 14.f);
    bool clicked = Interactive(id, r, enabled);
    float rad = std::min(r.H() / 2.f, 12.f);

    D2D1_COLOR_F accent1 = Col(62, 134, 255);
    D2D1_COLOR_F accent2 = Col(126, 92, 255);

    if (style == 0) {
        // 主按钮：渐变 + 泛光
        FillRRect(r.Inflate(6.f + 4.f * h), rad + 6.f, Alpha(Col(88, 128, 255), 0.10f + 0.10f * h));
        HGradient(r, rad, Mix(accent1, Col(255, 255, 255), 0.10f * h), Mix(accent2, Col(255, 255, 255), 0.10f * h));
        StrokeRRect(r, rad, ColF(1.f, 1.f, 1.f, 0.18f + 0.12f * h), 1.f);
        dc_->DrawLine(D2D1::Point2F(r.l + rad, r.t + 1.2f), D2D1::Point2F(r.r - rad, r.t + 1.2f),
                      Brush(ColF(1.f, 1.f, 1.f, 0.35f)), 1.f);
    } else if (style == 1) {
        FillRRect(r, rad, ColF(1.f, 1.f, 1.f, 0.06f + 0.05f * h));
        StrokeRRect(r, rad, ColF(1.f, 1.f, 1.f, 0.12f + 0.10f * h), 1.f);
    } else {
        FillRRect(r, rad, ColF(1.f, 1.f, 1.f, 0.03f + 0.06f * h));
    }
    if (!enabled) FillRRect(r, rad, ColF(0.05f, 0.06f, 0.09f, 0.45f));

    TextStyle ts;
    ts.size = 14.5f;
    ts.weight = 600;
    ts.align = 1;
    ts.color = style == 0 ? ColF(1.f, 1.f, 1.f, enabled ? 1.f : 0.4f)
                          : ColF(1.f, 1.f, 1.f, enabled ? (0.78f + 0.2f * h) : 0.35f);

    if (iconGlyph && *iconGlyph) {
        float iw = 16.f;
        float tw = TextWidth(label, ts.size, ts.weight);
        float total = iw + 8.f + tw;
        float x = r.l + (r.W() - total) / 2.f;
        Rect ibox{x, r.t, x + iw, r.b};
        Icon(iconGlyph, ibox, 13.f, ts.color, 1);
        Rect tbox{x + iw + 8.f, r.t, r.r, r.b};
        Rect tbox2{tbox.l, tbox.t, tbox.l + tw + 2.f, tbox.b};
        Text(label, tbox2, ts);
    } else {
        Text(label, r, ts);
    }

    // 按下反馈
    if (hot && mouseDown_) FillRRect(r, rad, ColF(1.f, 1.f, 1.f, 0.06f));
    return clicked;
}

bool Ui::Chip(const char* id, const Rect& r, const std::wstring& label, bool active) {
    bool hot = r.Hit(mx_, my_);
    float h = Anim(id, hot ? 1.f : 0.f, 14.f);
    bool clicked = Interactive(id, r);
    float rad = r.H() / 2.f;
    if (active) {
        FillRRect(r, rad, Alpha(Col(74, 140, 255), 0.30f + 0.06f * h));
        StrokeRRect(r, rad, Alpha(Col(120, 170, 255), 0.55f), 1.f);
    } else {
        FillRRect(r, rad, ColF(1.f, 1.f, 1.f, 0.05f + 0.05f * h));
        StrokeRRect(r, rad, ColF(1.f, 1.f, 1.f, 0.09f + 0.06f * h), 1.f);
    }
    TextStyle ts;
    ts.size = 12.5f;
    ts.weight = active ? 600 : 400;
    ts.align = 1;
    ts.color = active ? Col(226, 238, 255) : ColF(0.72f, 0.77f, 0.86f, 0.75f + 0.25f * h);
    Text(label, r, ts);
    return clicked;
}

bool Ui::TextField(const char* id, const Rect& r, std::wstring& text, const std::wstring& placeholder,
                   bool password) {
    bool hot = r.Hit(mx_, my_);
    bool focused = focusId_ == id;
    float h = Anim(id, hot ? 1.f : 0.f, 14.f);
    if (hot) {
        wantHand_ = true;
        if (pressedThisFrame_ && !inputBlocked_) {
            pressedId_ = id;
            focusId_ = id;
            focusBuf_ = &text;
        }
    }

    float rad = 10.f;
    FillRRect(r, rad, ColF(0.06f, 0.08f, 0.12f, 0.55f + 0.1f * h));
    StrokeRRect(r, rad, focused ? Alpha(Col(96, 150, 255), 0.75f)
                                : ColF(1.f, 1.f, 1.f, 0.10f + 0.08f * h), focused ? 1.4f : 1.f);

    std::wstring shown = password ? std::wstring(text.size(), L'\u25CF') : text;
    float pad = 14.f;
    float innerW = r.W() - pad * 2;

    TextStyle ts;
    ts.size = 14.f;
    ts.weight = 400;
    ts.color = Col(232, 240, 252);

    PushClip(Rect{r.l + 2, r.t + 2, r.r - 2, r.b - 2});
    if (shown.empty()) {
        if (!focused) {
            ts.color = ColF(0.55f, 0.60f, 0.70f, 0.65f);
            Text(placeholder, Rect{r.l + pad, r.t, r.r - pad, r.b}, ts);
        }
    } else {
        float tw = TextWidth(shown, ts.size, ts.weight);
        float shift = tw > innerW ? innerW - tw : 0.f;
        Text(shown, Rect{r.l + pad + shift, r.t, r.l + pad + shift + tw + 4.f, r.b}, ts);
    }
    if (focused) {
        float cw = shown.empty() ? 0.f : std::min(TextWidth(shown, ts.size, ts.weight), innerW);
        float caretX = r.l + pad + cw + 1.5f;
        bool on = std::fmod(now_, 1.1) < 0.6;
        if (on) dc_->FillRectangle(D2D1::RectF(caretX, r.t + r.H() * 0.28f, caretX + 1.6f, r.b - r.H() * 0.28f),
                                   Brush(Alpha(Col(120, 170, 255), 0.95f)));
    }
    PopClip();
    return true;
}

float Ui::ScrollArea(const char* id, const Rect& view, float contentH) {
    float& off = scrolls_[id];
    float maxOff = std::max(0.f, contentH - view.H());
    if (view.Hit(mx_, my_) && wheelDelta_ != 0) {
        off -= wheelDelta_ * 64.f;
        wheelDelta_ = 0;
    }
    off = std::max(0.f, std::min(off, maxOff));
    return off;
}

void Ui::ScrollBarDraw(const Rect& view, float offset, float contentH) {
    if (contentH <= view.H() + 1.f) return;
    float track = view.H();
    float th = std::max(28.f, track * view.H() / contentH);
    float t = offset / (contentH - view.H());
    float y = view.t + (track - th) * t;
    Rect bar{view.r - 5.f, y, view.r - 1.f, y + th};
    FillRRect(bar, 2.f, ColF(1.f, 1.f, 1.f, 0.16f));
}

} // namespace pmc
