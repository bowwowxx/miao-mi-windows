#include "ui.h"
#include "resource.h"
#include "text.h"
#include <windowsx.h>
#include <shellscalingapi.h>
#include <algorithm>
#include <cmath>
#include <map>

using namespace miaomi;

double seconds() { return GetTickCount64() / 1000.0; }

namespace {

constexpr wchar_t kClass[] = L"MiaoMiOverlay";
constexpr float kMascot = 56, kTail = 6;
const wchar_t* const kFont = L"Microsoft JhengHei UI";

ID2D1Factory* d2d() {
    static Com<ID2D1Factory> f = [] { Com<ID2D1Factory> p; D2D1CreateFactory(D2D1_FACTORY_TYPE_MULTI_THREADED, IID_PPV_ARGS(&p)); return p; }();
    return f.Get();
}
IDWriteFactory* dwrite() {
    static Com<IDWriteFactory> f = [] { Com<IDWriteFactory> p; DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), (IUnknown**)p.GetAddressOf()); return p; }();
    return f.Get();
}

struct Text {
    Com<IDWriteTextLayout> layout;
    float w = 0, h = 0;
};

Text makeText(const std::wstring& s, float size, bool bold = false, const wchar_t* font = kFont, float maxWidth = 4000) {
    Text t;
    Com<IDWriteTextFormat> f;
    if (!dwrite() || FAILED(dwrite()->CreateTextFormat(font, nullptr, bold ? DWRITE_FONT_WEIGHT_BOLD : DWRITE_FONT_WEIGHT_NORMAL,
                                         DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, size, L"zh-TW", &f))) return t;
    if (FAILED(dwrite()->CreateTextLayout(s.data(), (UINT32)s.size(), f.Get(), maxWidth, 4000, &t.layout))) return t;
    DWRITE_TEXT_METRICS m{};
    t.layout->GetMetrics(&m);
    t.w = std::ceil(m.widthIncludingTrailingWhitespace);
    t.h = std::ceil(m.height);
    return t;
}

D2D1_COLOR_F rgb(COLORREF c, float a = 1) { return {GetRValue(c) / 255.f, GetGValue(c) / 255.f, GetBValue(c) / 255.f, a}; }

struct Theme { D2D1_COLOR_F back, border, text, dim, accent, accentText, code; };
bool registryFlag(const wchar_t* name, bool fallback) {
    DWORD v = fallback, n = sizeof v;
    RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize", name, RRF_RT_REG_DWORD, nullptr, &v, &n);
    return v != 0;
}
Theme theme() {
    HIGHCONTRASTW hc{sizeof hc};
    if (SystemParametersInfoW(SPI_GETHIGHCONTRAST, sizeof hc, &hc, 0) && (hc.dwFlags & HCF_HIGHCONTRASTON)) {
        auto c = [](int i) { return rgb(GetSysColor(i)); };
        return {c(COLOR_WINDOW), c(COLOR_WINDOWTEXT), c(COLOR_WINDOWTEXT), c(COLOR_WINDOWTEXT), c(COLOR_HIGHLIGHT), c(COLOR_HIGHLIGHTTEXT), c(COLOR_WINDOWTEXT)};
    }
    auto accent = rgb(GetSysColor(COLOR_HIGHLIGHT)), onAccent = rgb(GetSysColor(COLOR_HIGHLIGHTTEXT));
    if (registryFlag(L"AppsUseLightTheme", true))
        return {rgb(0xFDFBFB), rgb(0xD0CCCC), rgb(0x201C1C), rgb(0x807878), accent, onAccent, rgb(RGB(0x8E, 0x3C, 0xC8))};
    return {rgb(0x302B2B), rgb(0x554E4E), rgb(0xF5F2F2), rgb(0xA8A0A0), accent, onAccent, rgb(RGB(0xD0, 0x9A, 0xFF))};
}

Com<ID2D1SolidColorBrush> brush(ID2D1RenderTarget* t, D2D1_COLOR_F c) {
    Com<ID2D1SolidColorBrush> b;
    t->CreateSolidColorBrush(c, &b);
    return b;
}
void drawText(ID2D1RenderTarget* t, const Text& s, float x, float y, D2D1_COLOR_F c) {
    if (s.layout) t->DrawTextLayout({x, y}, s.layout.Get(), brush(t, c).Get(), D2D1_DRAW_TEXT_OPTIONS_ENABLE_COLOR_FONT);
}
void box(ID2D1RenderTarget* t, float w, float h, float r, D2D1_COLOR_F fill, D2D1_COLOR_F line) {
    D2D1_ROUNDED_RECT rr{{.5f, .5f, w - .5f, h - .5f}, r, r};
    t->FillRoundedRectangle(rr, brush(t, fill).Get());
    t->DrawRoundedRectangle(rr, brush(t, line).Get());
}

/// 四張圖都解得開才顯示貓娘。固定縮成 2 倍大小，任何螢幕都清楚
const std::map<Face, Com<IWICBitmapSource>>& images() {
    static const auto all = [] {
        std::map<Face, Com<IWICBitmapSource>> out;
        Com<IWICImagingFactory> f;
        if (FAILED(CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f)))) return out;
        for (auto [face, id] : {std::pair{Face::idle, IDR_IDLE}, {Face::typing, IDR_TYPING}, {Face::combo, IDR_COMBO}, {Face::sleep, IDR_SLEEP}}) {
            auto data = shared::resource(id);
            Com<IWICStream> stream; Com<IWICBitmapDecoder> dec; Com<IWICBitmapFrameDecode> frame;
            Com<IWICFormatConverter> conv; Com<IWICBitmap> bmp;
            if (FAILED(f->CreateStream(&stream)) || FAILED(stream->InitializeFromMemory((BYTE*)data.data(), (DWORD)data.size())) ||
                FAILED(f->CreateDecoderFromStream(stream.Get(), nullptr, WICDecodeMetadataCacheOnLoad, &dec)) || FAILED(dec->GetFrame(0, &frame)) ||
                FAILED(f->CreateFormatConverter(&conv)) ||
                FAILED(conv->Initialize(frame.Get(), GUID_WICPixelFormat32bppPBGRA, WICBitmapDitherTypeNone, nullptr, 0, WICBitmapPaletteTypeCustom))) return std::map<Face, Com<IWICBitmapSource>>{};
            Com<IWICBitmapScaler> scaler;
            if (FAILED(f->CreateBitmapScaler(&scaler)) || FAILED(scaler->Initialize(conv.Get(), 168, 168, WICBitmapInterpolationModeFant)) ||
                FAILED(f->CreateBitmapFromSource(scaler.Get(), WICBitmapCacheOnLoad, &bmp))) return std::map<Face, Com<IWICBitmapSource>>{};
            out[face] = bmp;
        }
        return out;
    }();
    return all;
}

std::wstring fullWidth(char c) { return c >= '0' && c <= '9' ? std::wstring(1, wchar_t(0xFF10 + c - '0')) : std::wstring(1, wchar_t(c)); }

/// 選字窗的排版：位置都是 DIP
struct Piece { Text text; D2D1_RECT_F rect; bool chosen = false, dim = false; int index = -1; };
struct Layout { std::vector<Piece> pieces; float w = 0, h = 0; };

Layout layoutCandidates(const CandidateWindow::State& s, const Settings& set, bool fixed, float maxWidth) {
    Layout out;
    float size = float(fixed ? set.fixedFontSize : set.fontSize);
    bool horizontal = fixed || set.horizontal;
    float padX = 7, padY = 2, x = 5, y = 5, widest = 0, tallest = 0;
    auto add = [&](const std::wstring& text, float fontSize, int index, bool dim) {
        Piece p{makeText(text, fontSize, set.bold && !dim, kFont, std::max(60.f, maxWidth - 30)), {}, index >= 0 && index == s.highlight, dim, index};
        float w = p.text.w + padX * 2, h = p.text.h + padY * 2;
        if (horizontal && index >= 0 && !out.pieces.empty() && x + w + 90 > maxWidth) return;   // 超出螢幕的不畫
        p.rect = {x, y, x + w, y + h};
        if (horizontal) x += w + 2; else y += h + 1;
        widest = std::max(widest, w); tallest = std::max(tallest, h);
        out.pieces.push_back(std::move(p));
    };
    if (fixed && !s.composing.empty()) add(L"[" + wide(s.composing) + L"]", size, -1, false);
    for (size_t i = 0; i < s.items.size(); i++)
        add((s.numbered && i < s.keys.size() ? fullWidth(s.keys[i]) : L"") + wide(s.items[i]), size, (int)i, false);
    if (s.pages > 1) add(L"◀ " + std::to_wstring(s.page + 1) + L"/" + std::to_wstring(s.pages) + L" ▶", std::max(11.f, size * .65f), -1, true);
    if (fixed && !s.mode.empty()) add(L"[" + wide(s.mode) + L"]", std::max(11.f, size * .65f), -1, true);
    if (horizontal) {
        for (auto& p : out.pieces) { float d = (tallest - (p.rect.bottom - p.rect.top)) / 2; p.rect.top += d; p.rect.bottom += d; }
        out.w = x + 3; out.h = tallest + 10;
    } else {
        for (auto& p : out.pieces) p.rect.right = p.rect.left + widest;
        out.w = widest + 10; out.h = y + 4;
    }
    out.w = std::ceil(out.w); out.h = std::ceil(out.h);
    return out;
}

void paintCandidates(ID2D1RenderTarget* t, const Layout& l) {
    auto c = theme();
    box(t, l.w, l.h, 7, c.back, c.border);
    for (auto& p : l.pieces) {
        if (p.chosen) t->FillRoundedRectangle({p.rect, 4, 4}, brush(t, c.accent).Get());
        drawText(t, p.text, p.rect.left + 7, p.rect.top + 2, p.chosen ? c.accentText : p.dim ? c.dim : c.text);
    }
}

void paintMascot(ID2D1RenderTarget* t, Face face) {
    auto it = images().find(face);
    if (it == images().end()) return;
    Com<ID2D1Bitmap> b;
    if (SUCCEEDED(t->CreateBitmapFromWicBitmap(it->second.Get(), &b))) t->DrawBitmap(b.Get(), D2D1_RECT_F{0, 0, kMascot, kMascot});
}

struct BubbleText { Text text; float w, h; };
BubbleText bubbleText(const Lesson& l) {
    auto s = wide(l.bubble());
    BubbleText b{makeText(s, 14), 0, 0};
    auto strong = l.learned() ? (l.milestone ? std::to_wstring(l.milestone) : L"") : wide(l.code);
    if (size_t at = strong.empty() ? s.npos : s.rfind(strong); at != s.npos && b.text.layout) {
        DWRITE_TEXT_RANGE r{(UINT32)at, (UINT32)strong.size()};
        b.text.layout->SetFontWeight(DWRITE_FONT_WEIGHT_BOLD, r);
        b.text.layout->SetFontFamilyName(L"Consolas", r);
        b.text.layout->SetFontSize(16, r);
        DWRITE_TEXT_METRICS m{};
        b.text.layout->GetMetrics(&m);
        b.text.w = std::ceil(m.widthIncludingTrailingWhitespace); b.text.h = std::ceil(m.height);
    }
    // 四周都留尾巴的空間，換邊時大小不變
    b.w = b.text.w + 20 + kTail * 2; b.h = b.text.h + 12 + kTail * 2;
    return b;
}

void paintBubble(ID2D1RenderTarget* t, const Lesson& l, const BubbleText& b, Side side, float tailAt) {
    auto c = theme();
    D2D1_RECT_F body{kTail, kTail, b.w - kTail, b.h - kTail};
    bool horizontal = side == Side::right || side == Side::left;
    float lo = (horizontal ? body.top : body.left) + 9 + kTail, hi = (horizontal ? body.bottom : body.right) - 9 - kTail;
    float at = lo > hi ? (lo + hi) / 2 : std::clamp(tailAt, lo, hi);
    D2D1_POINT_2F p[3];
    switch (side) {
        case Side::right: p[0] = {body.left + 1, at - kTail}; p[1] = {0, at}; p[2] = {body.left + 1, at + kTail}; break;
        case Side::left:  p[0] = {body.right - 1, at - kTail}; p[1] = {b.w, at}; p[2] = {body.right - 1, at + kTail}; break;
        case Side::above: p[0] = {at - kTail, body.bottom - 1}; p[1] = {at, b.h}; p[2] = {at + kTail, body.bottom - 1}; break;
        case Side::below: p[0] = {at - kTail, body.top + 1}; p[1] = {at, 0}; p[2] = {at + kTail, body.top + 1}; break;
    }
    t->DrawRoundedRectangle({body, 9, 9}, brush(t, c.border).Get(), 1.5f);
    Com<ID2D1PathGeometry> g; Com<ID2D1GeometrySink> sink;
    d2d()->CreatePathGeometry(&g);
    if (g && SUCCEEDED(g->Open(&sink))) {
        sink->BeginFigure(p[0], D2D1_FIGURE_BEGIN_FILLED);
        sink->AddLine(p[1]); sink->AddLine(p[2]);
        sink->EndFigure(D2D1_FIGURE_END_CLOSED);
        sink->Close();
        t->DrawGeometry(g.Get(), brush(t, c.border).Get(), 1.5f);
        t->FillGeometry(g.Get(), brush(t, c.back).Get());
    }
    t->FillRoundedRectangle({body, 9, 9}, brush(t, c.back).Get());
    auto s = wide(l.bubble());
    auto strong = l.learned() ? (l.milestone ? std::to_wstring(l.milestone) : L"") : wide(l.code);
    if (size_t pos = strong.empty() ? s.npos : s.rfind(strong); pos != s.npos && b.text.layout)
        b.text.layout->SetDrawingEffect(brush(t, c.code).Get(), {(UINT32)pos, (UINT32)strong.size()});
    drawText(t, b.text, (b.w - b.text.w) / 2, (b.h - b.text.h) / 2, c.text);
}

void paintToast(ID2D1RenderTarget* t, const Text& s, float w, float h) {
    t->FillRoundedRectangle({{0, 0, w, h}, 10, 10}, brush(t, {.12f, .12f, .14f, .88f}).Get());
    drawText(t, s, (w - s.w) / 2, (h - s.h) / 2, {1, 1, 1, 1});
}

int px(float dip, float scale) { return (int)std::lround(dip * scale); }

} // namespace

Screen screenAt(POINT p) {
    HMONITOR m = MonitorFromPoint(p, MONITOR_DEFAULTTONEAREST);
    MONITORINFO mi{sizeof mi};
    GetMonitorInfoW(m, &mi);
    UINT x = 96, y = 96;
    GetDpiForMonitor(m, MDT_EFFECTIVE_DPI, &x, &y);
    auto& r = mi.rcWork;
    return {{r.left, r.top, r.right - r.left, r.bottom - r.top}, x / 96.f};
}

// MARK: - 透明視窗

void Overlay::unregister() { UnregisterClassW(kClass, g_module); }

LRESULT CALLBACK Overlay::proc(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_NCCREATE) {
        auto created = (Overlay*)((CREATESTRUCTW*)l)->lpCreateParams;
        SetWindowLongPtrW(h, GWLP_USERDATA, (LONG_PTR)created);
        created->hwnd_ = h;   // 建立期間的訊息就會用到
    }
    auto self = (Overlay*)GetWindowLongPtrW(h, GWLP_USERDATA);
    if (m == WM_NCDESTROY && self) {   // 擁有者視窗關閉時會一起被關掉
        SetWindowLongPtrW(h, GWLP_USERDATA, 0);
        self->hwnd_ = nullptr; self->shown_ = false;
        return DefWindowProcW(h, m, w, l);
    }
    if (m == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
    return self ? self->message(m, w, l) : DefWindowProcW(h, m, w, l);
}

LRESULT Overlay::message(UINT m, WPARAM w, LPARAM l) { return DefWindowProcW(hwnd_, m, w, l); }

void Overlay::destroy() { if (hwnd_) DestroyWindow(hwnd_); hwnd_ = nullptr; shown_ = false; }

void Overlay::hide() {
    if (visible()) ShowWindow(hwnd_, SW_HIDE);
    shown_ = false;
}

void Overlay::move(int x, int y) {
    frame_.x = x; frame_.y = y;
    if (hwnd_) SetWindowPos(hwnd_, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_NOACTIVATE);
}

void Overlay::present(HWND owner, const Rect& f, float scale, const Paint& paint, float alpha) {
    if (f.w <= 0 || f.h <= 0 || !d2d()) return;
    if (hwnd_ && owner != owner_) destroy();   // 要屬於正在打字的視窗，在開始功能表等地方才看得到
    if (!hwnd_) {
        WNDCLASSEXW c{sizeof c};
        c.style = CS_IME; c.lpfnWndProc = proc; c.hInstance = g_module; c.lpszClassName = kClass; c.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassExW(&c);
        DWORD ex = WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | (clickThrough() ? WS_EX_TRANSPARENT : 0);
        hwnd_ = CreateWindowExW(ex, kClass, L"", WS_POPUP, 0, 0, 0, 0, owner, nullptr, g_module, this);
        owner_ = owner;
        if (!hwnd_) return;
    }
    HDC screen = GetDC(nullptr), dc = CreateCompatibleDC(screen);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), f.w, -f.h, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    void* bits = nullptr;
    HBITMAP bmp = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    auto old = SelectObject(dc, bmp);
    if (!target_) {
        auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED));
        d2d()->CreateDCRenderTarget(&props, &target_);
    }
    RECT r{0, 0, f.w, f.h};
    if (bmp && target_ && SUCCEEDED(target_->BindDC(dc, &r))) {
        target_->SetDpi(96 * scale, 96 * scale);
        target_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
        target_->BeginDraw();
        target_->Clear({0, 0, 0, 0});
        paint(target_.Get());
        if (SUCCEEDED(target_->EndDraw())) {
            POINT to{f.x, f.y}, from{0, 0};
            SIZE size{f.w, f.h};
            BLENDFUNCTION blend{AC_SRC_OVER, 0, (BYTE)std::lround(alpha * 255), AC_SRC_ALPHA};
            UpdateLayeredWindow(hwnd_, screen, &to, &size, dc, &from, 0, &blend, ULW_ALPHA);
            frame_ = f;
            SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            shown_ = true;
        } else target_.Reset();
    }
    SelectObject(dc, old);
    DeleteObject(bmp);
    DeleteDC(dc);
    ReleaseDC(nullptr, screen);
}

// MARK: - 選字窗

void CandidateWindow::show(HWND owner, const State& s, const Settings& set, const Rect* caret) {
    fixed_ = set.fixed || !caret;
    POINT at{};
    if (caret) at = {caret->x, caret->y};
    else {
        RECT r{};
        GetWindowRect(GetForegroundWindow(), &r);
        at = {(r.left + r.right) / 2, (r.top + r.bottom) / 2};
    }
    screen_ = screenAt(at);
    auto& b = screen_.work;
    float k = screen_.scale;
    auto l = layoutCandidates(s, set, fixed_, b.w / k * .85f);
    Rect f{0, 0, px(l.w, k), px(l.h, k)};
    if (fixed_) {
        f.x = set.fixedX >= 0 ? b.x + (int)((int64_t)b.w * set.fixedX / 1000) - f.w / 2 : b.x + (b.w - f.w) / 2;
        f.y = set.fixedY >= 0 ? b.y + (int)((int64_t)b.h * set.fixedY / 1000) : b.bottom() - f.h - px(8, k);
        above_ = true;
    } else {
        f.x = caret->x;
        f.y = caret->bottom() + px(4, k);
        above_ = f.bottom() > b.bottom();   // 下面放不下就翻到游標上方
        if (above_) f.y = caret->y - f.h - px(4, k);
    }
    f.x = std::max(b.x, std::min(f.x, b.right() - f.w));
    f.y = std::max(b.y, std::min(f.y, b.bottom() - f.h));
    hits_.assign(s.items.size(), {});
    for (auto& p : l.pieces) if (p.index >= 0) hits_[p.index] = p.rect;
    if (!dragging_) present(owner, f, k, [&](ID2D1RenderTarget* t) { paintCandidates(t, l); }, fixed_ ? .92f : 1);
}

LRESULT CandidateWindow::message(UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_LBUTTONDOWN:
        down_ = true; dragging_ = false;
        grab_ = {GET_X_LPARAM(l), GET_Y_LPARAM(l)};
        SetCapture(hwnd_);
        return 0;
    case WM_MOUSEMOVE:
        if (down_ && fixed_) {
            int dx = GET_X_LPARAM(l) - grab_.x, dy = GET_Y_LPARAM(l) - grab_.y;
            if (!dragging_ && std::abs(dx) < 4 && std::abs(dy) < 4) return 0;   // 手抖不算拖曳
            dragging_ = true;
            auto& b = screen_.work;
            move(std::clamp(frame_.x + dx, b.x, std::max(b.x, b.right() - frame_.w)), std::clamp(frame_.y + dy, b.y, std::max(b.y, b.bottom() - frame_.h)));
            if (onMoved) onMoved();
        }
        return 0;
    case WM_CAPTURECHANGED: down_ = dragging_ = false; return 0;
    case WM_LBUTTONUP: {
        bool click = down_ && !dragging_, dragged = dragging_;
        auto b = screen_.work;
        ReleaseCapture();
        if (dragged)   // 位置只有兩個數字，由喵米程式存下來
            shared::send("fixed " + std::to_string((frame_.x + frame_.w / 2 - b.x) * 1000 / std::max(1, b.w)) + " " + std::to_string((frame_.y - b.y) * 1000 / std::max(1, b.h)));
        if (click) {
            float x = GET_X_LPARAM(l) / screen_.scale, y = GET_Y_LPARAM(l) / screen_.scale;
            for (size_t i = 0; i < hits_.size(); i++)
                if (auto& r = hits_[i]; x >= r.left && x < r.right && y >= r.top && y < r.bottom && onSelect) { auto f = onSelect; f(i); break; }
        }
        return 0;
    }
    }
    return Overlay::message(m, w, l);
}

// MARK: - 貓娘

bool Bubble::place(HWND owner, const Rect& cat, const Rect& panel, const Screen& s, bool growUp) {
    auto b = bubbleText(lesson_);
    auto spot = MascotMood::bubble(px(b.w, s.scale), px(b.h, s.scale), cat, panel, s.work, growUp);
    if (!spot) { hide(); return false; }
    bool horizontal = spot->side == Side::right || spot->side == Side::left;
    float tail = (horizontal ? cat.y + cat.h / 2 - spot->frame.y : cat.x + cat.w / 2 - spot->frame.x) / s.scale;
    present(owner, spot->frame, s.scale, [&](ID2D1RenderTarget* t) { paintBubble(t, lesson_, b, spot->side, tail); });
    return visible();
}

void Mascot::follow(HWND owner, const CandidateWindow& panel, bool fixed) {
    if (images().empty()) return;
    ownerWnd_ = owner;
    mood_.press(seconds());
    open_ = true;
    hideAt_ = 0;
    reposition(panel, fixed);
    refresh();
}

void Mascot::reposition(const CandidateWindow& panel, bool fixed) {
    if (!open_) return;
    panel_ = panel.frame();
    screen_ = panel.screen();
    growUp_ = fixed || panel.above();
    auto spot = MascotMood::beside(panel_, px(kMascot, screen_.scale), screen_.work, growUp_, px(4, screen_.scale));
    if (!spot) { hide(); bubble_.hide(); return; }
    spot_ = *spot;
    draw();
    if (speechUntil_) bubble_.place(ownerWnd_, spot_, panel_, screen_, growUp_);
}

void Mascot::draw() {
    double now = seconds();
    BOOL animate = TRUE;
    SystemParametersInfoW(SPI_GETCLIENTAREAANIMATION, 0, &animate, 0);
    drawn_ = !animate ? Face::idle : speechUntil_ ? speechFace_ : mood_.face(now);
    present(ownerWnd_, spot_, screen_.scale, [&](ID2D1RenderTarget* t) { paintMascot(t, drawn_); });
}

void Mascot::committed() {
    if (!visible()) return;
    mood_.press(seconds());
    refresh();
}

void Mascot::panelClosed(bool fixed) {
    if (!open_) return;
    open_ = false;
    hideAt_ = seconds() + (fixed ? 20 : 1.5);   // 每次送字都會關選字窗，立刻收掉會一直閃
    refresh();
}

bool Mascot::say(const Lesson& l) {
    if (!visible()) return false;
    bubble_.set(l);
    if (!bubble_.place(ownerWnd_, spot_, panel_, screen_, growUp_)) { speechUntil_ = 0; return false; }
    speechFace_ = l.learned() ? Face::combo : Face::typing;
    speechUntil_ = seconds() + 2;
    refresh();
    return true;
}

void Mascot::dismiss() {
    if (hwnd_) KillTimer(hwnd_, 1);
    hideAt_ = speechUntil_ = 0;
    open_ = false;
    bubble_.hide();
    hide();
}

void Mascot::refresh() {
    if (!hwnd_) return;
    KillTimer(hwnd_, 1);
    double now = seconds();
    if (speechUntil_ && now >= speechUntil_) { speechUntil_ = 0; bubble_.hide(); }
    double hideAt = hideAt_ ? std::max(hideAt_, speechUntil_) : 0;   // 話沒說完不收起
    if (hideAt && now >= hideAt) { dismiss(); return; }
    if (visible()) draw();
    double next = 0;
    for (double t : {hideAt, speechUntil_, mood_.nextChange(now).value_or(0)}) if (t && (!next || t < next)) next = t;
    if (next) SetTimer(hwnd_, 1, (UINT)std::max(10.0, (next - now) * 1000 + 10), nullptr);
}

LRESULT Mascot::message(UINT m, WPARAM w, LPARAM l) {
    if (m == WM_TIMER) { refresh(); return 0; }
    return Overlay::message(m, w, l);
}

// MARK: - 提示

void Toast::show(const std::string& text, double secs) {
    RECT r{};
    HWND front = GetForegroundWindow();
    GetWindowRect(front, &r);
    auto s = screenAt({(r.left + r.right) / 2, (r.top + r.bottom) / 2});
    auto t = makeText(wide(text), size_);
    float w = std::max(t.w + 32, 56.f), h = t.h + 16;
    Rect f{0, 0, px(w, s.scale), px(h, s.scale)};
    f.x = s.work.x + (s.work.w - f.w) / 2;
    f.y = s.work.y + (s.work.h - f.h) / 2 - px((float)offset_, s.scale);
    present(front, f, s.scale, [&](ID2D1RenderTarget* rt) { paintToast(rt, t, w, h); });
    if (hwnd_) SetTimer(hwnd_, 1, (UINT)(secs * 1000), nullptr);
}

LRESULT Toast::message(UINT m, WPARAM w, LPARAM l) {
    if (m == WM_TIMER) { KillTimer(hwnd_, 1); hide(); return 0; }
    return Overlay::message(m, w, l);
}

HICON modeIcon(bool english) {
    int n = GetSystemMetrics(SM_CXSMICON);
    BITMAPINFO bi{};
    bi.bmiHeader = {sizeof(BITMAPINFOHEADER), n, -n, 1, 32, BI_RGB, 0, 0, 0, 0, 0};
    DWORD* bits = nullptr;
    HDC dc = CreateCompatibleDC(nullptr);
    HBITMAP color = CreateDIBSection(dc, &bi, DIB_RGB_COLORS, (void**)&bits, nullptr, 0), mask = CreateBitmap(n, n, 1, 1, nullptr);
    HICON icon = nullptr;
    if (color && mask) {
        auto oldBmp = SelectObject(dc, color);
        HFONT font = CreateFontW(-n, 0, 0, 0, FW_NORMAL, 0, 0, 0, DEFAULT_CHARSET, 0, 0, ANTIALIASED_QUALITY, 0, kFont);
        auto oldFont = SelectObject(dc, font);
        SetTextColor(dc, 0xFFFFFF);
        SetBkMode(dc, TRANSPARENT);
        RECT r{0, 0, n, n};
        DrawTextW(dc, english ? L"英" : L"中", 1, &r, DT_CENTER | DT_VCENTER | DT_SINGLELINE | DT_NOCLIP);
        GdiFlush();
        // 白字的亮度就是透明度；工作列是淺色時改用黑字
        DWORD ink = registryFlag(L"SystemUsesLightTheme", false) ? 0 : 0xFF;
        for (int i = 0; i < n * n; i++) { DWORD a = bits[i] & 0xFF, v = ink * a / 255; bits[i] = a << 24 | v << 16 | v << 8 | v; }
        SelectObject(dc, oldFont); DeleteObject(font);
        SelectObject(dc, oldBmp);
        ICONINFO info{TRUE, 0, 0, mask, color};
        icon = CreateIconIndirect(&info);
    }
    DeleteObject(color); DeleteObject(mask); DeleteDC(dc);
    return icon;
}

// MARK: - 預覽圖（測試用）

/// 把選字窗、貓娘、泡泡與提示畫成一張 PNG，用來檢查外觀
extern "C" HRESULT MiaoMiRenderPreview(const wchar_t* path) {
    Com<IWICImagingFactory> f;
    HRESULT hr = CoCreateInstance(CLSID_WICImagingFactory, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&f));
    if (FAILED(hr)) return hr;
    const float k = 2, W = 720, H = 420;
    Com<IWICBitmap> bmp;
    f->CreateBitmap(UINT(W * k), UINT(H * k), GUID_WICPixelFormat32bppPBGRA, WICBitmapCacheOnLoad, &bmp);
    Com<ID2D1RenderTarget> t;
    auto props = D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_SOFTWARE, D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED), 96 * k, 96 * k);
    if (FAILED(hr = d2d()->CreateWicBitmapRenderTarget(bmp.Get(), &props, &t))) return hr;
    t->BeginDraw();
    t->Clear({.86f, .9f, .95f, 1});
    auto at = [&](float x, float y, auto draw) { t->SetTransform(D2D1::Matrix3x2F::Translation(x, y)); draw(); };
    Settings set;
    CandidateWindow::State s{{"喵", "米", "貓", "描", "瞄", "\U0002000B", "😀", "一二三四", "九"}, "1234567890", "ab", "", 0, 0, 3, true};
    auto v = layoutCandidates(s, set, false, 600);
    at(20, 20, [&] { paintCandidates(t.Get(), v); });
    at(20 + v.w + 4, 20, [&] { paintMascot(t.Get(), Face::typing); });
    set.horizontal = true;
    auto h = layoutCandidates(s, set, false, 600);
    at(230, 20, [&] { paintCandidates(t.Get(), h); });
    s.mode = "繁→簡"; set.bold = true;
    auto x = layoutCandidates(s, set, true, 480);
    at(230, 80, [&] { paintCandidates(t.Get(), x); });
    CandidateWindow::State two{{"好", "妤"}, "1234567890", "", "", -1, 0, 1, false};
    at(230, 140, [&] { paintCandidates(t.Get(), layoutCandidates(two, Settings{}, false, 480)); });
    int i = 0;
    for (auto side : {Side::right, Side::left, Side::above, Side::below}) {
        Lesson l{"好", i == 1 ? "" : "ab", i == 1 ? 50 : 0};
        auto b = bubbleText(l);
        at(300 + (i % 2) * 210.f, 140 + (i / 2) * 60.f, [&] { paintBubble(t.Get(), l, b, side, (side == Side::right || side == Side::left ? b.h : b.w) / 2); });
        i++;
    }
    i = 0;
    for (auto face : {Face::idle, Face::typing, Face::combo, Face::sleep}) at(300 + i++ * 64.f, 290, [&] { paintMascot(t.Get(), face); });
    float tx = 20;
    for (auto [text, size] : {std::pair{L"繁中", 36.f}, {L"罷 → ab / abc", 14.f}, {L",,AI", 14.f}}) {
        auto m = makeText(text, size);
        float w = std::max(m.w + 32, 56.f), th = m.h + 16;
        at(tx, 350, [&] { paintToast(t.Get(), m, w, th); });
        tx += w + 12;
    }
    if (FAILED(hr = t->EndDraw())) return hr;
    Com<IWICStream> out; Com<IWICBitmapEncoder> enc; Com<IWICBitmapFrameEncode> frame;
    f->CreateStream(&out);
    if (FAILED(hr = out->InitializeFromFilename(path, GENERIC_WRITE))) return hr;
    f->CreateEncoder(GUID_ContainerFormatPng, nullptr, &enc);
    enc->Initialize(out.Get(), WICBitmapEncoderNoCache);
    enc->CreateNewFrame(&frame, nullptr);
    frame->Initialize(nullptr);
    if (FAILED(hr = frame->WriteSource(bmp.Get(), nullptr))) return hr;
    frame->Commit();
    return enc->Commit();
}
