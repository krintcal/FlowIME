// FlowIME Windows Text Services Framework (TSF) COM Input Method DLL
// Direct2D + DirectWrite 32-bit ARGB per-pixel layered candidate rendering with:
// - True caret tracking (ITfContextView::GetTextExt + GetGUIThreadInfo fallback)
// - Mouse hover, click-to-select, click-to-page, 5x5 expandable grid, right-click pin/block menu
// - 120ms smooth sliding highlight capsule animation
// - Floating ModeIndicatorWindow ("中" / "EN" / "繁") on Shift / Ctrl+. / Ctrl+Shift+F
// - Custom data directory support & automatic config/theme hot-reload

#define NOMINMAX
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
#include <inputscope.h>
#include <msctf.h>
#include <olectl.h>
#include <richedit.h>
#include <shlobj.h>
#include <wrl/client.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <climits>
#include <functional>
#include <iterator>
#include <memory>
#include <mutex>
#include <new>
#include <utility>
#include <string>
#include <string_view>
#include <vector>
#include "flowime_c.h"
#include "../common/WinShared.hpp"
#include "WinAIPanel.hpp"

// {B8E5F412-9C7A-4D81-A342-61E9F4D8C101}
static const CLSID CLSID_FlowIMETextService = {
    0xb8e5f412, 0x9c7a, 0x4d81, {0xa3, 0x42, 0x61, 0xe9, 0xf4, 0xd8, 0xc1, 0x01}
};

// {B8E5F412-9C7A-4D81-A342-61E9F4D8C102}
static const GUID GUID_FlowIMEProfile = {
    0xb8e5f412, 0x9c7a, 0x4d81, {0xa3, 0x42, 0x61, 0xe9, 0xf4, 0xd8, 0xc1, 0x02}
};

static HINSTANCE g_hInst = nullptr;
static std::atomic<long> g_dllRefCount{0};

namespace {

using flowwin::Rgb8;
using flowwin::WinAppearance;
using flowwin::utf8_to_wide;

template <typename T>
inline void safe_release(T*& p) {
    if (p) {
        p->Release();
        p = nullptr;
    }
}

inline D2D1_COLOR_F rgba_f(uint8_t r, uint8_t g, uint8_t b, float a = 1.0f) {
    return D2D1::ColorF(r / 255.0f, g / 255.0f, b / 255.0f, a);
}

class PopupDpiContext {
public:
    PopupDpiContext() {
        if (set_context_) previous_ = set_context_(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    }
    ~PopupDpiContext() { if (previous_) set_context_(previous_); }

private:
    using SetContext = DPI_AWARENESS_CONTEXT (WINAPI*)(DPI_AWARENESS_CONTEXT);
    inline static const auto set_context_ = reinterpret_cast<SetContext>(
        GetProcAddress(GetModuleHandleW(L"user32.dll"), "SetThreadDpiAwarenessContext"));
    DPI_AWARENESS_CONTEXT previous_ = nullptr;
};

float monitor_scale(HMONITOR monitor) {
    using GetDpiForMonitorFn = HRESULT (WINAPI*)(HMONITOR, int, UINT*, UINT*);
    static const auto get_dpi_for_monitor = []() -> GetDpiForMonitorFn {
        HMODULE shcore = LoadLibraryW(L"shcore.dll");
        return shcore ? reinterpret_cast<GetDpiForMonitorFn>(GetProcAddress(shcore, "GetDpiForMonitor")) : nullptr;
    }();
    if (get_dpi_for_monitor && monitor) {
        UINT dpi_x = 0, dpi_y = 0;
        // MDT_EFFECTIVE_DPI == 0
        if (SUCCEEDED(get_dpi_for_monitor(monitor, 0, &dpi_x, &dpi_y)) && dpi_x > 0) {
            return static_cast<float>(dpi_x) / 96.0f;
        }
    }
    HDC screen = GetDC(nullptr);
    if (!screen) return 1.0f;
    const int system_dpi = GetDeviceCaps(screen, LOGPIXELSX);
    ReleaseDC(nullptr, screen);
    return system_dpi > 0 ? static_cast<float>(system_dpi) / 96.0f : 1.0f;
}

class WindowClass {
public:
    explicit WindowClass(const wchar_t* name) : name_(name) {}

    bool acquire(WNDPROC proc) {
        std::lock_guard lock(mutex_);
        if (!users_) {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = proc;
            wc.hInstance = g_hInst;
            wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
            wc.lpszClassName = name_;
            if (!RegisterClassExW(&wc)) return false;
        }
        ++users_;
        return true;
    }
    void release() {
        std::lock_guard lock(mutex_);
        if (--users_ == 0) UnregisterClassW(name_, g_hInst);
    }

private:
    const wchar_t* name_;
    std::mutex mutex_;
    unsigned users_ = 0;
};

class LayeredSurface {
public:
    LayeredSurface(int width, int height) {
        screen = GetDC(nullptr);
        if (!screen) return;
        memory = CreateCompatibleDC(screen);
        if (!memory) return;
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = width;
        bmi.bmiHeader.biHeight = -height;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        bitmap_ = CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        if (bitmap_ && bits) old_ = SelectObject(memory, bitmap_);
    }
    ~LayeredSurface() {
        if (*this) SelectObject(memory, old_);
        if (memory) DeleteDC(memory);
        if (bitmap_) DeleteObject(bitmap_);
        if (screen) ReleaseDC(nullptr, screen);
    }
    explicit operator bool() const { return old_ && old_ != HGDI_ERROR; }

    HDC screen = nullptr;
    HDC memory = nullptr;

private:
    HBITMAP bitmap_ = nullptr;
    HGDIOBJ old_ = nullptr;
};

inline bool pt_in_rectf(const D2D1_RECT_F& r, float x, float y) {
    return x >= r.left && x <= r.right && y >= r.top && y <= r.bottom;
}

// ---------- Floating Mode Indicator Pill (replica of macOS ModeIndicatorWindow) ----------
class WinModeIndicator {
public:
    ~WinModeIndicator() { destroy(); }

    void flash(const std::wstring& badge, const RECT& caret_rc, const WinAppearance& app) {
        if (badge.empty()) return;
        if (!ensure_resources()) return;

        badge_ = badge;
        app_ = app;
        const PopupDpiContext dpi;
        POINT anchor{caret_rc.left, caret_rc.top};
        const auto monitor = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
        scale_ = monitor_scale(monitor);

        float font_px = 13.0f * scale_;
        IDWriteTextFormat* fmt = nullptr;
        dwrite_->CreateTextFormat(L"Microsoft YaHei UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                  DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, font_px, L"zh-CN", &fmt);
        float text_w = 24.0f * scale_;
        if (fmt) {
            fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
            fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            IDWriteTextLayout* lay = nullptr;
            if (SUCCEEDED(dwrite_->CreateTextLayout(badge.c_str(), static_cast<UINT32>(badge.size()), fmt, 200.0f, 40.0f, &lay)) && lay) {
                DWRITE_TEXT_METRICS m{};
                if (SUCCEEDED(lay->GetMetrics(&m))) text_w = m.widthIncludingTrailingWhitespace;
                lay->Release();
            }
            fmt->Release();
        }

        pad_ = 10.0f * scale_;
        pill_w_ = std::max(34.0f * scale_, text_w + 18.0f * scale_);
        pill_h_ = 26.0f * scale_;
        win_w_ = static_cast<int>(std::ceil(pill_w_ + pad_ * 2.0f));
        win_h_ = static_cast<int>(std::ceil(pill_h_ + pad_ * 2.0f));

        int px = caret_rc.left;
        int py = caret_rc.top - static_cast<int>(std::ceil(pill_h_ + 8.0f * scale_));
        MONITORINFO mi{sizeof(mi)};
        if (GetMonitorInfoW(monitor, &mi)) {
            if (py < mi.rcWork.top + 6) py = caret_rc.bottom + static_cast<int>(6.0f * scale_);
            if (px + static_cast<int>(pill_w_) > mi.rcWork.right - 8) px = mi.rcWork.right - static_cast<int>(pill_w_) - 8;
            if (px < mi.rcWork.left + 8) px = mi.rcWork.left + 8;
        }
        win_x_ = px - static_cast<int>(std::lround(pad_));
        win_y_ = py - static_cast<int>(std::lround(pad_));

        start_ms_ = GetTickCount64();
        if (!SetTimer(hwnd_, kTimerId, 16, nullptr)) {
            ShowWindow(hwnd_, SW_HIDE);
            return;
        }
        render(1.0f);
    }

    void hide() {
        if (!hwnd_) return;
        KillTimer(hwnd_, kTimerId);
        ShowWindow(hwnd_, SW_HIDE);
    }

    void destroy() {
        if (hwnd_) {
            KillTimer(hwnd_, kTimerId);
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
            window_class_.release();
        }
        safe_release(dc_rt_);
        safe_release(dwrite_);
        safe_release(d2d_);
    }

private:
    inline static WindowClass window_class_{L"FlowIMEModeIndicatorD2D"};
    static constexpr UINT_PTR kTimerId = 41;
    HWND hwnd_ = nullptr;
    ID2D1Factory* d2d_ = nullptr;
    IDWriteFactory* dwrite_ = nullptr;
    ID2D1DCRenderTarget* dc_rt_ = nullptr;
    std::wstring badge_;
    WinAppearance app_{};
    float scale_ = 1.0f, pad_ = 10.0f, pill_w_ = 36.0f, pill_h_ = 26.0f;
    int win_x_ = 0, win_y_ = 0, win_w_ = 56, win_h_ = 46;
    uint64_t start_ms_ = 0;

    bool ensure_resources() {
        if (!hwnd_) {
            if (!window_class_.acquire(wnd_proc)) return false;
            const PopupDpiContext dpi;
            hwnd_ = CreateWindowExW(
                WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_TRANSPARENT | WS_EX_LAYERED,
                L"FlowIMEModeIndicatorD2D", L"", WS_POPUP, 0, 0, 10, 10,
                nullptr, nullptr, g_hInst, this);
            if (!hwnd_) {
                window_class_.release();
                return false;
            }
        }
        if (!d2d_ && (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d_)) || !d2d_)) return false;
        if (!dwrite_ && (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&dwrite_))) || !dwrite_)) return false;
        if (!dc_rt_) {
            D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                96.0f, 96.0f);
            if (FAILED(d2d_->CreateDCRenderTarget(&props, &dc_rt_)) || !dc_rt_) return false;
        }
        return d2d_ && dwrite_ && dc_rt_;
    }

    void lose_render_target() { safe_release(dc_rt_); }

    void render(float alpha_mul) {
        if (!ensure_resources()) return;
        LayeredSurface surface(win_w_, win_h_);
        if (!surface) return;

        RECT bindRc{0, 0, win_w_, win_h_};
        HRESULT hr = dc_rt_->BindDC(surface.memory, &bindRc);
        if (SUCCEEDED(hr)) {
            const bool dark = flowwin::resolve_is_dark(app_);
            const Rgb8 acc = flowwin::resolve_accent_rgb(app_);
            const float ox = pad_, oy = pad_;
            const float r = 8.5f * scale_;

            dc_rt_->BeginDraw();
            dc_rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            dc_rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            dc_rt_->Clear(D2D1::ColorF(0, 0, 0, 0));

            ID2D1SolidColorBrush* br = nullptr;
            hr = dc_rt_->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.14f), &br);
            if (FAILED(hr) || !br) {
                const HRESULT draw = dc_rt_->EndDraw();
                safe_release(br);
                if (hr == D2DERR_RECREATE_TARGET || draw == D2DERR_RECREATE_TARGET) lose_render_target();
                return;
            }

            // Soft shadow
            for (int i = 0; i < 3; ++i) {
                float sp = (5.0f - i * 1.6f) * scale_;
                br->SetColor(D2D1::ColorF(0, 0, 0, (dark ? 0.12f : 0.05f) * (i + 1) * 0.5f));
                dc_rt_->FillRoundedRectangle(D2D1::RoundedRect(
                    D2D1::RectF(ox - sp * 0.4f, oy + 2.0f * scale_ - sp * 0.2f, ox + pill_w_ + sp * 0.4f, oy + pill_h_ + 2.0f * scale_ + sp * 0.4f),
                    r + sp * 0.3f, r + sp * 0.3f), br);
            }

            // Pill fill & border
            br->SetColor(dark ? rgba_f(28, 30, 35, 0.92f) : rgba_f(255, 255, 255, 0.94f));
            D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(ox, oy, ox + pill_w_, oy + pill_h_), r, r);
            dc_rt_->FillRoundedRectangle(rr, br);
            br->SetColor(dark ? rgba_f(255, 255, 255, 0.15f) : rgba_f(0, 0, 0, 0.10f));
            dc_rt_->DrawRoundedRectangle(rr, br, 1.0f);

            // Badge text
            IDWriteTextFormat* fmt = nullptr;
            dwrite_->CreateTextFormat(L"Microsoft YaHei UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                      DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13.0f * scale_, L"zh-CN", &fmt);
            if (fmt) {
                fmt->SetTextAlignment(DWRITE_TEXT_ALIGNMENT_CENTER);
                fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
                bool accent_badge = (badge_ == L"中" || badge_ == L"繁" || badge_ == L"简");
                br->SetColor(accent_badge ? rgba_f(acc.r, acc.g, acc.b, 1.0f)
                                          : (dark ? rgba_f(240, 242, 246, 0.92f) : rgba_f(32, 34, 38, 0.88f)));
                dc_rt_->DrawText(badge_.c_str(), static_cast<UINT32>(badge_.size()), fmt,
                                 D2D1::RectF(ox, oy, ox + pill_w_, oy + pill_h_), br);
                fmt->Release();
            }
            safe_release(br);
            hr = dc_rt_->EndDraw();
        }

        if (hr == D2DERR_RECREATE_TARGET) lose_render_target();
        if (FAILED(hr)) return;
        const PopupDpiContext dpi;
        POINT ptDst{win_x_, win_y_};
        SIZE szWnd{win_w_, win_h_};
        POINT ptSrc{0, 0};
        BYTE alpha = static_cast<BYTE>(std::clamp(std::lround(alpha_mul * 255.0f), 0L, 255L));
        BLENDFUNCTION bf{AC_SRC_OVER, 0, alpha, AC_SRC_ALPHA};
        if (UpdateLayeredWindow(hwnd_, surface.screen, &ptDst, &szWnd, surface.memory, &ptSrc, 0, &bf, ULW_ALPHA)) {
            SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
    }

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) try {
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        if (msg == WM_DPICHANGED) return 0;
        auto* self = reinterpret_cast<WinModeIndicator*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_TIMER && wp == kTimerId && self) {
            uint64_t elapsed = GetTickCount64() - self->start_ms_;
            if (elapsed < 620) {
                if (!self->dc_rt_ || !IsWindowVisible(hwnd)) self->render(1.0f);
                return 0;
            }
            if (elapsed >= 820) {
                KillTimer(hwnd, kTimerId);
                ShowWindow(hwnd, SW_HIDE);
                return 0;
            }
            float t = static_cast<float>(elapsed - 620) / 200.0f;
            self->render(1.0f - t);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    } catch (...) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};

// ---------- Interactive Direct2D + DirectWrite + 32-bit ARGB Candidate Panel ----------
class WinCandidateWindow {
public:
    std::function<void(size_t)> on_select_candidate;
    std::function<void(int32_t)> on_page_delta;
    std::function<void()> on_toggle_expand;
    std::function<void(size_t)> on_pin_candidate;
    std::function<void(size_t)> on_block_candidate;

    WinCandidateWindow() = default;
    uint64_t generation() const { return generation_; }
    IUnknown* owner = nullptr;
    ~WinCandidateWindow() { destroy(); }

    void set_appearance(const WinAppearance& a) {
        appearance_ = a;
    }

    void show(const FlowResponseC* resp, const RECT& caret_rc) {
        ++generation_;
        if (!resp) return;
        if (!ensure_resources()) return;

        preedit_ = resp->preedit_display ? utf8_to_wide(resp->preedit_display) : L"";
        aux_hint_ = resp->aux_hint ? utf8_to_wide(resp->aux_hint) : L"";
        items_.clear();
        for (size_t i = 0; i < resp->candidate_count; ++i) {
            items_.push_back(resp->candidates[i].text ? utf8_to_wide(resp->candidates[i].text) : L"");
        }
        highlighted_ = resp->highlighted_index;
        has_prev_ = resp->has_prev_page;
        has_next_ = resp->has_next_page;
        expanded_grid_ = resp->expanded_grid;
        hovered_idx_ = -1;
        hovered_ctrl_ = 0;

        const PopupDpiContext dpi;
        const POINT anchor{caret_rc.left, caret_rc.top};
        const HMONITOR mon = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
        MONITORINFO mi{sizeof(mi)};
        const bool have_work_area = GetMonitorInfoW(mon, &mi) != FALSE;
        const float available_w = have_work_area ? static_cast<float>(mi.rcWork.right - mi.rcWork.left) : 1920.0f;
        const float available_h = have_work_area ? static_cast<float>(mi.rcWork.bottom - mi.rcWork.top) : 1080.0f;
        float scale = std::min(monitor_scale(mon), available_w / 220.0f);
        if (scale <= 0.0f || available_h <= 0.0f) { hide(); return; }

        Layout next_lo = compute_layout(scale, available_w);
        const float needed_h = next_lo.panel_h + next_lo.shadow_pad * 2.0f;
        if (needed_h > available_h) {
            scale *= available_h / (needed_h + 1.0f);
            next_lo = compute_layout(scale, available_w);
        }
        const int win_w = static_cast<int>(std::ceil(next_lo.panel_w + next_lo.shadow_pad * 2.0f));
        const int win_h = static_cast<int>(std::ceil(next_lo.panel_h + next_lo.shadow_pad * 2.0f));
        const int pad = static_cast<int>(std::lround(next_lo.shadow_pad));
        win_x_ = caret_rc.left - pad;
        win_y_ = caret_rc.bottom + static_cast<int>(6.0f * scale) - pad;
        if (have_work_area) {
            if (win_y_ + win_h > mi.rcWork.bottom) win_y_ = caret_rc.top - win_h;
            win_x_ = std::clamp(win_x_, static_cast<int>(mi.rcWork.left),
                                std::max(static_cast<int>(mi.rcWork.left), static_cast<int>(mi.rcWork.right) - win_w));
            win_y_ = std::clamp(win_y_, static_cast<int>(mi.rcWork.top),
                                std::max(static_cast<int>(mi.rcWork.top), static_cast<int>(mi.rcWork.bottom) - win_h));
        }
        win_w_ = win_w;
        win_h_ = win_h;

        bool was_visible = IsWindowVisible(hwnd_) != FALSE;
        bool same_shape = was_visible && (std::abs(next_lo.panel_w - layout_.panel_w) < 2.0f) &&
                          (std::abs(next_lo.panel_h - layout_.panel_h) < 2.0f);
        layout_ = std::move(next_lo);

        if (highlighted_ < layout_.items.size()) {
            D2D1_RECT_F target = layout_.items[highlighted_].box;
            if (same_shape && has_anim_rect_) {
                anim_start_rect_ = anim_curr_rect_;
                anim_target_rect_ = target;
                anim_start_ms_ = GetTickCount64();
                animating_ = SetTimer(hwnd_, kAnimTimerId, 16, nullptr) != 0;
                if (!animating_) anim_curr_rect_ = target;
            } else {
                anim_curr_rect_ = target;
                anim_target_rect_ = target;
                has_anim_rect_ = true;
                animating_ = false;
                KillTimer(hwnd_, kAnimTimerId);
            }
        } else {
            has_anim_rect_ = false;
            animating_ = false;
        }

        wanted_ = true;
        render_layered();
    }

    void hide() {
        ++generation_;
        wanted_ = false;
        if (hwnd_) {
            KillTimer(hwnd_, kAnimTimerId);
            animating_ = false;
            has_anim_rect_ = false;
            ShowWindow(hwnd_, SW_HIDE);
        }
    }

    void destroy() {
        if (hwnd_) {
            KillTimer(hwnd_, kAnimTimerId);
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
            window_class_.release();
        }
        safe_release(dc_rt_);
        safe_release(dwrite_factory_);
        safe_release(d2d_factory_);
    }

private:
    inline static WindowClass window_class_{L"FlowIMECandidateWindowD2D"};
    static constexpr UINT_PTR kAnimTimerId = 42;
    HWND hwnd_ = nullptr;
    ID2D1Factory* d2d_factory_ = nullptr;
    IDWriteFactory* dwrite_factory_ = nullptr;
    ID2D1DCRenderTarget* dc_rt_ = nullptr;

    bool wanted_ = false;
    uint64_t generation_ = 0;
    uint64_t rendered_generation_ = 0;
    WinAppearance appearance_{};
    std::wstring preedit_;
    std::wstring aux_hint_;
    std::vector<std::wstring> items_;
    size_t highlighted_ = 0;
    bool has_prev_ = false;
    bool has_next_ = false;
    bool expanded_grid_ = false;

    int win_x_ = 0, win_y_ = 0, win_w_ = 200, win_h_ = 60;
    int hovered_idx_ = -1;
    int hovered_ctrl_ = 0; // 0=none, 1=prev, 2=next, 3=expand
    bool tracking_mouse_ = false;

    bool has_anim_rect_ = false;
    bool animating_ = false;
    D2D1_RECT_F anim_start_rect_{};
    D2D1_RECT_F anim_curr_rect_{};
    D2D1_RECT_F anim_target_rect_{};
    uint64_t anim_start_ms_ = 0;

    std::wstring font_serif_;
    std::wstring font_sans_;
    std::wstring font_ui_;
    bool fonts_probed_ = false;

    struct Palette {
        D2D1_COLOR_F bg;
        D2D1_COLOR_F border;
        D2D1_COLOR_F top_rim;
        D2D1_COLOR_F text;
        D2D1_COLOR_F sub;
        D2D1_COLOR_F pre_text;
        D2D1_COLOR_F sep;
        D2D1_COLOR_F accent;
        D2D1_COLOR_F hover_bg;
        D2D1_COLOR_F keycap_bg;
        D2D1_COLOR_F keycap_border;
        D2D1_COLOR_F keycap_lip;
        bool dark;
    };

    struct ItemLayout {
        D2D1_RECT_F box;
        D2D1_RECT_F num_rect;
        D2D1_RECT_F text_rect;
        std::wstring num;
        std::wstring text;
    };

    struct Layout {
        float scale = 1.0f;
        float shadow_pad = 16.0f;
        float panel_w = 180.0f;
        float panel_h = 48.0f;
        float panel_radius = 12.0f;
        float pill_radius = 8.0f;
        float pad_x = 10.0f;
        float pad_y = 8.0f;
        float item_h = 30.0f;
        float font_px = 15.5f;
        float pre_px = 13.0f;
        float num_px = 12.5f;
        bool show_pre = false;
        bool is_inline_pill = false;
        bool is_vertical = false;
        bool is_grid = false;
        D2D1_RECT_F pre_rect{};
        float sep_y = 0.0f;
        std::vector<ItemLayout> items;
        bool show_controls = false;
        float ctrl_div_x = 0.0f;
        D2D1_RECT_F prev_btn{};
        D2D1_RECT_F next_btn{};
        D2D1_RECT_F expand_btn{};
    };

    Layout layout_{};

    bool ensure_resources() {
        if (!hwnd_) {
            if (!window_class_.acquire(wnd_proc)) return false;

            hwnd_ = CreateWindowExW(
                WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
                L"FlowIMECandidateWindowD2D",
                L"",
                WS_POPUP,
                0, 0, 10, 10,
                nullptr, nullptr, g_hInst, this
            );
            if (!hwnd_) {
                window_class_.release();
                return false;
            }
        }
        if (!d2d_factory_ && (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d_factory_)) || !d2d_factory_)) return false;
        if (!dwrite_factory_ && (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory), reinterpret_cast<IUnknown**>(&dwrite_factory_))) || !dwrite_factory_)) return false;
        if (!dc_rt_) {
            D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                96.0f, 96.0f);
            if (FAILED(d2d_factory_->CreateDCRenderTarget(&props, &dc_rt_)) || !dc_rt_) return false;
        }
        if (!d2d_factory_ || !dwrite_factory_ || !dc_rt_) return false;
        if (!fonts_probed_ && dwrite_factory_) {
            fonts_probed_ = true;
            IDWriteFontCollection* coll = nullptr;
            if (SUCCEEDED(dwrite_factory_->GetSystemFontCollection(&coll)) && coll) {
                auto pick = [&](const std::vector<const wchar_t*>& cands, const wchar_t* fallback) -> std::wstring {
                    for (const wchar_t* n : cands) {
                        UINT32 idx = 0;
                        BOOL exists = FALSE;
                        if (SUCCEEDED(coll->FindFamilyName(n, &idx, &exists)) && exists) return n;
                    }
                    return fallback;
                };
                font_serif_ = pick({L"Noto Serif SC", L"Source Han Serif SC", L"STSong", L"STZhongsong", L"FangSong", L"Microsoft YaHei UI"}, L"Microsoft YaHei UI");
                font_sans_ = pick({L"Microsoft YaHei UI", L"Noto Sans SC", L"Segoe UI"}, L"Segoe UI");
                font_ui_ = pick({L"Segoe UI Variable Text", L"Segoe UI", L"Microsoft YaHei UI"}, L"Segoe UI");
                coll->Release();
            } else {
                font_serif_ = L"Microsoft YaHei UI";
                font_sans_ = L"Microsoft YaHei UI";
                font_ui_ = L"Segoe UI";
            }
        }
        return true;
    }

    static Palette resolve_palette(const WinAppearance& app) {
        const bool dark = flowwin::resolve_is_dark(app);
        const Rgb8 acc = flowwin::resolve_accent_rgb(app);
        const float op = static_cast<float>(std::clamp(app.panel_opacity, 0.72, 1.0));
        Palette p{};
        p.dark = dark;
        p.accent = rgba_f(acc.r, acc.g, acc.b, 1.0f);
        p.hover_bg = dark ? rgba_f(255, 255, 255, 0.085f) : rgba_f(0, 0, 0, 0.055f);
        p.top_rim = dark ? rgba_f(255, 255, 255, 0.12f) : rgba_f(255, 255, 255, 0.78f);
        p.keycap_bg = dark ? rgba_f(46, 48, 56, 1.0f) : rgba_f(254, 254, 254, 1.0f);
        p.keycap_border = dark ? rgba_f(255, 255, 255, 0.11f) : rgba_f(0, 0, 0, 0.08f);
        p.keycap_lip = dark ? rgba_f(0, 0, 0, 0.78f) : rgba_f(184, 190, 200, 1.0f);

        switch (app.visual_style) {
            case 1:
                p.bg = dark ? rgba_f(24, 26, 31, std::min(1.0f, op * 0.95f)) : rgba_f(255, 255, 255, std::min(1.0f, op * 0.96f));
                p.border = dark ? rgba_f(255, 255, 255, 0.14f) : rgba_f(0, 0, 0, 0.085f);
                p.text = dark ? rgba_f(255, 255, 255, 0.94f) : rgba_f(20, 22, 26, 0.90f);
                p.sub = dark ? rgba_f(255, 255, 255, 0.48f) : rgba_f(0, 0, 0, 0.44f);
                p.pre_text = dark ? rgba_f(255, 255, 255, 0.80f) : rgba_f(0, 0, 0, 0.70f);
                p.sep = dark ? rgba_f(255, 255, 255, 0.10f) : rgba_f(0, 0, 0, 0.07f);
                break;
            case 2:
                p.bg = dark ? rgba_f(25, 26, 30, op) : rgba_f(229, 232, 237, op);
                p.border = dark ? rgba_f(255, 255, 255, 0.14f) : rgba_f(0, 0, 0, 0.12f);
                p.text = dark ? rgba_f(255, 255, 255, 0.94f) : rgba_f(24, 26, 30, 0.90f);
                p.sub = dark ? rgba_f(255, 255, 255, 0.48f) : rgba_f(0, 0, 0, 0.45f);
                p.pre_text = dark ? rgba_f(255, 255, 255, 0.78f) : rgba_f(0, 0, 0, 0.68f);
                p.sep = dark ? rgba_f(255, 255, 255, 0.10f) : rgba_f(0, 0, 0, 0.08f);
                break;
            case 3:
                p.bg = dark ? rgba_f(34, 29, 23, op) : rgba_f(247, 241, 227, op);
                p.border = dark ? rgba_f(92, 77, 59, 0.95f) : rgba_f(214, 199, 173, 0.95f);
                p.top_rim = dark ? rgba_f(255, 238, 214, 0.08f) : rgba_f(255, 255, 255, 0.65f);
                p.text = dark ? rgba_f(240, 227, 207, 1.0f) : rgba_f(59, 46, 33, 1.0f);
                p.sub = dark ? rgba_f(184, 166, 143, 0.78f) : rgba_f(115, 94, 71, 0.68f);
                p.pre_text = dark ? rgba_f(223, 208, 186, 0.92f) : rgba_f(91, 72, 52, 0.88f);
                p.sep = dark ? rgba_f(214, 199, 173, 0.16f) : rgba_f(140, 118, 86, 0.18f);
                break;
            case 4:
                p.bg = dark ? rgba_f(22, 25, 30, op) : rgba_f(246, 248, 250, op);
                p.border = dark ? rgba_f(255, 255, 255, 0.15f) : rgba_f(0, 0, 0, 0.11f);
                p.text = dark ? rgba_f(255, 255, 255, 0.94f) : rgba_f(20, 24, 30, 0.90f);
                p.sub = dark ? rgba_f(255, 255, 255, 0.48f) : rgba_f(0, 0, 0, 0.44f);
                p.pre_text = dark ? rgba_f(255, 255, 255, 0.78f) : rgba_f(0, 0, 0, 0.68f);
                p.sep = dark ? rgba_f(255, 255, 255, 0.10f) : rgba_f(0, 0, 0, 0.075f);
                break;
            case 5:
                p.bg = dark ? rgba_f(24, 23, 21, op) : rgba_f(250, 249, 245, op);
                p.border = dark ? rgba_f(49, 47, 43, 1.0f) : rgba_f(230, 223, 216, 1.0f);
                p.top_rim = dark ? rgba_f(255, 250, 242, 0.07f) : rgba_f(255, 255, 255, 0.85f);
                p.text = dark ? rgba_f(250, 249, 245, 1.0f) : rgba_f(20, 20, 19, 1.0f);
                p.sub = dark ? rgba_f(160, 157, 150, 0.90f) : rgba_f(108, 106, 100, 0.86f);
                p.pre_text = dark ? rgba_f(216, 212, 204, 0.92f) : rgba_f(74, 72, 66, 0.88f);
                p.sep = dark ? rgba_f(255, 255, 255, 0.10f) : rgba_f(20, 20, 19, 0.08f);
                break;
            case 0:
            default:
                p.bg = dark ? rgba_f(30, 32, 37, std::min(0.96f, op * 0.90f)) : rgba_f(252, 253, 255, std::min(0.97f, op * 0.92f));
                p.border = dark ? rgba_f(255, 255, 255, 0.16f) : rgba_f(0, 0, 0, 0.09f);
                p.text = dark ? rgba_f(255, 255, 255, 0.94f) : rgba_f(20, 22, 26, 0.89f);
                p.sub = dark ? rgba_f(255, 255, 255, 0.48f) : rgba_f(0, 0, 0, 0.43f);
                p.pre_text = dark ? rgba_f(255, 255, 255, 0.82f) : rgba_f(0, 0, 0, 0.72f);
                p.sep = dark ? rgba_f(255, 255, 255, 0.10f) : rgba_f(0, 0, 0, 0.07f);
                break;
        }
        return p;
    }

    IDWriteTextFormat* make_format(const std::wstring& family, float px, DWRITE_FONT_WEIGHT weight, DWRITE_TEXT_ALIGNMENT align = DWRITE_TEXT_ALIGNMENT_LEADING) const {
        IDWriteTextFormat* fmt = nullptr;
        if (SUCCEEDED(dwrite_factory_->CreateTextFormat(
                family.c_str(), nullptr, weight, DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL,
                px, L"zh-CN", &fmt)) && fmt) {
            fmt->SetTextAlignment(align);
            fmt->SetParagraphAlignment(DWRITE_PARAGRAPH_ALIGNMENT_CENTER);
            fmt->SetWordWrapping(DWRITE_WORD_WRAPPING_NO_WRAP);
            DWRITE_TRIMMING trim{DWRITE_TRIMMING_GRANULARITY_CHARACTER, 0, 0};
            IDWriteInlineObject* ellipsis = nullptr;
            if (SUCCEEDED(dwrite_factory_->CreateEllipsisTrimmingSign(fmt, &ellipsis)) && ellipsis) {
                fmt->SetTrimming(&trim, ellipsis);
                ellipsis->Release();
            }
        }
        return fmt;
    }

    float measure_text_w(const std::wstring& text, IDWriteTextFormat* fmt, float max_w = 1000.0f) const {
        if (text.empty() || !fmt) return 0.0f;
        IDWriteTextLayout* layout = nullptr;
        float w = 0.0f;
        if (SUCCEEDED(dwrite_factory_->CreateTextLayout(
                text.c_str(), static_cast<UINT32>(text.size()), fmt, max_w, 100.0f, &layout)) && layout) {
            DWRITE_TEXT_METRICS m{};
            if (SUCCEEDED(layout->GetMetrics(&m))) w = m.widthIncludingTrailingWhitespace;
            layout->Release();
        }
        return w;
    }

    Layout compute_layout(float scale, float available_w) const {
        const auto& app = appearance_;
        const bool is_geek = (app.visual_style == 4);
        const bool is_keycap = (app.visual_style == 2);
        const bool is_serif = (app.visual_style == 3 || app.visual_style == 5);
        const bool is_grid = expanded_grid_ && items_.size() > 1;
        const bool is_vertical = !is_grid && (app.layout == 1);
        const bool is_inline_pill = !is_grid && !is_vertical && (app.visual_style == 1);
        const bool show_pre = app.show_preedit_in_panel && !preedit_.empty();

        Layout lo{};
        lo.scale = scale;
        lo.shadow_pad = 16.0f * scale;
        lo.show_pre = show_pre;
        lo.is_inline_pill = is_inline_pill;
        lo.is_vertical = is_vertical;
        lo.is_grid = is_grid;
        lo.font_px = static_cast<float>(std::clamp(app.font_size, 13.0, 22.0)) * scale;
        lo.pre_px = std::max(11.5f * scale, lo.font_px - 2.3f * scale);
        lo.num_px = std::max(10.8f * scale, lo.font_px - 3.0f * scale);

        const std::wstring& cand_fam = is_serif ? font_serif_ : font_sans_;
        IDWriteTextFormat* preFmt = make_format(font_ui_, lo.pre_px, DWRITE_FONT_WEIGHT_MEDIUM);
        IDWriteTextFormat* numFmt = make_format(font_ui_, lo.num_px, DWRITE_FONT_WEIGHT_REGULAR);
        IDWriteTextFormat* candFmt = make_format(cand_fam, lo.font_px, DWRITE_FONT_WEIGHT_REGULAR);
        IDWriteTextFormat* actFmt = make_format(cand_fam, lo.font_px, DWRITE_FONT_WEIGHT_MEDIUM);

        lo.pad_x = (is_geek ? 7.0f : 10.0f) * scale;
        lo.pad_y = (is_geek ? 6.0f : 8.0f) * scale;
        lo.item_h = lo.font_px + (is_geek ? 10.0f : 13.0f) * scale;

        const float item_pad_x = (is_geek ? 7.5f : (is_inline_pill ? 11.0f : 9.5f)) * scale;
        const float num_gap = (is_geek ? 4.5f : 5.5f) * scale;
        const float item_gap = (is_geek ? 3.5f : (is_keycap ? 6.0f : 5.0f)) * scale;
        const float max_word_w = (is_vertical ? 300.0f : 220.0f) * scale;

        const float max_panel_w = std::max(100.0f * scale, available_w - 2.0f * lo.shadow_pad - 2.0f);
        float pre_w = show_pre ? std::min(measure_text_w(preedit_, preFmt), max_panel_w - 36.0f * scale) : 0.0f;
        if (is_inline_pill) pre_w = std::min(pre_w, max_panel_w * 0.25f);
        float pre_h = lo.pre_px + 5.0f * scale;
        float row_y = lo.pad_y;

        if (show_pre && !is_inline_pill) {
            lo.pre_rect = D2D1::RectF(lo.pad_x + 4.0f * scale, lo.pad_y, lo.pad_x + 4.0f * scale + pre_w + 8.0f * scale, lo.pad_y + pre_h);
            lo.sep_y = lo.pad_y + pre_h + 4.5f * scale;
            row_y = lo.sep_y + 6.0f * scale;
        }

        lo.show_controls = (has_prev_ || has_next_ || expanded_grid_ || items_.size() >= 3);
        const float btn_s = 20.0f * scale;

        if (is_grid) {
            constexpr size_t kCols = 5;
            const size_t rows = (items_.size() + kCols - 1) / kCols;
            float cell_w = 78.0f * scale;
            for (size_t i = 0; i < items_.size(); ++i) {
                float ww = std::min(measure_text_w(items_[i], candFmt), 120.0f * scale);
                cell_w = std::max(cell_w, ww + item_pad_x * 2.0f + 16.0f * scale);
            }
            cell_w = std::min({cell_w, 148.0f * scale,
                               (max_panel_w - lo.pad_x * 2.0f - static_cast<float>(kCols - 1) * item_gap) / kCols});
            float grid_w = static_cast<float>(kCols) * cell_w + static_cast<float>(kCols - 1) * item_gap;
            for (size_t i = 0; i < items_.size(); ++i) {
                size_t r = i / kCols;
                size_t c = i % kCols;
                float x = lo.pad_x + static_cast<float>(c) * (cell_w + item_gap);
                float y = row_y + static_cast<float>(r) * (lo.item_h + 4.0f * scale);
                ItemLayout ir{};
                ir.num = (i < 9) ? flowwin::format_cand_index(app.number_style, i) : L"";
                ir.text = items_[i];
                ir.box = D2D1::RectF(x, y, x + cell_w, y + lo.item_h);
                float tx = x + 8.0f * scale;
                if (!ir.num.empty()) {
                    float nw = measure_text_w(ir.num, numFmt);
                    ir.num_rect = D2D1::RectF(tx, y, tx + nw + 2.0f * scale, y + lo.item_h);
                    tx += nw + 4.5f * scale;
                }
                ir.text_rect = D2D1::RectF(tx, y, std::max(tx, x + cell_w - 6.0f * scale), y + lo.item_h);
                lo.items.push_back(std::move(ir));
            }
            float bottom_y = row_y + static_cast<float>(rows) * (lo.item_h + 4.0f * scale);
            float ctrl_y = bottom_y + 2.0f * scale;
            float rx = lo.pad_x + grid_w;
            lo.expand_btn = D2D1::RectF(rx - btn_s, ctrl_y, rx, ctrl_y + btn_s);
            lo.next_btn = D2D1::RectF(rx - btn_s * 2.0f - 2.0f * scale, ctrl_y, rx - btn_s - 2.0f * scale, ctrl_y + btn_s);
            lo.prev_btn = D2D1::RectF(rx - btn_s * 3.0f - 4.0f * scale, ctrl_y, rx - btn_s * 2.0f - 4.0f * scale, ctrl_y + btn_s);
            lo.panel_w = grid_w + lo.pad_x * 2.0f;
            lo.panel_h = ctrl_y + btn_s + lo.pad_y;
        } else if (is_vertical) {
            float max_item_w = std::max(pre_w + 20.0f * scale, 180.0f * scale);
            std::vector<float> num_ws(items_.size(), 0.0f);
            for (size_t i = 0; i < items_.size(); ++i) {
                std::wstring num = flowwin::format_cand_index(app.number_style, i);
                float nw = measure_text_w(num, numFmt);
                num_ws[i] = nw;
                float ww = std::min(measure_text_w(items_[i], i == highlighted_ ? actFmt : candFmt), max_word_w);
                float iw = item_pad_x * 2.0f + (nw > 0 ? (nw + num_gap) : 0.0f) + ww + 8.0f * scale;
                max_item_w = std::max(max_item_w, iw);
            }
            float content_w = std::min({max_item_w, 380.0f * scale, max_panel_w - lo.pad_x * 2.0f});
            float cy = row_y;
            for (size_t i = 0; i < items_.size(); ++i) {
                std::wstring num = flowwin::format_cand_index(app.number_style, i);
                float nw = num_ws[i];
                ItemLayout ir{};
                ir.num = num;
                ir.text = items_[i];
                ir.box = D2D1::RectF(lo.pad_x, cy, lo.pad_x + content_w, cy + lo.item_h);
                float tx = lo.pad_x + item_pad_x;
                if (!num.empty()) {
                    ir.num_rect = D2D1::RectF(tx, cy, tx + nw + 2.0f * scale, cy + lo.item_h);
                    tx += nw + num_gap;
                }
                ir.text_rect = D2D1::RectF(tx, cy, std::max(tx + 12.0f, lo.pad_x + content_w - item_pad_x), cy + lo.item_h);
                lo.items.push_back(std::move(ir));
                cy += lo.item_h + 3.0f * scale;
            }
            if (lo.show_controls) {
                float rx = lo.pad_x + content_w;
                lo.expand_btn = D2D1::RectF(rx - btn_s, cy + 2.0f * scale, rx, cy + 2.0f * scale + btn_s);
                lo.next_btn = D2D1::RectF(rx - btn_s * 2.0f - 2.0f * scale, cy + 2.0f * scale, rx - btn_s - 2.0f * scale, cy + 2.0f * scale + btn_s);
                lo.prev_btn = D2D1::RectF(rx - btn_s * 3.0f - 4.0f * scale, cy + 2.0f * scale, rx - btn_s * 2.0f - 4.0f * scale, cy + 2.0f * scale + btn_s);
                cy += btn_s + 4.0f * scale;
            }
            lo.panel_w = content_w + lo.pad_x * 2.0f;
            lo.panel_h = cy - 2.0f * scale + lo.pad_y + (is_keycap ? 2.5f * scale : 0.0f);
        } else {
            float cx = lo.pad_x;
            if (is_inline_pill && show_pre) {
                float bw = pre_w + 18.0f * scale;
                lo.pre_rect = D2D1::RectF(cx, row_y + 2.0f * scale, cx + bw, row_y + lo.item_h - 2.0f * scale);
                cx += bw + 7.0f * scale;
            }
            for (size_t i = 0; i < items_.size(); ++i) {
                std::wstring num = flowwin::format_cand_index(app.number_style, i);
                float nw = measure_text_w(num, numFmt);
                float ww = std::min(measure_text_w(items_[i], i == highlighted_ ? actFmt : candFmt), max_word_w);
                float item_w = item_pad_x * 2.0f + (nw > 0 ? (nw + num_gap) : 0.0f) + ww + 1.0f * scale;

                ItemLayout ir{};
                ir.num = num;
                ir.text = items_[i];
                ir.box = D2D1::RectF(cx, row_y, cx + item_w, row_y + lo.item_h);
                float tx = cx + item_pad_x;
                if (!num.empty()) {
                    ir.num_rect = D2D1::RectF(tx, row_y, tx + nw + 2.0f * scale, row_y + lo.item_h);
                    tx += nw + num_gap;
                }
                ir.text_rect = D2D1::RectF(tx, row_y, tx + ww + 3.0f * scale, row_y + lo.item_h);
                lo.items.push_back(std::move(ir));
                cx += item_w + item_gap;
            }
            if (!items_.empty()) cx -= item_gap;
            if (lo.show_controls) {
                lo.ctrl_div_x = cx + 6.0f * scale;
                float bx = lo.ctrl_div_x + 5.0f * scale;
                float by = row_y + (lo.item_h - btn_s) * 0.5f;
                lo.prev_btn = D2D1::RectF(bx, by, bx + btn_s, by + btn_s);
                bx += btn_s;
                lo.next_btn = D2D1::RectF(bx, by, bx + btn_s, by + btn_s);
                bx += btn_s;
                lo.expand_btn = D2D1::RectF(bx, by, bx + btn_s, by + btn_s);
                cx = bx + btn_s;
            }
            float min_pre_w = (show_pre && !is_inline_pill) ? (pre_w + lo.pad_x * 2.0f + 16.0f * scale) : 0.0f;
            const float natural_w = std::max({cx + lo.pad_x, min_pre_w, 120.0f * scale});
            lo.panel_w = std::min(natural_w, max_panel_w);
            if (natural_w > lo.panel_w) {
                const float ratio = lo.panel_w / natural_w;
                auto fit = [ratio](D2D1_RECT_F& r) { r.left *= ratio; r.right *= ratio; };
                fit(lo.pre_rect);
                fit(lo.prev_btn);
                fit(lo.next_btn);
                fit(lo.expand_btn);
                lo.ctrl_div_x *= ratio;
                for (auto& item : lo.items) { fit(item.box); fit(item.num_rect); fit(item.text_rect); }
            }
            lo.panel_h = row_y + lo.item_h + lo.pad_y + (is_keycap ? 2.5f * scale : 0.0f);
        }

        lo.panel_radius = is_inline_pill
                              ? (lo.panel_h * 0.5f)
                              : (is_geek ? 6.0f * scale : (is_keycap ? 10.0f * scale : static_cast<float>(std::clamp(app.corner_radius, 6.0, 18.0)) * scale));
        lo.pill_radius = is_inline_pill
                             ? (lo.item_h * 0.5f)
                             : (is_geek ? 4.0f * scale : (is_keycap ? 6.0f * scale : std::max(6.0f * scale, lo.panel_radius - 4.0f * scale)));

        safe_release(preFmt);
        safe_release(numFmt);
        safe_release(candFmt);
        safe_release(actFmt);
        return lo;
    }

    void draw_chevron(float cx, float cy, float size, int dir, ID2D1SolidColorBrush* brush, float stroke) {
        // dir: 0=left, 1=right, 2=down, 3=up
        ID2D1PathGeometry* geo = nullptr;
        ID2D1GeometrySink* sink = nullptr;
        if (FAILED(d2d_factory_->CreatePathGeometry(&geo)) || !geo) return;
        if (SUCCEEDED(geo->Open(&sink)) && sink) {
            D2D1_POINT_2F p0{}, p1{}, p2{};
            if (dir == 0) {
                p0 = {cx + size * 0.35f, cy - size * 0.65f}; p1 = {cx - size * 0.35f, cy}; p2 = {cx + size * 0.35f, cy + size * 0.65f};
            } else if (dir == 1) {
                p0 = {cx - size * 0.35f, cy - size * 0.65f}; p1 = {cx + size * 0.35f, cy}; p2 = {cx - size * 0.35f, cy + size * 0.65f};
            } else if (dir == 2) {
                p0 = {cx - size * 0.65f, cy - size * 0.32f}; p1 = {cx, cy + size * 0.35f}; p2 = {cx + size * 0.65f, cy - size * 0.32f};
            } else {
                p0 = {cx - size * 0.65f, cy + size * 0.32f}; p1 = {cx, cy - size * 0.35f}; p2 = {cx + size * 0.65f, cy + size * 0.32f};
            }
            sink->BeginFigure(p0, D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLine(p1);
            sink->AddLine(p2);
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            HRESULT shape = sink->Close();
            sink->Release();
            ID2D1StrokeStyle* ss = nullptr;
            D2D1_STROKE_STYLE_PROPERTIES ssp = D2D1::StrokeStyleProperties(
                D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
            if (SUCCEEDED(shape) && SUCCEEDED(d2d_factory_->CreateStrokeStyle(&ssp, nullptr, 0, &ss)) && ss) {
                dc_rt_->DrawGeometry(geo, brush, stroke, ss);
            }
            safe_release(ss);
        }
        geo->Release();
    }

    void lose_render_target() {
        safe_release(dc_rt_);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void render_layered() {
        if (!wanted_ || !hwnd_ || win_w_ <= 0 || win_h_ <= 0 || !ensure_resources()) return;

        LayeredSurface surface(win_w_, win_h_);
        if (!surface) return;

        RECT bindRc{0, 0, win_w_, win_h_};
        HRESULT hr = dc_rt_->BindDC(surface.memory, &bindRc);
        if (SUCCEEDED(hr)) {
            const auto& app = appearance_;
            const Palette pal = resolve_palette(app);
            const auto& lo = layout_;
            const float sc = lo.scale;
            const float ox = lo.shadow_pad;
            const float oy = lo.shadow_pad;
            const bool is_keycap = (app.visual_style == 2);
            const bool is_serif = (app.visual_style == 3 || app.visual_style == 5);
            const std::wstring& cand_fam = is_serif ? font_serif_ : font_sans_;

            dc_rt_->BeginDraw();
            dc_rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
            dc_rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
            dc_rt_->Clear(D2D1::ColorF(0, 0, 0, 0));

            ID2D1SolidColorBrush* br = nullptr;
            hr = dc_rt_->CreateSolidColorBrush(pal.bg, &br);
            if (FAILED(hr) || !br) {
                const HRESULT draw = dc_rt_->EndDraw();
                safe_release(br);
                if (hr == D2DERR_RECREATE_TARGET || draw == D2DERR_RECREATE_TARGET) lose_render_target();
                return;
            }

            // 1. Multi-layer soft ambient drop shadow
            const float shadow_layers[][4] = {
                {11.0f, 7.0f, 0.018f, 0.045f},
                {8.0f,  5.0f, 0.026f, 0.065f},
                {5.5f,  3.5f, 0.036f, 0.085f},
                {3.0f,  2.0f, 0.048f, 0.110f},
                {1.2f,  0.8f, 0.060f, 0.130f},
            };
            for (const auto& sl : shadow_layers) {
                float spread = sl[0] * sc;
                float yoff = sl[1] * sc;
                float alpha = pal.dark ? sl[3] : sl[2];
                br->SetColor(D2D1::ColorF(0.0f, 0.0f, 0.0f, alpha));
                D2D1_ROUNDED_RECT sr = D2D1::RoundedRect(
                    D2D1::RectF(ox - spread * 0.55f, oy + yoff - spread * 0.35f,
                                ox + lo.panel_w + spread * 0.55f, oy + lo.panel_h + yoff + spread * 0.55f),
                    lo.panel_radius + spread * 0.45f,
                    lo.panel_radius + spread * 0.45f);
                dc_rt_->FillRoundedRectangle(sr, br);
            }

            // 2. Main panel + specular rim + curved border
            D2D1_ROUNDED_RECT panelRR = D2D1::RoundedRect(D2D1::RectF(ox, oy, ox + lo.panel_w, oy + lo.panel_h), lo.panel_radius, lo.panel_radius);
            br->SetColor(pal.bg);
            dc_rt_->FillRoundedRectangle(panelRR, br);

            D2D1_ROUNDED_RECT innerRim = D2D1::RoundedRect(
                D2D1::RectF(ox + 1.0f, oy + 1.0f, ox + lo.panel_w - 1.0f, oy + lo.panel_h - 1.0f),
                std::max(1.0f, lo.panel_radius - 1.0f), std::max(1.0f, lo.panel_radius - 1.0f));
            br->SetColor(pal.top_rim);
            dc_rt_->DrawRoundedRectangle(innerRim, br, 0.8f);

            D2D1_ROUNDED_RECT borderRR = D2D1::RoundedRect(
                D2D1::RectF(ox + 0.5f, oy + 0.5f, ox + lo.panel_w - 0.5f, oy + lo.panel_h - 0.5f),
                std::max(1.0f, lo.panel_radius - 0.5f), std::max(1.0f, lo.panel_radius - 0.5f));
            br->SetColor(pal.border);
            dc_rt_->DrawRoundedRectangle(borderRR, br, 1.0f);

            IDWriteTextFormat* preFmt = make_format(font_ui_, lo.pre_px, DWRITE_FONT_WEIGHT_MEDIUM,
                lo.is_inline_pill ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING);
            IDWriteTextFormat* numFmt = make_format(font_ui_, lo.num_px, DWRITE_FONT_WEIGHT_REGULAR);
            IDWriteTextFormat* candFmt = make_format(cand_fam, lo.font_px, DWRITE_FONT_WEIGHT_REGULAR);
            IDWriteTextFormat* actFmt = make_format(cand_fam, lo.font_px, DWRITE_FONT_WEIGHT_MEDIUM);

            // 3. Preedit header or inline super-pill
            if (lo.show_pre) {
                D2D1_RECT_F pr = D2D1::RectF(ox + lo.pre_rect.left, oy + lo.pre_rect.top, ox + lo.pre_rect.right, oy + lo.pre_rect.bottom);
                if (lo.is_inline_pill) {
                    D2D1_COLOR_F badgeBg = pal.accent;
                    badgeBg.a = pal.dark ? 0.22f : 0.13f;
                    br->SetColor(badgeBg);
                    float r = (pr.bottom - pr.top) * 0.5f;
                    dc_rt_->FillRoundedRectangle(D2D1::RoundedRect(pr, r, r), br);
                    br->SetColor(pal.accent);
                    dc_rt_->DrawText(preedit_.c_str(), static_cast<UINT32>(preedit_.size()), preFmt, pr, br);
                } else {
                    br->SetColor(pal.pre_text);
                    dc_rt_->DrawText(preedit_.c_str(), static_cast<UINT32>(preedit_.size()), preFmt, pr, br);
                    br->SetColor(pal.sep);
                    dc_rt_->DrawLine(D2D1::Point2F(ox + lo.pad_x, oy + lo.sep_y),
                                     D2D1::Point2F(ox + lo.panel_w - lo.pad_x, oy + lo.sep_y), br, 0.85f);
                }
            }

            // 4a. Unselected keycap / hover backdrops first
            for (size_t i = 0; i < lo.items.size(); ++i) {
                const auto& ir = lo.items[i];
                const bool sel = (i == highlighted_);
                D2D1_RECT_F bx = D2D1::RectF(ox + ir.box.left, oy + ir.box.top, ox + ir.box.right, oy + ir.box.bottom);
                if (is_keycap && !sel) {
                    D2D1_RECT_F lip = bx;
                    lip.top += 2.2f * sc; lip.bottom += 2.2f * sc;
                    br->SetColor(pal.keycap_lip);
                    dc_rt_->FillRoundedRectangle(D2D1::RoundedRect(lip, lo.pill_radius, lo.pill_radius), br);
                    br->SetColor(static_cast<int>(i) == hovered_idx_ ? pal.hover_bg : pal.keycap_bg);
                    dc_rt_->FillRoundedRectangle(D2D1::RoundedRect(bx, lo.pill_radius, lo.pill_radius), br);
                    br->SetColor(pal.keycap_border);
                    dc_rt_->DrawRoundedRectangle(D2D1::RoundedRect(bx, lo.pill_radius, lo.pill_radius), br, 0.9f);
                } else if (!sel && static_cast<int>(i) == hovered_idx_) {
                    br->SetColor(pal.hover_bg);
                    dc_rt_->FillRoundedRectangle(D2D1::RoundedRect(bx, lo.pill_radius, lo.pill_radius), br);
                }
            }

            // 4b. Smoothly animated highlight capsule
            if (has_anim_rect_ && highlighted_ < lo.items.size()) {
                D2D1_RECT_F hx = D2D1::RectF(ox + anim_curr_rect_.left, oy + anim_curr_rect_.top,
                                             ox + anim_curr_rect_.right, oy + anim_curr_rect_.bottom);
                br->SetColor(pal.accent);
                dc_rt_->FillRoundedRectangle(D2D1::RoundedRect(hx, lo.pill_radius, lo.pill_radius), br);
            }

            // 4c. Crisp DirectWrite foreground text (always drawn strictly above highlight pill)
            for (size_t i = 0; i < lo.items.size(); ++i) {
                const auto& ir = lo.items[i];
                const bool sel = (i == highlighted_);
                if (!ir.num.empty()) {
                    D2D1_RECT_F nr = D2D1::RectF(ox + ir.num_rect.left, oy + ir.num_rect.top + 0.5f * sc,
                                                 ox + ir.num_rect.right, oy + ir.num_rect.bottom + 0.5f * sc);
                    br->SetColor(sel ? rgba_f(255, 255, 255, 0.88f) : pal.sub);
                    dc_rt_->DrawText(ir.num.c_str(), static_cast<UINT32>(ir.num.size()), numFmt, nr, br);
                }
                D2D1_RECT_F tr = D2D1::RectF(ox + ir.text_rect.left, oy + ir.text_rect.top,
                                             ox + ir.text_rect.right, oy + ir.text_rect.bottom);
                br->SetColor(sel ? rgba_f(255, 255, 255, 1.0f) : pal.text);
                dc_rt_->DrawText(ir.text.c_str(), static_cast<UINT32>(ir.text.size()), sel ? actFmt : candFmt, tr, br, D2D1_DRAW_TEXT_OPTIONS_CLIP);
            }

            // 5. Pager & Expand controls (< > v/^) with hover states
            if (lo.show_controls) {
                if (!lo.is_vertical && !lo.is_grid && lo.ctrl_div_x > 0.0f) {
                    br->SetColor(pal.sep);
                    float div_x = ox + lo.ctrl_div_x;
                    dc_rt_->DrawLine(D2D1::Point2F(div_x, oy + lo.prev_btn.top + 2.0f * sc),
                                     D2D1::Point2F(div_x, oy + lo.prev_btn.bottom - 2.0f * sc), br, 0.85f);
                }
                auto draw_ctrl = [&](const D2D1_RECT_F& r, int ctrl_id, int dir, D2D1_COLOR_F col) {
                    D2D1_RECT_F brRc = D2D1::RectF(ox + r.left, oy + r.top, ox + r.right, oy + r.bottom);
                    if (hovered_ctrl_ == ctrl_id) {
                        br->SetColor(pal.hover_bg);
                        dc_rt_->FillRoundedRectangle(D2D1::RoundedRect(brRc, 5.0f * sc, 5.0f * sc), br);
                    }
                    br->SetColor(col);
                    draw_chevron((brRc.left + brRc.right) * 0.5f, (brRc.top + brRc.bottom) * 0.5f, 4.2f * sc, dir, br, 1.5f * sc);
                };
                D2D1_COLOR_F onCol = pal.text; onCol.a = 0.78f;
                D2D1_COLOR_F offCol = pal.sub; offCol.a = 0.25f;
                draw_ctrl(lo.prev_btn, 1, 0, has_prev_ ? onCol : offCol);
                draw_ctrl(lo.next_btn, 2, 1, has_next_ ? onCol : offCol);
                draw_ctrl(lo.expand_btn, 3, expanded_grid_ ? 3 : 2, pal.accent);
            }

            safe_release(preFmt);
            safe_release(numFmt);
            safe_release(candFmt);
            safe_release(actFmt);
            safe_release(br);

            hr = dc_rt_->EndDraw();
        }

        if (hr == D2DERR_RECREATE_TARGET) lose_render_target();
        if (FAILED(hr)) return;
        const PopupDpiContext dpi;
        POINT ptDst{win_x_, win_y_};
        SIZE szWnd{win_w_, win_h_};
        POINT ptSrc{0, 0};
        BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        if (UpdateLayeredWindow(hwnd_, surface.screen, &ptDst, &szWnd, surface.memory, &ptSrc, 0, &bf, ULW_ALPHA)) {
            rendered_generation_ = generation_;
            SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                         SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
        }
    }

    int hit_test_item(float x, float y) const {
        float lx = x - layout_.shadow_pad;
        float ly = y - layout_.shadow_pad;
        for (size_t i = 0; i < layout_.items.size(); ++i) {
            if (pt_in_rectf(layout_.items[i].box, lx, ly)) return static_cast<int>(i);
        }
        return -1;
    }

    int hit_test_ctrl(float x, float y) const {
        if (!layout_.show_controls) return 0;
        float lx = x - layout_.shadow_pad;
        float ly = y - layout_.shadow_pad;
        if (pt_in_rectf(layout_.prev_btn, lx, ly)) return 1;
        if (pt_in_rectf(layout_.next_btn, lx, ly)) return 2;
        if (pt_in_rectf(layout_.expand_btn, lx, ly)) return 3;
        return 0;
    }

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) try {
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        if (msg == WM_DPICHANGED) return 0;
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;

        auto* self = reinterpret_cast<WinCandidateWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (!self) return DefWindowProcW(hwnd, msg, wp, lp);

        switch (msg) {
            case WM_PAINT: {
                PAINTSTRUCT paint{};
                BeginPaint(hwnd, &paint);
                EndPaint(hwnd, &paint);
                if (!self->dc_rt_) self->render_layered();
                return 0;
            }
            case WM_TIMER:
                if (wp == kAnimTimerId && self->animating_) {
                    uint64_t dt = GetTickCount64() - self->anim_start_ms_;
                    float t = std::clamp(static_cast<float>(dt) / 120.0f, 0.0f, 1.0f);
                    float ease = 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t);
                    auto lerp = [](float a, float b, float k) { return a + (b - a) * k; };
                    self->anim_curr_rect_.left = lerp(self->anim_start_rect_.left, self->anim_target_rect_.left, ease);
                    self->anim_curr_rect_.top = lerp(self->anim_start_rect_.top, self->anim_target_rect_.top, ease);
                    self->anim_curr_rect_.right = lerp(self->anim_start_rect_.right, self->anim_target_rect_.right, ease);
                    self->anim_curr_rect_.bottom = lerp(self->anim_start_rect_.bottom, self->anim_target_rect_.bottom, ease);
                    self->render_layered();
                    if (t >= 1.0f) {
                        self->animating_ = false;
                        KillTimer(hwnd, kAnimTimerId);
                    }
                    return 0;
                }
                break;

            case WM_MOUSEMOVE: {
                if (!self->tracking_mouse_) {
                    TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                    TrackMouseEvent(&tme);
                    self->tracking_mouse_ = true;
                }
                float mx = static_cast<float>(static_cast<short>(LOWORD(lp)));
                float my = static_cast<float>(static_cast<short>(HIWORD(lp)));
                int hi = self->hit_test_item(mx, my);
                int hc = (hi < 0) ? self->hit_test_ctrl(mx, my) : 0;
                if (hi != self->hovered_idx_ || hc != self->hovered_ctrl_) {
                    self->hovered_idx_ = hi;
                    self->hovered_ctrl_ = hc;
                    self->render_layered();
                }
                return 0;
            }

            case WM_MOUSELEAVE:
                self->tracking_mouse_ = false;
                if (self->hovered_idx_ != -1 || self->hovered_ctrl_ != 0) {
                    self->hovered_idx_ = -1;
                    self->hovered_ctrl_ = 0;
                    self->render_layered();
                }
                return 0;

            case WM_LBUTTONDOWN: {
                if (!self->wanted_ || self->rendered_generation_ != self->generation_) return 0;
                float mx = static_cast<float>(static_cast<short>(LOWORD(lp)));
                float my = static_cast<float>(static_cast<short>(HIWORD(lp)));
                int hi = self->hit_test_item(mx, my);
                if (hi >= 0 && self->on_select_candidate) {
                    self->on_select_candidate(static_cast<size_t>(hi));
                    return 0;
                }
                int hc = self->hit_test_ctrl(mx, my);
                if (hc == 1 && self->has_prev_ && self->on_page_delta) self->on_page_delta(-1);
                else if (hc == 2 && self->has_next_ && self->on_page_delta) self->on_page_delta(1);
                else if (hc == 3 && self->on_toggle_expand) self->on_toggle_expand();
                return 0;
            }

            case WM_RBUTTONUP: {
                if (!self->wanted_ || self->rendered_generation_ != self->generation_) return 0;
                Microsoft::WRL::ComPtr<IUnknown> keep_alive(self->owner);
                const auto generation = self->generation_;
                float mx = static_cast<float>(static_cast<short>(LOWORD(lp)));
                float my = static_cast<float>(static_cast<short>(HIWORD(lp)));
                int hi = self->hit_test_item(mx, my);
                if (hi >= 0) {
                    HMENU menu = CreatePopupMenu();
                    if (!menu) return 0;
                    AppendMenuW(menu, MF_STRING, 1, L"置顶该候选词");
                    AppendMenuW(menu, MF_STRING, 2, L"屏蔽该候选词");
                    POINT pt{};
                    GetCursorPos(&pt);
                    UINT cmd = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_LEFTALIGN | TPM_TOPALIGN,
                                                pt.x, pt.y, hwnd, nullptr);
                    DestroyMenu(menu);
                    if (generation != self->generation_ || !self->wanted_) return 0;
                    if (cmd == 1 && self->on_pin_candidate) self->on_pin_candidate(static_cast<size_t>(hi));
                    else if (cmd == 2 && self->on_block_candidate) self->on_block_candidate(static_cast<size_t>(hi));
                }
                return 0;
            }
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    } catch (...) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};

using Microsoft::WRL::ComPtr;

class EditSession final : public ITfEditSession {
public:
    explicit EditSession(std::function<HRESULT(TfEditCookie)> action)
        : action_(std::move(action)) { ++g_dllRefCount; }
    ~EditSession() { --g_dllRefCount; }

    STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid != IID_IUnknown && iid != IID_ITfEditSession) return E_NOINTERFACE;
        *out = static_cast<ITfEditSession*>(this);
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    STDMETHODIMP_(ULONG) Release() override {
        const ULONG count = --refs_;
        if (!count) delete this;
        return count;
    }
    STDMETHODIMP DoEditSession(TfEditCookie cookie) override {
        try { return action_(cookie); }
        catch (...) { return E_FAIL; }
    }

private:
    std::atomic<ULONG> refs_{1};
    std::function<HRESULT(TfEditCookie)> action_;
};

bool same_com_object(IUnknown* a, IUnknown* b) {
    if (a == b) return true;
    if (!a || !b) return false;
    ComPtr<IUnknown> ua, ub;
    return SUCCEEDED(a->QueryInterface(IID_PPV_ARGS(ua.GetAddressOf()))) &&
           SUCCEEDED(b->QueryInterface(IID_PPV_ARGS(ub.GetAddressOf()))) &&
           ua.Get() == ub.Get();
}

HRESULT edit_text(ITfContext* ctx, TfEditCookie cookie, const std::wstring& text, bool undo) {
    if (text.empty()) return S_OK;
    if (text.size() > static_cast<size_t>(LONG_MAX)) return E_INVALIDARG;
    const LONG size = static_cast<LONG>(text.size());
    if (!undo) {
        ComPtr<ITfInsertAtSelection> insert;
        HRESULT hr = ctx->QueryInterface(IID_PPV_ARGS(insert.GetAddressOf()));
        if (FAILED(hr)) return hr;
        ComPtr<ITfRange> range;
        hr = insert->InsertTextAtSelection(cookie, 0, text.data(), size, range.GetAddressOf());
        if (SUCCEEDED(hr) && range) {
            if (SUCCEEDED(range->Collapse(cookie, TF_ANCHOR_END))) {
                TF_SELECTION sel{};
                sel.range = range.Get();
                sel.style.ase = TF_AE_NONE;
                sel.style.fInterimChar = FALSE;
                ctx->SetSelection(cookie, 1, &sel);
            }
        }
        return hr;
    }

    TF_SELECTION selection{};
    ULONG fetched = 0;
    HRESULT hr = ctx->GetSelection(cookie, TF_DEFAULT_SELECTION, 1, &selection, &fetched);
    ComPtr<ITfRange> range;
    range.Attach(selection.range);
    if (FAILED(hr) || fetched != 1 || !range) return FAILED(hr) ? hr : E_FAIL;
    BOOL empty = FALSE;
    hr = range->IsEmpty(cookie, &empty);
    if (FAILED(hr) || !empty) return FAILED(hr) ? hr : E_FAIL;
    LONG moved = 0;
    hr = range->ShiftStart(cookie, -size, &moved, nullptr);
    if (FAILED(hr) || moved != -size) return FAILED(hr) ? hr : E_FAIL;
    std::wstring before(text.size(), L'\0');
    ULONG actual = 0;
    hr = range->GetText(cookie, 0, before.data(), static_cast<ULONG>(size), &actual);
    if (FAILED(hr) || actual != static_cast<ULONG>(size) || before != text) return FAILED(hr) ? hr : E_FAIL;
    return range->SetText(cookie, 0, L"", 0);
}

bool get_caret_rect(ITfContext* ctx, TfEditCookie cookie, RECT& rc) {
    TF_SELECTION selection{};
    ULONG fetched = 0;
    HRESULT hr = ctx->GetSelection(cookie, TF_DEFAULT_SELECTION, 1, &selection, &fetched);
    ComPtr<ITfRange> range;
    range.Attach(selection.range);
    ComPtr<ITfContextView> view;
    if (FAILED(hr) || fetched != 1 || !range ||
        FAILED(ctx->GetActiveView(view.GetAddressOf())) || !view) return false;

    BOOL clipped = FALSE;
    if (FAILED(view->GetTextExt(cookie, range.Get(), &rc, &clipped))) return false;
    if (clipped) {
        RECT visible{};
        if (FAILED(view->GetScreenExt(&visible)) || IsRectEmpty(&visible)) return false;
        if (rc.left == 0 && rc.right == 0 && rc.top == 0 && rc.bottom == 0) return false;
        rc.left = std::clamp(rc.left, visible.left, visible.right - 1);
        rc.right = std::clamp(rc.right, rc.left, visible.right);
        rc.top = std::clamp(rc.top, visible.top, visible.bottom - 1);
        rc.bottom = std::clamp(rc.bottom, rc.top + 1, visible.bottom);
    }
    return rc.left || rc.right || rc.top || rc.bottom;
}

class FlowTextService final : public ITfTextInputProcessorEx, public ITfKeyEventSink,
                              public ITfThreadMgrEventSink, public ITfThreadFocusSink {
public:
    FlowTextService() {
        ++g_dllRefCount;
        cand_win_.owner = static_cast<ITfTextInputProcessorEx*>(this);
    }
    ~FlowTextService() {
        ai_panel_.destroy();
        cand_win_.destroy();
        mode_win_.destroy();
        flow_engine_destroy(engine_);
        --g_dllRefCount;
    }

    STDMETHODIMP QueryInterface(REFIID iid, void** out) override {
        if (!out) return E_POINTER;
        *out = nullptr;
        if (iid == IID_IUnknown || iid == IID_ITfTextInputProcessor || iid == IID_ITfTextInputProcessorEx) {
            *out = static_cast<ITfTextInputProcessorEx*>(this);
        } else if (iid == IID_ITfKeyEventSink) {
            *out = static_cast<ITfKeyEventSink*>(this);
        } else if (iid == IID_ITfThreadMgrEventSink) {
            *out = static_cast<ITfThreadMgrEventSink*>(this);
        } else if (iid == IID_ITfThreadFocusSink) {
            *out = static_cast<ITfThreadFocusSink*>(this);
        }
        if (!*out) return E_NOINTERFACE;
        AddRef();
        return S_OK;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return ++refs_; }
    STDMETHODIMP_(ULONG) Release() override {
        const ULONG count = --refs_;
        if (!count) delete this;
        return count;
    }

    STDMETHODIMP Activate(ITfThreadMgr* mgr, TfClientId tid) override { return ActivateEx(mgr, tid, 0); }

    STDMETHODIMP ActivateEx(ITfThreadMgr* mgr, TfClientId tid, DWORD) override {
        if (!mgr || thread_mgr_ || engine_busy_) return E_INVALIDARG;
        thread_mgr_ = mgr;
        client_id_ = tid;
        key_foreground_ = thread_foreground_ = true;
        try {
            init_engine();
            cand_win_.on_select_candidate = [this](size_t idx) { select_from_window(idx); };
            cand_win_.on_page_delta = [this](int32_t delta) {
                if (focused_context(active_ctx_.Get())) {
                    run_engine(active_ctx_.Get(), [&] { return flow_engine_page_delta(engine_, delta); });
                }
            };
            cand_win_.on_toggle_expand = [this] {
                if (focused_context(active_ctx_.Get())) {
                    run_engine(active_ctx_.Get(), [&] { return flow_engine_toggle_expand_grid(engine_); });
                }
            };
            cand_win_.on_pin_candidate = [this](size_t idx) { edit_candidate(idx, true); };
            cand_win_.on_block_candidate = [this](size_t idx) { edit_candidate(idx, false); };
            ai_panel_.set_hinstance(g_hInst, &g_dllRefCount);
            ai_panel_.on_accept = [this](const std::string& text) {
                accept_ai_result(text);
            };

            HRESULT hr = engine_ ? thread_mgr_.As(&source_) : E_FAIL;
            if (SUCCEEDED(hr)) {
                hr = source_->AdviseSink(IID_ITfThreadMgrEventSink,
                                         static_cast<ITfThreadMgrEventSink*>(this), &thread_cookie_);
            }
            if (SUCCEEDED(hr)) {
                hr = source_->AdviseSink(IID_ITfThreadFocusSink,
                                         static_cast<ITfThreadFocusSink*>(this), &focus_cookie_);
            }
            ComPtr<ITfKeystrokeMgr> keys;
            if (SUCCEEDED(hr)) hr = thread_mgr_.As(&keys);
            if (SUCCEEDED(hr)) {
                hr = keys->AdviseKeyEventSink(client_id_, static_cast<ITfKeyEventSink*>(this), TRUE);
                keys_advised_ = SUCCEEDED(hr);
            }
            if (FAILED(hr)) Deactivate();
            return hr;
        } catch (...) {
            Deactivate();
            return E_FAIL;
        }
    }

    STDMETHODIMP Deactivate() override {
        clear_focus();
        ComPtr<ITfKeystrokeMgr> keys;
        if (keys_advised_ && thread_mgr_ && SUCCEEDED(thread_mgr_.As(&keys))) {
            keys_advised_ = false;
            keys->UnadviseKeyEventSink(client_id_);
        }
        if (source_ && thread_cookie_ != TF_INVALID_COOKIE) {
            source_->UnadviseSink(std::exchange(thread_cookie_, TF_INVALID_COOKIE));
        }
        if (source_ && focus_cookie_ != TF_INVALID_COOKIE) {
            source_->UnadviseSink(std::exchange(focus_cookie_, TF_INVALID_COOKIE));
        }
        source_.Reset();
        thread_mgr_.Reset();
        client_id_ = TF_CLIENTID_NULL;
        ai_panel_.destroy();
        cand_win_.destroy();
        mode_win_.destroy();
        if (engine_busy_) retire_engine_ = true;
        else flow_engine_destroy(std::exchange(engine_, nullptr));
        return S_OK;
    }

    STDMETHODIMP OnSetFocus(BOOL foreground) override {
        key_foreground_ = foreground != FALSE;
        if (!key_foreground_) clear_focus();
        return S_OK;
    }
    STDMETHODIMP OnSetThreadFocus() override { thread_foreground_ = true; return S_OK; }
    STDMETHODIMP OnKillThreadFocus() override { thread_foreground_ = false; clear_focus(); return S_OK; }
    STDMETHODIMP OnSetFocus(ITfDocumentMgr* next, ITfDocumentMgr* previous) override {
        if (next != previous) clear_focus();
        return S_OK;
    }
    STDMETHODIMP OnInitDocumentMgr(ITfDocumentMgr*) override { return S_OK; }
    STDMETHODIMP OnUninitDocumentMgr(ITfDocumentMgr* mgr) override {
        ComPtr<ITfDocumentMgr> current;
        if (active_ctx_ && SUCCEEDED(active_ctx_->GetDocumentMgr(current.GetAddressOf())) &&
            current.Get() == mgr) clear_focus();
        return S_OK;
    }
    STDMETHODIMP OnPushContext(ITfContext* ctx) override {
        ComPtr<ITfDocumentMgr> pushed;
        ComPtr<ITfDocumentMgr> focused;
        if (ctx && active_ctx_ && ctx != active_ctx_.Get() && thread_mgr_ &&
            SUCCEEDED(ctx->GetDocumentMgr(pushed.GetAddressOf())) &&
            SUCCEEDED(thread_mgr_->GetFocus(focused.GetAddressOf())) &&
            pushed && pushed.Get() == focused.Get()) clear_focus();
        return S_OK;
    }
    STDMETHODIMP OnPopContext(ITfContext* ctx) override {
        if (ctx == active_ctx_.Get()) clear_focus();
        return S_OK;
    }

    STDMETHODIMP OnTestKeyDown(ITfContext* ctx, WPARAM vk, LPARAM lp, BOOL* eaten) override {
        *eaten = FALSE;
        try {
            if (!prepare_key(ctx)) return S_OK;
            if (ai_panel_.is_visible()) {
                *eaten = ai_panel_.handle_key(vk, false) ? TRUE : FALSE;
                return S_OK;
            }
            if ((GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_MENU) & 0x8000) &&
                !(GetKeyState(VK_SHIFT) & 0x8000) && vk == 'A' &&
                flowtsf::load_ai_config(user_dir_).enabled) {
                *eaten = TRUE;
                return S_OK;
            }
            const auto key = key_down(vk, lp);
            if (!key.handle && predicting_ && !composing_ &&
                !is_shift(vk) && vk != VK_CONTROL && vk != VK_LCONTROL && vk != VK_RCONTROL &&
                vk != VK_MENU && vk != VK_LMENU && vk != VK_RMENU && vk != VK_LWIN && vk != VK_RWIN) {
                predicting_ = false;
                cand_count_ = 0;
                cand_win_.hide();
            }
            *eaten = key.handle ? TRUE : FALSE;
            return S_OK;
        } catch (...) { return E_FAIL; }
    }
    STDMETHODIMP OnKeyDown(ITfContext* ctx, WPARAM vk, LPARAM lp, BOOL* eaten) override {
        *eaten = FALSE;
        try {
            if (!prepare_key(ctx)) return S_OK;
            if (ai_panel_.is_visible()) {
                *eaten = ai_panel_.handle_key(vk, true) ? TRUE : FALSE;
                return S_OK;
            }
            if ((GetKeyState(VK_CONTROL) & 0x8000) && (GetKeyState(VK_MENU) & 0x8000) &&
                !(GetKeyState(VK_SHIFT) & 0x8000) && vk == 'A' &&
                flowtsf::load_ai_config(user_dir_).enabled) {
                bool truncated = false;
                std::wstring sel_w;
                std::string src = read_selected_text(ctx, sel_w, truncated);
                if (truncated) {
                    *eaten = TRUE;
                    return S_OK;
                }
                const bool from_selection = !src.empty();
                if (!from_selection) src = flowtsf::read_clipboard_utf8();
                const RECT caret = resolve_caret_rect(ctx, nullptr);
                last_caret_ = caret;
                if (!src.empty() && ai_panel_.show(src, caret, appearance_, user_dir_)) {
                    ai_source_ctx_ = ctx;
                    ai_source_gen_ = focus_generation_;
                    ai_from_selection_ = from_selection;
                    ai_expected_sel_w_ = std::move(sel_w);
                }
                *eaten = TRUE;
                return S_OK;
            }
            const auto key = key_down(vk, lp);
            if (!key.handle) return S_OK;
            if (!composing_) {
                const bool pred_nav_key = predicting_ && (
                    key.code == FLOW_KEY_ESCAPE || key.code == FLOW_KEY_TAB ||
                    key.code == FLOW_KEY_LEFT || key.code == FLOW_KEY_RIGHT ||
                    key.code == FLOW_KEY_PAGE_UP || key.code == FLOW_KEY_PAGE_DOWN ||
                    (key.code == FLOW_KEY_CHAR && ((key.text >= '1' && key.text <= '9') || key.text == '-' || key.text == '=')));
                if (!pred_nav_key && key.code != FLOW_KEY_UNDO_COMMIT &&
                    key.code != FLOW_KEY_TOGGLE_PUNCTUATION && key.code != FLOW_KEY_TOGGLE_TRADITIONAL) {
                    const uint64_t gen_before = focus_generation_;
                    sync_surrounding_context(ctx);
                    if (gen_before != focus_generation_ || !same_com_object(active_ctx_.Get(), ctx)) {
                        return S_OK;
                    }
                }
            }
            const char text[] = {key.text, '\0'};
            in_key_event_ = true;
            const bool consumed = run_engine(ctx, [&] {
                return flow_engine_handle_key(engine_, key.code, key.modifiers, key.text ? text : nullptr);
            });
            in_key_event_ = false;
            *eaten = consumed ? TRUE : FALSE;
            return S_OK;
        } catch (...) { in_key_event_ = false; return E_FAIL; }
    }
    STDMETHODIMP OnTestKeyUp(ITfContext* ctx, WPARAM vk, LPARAM lp, BOOL* eaten) override {
        *eaten = shift_up(ctx, vk, lp) ? TRUE : FALSE;
        return S_OK;
    }
    STDMETHODIMP OnKeyUp(ITfContext* ctx, WPARAM vk, LPARAM lp, BOOL* eaten) override {
        *eaten = FALSE;
        if (!shift_up(ctx, vk, lp)) return S_OK;
        shift_pending_ = 0;
        try {
            in_key_event_ = true;
            run_engine(ctx, [&] { return flow_engine_handle_key(engine_, FLOW_KEY_SHIFT_TOGGLE, 0, nullptr); });
            in_key_event_ = false;
            *eaten = TRUE;
            return S_OK;
        } catch (...) { in_key_event_ = false; return E_FAIL; }
    }
    STDMETHODIMP OnPreservedKey(ITfContext*, REFGUID, BOOL* eaten) override { *eaten = FALSE; return S_OK; }

private:
    struct Key {
        bool handle = false;
        FlowKeyCode code = FLOW_KEY_CHAR;
        uint32_t modifiers = 0;
        char text = 0;
    };

    std::atomic<ULONG> refs_{1};
    ComPtr<ITfThreadMgr> thread_mgr_;
    ComPtr<ITfSource> source_;
    ComPtr<ITfContext> active_ctx_;
    ComPtr<ITfContext> ai_source_ctx_;
    uint64_t ai_source_gen_ = 0;
    bool ai_from_selection_ = false;
    std::wstring ai_expected_sel_w_;
    DWORD thread_cookie_ = TF_INVALID_COOKIE, focus_cookie_ = TF_INVALID_COOKIE;
    TfClientId client_id_ = TF_CLIENTID_NULL;
    bool keys_advised_ = false, key_foreground_ = true, thread_foreground_ = true;
    FlowEngineHandle* engine_ = nullptr;
    WinCandidateWindow cand_win_;
    WinModeIndicator mode_win_;
    flowtsf::WinAIPanel ai_panel_;
    WinAppearance appearance_{};
    std::string user_dir_;
    std::string host_app_id_;
    RECT last_caret_{100, 100, 102, 120};
    uint64_t focus_generation_ = 0;
    uint64_t last_reload_check_ms_ = 0, last_config_mtime_ = 0, last_appearance_mtime_ = 0;
    uint64_t last_auto_sync_ms_ = 0;
    bool auto_sync_enabled_ = false;
    uint32_t auto_sync_interval_min_ = 5;
    std::string auto_sync_dir_;
    UINT shift_pending_ = 0;
    bool composing_ = false, predicting_ = false, digit_in_preedit_ = false;
    bool ctx_reported_surrounding_ = false;
    size_t cand_count_ = 0;
    bool engine_busy_ = false, retire_engine_ = false, in_key_event_ = false;
    const TfEditCookie* current_cookie_ = nullptr;

    static std::string detect_host_app_id() {
        const std::wstring full = flowwin::get_module_path(nullptr);
        if (full.empty()) return {};
        std::string name = flowwin::wide_to_utf8(std::filesystem::path(full).filename().wstring());
        for (char& ch : name) {
            if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
        }
        return name;
    }

    std::string read_selected_text(ITfContext* ctx, std::wstring& out_wide, bool& truncated) {
        out_wide.clear();
        truncated = false;
        if (!ctx) return {};
        ComPtr<ITfEditSession> session;
        session.Attach(new EditSession([&](TfEditCookie ec) -> HRESULT {
            TF_SELECTION sel{};
            ULONG fetched = 0;
            if (FAILED(ctx->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &fetched)) || fetched != 1 || !sel.range) {
                return S_FALSE;
            }
            ComPtr<ITfRange> range;
            range.Attach(sel.range);
            BOOL empty = TRUE;
            if (FAILED(range->IsEmpty(ec, &empty)) || empty) return S_FALSE;
            constexpr ULONG kCap = 2048;
            wchar_t buf[kCap + 1] = {};
            ULONG got = 0;
            if (SUCCEEDED(range->GetText(ec, 0, buf, kCap, &got)) && got > 0) {
                if (got >= kCap) {
                    truncated = true;
                    return S_FALSE;
                }
                out_wide.assign(buf, got);
                return S_OK;
            }
            return S_FALSE;
        }));
        HRESULT result = E_FAIL;
        ctx->RequestEditSession(client_id_, session.Get(), TF_ES_SYNC | TF_ES_READ, &result);
        return truncated ? std::string{} : flowwin::wide_to_utf8(out_wide);
    }

    void accept_ai_result(const std::string& utf8) {
        auto ctx = ai_source_ctx_;
        const uint64_t expected_gen = ai_source_gen_;
        const bool verify_sel = ai_from_selection_;
        const std::wstring expected_sel = ai_expected_sel_w_;
        ai_source_ctx_.Reset();
        ai_from_selection_ = false;
        ai_expected_sel_w_.clear();

        if (!ctx || expected_gen != focus_generation_ || !same_com_object(active_ctx_.Get(), ctx.Get())) return;
        const std::wstring replacement = utf8_to_wide(utf8);
        if (!utf8.empty() && replacement.empty()) return;

        ComPtr<ITfEditSession> session;
        session.Attach(new EditSession(
            [this, self = ComPtr<ITfTextInputProcessorEx>(this), ctx, expected_gen, verify_sel, expected_sel, replacement](TfEditCookie cookie) -> HRESULT {
                if (expected_gen != focus_generation_ || !same_com_object(active_ctx_.Get(), ctx.Get())) {
                    return TF_E_DISCONNECTED;
                }
                if (verify_sel) {
                    TF_SELECTION sel{};
                    ULONG fetched = 0;
                    if (FAILED(ctx->GetSelection(cookie, TF_DEFAULT_SELECTION, 1, &sel, &fetched)) || fetched != 1 || !sel.range) {
                        return E_FAIL;
                    }
                    ComPtr<ITfRange> range;
                    range.Attach(sel.range);
                    std::wstring current(expected_sel.size() + 2, L'\0');
                    ULONG got = 0;
                    if (FAILED(range->GetText(cookie, 0, current.data(), static_cast<ULONG>(current.size()), &got)) ||
                        got != expected_sel.size() ||
                        std::wstring_view(current.data(), got) != expected_sel) {
                        return E_ABORT;
                    }
                }
                return edit_text(ctx.Get(), cookie, replacement, false);
            }));
        HRESULT result = E_FAIL;
        HRESULT requested = ctx->RequestEditSession(client_id_, session.Get(), TF_ES_SYNC | TF_ES_READWRITE, &result);
        if ((FAILED(requested) || FAILED(result)) && result != TS_E_READONLY && result != E_ABORT) {
            result = E_FAIL;
            ctx->RequestEditSession(client_id_, session.Get(), TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &result);
        }
    }

    static void sanitize_surrounding_wide(std::wstring& text_w) {
        if (!text_w.empty() && text_w[0] >= 0xDC00 && text_w[0] <= 0xDFFF) {
            text_w.erase(0, 1);
        }
        // Treat TSF/RichEdit embedded object placeholders as clause breaks
        for (wchar_t& ch : text_w) {
            if (ch == L'\uFFFC') ch = L'\n';
        }
    }

    static bool is_sensitive_input_scope(ITfContext* ctx, TfEditCookie ec, ITfRange* range) {
        static const GUID kGuidPropInputScope = {
            0x1713dd5a, 0x68e7, 0x4a5b, {0x9a, 0xf6, 0x59, 0x2a, 0x59, 0x5c, 0x77, 0x8d}
        };
        if (!ctx || !range) return false;
        ComPtr<ITfReadOnlyProperty> prop;
        if (FAILED(ctx->GetProperty(kGuidPropInputScope, prop.GetAddressOf())) || !prop) return false;
        VARIANT var;
        VariantInit(&var);
        bool sensitive = false;
        if (SUCCEEDED(prop->GetValue(ec, range, &var)) && var.vt == VT_UNKNOWN && var.punkVal) {
            ComPtr<ITfInputScope> iscope;
            if (SUCCEEDED(var.punkVal->QueryInterface(IID_PPV_ARGS(iscope.GetAddressOf()))) && iscope) {
                InputScope* scopes = nullptr;
                UINT count = 0;
                if (SUCCEEDED(iscope->GetInputScopes(&scopes, &count)) && scopes) {
                    for (UINT i = 0; i < count; ++i) {
                        if (scopes[i] == IS_PASSWORD || scopes[i] == IS_ALPHANUMERIC_PIN ||
                            scopes[i] == IS_NUMERIC_PIN || scopes[i] == IS_PRIVATE) {
                            sensitive = true;
                            break;
                        }
                    }
                    CoTaskMemFree(scopes);
                }
            }
        }
        VariantClear(&var);
        return sensitive;
    }

    static HWND get_current_thread_context_focus(ITfContext* ctx) {
        GUITHREADINFO gti{sizeof(gti)};
        const DWORD tid = GetCurrentThreadId();
        if (!GetGUIThreadInfo(tid, &gti) || !gti.hwndFocus) return nullptr;
        HWND hwnd = gti.hwndFocus;
        if (GetWindowThreadProcessId(hwnd, nullptr) != tid) return nullptr;
        if (ctx) {
            ComPtr<ITfContextView> view;
            HWND ctx_hwnd = nullptr;
            if (SUCCEEDED(ctx->GetActiveView(view.GetAddressOf())) && view &&
                SUCCEEDED(view->GetWnd(&ctx_hwnd)) && ctx_hwnd) {
                if (hwnd != ctx_hwnd && !IsChild(ctx_hwnd, hwnd)) return nullptr;
            }
        }
        return hwnd;
    }

    static bool is_win32_password_hwnd(HWND hwnd) {
        if (!hwnd) return false;
        if ((GetWindowLongPtrW(hwnd, GWL_STYLE) & ES_PASSWORD) != 0) return true;
        wchar_t cls_buf[64] = {};
        const int cls_len = GetClassNameW(hwnd, cls_buf, static_cast<int>(std::size(cls_buf)));
        if (cls_len <= 0) return false;
        std::wstring cls(cls_buf, static_cast<size_t>(cls_len));
        for (wchar_t& ch : cls) {
            if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
        }
        if (cls == L"edit" || cls.find(L"richedit") != std::wstring::npos) {
            if (SendMessageW(hwnd, EM_GETPASSWORDCHAR, 0, 0) != 0) return true;
        }
        return false;
    }

    bool read_surrounding_before_tsf(ITfContext* ctx, std::string& out_utf8, bool& out_sensitive) {
        out_utf8.clear();
        out_sensitive = false;
        if (!ctx) return false;
        bool ok = false;
        std::wstring text_w;
        ComPtr<ITfEditSession> session;
        session.Attach(new EditSession([&](TfEditCookie ec) -> HRESULT {
            TF_SELECTION sel{};
            ULONG fetched = 0;
            if (FAILED(ctx->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &fetched)) ||
                fetched != 1 || !sel.range) {
                return S_FALSE;
            }
            ComPtr<ITfRange> range;
            range.Attach(sel.range);
            if (is_sensitive_input_scope(ctx, ec, range.Get())) {
                out_sensitive = true;
                return S_OK;
            }
            ComPtr<ITfRange> before;
            if (FAILED(range->Clone(before.GetAddressOf())) || !before) return S_FALSE;
            if (FAILED(before->Collapse(ec, TF_ANCHOR_START))) return S_FALSE;
            constexpr LONG kLookback = 128;
            LONG moved = 0;
            if (FAILED(before->ShiftStart(ec, -kLookback, &moved, nullptr))) return S_FALSE;
            if (moved == 0) {
                ok = true;
                return S_OK;
            }
            wchar_t buf[kLookback + 2] = {};
            ULONG got = 0;
            if (SUCCEEDED(before->GetText(ec, 0, buf, static_cast<ULONG>(kLookback), &got))) {
                if (got > 0) text_w.assign(buf, got);
                ok = true;
                return S_OK;
            }
            return S_FALSE;
        }));
        HRESULT result = E_FAIL;
        const HRESULT req = ctx->RequestEditSession(client_id_, session.Get(), TF_ES_SYNC | TF_ES_READ, &result);
        if (out_sensitive) return false;
        if (FAILED(req) || FAILED(result) || !ok) return false;
        sanitize_surrounding_wide(text_w);
        out_utf8 = flowwin::wide_to_utf8(text_w);
        return true;
    }

    static bool read_surrounding_before_win32(HWND hwnd, std::string& out_utf8) {
        out_utf8.clear();
        if (!hwnd || is_win32_password_hwnd(hwnd)) return false;

        wchar_t cls_buf[64] = {};
        const int cls_len = GetClassNameW(hwnd, cls_buf, static_cast<int>(std::size(cls_buf)));
        if (cls_len <= 0) return false;
        std::wstring cls(cls_buf, static_cast<size_t>(cls_len));
        for (wchar_t& ch : cls) {
            if (ch >= L'A' && ch <= L'Z') ch = static_cast<wchar_t>(ch - L'A' + L'a');
        }
        const bool is_edit = (cls == L"edit");
        const bool is_richedit = (cls.find(L"richedit") != std::wstring::npos);
        if (!is_edit && !is_richedit) return false;

        constexpr LONG kLookback = 128;
        if (is_richedit) {
            CHARRANGE cr{};
            SendMessageW(hwnd, EM_EXGETSEL, 0, reinterpret_cast<LPARAM>(&cr));
            if (cr.cpMin <= 0) return true;
            const LONG start = std::max<LONG>(0, cr.cpMin - kLookback);
            wchar_t buf[kLookback + 2] = {};
            TEXTRANGEW tr{};
            tr.chrg.cpMin = start;
            tr.chrg.cpMax = cr.cpMin;
            tr.lpstrText = buf;
            const LRESULT got = SendMessageW(hwnd, EM_GETTEXTRANGE, 0, reinterpret_cast<LPARAM>(&tr));
            if (got < 0 || got > kLookback) return false;
            std::wstring text_w(buf, static_cast<size_t>(got));
            sanitize_surrounding_wide(text_w);
            out_utf8 = flowwin::wide_to_utf8(text_w);
            return true;
        }

        DWORD sel_start = 0, sel_end = 0;
        SendMessageW(hwnd, EM_GETSEL, reinterpret_cast<WPARAM>(&sel_start), reinterpret_cast<LPARAM>(&sel_end));
        if (sel_start == 0) return true;
        const int total_len = GetWindowTextLengthW(hwnd);
        if (total_len <= 0 || total_len > 16384 || sel_start > static_cast<DWORD>(total_len)) return false;
        std::wstring full(static_cast<size_t>(total_len) + 1, L'\0');
        const int got = GetWindowTextW(hwnd, full.data(), total_len + 1);
        if (got <= 0) return false;
        const size_t end_pos = std::min<size_t>(static_cast<size_t>(sel_start), static_cast<size_t>(got));
        const size_t start_pos = (end_pos > static_cast<size_t>(kLookback)) ? (end_pos - static_cast<size_t>(kLookback)) : 0;
        std::wstring text_w = full.substr(start_pos, end_pos - start_pos);
        sanitize_surrounding_wide(text_w);
        out_utf8 = flowwin::wide_to_utf8(text_w);
        return true;
    }

    void sync_surrounding_context(ITfContext* ctx) {
        if (!engine_ || !ctx || composing_ || engine_busy_) return;
        const uint64_t gen = focus_generation_;
        HWND focus_hwnd = get_current_thread_context_focus(ctx);
        if (is_win32_password_hwnd(focus_hwnd)) {
            if (gen == focus_generation_ && same_com_object(active_ctx_.Get(), ctx) && engine_ && !composing_ && !engine_busy_) {
                ctx_reported_surrounding_ = false;
                flow_engine_reset_host_context(engine_);
                flow_engine_set_context(engine_, host_app_id_.c_str(), "");
            }
            return;
        }
        std::string surrounding;
        bool sensitive = false;
        bool ok = read_surrounding_before_tsf(ctx, surrounding, sensitive);
        if (gen != focus_generation_ || !same_com_object(active_ctx_.Get(), ctx) ||
            !engine_ || composing_ || engine_busy_) {
            return;
        }
        if (sensitive) {
            ctx_reported_surrounding_ = false;
            flow_engine_reset_host_context(engine_);
            flow_engine_set_context(engine_, host_app_id_.c_str(), "");
            return;
        }
        if (!ok || surrounding.empty()) {
            std::string win32_surr;
            if (read_surrounding_before_win32(focus_hwnd, win32_surr) && (!ok || !win32_surr.empty())) {
                surrounding = std::move(win32_surr);
                ok = true;
            }
        }
        if (gen != focus_generation_ || !same_com_object(active_ctx_.Get(), ctx) ||
            !engine_ || composing_ || engine_busy_) {
            return;
        }
        if (!ok) return;
        if (!surrounding.empty()) {
            ctx_reported_surrounding_ = true;
            flow_engine_set_context(engine_, host_app_id_.c_str(), surrounding.c_str());
        } else if (ctx_reported_surrounding_) {
            flow_engine_reset_host_context(engine_);
            flow_engine_set_context(engine_, host_app_id_.c_str(), "");
        }
    }

    void clear_focus() {
        active_ctx_.Reset();
        ai_source_ctx_.Reset();
        ai_from_selection_ = false;
        ai_expected_sel_w_.clear();
        ++focus_generation_;
        shift_pending_ = 0;
        composing_ = predicting_ = digit_in_preedit_ = false;
        ctx_reported_surrounding_ = false;
        cand_count_ = 0;
        ai_panel_.hide();
        cand_win_.hide();
        mode_win_.hide();
        last_caret_ = RECT{100, 100, 102, 120};
        if (engine_ && !engine_busy_) {
            flow_engine_reset_host_context(engine_);
            if (!host_app_id_.empty()) flow_engine_set_context(engine_, host_app_id_.c_str(), "");
            maybe_auto_sync();
        }
    }

    bool focused_context(ITfContext* ctx) const {
        if (!engine_ || !key_foreground_ || !thread_foreground_ || !ctx || !thread_mgr_) return false;
        ComPtr<ITfDocumentMgr> doc;
        ComPtr<ITfContext> top;
        return SUCCEEDED(thread_mgr_->GetFocus(doc.GetAddressOf())) && doc &&
            SUCCEEDED(doc->GetTop(top.GetAddressOf())) && same_com_object(top.Get(), ctx);
    }

    bool prepare_key(ITfContext* ctx) {
        if (engine_busy_ || !thread_mgr_ || !key_foreground_ || !thread_foreground_ || !ctx) return false;
        if (!same_com_object(active_ctx_.Get(), ctx)) {
            clear_focus();
            active_ctx_ = ctx;
        }
        maybe_hot_reload();
        if (engine_ && !active_ctx_) active_ctx_ = ctx;
        return engine_ != nullptr;
    }

    template<class Action>
    bool run_engine(ITfContext* ctx, Action action, const TfEditCookie* cookie = nullptr) {
        if (!ctx || !engine_ || engine_busy_ || !same_com_object(active_ctx_.Get(), ctx)) return false;
        const uint64_t generation = focus_generation_;
        ComPtr<ITfTextInputProcessorEx> self(this);
        ComPtr<ITfContext> context(ctx);
        engine_busy_ = true;
        current_cookie_ = cookie;
        std::unique_ptr<FlowResponseC, decltype(&flow_response_free)> response(action(), flow_response_free);
        current_cookie_ = nullptr;
        engine_busy_ = false;
        if (std::exchange(retire_engine_, false)) flow_engine_destroy(std::exchange(engine_, nullptr));
        if (generation != focus_generation_) {
            if (engine_) flow_engine_reset_host_context(engine_);
            return response && response->consumed;
        }
        if (!response) return false;
        apply_response(context.Get(), *response, cookie);
        return response->consumed;
    }

    bool write_host_text(const char* utf8, bool undo) {
        const std::wstring text = utf8_to_wide(utf8);
        if (*utf8 && text.empty()) return false;
        auto ctx = active_ctx_;
        if (!ctx || !engine_ || !key_foreground_ || !thread_foreground_) return false;
        if (!in_key_event_ && !focused_context(ctx.Get())) return false;
        if (current_cookie_) return SUCCEEDED(edit_text(ctx.Get(), *current_cookie_, text, undo));

        const auto generation = focus_generation_;
        const bool from_key = in_key_event_;
        ComPtr<ITfEditSession> session;
        session.Attach(new EditSession(
            [this, self = ComPtr<ITfTextInputProcessorEx>(this), ctx, text, undo, generation, from_key](TfEditCookie cookie) -> HRESULT {
                if (generation != focus_generation_) return TF_E_DISCONNECTED;
                if (!from_key && !focused_context(ctx.Get())) return TF_E_DISCONNECTED;
                return edit_text(ctx.Get(), cookie, text, undo);
            }));
        HRESULT result = E_FAIL;
        HRESULT requested = ctx->RequestEditSession(client_id_, session.Get(), TF_ES_SYNC | TF_ES_READWRITE, &result);
        if (!undo && (FAILED(requested) || FAILED(result)) && result != TS_E_READONLY) {
            result = E_FAIL;
            requested = ctx->RequestEditSession(client_id_, session.Get(), TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &result);
            return SUCCEEDED(requested) && (requested == TS_S_ASYNC || SUCCEEDED(result));
        }
        return SUCCEEDED(requested) && SUCCEEDED(result);
    }

    void select_from_window(size_t index) {
        auto ctx = active_ctx_;
        if (!focused_context(ctx.Get())) return;
        const auto focus = focus_generation_;
        const auto candidates = cand_win_.generation();
        ComPtr<ITfEditSession> session;
        session.Attach(new EditSession(
            [this, self = ComPtr<ITfTextInputProcessorEx>(this), ctx, focus, candidates, index](TfEditCookie cookie) -> HRESULT {
                if (focus != focus_generation_ || candidates != cand_win_.generation() ||
                    active_ctx_.Get() != ctx.Get() || !focused_context(ctx.Get())) return TF_E_DISCONNECTED;
                return run_engine(ctx.Get(), [&] { return flow_engine_select_candidate(engine_, index); }, &cookie)
                    ? S_OK : S_FALSE;
            }));
        HRESULT result = E_FAIL;
        const HRESULT requested = ctx->RequestEditSession(client_id_, session.Get(),
                                                           TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &result);
        if (FAILED(requested) || FAILED(result)) {
            // Leave the existing composition available after rejection.
            return;
        }
    }

    void edit_candidate(size_t index, bool pin) {
        if (!focused_context(active_ctx_.Get())) return;
        const bool ok = pin ? flow_engine_pin_candidate(engine_, index) : flow_engine_delete_candidate(engine_, index);
        if (ok) run_engine(active_ctx_.Get(), [&] { return flow_engine_page_delta(engine_, 0); });
    }

    static bool is_shift(WPARAM vk) { return vk == VK_SHIFT || vk == VK_LSHIFT || vk == VK_RSHIFT; }

    static UINT shift_side(WPARAM vk, LPARAM lp) {
        if (vk == VK_RSHIFT || vk == VK_LSHIFT) return static_cast<UINT>(vk);
        const UINT scan = (static_cast<UINT>(lp) >> 16) & 0xffu;
        return MapVirtualKeyW(scan, MAPVK_VSC_TO_VK_EX) == VK_RSHIFT ? VK_RSHIFT : VK_LSHIFT;
    }

    bool shift_up(ITfContext* ctx, WPARAM vk, LPARAM lp) const {
        return engine_ && key_foreground_ && thread_foreground_ && ctx && ctx == active_ctx_.Get() && is_shift(vk) &&
            shift_pending_ == shift_side(vk, lp);
    }

    static bool is_mapped_cn_punct(char c) {
        switch (c) {
            case ',': case '.': case '?': case '!': case ':': case ';':
            case '(': case ')': case '[': case ']': case '<': case '>':
            case '\\': case '^': case '_': case '"': case '\'':
                return true;
            default:
                return false;
        }
    }

    Key key_down(WPARAM vk, LPARAM lp) {
        constexpr uint32_t shift = 1u, ctrl = 2u, alt = 4u;
        uint32_t mods = 0;
        if (GetKeyState(VK_SHIFT) & 0x8000) mods |= shift;
        if (GetKeyState(VK_CONTROL) & 0x8000) mods |= ctrl;
        if (GetKeyState(VK_MENU) & 0x8000) mods |= alt;
        const FlowConfigC cfg = flow_engine_get_config(engine_);
        if (is_shift(vk)) {
            const UINT side = shift_side(vk, lp);
            const auto mode = cfg.shift_mode;
            const bool allowed = mode == 0 || (mode == 1 && side == VK_LSHIFT) || (mode == 2 && side == VK_RSHIFT);
            const bool other_shift = GetKeyState(side == VK_LSHIFT ? VK_RSHIFT : VK_LSHIFT) & 0x8000;
            if (!(static_cast<UINT_PTR>(lp) & (UINT_PTR{1} << 30))) {
                shift_pending_ = allowed && !other_shift && !(mods & (ctrl | alt)) ? side : 0;
            }
            return {};
        }
        shift_pending_ = 0;
        if (mods == ctrl && vk == VK_OEM_PERIOD) return {true, FLOW_KEY_TOGGLE_PUNCTUATION, mods};
        if (mods == (ctrl | shift) && vk == 'F') return {true, FLOW_KEY_TOGGLE_TRADITIONAL, mods};
        if (mods == ctrl && vk == 'Z' && flow_engine_can_undo(engine_)) return {true, FLOW_KEY_UNDO_COMMIT, mods};
        if (mods == alt && vk == VK_DOWN && composing_) return {true, FLOW_KEY_TOGGLE_EXPAND_GRID, mods};
        if ((vk == VK_CAPITAL || (GetKeyState(VK_CAPITAL) & 1)) && (composing_ || predicting_)) clear_focus();
        if (vk == VK_CAPITAL || (mods & (ctrl | alt)) || (GetKeyState(VK_CAPITAL) & 1) ||
            !flow_engine_get_chinese_mode(engine_)) return {};
        if (composing_ && mods == shift && vk == VK_LEFT) return {true, FLOW_KEY_SEGMENT_LEFT, mods};
        if (composing_ && mods == shift && vk == VK_RIGHT) return {true, FLOW_KEY_SEGMENT_RIGHT, mods};

        const bool pred_nav = predicting_ && !composing_;
        switch (vk) {
            case VK_BACK: return {composing_, FLOW_KEY_BACKSPACE, mods};
            case VK_DELETE: return {composing_, FLOW_KEY_DELETE, mods};
            case VK_RETURN: return {composing_, FLOW_KEY_ENTER, mods};
            case VK_SPACE: return {composing_, FLOW_KEY_SPACE, mods};
            case VK_ESCAPE: return {composing_ || pred_nav, FLOW_KEY_ESCAPE, mods};
            case VK_TAB: return {composing_ || pred_nav, FLOW_KEY_TAB, mods};
            case VK_LEFT: return {composing_ || pred_nav, FLOW_KEY_LEFT, mods};
            case VK_RIGHT: return {composing_ || pred_nav, FLOW_KEY_RIGHT, mods};
            case VK_UP: return {composing_, FLOW_KEY_UP, mods};
            case VK_DOWN: return {composing_, FLOW_KEY_DOWN, mods};
            case VK_PRIOR: return {composing_ || pred_nav, FLOW_KEY_PAGE_UP, mods};
            case VK_NEXT: return {composing_ || pred_nav, FLOW_KEY_PAGE_DOWN, mods};
            default: break;
        }
        BYTE state[256]{};
        WCHAR chars[4]{};
        const UINT scan = (static_cast<UINT>(lp) >> 16) & 0xffu;
        if (GetKeyboardState(state) &&
            ToUnicode(static_cast<UINT>(vk), scan, state, chars, 4, 4) == 1 &&
            chars[0] > 0x20 && chars[0] < 0x7f) {
            const char ch = static_cast<char>(chars[0]);
            const bool is_alpha = (ch >= 'a' && ch <= 'z') || (ch >= 'A' && ch <= 'Z');
            if (is_alpha) return {true, FLOW_KEY_CHAR, mods, ch};
            if (ch >= '0' && ch <= '9') {
                if (composing_) {
                    const bool select = (ch >= '1') && (static_cast<size_t>(ch - '1') < cand_count_);
                    return {digit_in_preedit_ || select, FLOW_KEY_CHAR, mods, ch};
                }
                if (pred_nav) {
                    const bool select = (ch >= '1') && (static_cast<size_t>(ch - '1') < cand_count_);
                    return {select, FLOW_KEY_CHAR, mods, ch};
                }
                return {};
            }
            if (composing_) return {true, FLOW_KEY_CHAR, mods, ch};
            if (pred_nav && (ch == '-' || ch == '=')) return {true, FLOW_KEY_CHAR, mods, ch};
            if (cfg.chinese_punctuation && is_mapped_cn_punct(ch)) return {true, FLOW_KEY_CHAR, mods, ch};
            return {};
        }
        return {};
    }

    void apply_response(ITfContext* ctx, const FlowResponseC& response, const TfEditCookie* cookie) {
        const auto generation = focus_generation_;
        composing_ = response.composing;
        predicting_ = response.prediction_mode;
        cand_count_ = response.candidate_count;
        digit_in_preedit_ = false;
        if (composing_ && response.preedit_display && *response.preedit_display) {
            const std::string_view pre(response.preedit_display);
            digit_in_preedit_ = (pre[0] == 'v') ||
                (pre.find('.') != std::string_view::npos) ||
                (pre.find('@') != std::string_view::npos) ||
                (pre.find(':') != std::string_view::npos) ||
                (pre.find('/') != std::string_view::npos);
        }
        if ((!composing_ && !predicting_) || !response.candidate_count) cand_win_.hide();
        if ((!response.mode_badge || !*response.mode_badge) && !composing_ && !predicting_) return;
        const RECT caret = resolve_caret_rect(ctx, cookie);
        if (generation != focus_generation_) return;
        last_caret_ = caret;
        if (response.mode_badge && *response.mode_badge) mode_win_.flash(utf8_to_wide(response.mode_badge), caret, appearance_);
        if (composing_ || predicting_) cand_win_.show(&response, caret);
    }

    RECT resolve_caret_rect(ITfContext* ctx, const TfEditCookie* cookie) {
        RECT rc{};
        if (cookie) {
            if (get_caret_rect(ctx, *cookie, rc)) return rc;
        } else {
            ComPtr<ITfEditSession> session;
            session.Attach(new EditSession([&](TfEditCookie ec) -> HRESULT {
                return get_caret_rect(ctx, ec, rc) ? S_OK : S_FALSE;
            }));
            HRESULT result = E_FAIL;
            const HRESULT requested = ctx->RequestEditSession(client_id_, session.Get(), TF_ES_SYNC | TF_ES_READ, &result);
            if (requested == S_OK && result == S_OK) {
                if (rc.bottom <= rc.top) rc.bottom = rc.top + 20;
                return rc;
            }
        }
        GUITHREADINFO info{sizeof(info)};
        if (GetGUIThreadInfo(0, &info) && info.hwndCaret &&
            (info.rcCaret.right > info.rcCaret.left || info.rcCaret.bottom > info.rcCaret.top)) {
            POINT tl{info.rcCaret.left, info.rcCaret.top}, br{info.rcCaret.right, info.rcCaret.bottom};
            if (ClientToScreen(info.hwndCaret, &tl) && ClientToScreen(info.hwndCaret, &br)) {
                return RECT{tl.x, tl.y, br.x, std::max(br.y, tl.y + 1)};
            }
        }
        return last_caret_;
    }

    void init_engine() {
        flow_engine_destroy(std::exchange(engine_, nullptr));
        const auto data_dir = flowwin::resolve_data_dir(g_hInst);
        user_dir_ = flowwin::get_user_data_dir(g_hInst);
        host_app_id_ = detect_host_app_id();
        engine_ = flow_engine_create(data_dir.c_str(), user_dir_.c_str());
        if (engine_ && !flow_engine_set_host_edit(engine_, [](void* service, const char* text, bool undo) {
                return static_cast<FlowTextService*>(service)->write_host_text(text, undo);
            }, this)) flow_engine_destroy(std::exchange(engine_, nullptr));
        if (engine_ && !host_app_id_.empty()) {
            flow_engine_set_context(engine_, host_app_id_.c_str(), "");
        }
        appearance_ = flowwin::load_appearance(user_dir_);
        cand_win_.set_appearance(appearance_);
        last_config_mtime_ = flowwin::get_file_mtime_u64(user_dir_ + "\\config.ini");
        last_appearance_mtime_ = flowwin::get_file_mtime_u64(user_dir_ + "\\appearance.ini");
        last_reload_check_ms_ = GetTickCount64();
        refresh_sync_config();
    }

    void refresh_sync_config() {
        auto_sync_enabled_ = false;
        auto_sync_interval_min_ = 5;
        auto_sync_dir_.clear();
        if (!engine_) return;
        char* raw = flow_engine_get_sync_config_json(engine_);
        if (!raw) return;
        std::string s(raw);
        flow_string_free(raw);
        auto find_str = [&](const std::string& key) -> std::string {
            std::string pat = "\"" + key + "\":\"";
            size_t p = s.find(pat);
            if (p == std::string::npos) return "";
            p += pat.size();
            std::string out;
            while (p < s.size() && s[p] != '"') {
                if (s[p] == '\\' && p + 1 < s.size()) {
                    ++p;
                    if (s[p] == 'n') out.push_back('\n');
                    else if (s[p] == 't') out.push_back('\t');
                    else out.push_back(s[p]);
                } else out.push_back(s[p]);
                ++p;
            }
            return out;
        };
        auto_sync_dir_ = find_str("syncDir");
        auto_sync_enabled_ = s.find("\"autoSyncEnabled\":true") != std::string::npos;
        size_t ivp = s.find("\"intervalMinutes\":");
        if (ivp != std::string::npos) {
            ivp += 18;
            uint32_t v = 0;
            while (ivp < s.size() && s[ivp] >= '0' && s[ivp] <= '9') {
                v = v * 10 + static_cast<uint32_t>(s[ivp] - '0');
                ++ivp;
            }
            if (v >= 1 && v <= 1440) auto_sync_interval_min_ = v;
        }
    }

    void maybe_auto_sync() {
        if (!engine_ || engine_busy_ || composing_ || !auto_sync_enabled_ || auto_sync_dir_.empty()) return;
        const uint64_t now = GetTickCount64();
        const uint64_t interval_ms = static_cast<uint64_t>(std::max<uint32_t>(1, auto_sync_interval_min_)) * 60000ULL;
        if (last_auto_sync_ms_ != 0 && (now - last_auto_sync_ms_) < interval_ms) return;
        last_auto_sync_ms_ = now;
        if (char* rep = flow_engine_sync_if_needed_json(engine_, auto_sync_dir_.c_str())) {
            flow_string_free(rep);
        }
    }

    void maybe_hot_reload() {
        const auto now = GetTickCount64();
        if (now - last_reload_check_ms_ < 600) return;
        last_reload_check_ms_ = now;
        if (!engine_ || flowwin::get_user_data_dir(g_hInst) != user_dir_) {
            clear_focus();
            init_engine();
            return;
        }
        const auto config = flowwin::get_file_mtime_u64(user_dir_ + "\\config.ini");
        const auto appearance = flowwin::get_file_mtime_u64(user_dir_ + "\\appearance.ini");
        if (appearance != last_appearance_mtime_) {
            last_appearance_mtime_ = appearance;
            appearance_ = flowwin::load_appearance(user_dir_);
            cand_win_.set_appearance(appearance_);
        }
        if (!composing_ && !predicting_ &&
            (config != last_config_mtime_ || flow_engine_has_external_db_changes(engine_))) {
            last_config_mtime_ = config;
            flow_engine_reload_from_disk(engine_);
            refresh_sync_config();
        }
    }
};

class FlowClassFactory : public IClassFactory {
public:
    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_INVALIDARG;
        *ppv = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_IClassFactory)) {
            *ppv = static_cast<IClassFactory*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(++g_dllRefCount); }
    STDMETHODIMP_(ULONG) Release() override { return static_cast<ULONG>(--g_dllRefCount); }
    STDMETHODIMP CreateInstance(IUnknown* pOuter, REFIID riid, void** ppv) override {
        if (pOuter) return CLASS_E_NOAGGREGATION;
        auto* svc = new (std::nothrow) FlowTextService();
        if (!svc) return E_OUTOFMEMORY;
        HRESULT hr = svc->QueryInterface(riid, ppv);
        svc->Release();
        return hr;
    }
    STDMETHODIMP LockServer(BOOL fLock) override {
        if (fLock) ++g_dllRefCount; else --g_dllRefCount;
        return S_OK;
    }
};

static FlowClassFactory g_factory;

} // namespace

BOOL WINAPI DllMain(HINSTANCE hInst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        g_hInst = hInst;
        DisableThreadLibraryCalls(hInst);
    }
    return TRUE;
}

STDAPI DllCanUnloadNow(void) {
    return g_dllRefCount.load() == 0 ? S_OK : S_FALSE;
}

STDAPI DllGetClassObject(REFCLSID rclsid, REFIID riid, void** ppv) {
    if (!IsEqualCLSID(rclsid, CLSID_FlowIMETextService)) return CLASS_E_CLASSNOTAVAILABLE;
    return g_factory.QueryInterface(riid, ppv);
}

namespace {

constexpr LANGID kProfileLanguage = MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED);
const GUID* const kCategories[] = {&GUID_TFCAT_TIP_KEYBOARD, &GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT,
                                  &GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT};

class ComInitialization {
public:
    ComInitialization() : result(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED)) {}
    ~ComInitialization() { if (SUCCEEDED(result)) CoUninitialize(); }
    const HRESULT result;
    bool usable() const { return SUCCEEDED(result) || result == RPC_E_CHANGED_MODE; }
};

std::wstring server_registry_path() {
    wchar_t clsid[39]{};
    return StringFromGUID2(CLSID_FlowIMETextService, clsid, 39)
        ? std::wstring(L"CLSID\\") + clsid : std::wstring{};
}

LSTATUS write_server_registry(const std::wstring& key, const std::wstring& path) {
    constexpr wchar_t name[] = L"FlowIME 流光拼音";
    constexpr wchar_t model[] = L"Apartment";
    HKEY clsid = nullptr, server = nullptr;
    LSTATUS status = RegCreateKeyExW(HKEY_CLASSES_ROOT, key.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE,
                                    KEY_WRITE, nullptr, &clsid, nullptr);
    if (status == ERROR_SUCCESS) {
        status = RegSetValueExW(clsid, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(name), sizeof(name));
    }
    if (status == ERROR_SUCCESS) {
        status = RegCreateKeyExW(clsid, L"InprocServer32", 0, nullptr, REG_OPTION_NON_VOLATILE,
                                 KEY_WRITE, nullptr, &server, nullptr);
    }
    if (status == ERROR_SUCCESS) {
        status = RegSetValueExW(server, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(path.c_str()),
                                static_cast<DWORD>((path.size() + 1) * sizeof(wchar_t)));
    }
    if (status == ERROR_SUCCESS) {
        status = RegSetValueExW(server, L"ThreadingModel", 0, REG_SZ, reinterpret_cast<const BYTE*>(model), sizeof(model));
    }
    if (server) RegCloseKey(server);
    if (clsid) RegCloseKey(clsid);
    return status;
}

} // namespace

STDAPI DllRegisterServer(void) try {
    const std::wstring path = flowwin::get_module_path(g_hInst);
    const std::wstring key = server_registry_path();
    if (path.empty() || key.empty()) return E_FAIL;

    ComInitialization com;
    if (!com.usable()) return com.result;
    ComPtr<ITfInputProcessorProfileMgr> profiles;
    HRESULT hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                                  IID_PPV_ARGS(profiles.GetAddressOf()));
    if (FAILED(hr)) return hr;
    ComPtr<ITfCategoryMgr> categories;
    hr = CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
                          IID_PPV_ARGS(categories.GetAddressOf()));
    if (FAILED(hr)) return hr;

    const LSTATUS status = write_server_registry(key, path);
    if (status != ERROR_SUCCESS) {
        RegDeleteTreeW(HKEY_CLASSES_ROOT, key.c_str());
        return HRESULT_FROM_WIN32(status);
    }

    constexpr wchar_t name[] = L"FlowIME 流光拼音";
    hr = profiles->RegisterProfile(CLSID_FlowIMETextService, kProfileLanguage, GUID_FlowIMEProfile, name,
                                    static_cast<ULONG>(std::size(name) - 1), path.c_str(),
                                    static_cast<ULONG>(path.size()), 0, nullptr, 0, TRUE, 0);
    const bool profile_registered = SUCCEEDED(hr);
    size_t registered = 0;
    if (profile_registered) {
        for (const auto* category : kCategories) {
            hr = categories->RegisterCategory(CLSID_FlowIMETextService, *category, CLSID_FlowIMETextService);
            if (FAILED(hr)) break;
            ++registered;
        }
    }
    if (FAILED(hr)) {
        while (registered) {
            categories->UnregisterCategory(CLSID_FlowIMETextService, *kCategories[--registered], CLSID_FlowIMETextService);
        }
        if (profile_registered) profiles->UnregisterProfile(CLSID_FlowIMETextService, kProfileLanguage, GUID_FlowIMEProfile, 0);
        RegDeleteTreeW(HKEY_CLASSES_ROOT, key.c_str());
    }
    return hr;
} catch (...) {
    return E_FAIL;
}

STDAPI DllUnregisterServer(void) try {
    ComInitialization com;
    HRESULT result = S_OK;
    auto check = [&result](HRESULT hr) { if (FAILED(hr) && SUCCEEDED(result)) result = hr; };
    if (com.usable()) {
        ComPtr<ITfCategoryMgr> categories;
        HRESULT hr = CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER,
                                      IID_PPV_ARGS(categories.GetAddressOf()));
        check(hr);
        if (SUCCEEDED(hr)) {
            for (const auto* category : kCategories) {
                check(categories->UnregisterCategory(CLSID_FlowIMETextService, *category, CLSID_FlowIMETextService));
            }
        }
        ComPtr<ITfInputProcessorProfileMgr> profiles;
        hr = CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER,
                              IID_PPV_ARGS(profiles.GetAddressOf()));
        check(hr);
        if (SUCCEEDED(hr)) {
            check(profiles->UnregisterProfile(CLSID_FlowIMETextService, kProfileLanguage, GUID_FlowIMEProfile, 0));
        }
    } else check(com.result);

    const auto key = server_registry_path();
    if (key.empty()) check(E_FAIL);
    else {
        LSTATUS deleted = RegDeleteTreeW(HKEY_CLASSES_ROOT, key.c_str());
        if (deleted != ERROR_SUCCESS && deleted != ERROR_FILE_NOT_FOUND && deleted != ERROR_PATH_NOT_FOUND) {
            check(HRESULT_FROM_WIN32(deleted));
        }
    }
    return result;
} catch (...) {
    return E_FAIL;
}
