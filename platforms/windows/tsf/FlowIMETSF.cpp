// FlowIME Windows Text Services Framework (TSF) COM Input Method DLL
// Bridges Windows TSF key events & composition directly to the cross-platform C++20 FlowIME Core (flowime.dll),
// with full 6-style GDI+ candidate rendering, custom data directory support, and automatic config/theme hot-reload.

#define NOMINMAX
#include <windows.h>
#include <dwmapi.h>
#include <gdiplus.h>
#include <msctf.h>
#include <olectl.h>
#include <shlobj.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <string>
#include <vector>
#include "flowime_c.h"
#include "../common/WinShared.hpp"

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

// Modern Windows 11 DWM Rounded + DPI-Aware GDI+ Vector Candidate Window (6 visual styles + H/V layout)
class WinCandidateWindow {
public:
    WinCandidateWindow() {
        Gdiplus::GdiplusStartupInput gsi{};
        Gdiplus::GdiplusStartup(&gdip_token_, &gsi, nullptr);
    }
    ~WinCandidateWindow() {
        destroy();
        if (gdip_token_) {
            Gdiplus::GdiplusShutdown(gdip_token_);
            gdip_token_ = 0;
        }
    }

    void set_appearance(const WinAppearance& a) {
        appearance_ = a;
    }

    void ensure_created() {
        if (hwnd_) return;
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wnd_proc;
        wc.hInstance = g_hInst;
        wc.lpszClassName = L"FlowIMECandidateWindow";
        wc.hbrBackground = nullptr;
        RegisterClassExW(&wc);

        hwnd_ = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
            L"FlowIMECandidateWindow",
            L"",
            WS_POPUP,
            100, 100, 320, 70,
            nullptr, nullptr, g_hInst, this
        );
        apply_win11_material();
    }

    struct Palette {
        Gdiplus::Color bg;
        COLORREF border_ref;
        Gdiplus::Color text;
        Gdiplus::Color sub;
        Gdiplus::Color pre_text;
        Gdiplus::Color sep;
        Gdiplus::Color keycap_bg;
        Gdiplus::Color keycap_border;
        Gdiplus::Color keycap_lip;
        Gdiplus::Color accent;
    };

    static Palette resolve_palette(const WinAppearance& app) {
        const bool dark = flowwin::resolve_is_dark(app);
        const Rgb8 acc = flowwin::resolve_accent_rgb(app);
        Palette p{};
        p.accent = Gdiplus::Color(255, acc.r, acc.g, acc.b);
        p.keycap_bg = dark ? Gdiplus::Color(255, 46, 48, 56) : Gdiplus::Color(255, 254, 254, 254);
        p.keycap_border = dark ? Gdiplus::Color(28, 255, 255, 255) : Gdiplus::Color(22, 0, 0, 0);
        p.keycap_lip = dark ? Gdiplus::Color(210, 0, 0, 0) : Gdiplus::Color(255, 189, 194, 204);

        switch (app.visual_style) {
            case 1: // wechatFresh / Super-Pill
                p.bg = dark ? Gdiplus::Color(255, 26, 28, 33) : Gdiplus::Color(255, 255, 255, 255);
                p.border_ref = dark ? RGB(58, 62, 70) : RGB(226, 229, 234);
                p.text = dark ? Gdiplus::Color(242, 255, 255, 255) : Gdiplus::Color(230, 20, 22, 26);
                p.sub = dark ? Gdiplus::Color(135, 255, 255, 255) : Gdiplus::Color(125, 0, 0, 0);
                p.pre_text = dark ? Gdiplus::Color(210, 255, 255, 255) : Gdiplus::Color(185, 0, 0, 0);
                p.sep = dark ? Gdiplus::Color(26, 255, 255, 255) : Gdiplus::Color(18, 0, 0, 0);
                break;
            case 2: // minimalFlat / 3D Keycaps
                p.bg = dark ? Gdiplus::Color(255, 26, 27, 31) : Gdiplus::Color(255, 229, 232, 237);
                p.border_ref = dark ? RGB(60, 63, 72) : RGB(204, 208, 216);
                p.text = dark ? Gdiplus::Color(240, 255, 255, 255) : Gdiplus::Color(232, 24, 26, 30);
                p.sub = dark ? Gdiplus::Color(135, 255, 255, 255) : Gdiplus::Color(120, 0, 0, 0);
                p.pre_text = dark ? Gdiplus::Color(200, 255, 255, 255) : Gdiplus::Color(175, 0, 0, 0);
                p.sep = dark ? Gdiplus::Color(28, 255, 255, 255) : Gdiplus::Color(22, 0, 0, 0);
                break;
            case 3: // warmPaper
                p.bg = dark ? Gdiplus::Color(255, 34, 29, 23) : Gdiplus::Color(255, 247, 241, 227);
                p.border_ref = dark ? RGB(92, 77, 59) : RGB(214, 199, 173);
                p.text = dark ? Gdiplus::Color(255, 240, 227, 207) : Gdiplus::Color(255, 59, 46, 33);
                p.sub = dark ? Gdiplus::Color(200, 184, 166, 143) : Gdiplus::Color(175, 115, 94, 71);
                p.pre_text = dark ? Gdiplus::Color(255, 223, 208, 186) : Gdiplus::Color(255, 91, 72, 52);
                p.sep = dark ? Gdiplus::Color(40, 214, 199, 173) : Gdiplus::Color(48, 140, 118, 86);
                break;
            case 4: // compactGeek
                p.bg = dark ? Gdiplus::Color(255, 23, 26, 31) : Gdiplus::Color(255, 246, 248, 250);
                p.border_ref = dark ? RGB(56, 62, 72) : RGB(212, 218, 226);
                p.text = dark ? Gdiplus::Color(240, 255, 255, 255) : Gdiplus::Color(232, 20, 24, 30);
                p.sub = dark ? Gdiplus::Color(135, 255, 255, 255) : Gdiplus::Color(120, 0, 0, 0);
                p.pre_text = dark ? Gdiplus::Color(200, 255, 255, 255) : Gdiplus::Color(175, 0, 0, 0);
                p.sep = dark ? Gdiplus::Color(28, 255, 255, 255) : Gdiplus::Color(20, 0, 0, 0);
                break;
            case 5: // claudeEditorial
                p.bg = dark ? Gdiplus::Color(255, 24, 23, 21) : Gdiplus::Color(255, 250, 249, 245);
                p.border_ref = dark ? RGB(47, 45, 41) : RGB(230, 223, 216);
                p.text = dark ? Gdiplus::Color(255, 250, 249, 245) : Gdiplus::Color(255, 20, 20, 19);
                p.sub = dark ? Gdiplus::Color(255, 160, 157, 150) : Gdiplus::Color(255, 108, 106, 100);
                p.pre_text = dark ? Gdiplus::Color(255, 216, 212, 204) : Gdiplus::Color(255, 74, 72, 66);
                p.sep = dark ? Gdiplus::Color(28, 255, 255, 255) : Gdiplus::Color(24, 20, 20, 19);
                break;
            case 0:
            default: // macOSNative
                p.bg = dark ? Gdiplus::Color(255, 34, 36, 41) : Gdiplus::Color(255, 252, 253, 255);
                p.border_ref = dark ? RGB(64, 68, 76) : RGB(224, 228, 235);
                p.text = dark ? Gdiplus::Color(242, 255, 255, 255) : Gdiplus::Color(228, 20, 22, 26);
                p.sub = dark ? Gdiplus::Color(135, 255, 255, 255) : Gdiplus::Color(115, 0, 0, 0);
                p.pre_text = dark ? Gdiplus::Color(208, 255, 255, 255) : Gdiplus::Color(180, 0, 0, 0);
                p.sep = dark ? Gdiplus::Color(28, 255, 255, 255) : Gdiplus::Color(18, 0, 0, 0);
                break;
        }
        return p;
    }

    static float get_dpi_scale(HWND hwnd) {
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        static auto fn = reinterpret_cast<GetDpiForWindowFn>(
            GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
        UINT dpi = (fn && hwnd) ? fn(hwnd) : 96u;
        return std::clamp(static_cast<float>(dpi) / 96.0f, 1.0f, 2.5f);
    }

    static const wchar_t* pick_font_name(bool serif, bool ui_only) {
        static std::wstring s_serif_cached;
        static std::wstring s_sans_cached;
        static std::wstring s_ui_cached;
        static bool s_probed = false;
        if (!s_probed) {
            s_probed = true;
            auto has_font = [](const wchar_t* name) -> bool {
                Gdiplus::FontFamily ff(name);
                return ff.IsAvailable() != FALSE;
            };
            const wchar_t* serif_list[] = {L"Noto Serif SC", L"Source Han Serif SC", L"STSong", L"STZhongsong", L"FangSong", L"Microsoft YaHei UI"};
            for (auto* n : serif_list) { if (has_font(n)) { s_serif_cached = n; break; } }
            if (s_serif_cached.empty()) s_serif_cached = L"Microsoft YaHei UI";

            const wchar_t* sans_list[] = {L"Microsoft YaHei UI", L"Noto Sans SC", L"Segoe UI"};
            for (auto* n : sans_list) { if (has_font(n)) { s_sans_cached = n; break; } }
            if (s_sans_cached.empty()) s_sans_cached = L"Segoe UI";

            const wchar_t* ui_list[] = {L"Segoe UI Variable Text", L"Segoe UI", L"Microsoft YaHei UI"};
            for (auto* n : ui_list) { if (has_font(n)) { s_ui_cached = n; break; } }
            if (s_ui_cached.empty()) s_ui_cached = L"Segoe UI";
        }
        if (ui_only) return s_ui_cached.c_str();
        return serif ? s_serif_cached.c_str() : s_sans_cached.c_str();
    }

    struct ItemRect {
        Gdiplus::RectF box;
        Gdiplus::RectF num_rect;
        Gdiplus::RectF text_rect;
        std::wstring num;
        std::wstring text;
    };

    struct Layout {
        int width = 180;
        int height = 46;
        float scale = 1.0f;
        float pad_x = 10.0f;
        float pad_y = 8.0f;
        float pill_radius = 8.0f;
        float item_h = 30.0f;
        bool show_pre = false;
        bool is_inline_pill = false;
        bool is_vertical = false;
        Gdiplus::RectF pre_rect{};
        float sep_y = 0.0f;
        std::vector<ItemRect> items;
        bool show_pager = false;
        float pager_x = 0.0f;
        float pager_y = 0.0f;
        float pager_h = 0.0f;
    };

    static float measure_width(Gdiplus::Graphics& g, const std::wstring& text, const Gdiplus::Font& font) {
        if (text.empty()) return 0.0f;
        Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
        fmt.SetFormatFlags(fmt.GetFormatFlags() | Gdiplus::StringFormatFlagsMeasureTrailingSpaces | Gdiplus::StringFormatFlagsNoWrap);
        Gdiplus::RectF bounds{};
        g.MeasureString(text.c_str(), static_cast<INT>(text.size()), &font, Gdiplus::PointF(0, 0), &fmt, &bounds);
        return bounds.Width;
    }

    Layout compute_layout(Gdiplus::Graphics& g, float scale) const {
        const auto& app = appearance_;
        const bool is_geek = (app.visual_style == 4);
        const bool is_keycap = (app.visual_style == 2);
        const bool is_serif = (app.visual_style == 3 || app.visual_style == 5);
        const bool is_vertical = (app.layout == 1);
        const bool is_inline_pill = (app.visual_style == 1 && !is_vertical);
        const bool show_pre = app.show_preedit_in_panel && !preedit_.empty();

        const float font_px = static_cast<float>(std::clamp(app.font_size, 13.0, 22.0)) * scale;
        const float pre_px = std::max(11.5f * scale, font_px - 2.4f * scale);
        const float num_px = std::max(10.5f * scale, font_px - 3.0f * scale);

        Gdiplus::FontFamily uiFam(pick_font_name(false, true));
        Gdiplus::FontFamily candFam(pick_font_name(is_serif, false));
        Gdiplus::Font preFont(&uiFam, pre_px, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font numFont(&uiFam, num_px, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font candFont(&candFam, font_px, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
        Gdiplus::Font activeFont(&candFam, font_px, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

        Layout lo{};
        lo.scale = scale;
        lo.show_pre = show_pre;
        lo.is_inline_pill = is_inline_pill;
        lo.is_vertical = is_vertical;
        lo.pad_x = (is_geek ? 7.0f : (is_inline_pill ? 10.0f : 10.0f)) * scale;
        lo.pad_y = (is_geek ? 6.0f : 8.0f) * scale;
        lo.item_h = font_px + (is_geek ? 10.0f : 13.0f) * scale;
        lo.pill_radius = is_inline_pill
                             ? (lo.item_h * 0.5f)
                             : (is_geek ? 4.5f * scale : (is_keycap ? 6.0f * scale : std::max(6.0f, static_cast<float>(app.corner_radius) - 4.0f) * scale));

        const float item_pad_x = (is_geek ? 7.5f : (is_inline_pill ? 11.0f : 10.0f)) * scale;
        const float num_gap = (is_geek ? 4.5f : 5.5f) * scale;
        const float item_gap = (is_geek ? 3.5f : (is_keycap ? 6.0f : 5.0f)) * scale;
        const float max_word_w = (is_vertical ? 300.0f : 220.0f) * scale;

        float pre_w = show_pre ? measure_width(g, preedit_, preFont) : 0.0f;
        float pre_h = pre_px + 4.0f * scale;
        float row_y = lo.pad_y;

        if (show_pre && !is_inline_pill) {
            lo.pre_rect = Gdiplus::RectF(lo.pad_x + 4.0f * scale, lo.pad_y, pre_w + 8.0f * scale, pre_h);
            lo.sep_y = lo.pad_y + pre_h + 5.0f * scale;
            row_y = lo.sep_y + 6.5f * scale;
        }

        lo.show_pager = (has_prev_ || has_next_);
        const float pager_w = 34.0f * scale;

        if (is_vertical) {
            float max_item_w = std::max(pre_w + 20.0f * scale, 168.0f * scale);
            std::vector<float> num_ws(items_.size(), 0.0f);
            for (size_t i = 0; i < items_.size(); ++i) {
                std::wstring num = flowwin::format_cand_index(app.number_style, i);
                float nw = measure_width(g, num, numFont);
                num_ws[i] = nw;
                float ww = std::min(measure_width(g, items_[i], i == highlighted_ ? activeFont : candFont), max_word_w);
                float iw = item_pad_x * 2.0f + (nw > 0 ? (nw + num_gap) : 0.0f) + ww + 8.0f * scale;
                max_item_w = std::max(max_item_w, iw);
            }
            float content_w = std::min(max_item_w, 380.0f * scale);
            float cy = row_y;
            for (size_t i = 0; i < items_.size(); ++i) {
                std::wstring num = flowwin::format_cand_index(app.number_style, i);
                float nw = num_ws[i];
                ItemRect ir{};
                ir.num = num;
                ir.text = items_[i];
                ir.box = Gdiplus::RectF(lo.pad_x, cy, content_w, lo.item_h);
                float tx = lo.pad_x + item_pad_x;
                if (!num.empty()) {
                    ir.num_rect = Gdiplus::RectF(tx, cy, nw + 2.0f * scale, lo.item_h);
                    tx += nw + num_gap;
                }
                ir.text_rect = Gdiplus::RectF(tx, cy, std::max(10.0f, lo.pad_x + content_w - item_pad_x - tx), lo.item_h);
                lo.items.push_back(std::move(ir));
                cy += lo.item_h + 3.0f * scale;
            }
            if (lo.show_pager) {
                lo.pager_x = lo.pad_x + content_w - pager_w;
                lo.pager_y = cy + 2.0f * scale;
                lo.pager_h = 18.0f * scale;
                cy += 20.0f * scale;
            }
            lo.width = static_cast<int>(std::ceil(content_w + lo.pad_x * 2.0f));
            lo.height = static_cast<int>(std::ceil(cy - 3.0f * scale + lo.pad_y + (is_keycap ? 2.0f * scale : 0.0f)));
        } else {
            float cx = lo.pad_x;
            if (is_inline_pill && show_pre) {
                float bw = pre_w + 18.0f * scale;
                lo.pre_rect = Gdiplus::RectF(cx, row_y + 2.0f * scale, bw, lo.item_h - 4.0f * scale);
                cx += bw + 7.0f * scale;
            }
            for (size_t i = 0; i < items_.size(); ++i) {
                std::wstring num = flowwin::format_cand_index(app.number_style, i);
                float nw = measure_width(g, num, numFont);
                float ww = std::min(measure_width(g, items_[i], i == highlighted_ ? activeFont : candFont), max_word_w);
                float item_w = item_pad_x * 2.0f + (nw > 0 ? (nw + num_gap) : 0.0f) + ww + 2.0f * scale;

                ItemRect ir{};
                ir.num = num;
                ir.text = items_[i];
                ir.box = Gdiplus::RectF(cx, row_y, item_w, lo.item_h);
                float tx = cx + item_pad_x;
                if (!num.empty()) {
                    ir.num_rect = Gdiplus::RectF(tx, row_y, nw + 2.0f * scale, lo.item_h);
                    tx += nw + num_gap;
                }
                ir.text_rect = Gdiplus::RectF(tx, row_y, ww + 4.0f * scale, lo.item_h);
                lo.items.push_back(std::move(ir));
                cx += item_w + item_gap;
            }
            if (!items_.empty()) cx -= item_gap;
            if (lo.show_pager) {
                lo.pager_x = cx + 6.0f * scale;
                lo.pager_y = row_y;
                lo.pager_h = lo.item_h;
                cx = lo.pager_x + pager_w;
            }
            float min_pre_w = (show_pre && !is_inline_pill) ? (pre_w + lo.pad_x * 2.0f + 16.0f * scale) : 0.0f;
            lo.width = std::clamp(static_cast<int>(std::ceil(std::max(cx + lo.pad_x, min_pre_w))), 120, static_cast<int>(860 * scale));
            lo.height = static_cast<int>(std::ceil(row_y + lo.item_h + lo.pad_y + (is_keycap ? 2.5f * scale : 0.0f)));
        }
        return lo;
    }

    void apply_win11_material() {
        if (!hwnd_) return;
        const auto pal = resolve_palette(appearance_);
        BOOL dark = flowwin::resolve_is_dark(appearance_) ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd_, 20, &dark, sizeof(dark));
        DWORD corner = (appearance_.visual_style == 4) ? 3u : 2u; // 3=RoundSmall, 2=Round
        DwmSetWindowAttribute(hwnd_, 33, &corner, sizeof(corner));
        // Native Win11 DWM rounded border color (DWMWA_BORDER_COLOR = 34) — crisp curved edge!
        COLORREF borderColor = pal.border_ref;
        DwmSetWindowAttribute(hwnd_, 34, &borderColor, sizeof(borderColor));
        DWORD backdrop = (appearance_.visual_style == 0) ? 3u : 1u;
        DwmSetWindowAttribute(hwnd_, 38, &backdrop, sizeof(backdrop));
        BYTE alpha = static_cast<BYTE>(std::clamp(std::lround(appearance_.panel_opacity * 255.0), 195L, 255L));
        SetLayeredWindowAttributes(hwnd_, 0, alpha, LWA_ALPHA);
    }

    void show(const FlowResponseC* resp, int x, int y) {
        ensure_created();
        if (!hwnd_ || !resp) return;
        apply_win11_material();

        preedit_ = resp->preedit_display ? utf8_to_wide(resp->preedit_display) : L"";
        aux_hint_ = resp->aux_hint ? utf8_to_wide(resp->aux_hint) : L"";
        items_.clear();
        for (size_t i = 0; i < resp->candidate_count; ++i) {
            items_.push_back(resp->candidates[i].text ? utf8_to_wide(resp->candidates[i].text) : L"");
        }
        highlighted_ = resp->highlighted_index;
        has_prev_ = resp->has_prev_page;
        has_next_ = resp->has_next_page;

        HDC hdc = GetDC(hwnd_);
        Gdiplus::Graphics g(hdc);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);
        float scale = get_dpi_scale(hwnd_);
        layout_ = compute_layout(g, scale);
        ReleaseDC(hwnd_, hdc);

        MONITORINFO mi{sizeof(mi)};
        POINT anchor{x, y};
        HMONITOR mon = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
        int px = x;
        int py = y + static_cast<int>(22 * scale);
        if (GetMonitorInfoW(mon, &mi)) {
            if (px + layout_.width > mi.rcWork.right - 8) px = mi.rcWork.right - layout_.width - 8;
            if (px < mi.rcWork.left + 8) px = mi.rcWork.left + 8;
            if (py + layout_.height > mi.rcWork.bottom - 8) py = y - layout_.height - 8;
        }

        SetWindowPos(hwnd_, HWND_TOPMOST, px, py, layout_.width, layout_.height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(hwnd_, nullptr, FALSE);
    }

    void hide() {
        if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
    }

    void destroy() {
        if (hwnd_) { DestroyWindow(hwnd_); hwnd_ = nullptr; }
    }

private:
    ULONG_PTR gdip_token_ = 0;
    HWND hwnd_ = nullptr;
    WinAppearance appearance_{};
    Layout layout_{};
    std::wstring preedit_;
    std::wstring aux_hint_;
    std::vector<std::wstring> items_;
    size_t highlighted_ = 0;
    bool has_prev_ = false;
    bool has_next_ = false;

    static void add_rounded_rect(Gdiplus::GraphicsPath& path, float x, float y, float w, float h, float r) {
        float rr = std::min(r, std::min(w, h) * 0.5f);
        if (rr < 1.0f) {
            path.AddRectangle(Gdiplus::RectF(x, y, w, h));
            return;
        }
        float d = rr * 2.0f;
        path.AddArc(x, y, d, d, 180, 90);
        path.AddArc(x + w - d, y, d, d, 270, 90);
        path.AddArc(x + w - d, y + h - d, d, d, 0, 90);
        path.AddArc(x, y + h - d, d, d, 90, 90);
        path.CloseFigure();
    }

    static void draw_chevron(Gdiplus::Graphics& g, float cx, float cy, float size, bool right, Gdiplus::Color col, float stroke) {
        Gdiplus::Pen pen(col, stroke);
        pen.SetStartCap(Gdiplus::LineCapRound);
        pen.SetEndCap(Gdiplus::LineCapRound);
        pen.SetLineJoin(Gdiplus::LineJoinRound);
        float dx = right ? size * 0.45f : -size * 0.45f;
        Gdiplus::PointF pts[3] = {
            {cx - dx, cy - size * 0.72f},
            {cx + dx, cy},
            {cx - dx, cy + size * 0.72f},
        };
        g.DrawLines(&pen, pts, 3);
    }

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        if (msg == WM_ERASEBKGND) return 1;
        auto* self = reinterpret_cast<WinCandidateWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_PAINT && self) {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            int w = rc.right - rc.left;
            int h = rc.bottom - rc.top;

            HDC memDC = CreateCompatibleDC(hdc);
            HBITMAP bmp = CreateCompatibleBitmap(hdc, w, h);
            HGDIOBJ oldBmp = SelectObject(memDC, bmp);

            const auto& app = self->appearance_;
            const auto pal = resolve_palette(app);
            const auto& lo = self->layout_;
            const float sc = lo.scale;
            const bool is_keycap = (app.visual_style == 2);
            const bool is_serif = (app.visual_style == 3 || app.visual_style == 5);

            Gdiplus::Graphics g(memDC);
            g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
            g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAlias);

            g.Clear(pal.bg);

            const float font_px = static_cast<float>(std::clamp(app.font_size, 13.0, 22.0)) * sc;
            const float pre_px = std::max(11.5f * sc, font_px - 2.4f * sc);
            const float num_px = std::max(10.5f * sc, font_px - 3.0f * sc);

            Gdiplus::FontFamily uiFam(pick_font_name(false, true));
            Gdiplus::FontFamily candFam(pick_font_name(is_serif, false));
            Gdiplus::Font preFont(&uiFam, pre_px, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font numFont(&uiFam, num_px, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font candFont(&candFam, font_px, Gdiplus::FontStyleRegular, Gdiplus::UnitPixel);
            Gdiplus::Font activeFont(&candFam, font_px, Gdiplus::FontStyleBold, Gdiplus::UnitPixel);

            Gdiplus::StringFormat fmt(Gdiplus::StringFormat::GenericTypographic());
            fmt.SetAlignment(Gdiplus::StringAlignmentNear);
            fmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            fmt.SetTrimming(Gdiplus::StringTrimmingEllipsisCharacter);
            fmt.SetFormatFlags(fmt.GetFormatFlags() | Gdiplus::StringFormatFlagsNoWrap);

            Gdiplus::StringFormat centerFmt(Gdiplus::StringFormat::GenericTypographic());
            centerFmt.SetAlignment(Gdiplus::StringAlignmentCenter);
            centerFmt.SetLineAlignment(Gdiplus::StringAlignmentCenter);
            centerFmt.SetFormatFlags(centerFmt.GetFormatFlags() | Gdiplus::StringFormatFlagsNoWrap);

            // 1. Preedit header or inline super-pill badge
            if (lo.show_pre) {
                if (lo.is_inline_pill) {
                    Gdiplus::GraphicsPath bp;
                    add_rounded_rect(bp, lo.pre_rect.X, lo.pre_rect.Y, lo.pre_rect.Width, lo.pre_rect.Height, lo.pre_rect.Height * 0.5f);
                    Gdiplus::SolidBrush bb(Gdiplus::Color(40, pal.accent.GetR(), pal.accent.GetG(), pal.accent.GetB()));
                    g.FillPath(&bb, &bp);
                    Gdiplus::SolidBrush tb(pal.accent);
                    g.DrawString(self->preedit_.c_str(), static_cast<INT>(self->preedit_.size()), &preFont, lo.pre_rect, &centerFmt, &tb);
                } else {
                    Gdiplus::SolidBrush pb(pal.pre_text);
                    g.DrawString(self->preedit_.c_str(), static_cast<INT>(self->preedit_.size()), &preFont, lo.pre_rect, &fmt, &pb);
                    Gdiplus::Pen sepPen(pal.sep, 1.0f);
                    g.DrawLine(&sepPen, lo.pad_x, lo.sep_y, static_cast<float>(w) - lo.pad_x, lo.sep_y);
                }
            }

            // 2. Candidates
            Gdiplus::SolidBrush accBrush(pal.accent);
            Gdiplus::SolidBrush whiteBrush(Gdiplus::Color(255, 255, 255, 255));
            Gdiplus::SolidBrush whiteNumBrush(Gdiplus::Color(225, 255, 255, 255));
            Gdiplus::SolidBrush txtBrush(pal.text);
            Gdiplus::SolidBrush subBrush(pal.sub);
            Gdiplus::SolidBrush kcBrush(pal.keycap_bg);
            Gdiplus::SolidBrush lipBrush(pal.keycap_lip);
            Gdiplus::Pen kcBorderPen(pal.keycap_border, 1.0f);

            for (size_t i = 0; i < lo.items.size(); ++i) {
                const auto& ir = lo.items[i];
                const bool sel = (i == self->highlighted_);

                if (is_keycap) {
                    if (!sel) {
                        Gdiplus::GraphicsPath lip;
                        add_rounded_rect(lip, ir.box.X, ir.box.Y + 2.2f * sc, ir.box.Width, ir.box.Height, lo.pill_radius);
                        g.FillPath(&lipBrush, &lip);
                    }
                    Gdiplus::GraphicsPath cap;
                    add_rounded_rect(cap, ir.box.X, ir.box.Y, ir.box.Width, ir.box.Height, lo.pill_radius);
                    g.FillPath(sel ? &accBrush : &kcBrush, &cap);
                    if (!sel) g.DrawPath(&kcBorderPen, &cap);
                } else if (sel) {
                    Gdiplus::GraphicsPath pill;
                    add_rounded_rect(pill, ir.box.X, ir.box.Y, ir.box.Width, ir.box.Height, lo.pill_radius);
                    g.FillPath(&accBrush, &pill);
                }

                if (!ir.num.empty()) {
                    // Slight +0.5px vertical optical alignment so digits sit dead-center with CJK glyphs
                    Gdiplus::RectF nr = ir.num_rect;
                    nr.Y += 0.6f * sc;
                    g.DrawString(ir.num.c_str(), static_cast<INT>(ir.num.size()), &numFont, nr, &fmt, sel ? &whiteNumBrush : &subBrush);
                }
                g.DrawString(ir.text.c_str(), static_cast<INT>(ir.text.size()), sel ? &activeFont : &candFont, ir.text_rect, &fmt, sel ? &whiteBrush : &txtBrush);
            }

            // 3. Vector crisp pager chevrons
            if (lo.show_pager) {
                float cy = lo.pager_y + lo.pager_h * 0.5f;
                if (!lo.is_vertical) {
                    Gdiplus::Pen divPen(pal.sep, 1.0f);
                    g.DrawLine(&divPen, lo.pager_x, lo.pager_y + 5.0f * sc, lo.pager_x, lo.pager_y + lo.pager_h - 5.0f * sc);
                }
                Gdiplus::Color onCol(205, pal.text.GetR(), pal.text.GetG(), pal.text.GetB());
                Gdiplus::Color offCol(65, pal.sub.GetR(), pal.sub.GetG(), pal.sub.GetB());
                draw_chevron(g, lo.pager_x + 12.0f * sc, cy, 4.5f * sc, false, self->has_prev_ ? onCol : offCol, 1.5f * sc);
                draw_chevron(g, lo.pager_x + 25.0f * sc, cy, 4.5f * sc, true, self->has_next_ ? onCol : offCol, 1.5f * sc);
            }

            BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);
            SelectObject(memDC, oldBmp);
            DeleteObject(bmp);
            DeleteDC(memDC);
            EndPaint(hwnd, &ps);
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};

// EditSession that commits UTF-16 text into the active Windows TSF context
class CommitTextEditSession : public ITfEditSession {
public:
    CommitTextEditSession(ITfContext* ctx, std::wstring text)
        : ctx_(ctx), text_(std::move(text)), ref_(1) {
        if (ctx_) ctx_->AddRef();
    }
    ~CommitTextEditSession() { if (ctx_) ctx_->Release(); }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_INVALIDARG;
        *ppv = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfEditSession)) {
            *ppv = static_cast<ITfEditSession*>(this);
            AddRef();
            return S_OK;
        }
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(++ref_); }
    STDMETHODIMP_(ULONG) Release() override {
        long r = --ref_;
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }

    STDMETHODIMP DoEditSession(TfEditCookie ec) override {
        ITfInsertAtSelection* inserter = nullptr;
        if (SUCCEEDED(ctx_->QueryInterface(IID_ITfInsertAtSelection, reinterpret_cast<void**>(&inserter))) && inserter) {
            ITfRange* range = nullptr;
            inserter->InsertTextAtSelection(ec, 0, text_.c_str(), static_cast<LONG>(text_.size()), &range);
            if (range) range->Release();
            inserter->Release();
        }
        return S_OK;
    }

private:
    ITfContext* ctx_;
    std::wstring text_;
    std::atomic<long> ref_;
};

class FlowTextService : public ITfTextInputProcessorEx, public ITfKeyEventSink {
public:
    FlowTextService() : ref_(1) { ++g_dllRefCount; }
    ~FlowTextService() {
        if (engine_) flow_engine_destroy(engine_);
        cand_win_.destroy();
        --g_dllRefCount;
    }

    STDMETHODIMP QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_INVALIDARG;
        *ppv = nullptr;
        if (IsEqualIID(riid, IID_IUnknown) || IsEqualIID(riid, IID_ITfTextInputProcessor) || IsEqualIID(riid, IID_ITfTextInputProcessorEx)) {
            *ppv = static_cast<ITfTextInputProcessorEx*>(this);
        } else if (IsEqualIID(riid, IID_ITfKeyEventSink)) {
            *ppv = static_cast<ITfKeyEventSink*>(this);
        }
        if (*ppv) { AddRef(); return S_OK; }
        return E_NOINTERFACE;
    }
    STDMETHODIMP_(ULONG) AddRef() override { return static_cast<ULONG>(++ref_); }
    STDMETHODIMP_(ULONG) Release() override {
        long r = --ref_;
        if (r == 0) delete this;
        return static_cast<ULONG>(r);
    }

    STDMETHODIMP Activate(ITfThreadMgr* ptim, TfClientId tid) override {
        return ActivateEx(ptim, tid, 0);
    }

    STDMETHODIMP ActivateEx(ITfThreadMgr* ptim, TfClientId tid, DWORD) override {
        thread_mgr_ = ptim;
        if (thread_mgr_) thread_mgr_->AddRef();
        client_id_ = tid;

        init_engine();

        ITfKeystrokeMgr* km = nullptr;
        if (thread_mgr_ && SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void**>(&km))) && km) {
            km->AdviseKeyEventSink(client_id_, static_cast<ITfKeyEventSink*>(this), TRUE);
            km->Release();
        }
        return S_OK;
    }

    STDMETHODIMP Deactivate() override {
        ITfKeystrokeMgr* km = nullptr;
        if (thread_mgr_ && SUCCEEDED(thread_mgr_->QueryInterface(IID_ITfKeystrokeMgr, reinterpret_cast<void**>(&km))) && km) {
            km->UnadviseKeyEventSink(client_id_);
            km->Release();
        }
        cand_win_.hide();
        if (engine_) { flow_engine_destroy(engine_); engine_ = nullptr; }
        if (thread_mgr_) { thread_mgr_->Release(); thread_mgr_ = nullptr; }
        return S_OK;
    }

    STDMETHODIMP OnSetFocus(BOOL fForeground) override {
        if (fForeground) maybe_hot_reload();
        return S_OK;
    }

    STDMETHODIMP OnTestKeyDown(ITfContext*, WPARAM wParam, LPARAM, BOOL* pfEaten) override {
        *pfEaten = should_handle_vk(wParam) ? TRUE : FALSE;
        return S_OK;
    }

    STDMETHODIMP OnTestKeyUp(ITfContext*, WPARAM, LPARAM, BOOL* pfEaten) override {
        *pfEaten = FALSE;
        return S_OK;
    }

    STDMETHODIMP OnKeyDown(ITfContext* pic, WPARAM wParam, LPARAM, BOOL* pfEaten) override {
        *pfEaten = FALSE;
        maybe_hot_reload();
        if (!engine_) return S_OK;

        // Caps Lock native uppercase passthrough
        if ((GetKeyState(VK_CAPITAL) & 0x0001) != 0) {
            cand_win_.hide();
            return S_OK;
        }

        uint32_t mods = 0;
        if (GetKeyState(VK_SHIFT) & 0x8000) mods |= (1u << 0);
        if (GetKeyState(VK_CONTROL) & 0x8000) mods |= (1u << 1);
        if (GetKeyState(VK_MENU) & 0x8000) mods |= (1u << 2);

        FlowKeyCode kc = map_vk(wParam);
        char ch_buf[2] = {0, 0};
        const char* txt = nullptr;

        if ((mods & (1u << 1)) != 0 && wParam == VK_OEM_PERIOD) {
            kc = FLOW_KEY_TOGGLE_PUNCTUATION;
        } else if ((mods & (1u << 1)) != 0 && (mods & (1u << 0)) != 0 && wParam == 'F') {
            kc = FLOW_KEY_TOGGLE_TRADITIONAL;
        } else if ((mods & (1u << 1)) != 0 && wParam == 'Z') {
            kc = FLOW_KEY_UNDO_COMMIT;
        } else if ((mods & (1u << 0)) != 0 && wParam == VK_LEFT) {
            kc = FLOW_KEY_SEGMENT_LEFT;
        } else if ((mods & (1u << 0)) != 0 && wParam == VK_RIGHT) {
            kc = FLOW_KEY_SEGMENT_RIGHT;
        } else if ((mods & (1u << 2)) != 0 && wParam == VK_DOWN) {
            kc = FLOW_KEY_TOGGLE_EXPAND_GRID;
        } else if (kc == FLOW_KEY_CHAR) {
            BYTE ks[256] = {};
            GetKeyboardState(ks);
            WCHAR wch[4] = {};
            if (ToUnicode(static_cast<UINT>(wParam), 0, ks, wch, 4, 0) == 1 && wch[0] >= 0x20 && wch[0] < 0x7F) {
                ch_buf[0] = static_cast<char>(wch[0]);
                txt = ch_buf;
            } else {
                return S_OK;
            }
        }

        FlowResponseC* resp = flow_engine_handle_key(engine_, kc, mods, txt);
        if (!resp) return S_OK;

        *pfEaten = resp->consumed ? TRUE : FALSE;
        if (resp->commit_text && *resp->commit_text && pic) {
            auto* es = new CommitTextEditSession(pic, utf8_to_wide(resp->commit_text));
            HRESULT hrSession = S_OK;
            pic->RequestEditSession(client_id_, es, TF_ES_ASYNCDONTCARE | TF_ES_READWRITE, &hrSession);
            es->Release();
        }
        if (resp->composing) {
            POINT pt{};
            GetCursorPos(&pt);
            cand_win_.show(resp, pt.x, pt.y);
        } else {
            cand_win_.hide();
        }
        flow_response_free(resp);
        return S_OK;
    }

    STDMETHODIMP OnKeyUp(ITfContext*, WPARAM, LPARAM, BOOL* pfEaten) override { *pfEaten = FALSE; return S_OK; }
    STDMETHODIMP OnPreservedKey(ITfContext*, REFGUID, BOOL* pfEaten) override { *pfEaten = FALSE; return S_OK; }

private:
    std::atomic<long> ref_;
    ITfThreadMgr* thread_mgr_ = nullptr;
    TfClientId client_id_ = TF_CLIENTID_NULL;
    FlowEngineHandle* engine_ = nullptr;
    WinCandidateWindow cand_win_;
    std::string user_dir_;
    uint64_t last_reload_check_ms_ = 0;
    uint64_t last_config_mtime_ = 0;
    uint64_t last_appearance_mtime_ = 0;
    uint64_t last_db_mtime_ = 0;

    void init_engine() {
        if (engine_) { flow_engine_destroy(engine_); engine_ = nullptr; }
        std::string data_dir = flowwin::get_module_dir(g_hInst) + "\\data";
        user_dir_ = flowwin::get_user_data_dir(g_hInst);
        engine_ = flow_engine_create(data_dir.c_str(), user_dir_.c_str());
        cand_win_.set_appearance(flowwin::load_appearance(user_dir_));
        last_config_mtime_ = flowwin::get_file_mtime_u64(user_dir_ + "\\config.ini");
        last_appearance_mtime_ = flowwin::get_file_mtime_u64(user_dir_ + "\\appearance.ini");
        last_db_mtime_ = flowwin::get_file_mtime_u64(user_dir_ + "\\user.db");
        last_reload_check_ms_ = GetTickCount64();
    }

    void maybe_hot_reload() {
        uint64_t now = GetTickCount64();
        if (now - last_reload_check_ms_ < 600) return;
        last_reload_check_ms_ = now;

        std::string cur_dir = flowwin::get_user_data_dir(g_hInst);
        if (cur_dir != user_dir_) {
            init_engine();
            return;
        }
        uint64_t cm = flowwin::get_file_mtime_u64(user_dir_ + "\\config.ini");
        uint64_t am = flowwin::get_file_mtime_u64(user_dir_ + "\\appearance.ini");
        uint64_t dm = flowwin::get_file_mtime_u64(user_dir_ + "\\user.db");
        if (am != last_appearance_mtime_) {
            last_appearance_mtime_ = am;
            cand_win_.set_appearance(flowwin::load_appearance(user_dir_));
        }
        if (cm != last_config_mtime_ || dm != last_db_mtime_) {
            last_config_mtime_ = cm;
            last_db_mtime_ = dm;
            if (engine_) flow_engine_reload_from_disk(engine_);
        }
    }

    static FlowKeyCode map_vk(WPARAM vk) {
        switch (vk) {
            case VK_BACK: return FLOW_KEY_BACKSPACE;
            case VK_DELETE: return FLOW_KEY_DELETE;
            case VK_RETURN: return FLOW_KEY_ENTER;
            case VK_SPACE: return FLOW_KEY_SPACE;
            case VK_ESCAPE: return FLOW_KEY_ESCAPE;
            case VK_TAB: return FLOW_KEY_TAB;
            case VK_LEFT: return FLOW_KEY_LEFT;
            case VK_RIGHT: return FLOW_KEY_RIGHT;
            case VK_UP: return FLOW_KEY_UP;
            case VK_DOWN: return FLOW_KEY_DOWN;
            case VK_PRIOR: return FLOW_KEY_PAGE_UP;
            case VK_NEXT: return FLOW_KEY_PAGE_DOWN;
            default: return FLOW_KEY_CHAR;
        }
    }

    bool should_handle_vk(WPARAM vk) const {
        if (!engine_ || !flow_engine_get_chinese_mode(engine_)) return false;
        if (vk >= 'A' && vk <= 'Z') return true;
        if (vk == VK_BACK || vk == VK_SPACE || vk == VK_RETURN || vk == VK_ESCAPE ||
            vk == VK_LEFT || vk == VK_RIGHT || vk == VK_UP || vk == VK_DOWN ||
            (vk >= '1' && vk <= '9') || vk == VK_OEM_MINUS || vk == VK_OEM_PLUS ||
            vk == VK_OEM_COMMA || vk == VK_OEM_PERIOD || vk == VK_OEM_1 ||
            vk == VK_OEM_4 || vk == VK_OEM_6) {
            return true;
        }
        return false;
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
        auto* svc = new FlowTextService();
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

STDAPI DllRegisterServer(void) {
    wchar_t clsidStr[64] = {};
    StringFromGUID2(CLSID_FlowIMETextService, clsidStr, 64);

    wchar_t dllPath[MAX_PATH] = {};
    GetModuleFileNameW(g_hInst, dllPath, MAX_PATH);

    std::wstring keyPath = std::wstring(L"CLSID\\") + clsidStr;
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(HKEY_CLASSES_ROOT, keyPath.c_str(), 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hKey, nullptr) == ERROR_SUCCESS) {
        const wchar_t* desc = L"FlowIME 流光拼音";
        RegSetValueExW(hKey, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(desc), static_cast<DWORD>((wcslen(desc) + 1) * sizeof(wchar_t)));
        HKEY hInproc = nullptr;
        if (RegCreateKeyExW(hKey, L"InprocServer32", 0, nullptr, REG_OPTION_NON_VOLATILE, KEY_WRITE, nullptr, &hInproc, nullptr) == ERROR_SUCCESS) {
            RegSetValueExW(hInproc, nullptr, 0, REG_SZ, reinterpret_cast<const BYTE*>(dllPath), static_cast<DWORD>((wcslen(dllPath) + 1) * sizeof(wchar_t)));
            const wchar_t* model = L"Apartment";
            RegSetValueExW(hInproc, L"ThreadingModel", 0, REG_SZ, reinterpret_cast<const BYTE*>(model), static_cast<DWORD>((wcslen(model) + 1) * sizeof(wchar_t)));
            RegCloseKey(hInproc);
        }
        RegCloseKey(hKey);
    }

    CoInitialize(nullptr);
    ITfInputProcessorProfileMgr* profMgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfileMgr, reinterpret_cast<void**>(&profMgr))) && profMgr) {
        const wchar_t* name = L"FlowIME 流光拼音";
        profMgr->RegisterProfile(
            CLSID_FlowIMETextService,
            MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED),
            GUID_FlowIMEProfile,
            name, static_cast<ULONG>(wcslen(name)),
            dllPath, static_cast<ULONG>(wcslen(dllPath)),
            0, nullptr, 0, TRUE, 0
        );
        profMgr->Release();
    }

    ITfCategoryMgr* catMgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_CategoryMgr, nullptr, CLSCTX_INPROC_SERVER, IID_ITfCategoryMgr, reinterpret_cast<void**>(&catMgr))) && catMgr) {
        catMgr->RegisterCategory(CLSID_FlowIMETextService, GUID_TFCAT_TIP_KEYBOARD, CLSID_FlowIMETextService);
        catMgr->RegisterCategory(CLSID_FlowIMETextService, GUID_TFCAT_TIPCAP_IMMERSIVESUPPORT, CLSID_FlowIMETextService);
        catMgr->RegisterCategory(CLSID_FlowIMETextService, GUID_TFCAT_TIPCAP_SYSTRAYSUPPORT, CLSID_FlowIMETextService);
        catMgr->Release();
    }
    CoUninitialize();
    return S_OK;
}

STDAPI DllUnregisterServer(void) {
    CoInitialize(nullptr);
    ITfInputProcessorProfileMgr* profMgr = nullptr;
    if (SUCCEEDED(CoCreateInstance(CLSID_TF_InputProcessorProfiles, nullptr, CLSCTX_INPROC_SERVER, IID_ITfInputProcessorProfileMgr, reinterpret_cast<void**>(&profMgr))) && profMgr) {
        profMgr->UnregisterProfile(CLSID_FlowIMETextService, MAKELANGID(LANG_CHINESE, SUBLANG_CHINESE_SIMPLIFIED), GUID_FlowIMEProfile, 0);
        profMgr->Release();
    }
    CoUninitialize();
    return S_OK;
}
