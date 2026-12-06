// FlowIME Windows Text Services Framework (TSF) COM Input Method DLL
// Bridges Windows TSF key events & composition to the cross-platform C++20 FlowIME Core (flowime.dll),
// with Direct2D + DirectWrite 32-bit ARGB per-pixel layered candidate rendering, true caret tracking,
// custom data directory support, and automatic config/theme hot-reload.

#define NOMINMAX
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <dwmapi.h>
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

// Hardware-quality Direct2D + DirectWrite + 32-bit ARGB UpdateLayeredWindow Candidate Panel
// Renders true arbitrary corner radii (including full capsule pill), soft multi-layer ambient shadows,
// subtle top glass specular rim, and 100% opaque crisp DirectWrite typography on semi-transparent backdrops.
class WinCandidateWindow {
public:
    WinCandidateWindow() = default;
    ~WinCandidateWindow() {
        destroy();
        safe_release(dc_rt_);
        safe_release(dwrite_factory_);
        safe_release(d2d_factory_);
    }

    void set_appearance(const WinAppearance& a) {
        appearance_ = a;
    }

    void show(const FlowResponseC* resp, const RECT& caret_rc) {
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

        POINT anchor{caret_rc.left, caret_rc.bottom};
        HMONITOR mon = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
        float scale = get_dpi_scale(hwnd_);

        Layout lo = compute_layout(scale);
        int win_w = static_cast<int>(std::ceil(lo.panel_w + lo.shadow_pad * 2.0f));
        int win_h = static_cast<int>(std::ceil(lo.panel_h + lo.shadow_pad * 2.0f));

        // Anchor the visible panel cleanly below (or above) the real text caret
        int panel_x = caret_rc.left;
        int panel_y = caret_rc.bottom + static_cast<int>(std::lround(6.0f * scale));
        int panel_iw = static_cast<int>(std::ceil(lo.panel_w));
        int panel_ih = static_cast<int>(std::ceil(lo.panel_h));

        MONITORINFO mi{sizeof(mi)};
        if (GetMonitorInfoW(mon, &mi)) {
            if (panel_x + panel_iw > mi.rcWork.right - 8) panel_x = mi.rcWork.right - panel_iw - 8;
            if (panel_x < mi.rcWork.left + 8) panel_x = mi.rcWork.left + 8;
            if (panel_y + panel_ih > mi.rcWork.bottom - 8) {
                panel_y = caret_rc.top - panel_ih - static_cast<int>(std::lround(6.0f * scale));
            }
            if (panel_y < mi.rcWork.top + 8) panel_y = mi.rcWork.top + 8;
        }

        int win_x = panel_x - static_cast<int>(std::lround(lo.shadow_pad));
        int win_y = panel_y - static_cast<int>(std::lround(lo.shadow_pad));

        render_layered(lo, win_x, win_y, win_w, win_h);
    }

    void hide() {
        if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
    }

    void destroy() {
        if (hwnd_) {
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
        }
    }

private:
    HWND hwnd_ = nullptr;
    ID2D1Factory* d2d_factory_ = nullptr;
    IDWriteFactory* dwrite_factory_ = nullptr;
    ID2D1DCRenderTarget* dc_rt_ = nullptr;

    WinAppearance appearance_{};
    std::wstring preedit_;
    std::wstring aux_hint_;
    std::vector<std::wstring> items_;
    size_t highlighted_ = 0;
    bool has_prev_ = false;
    bool has_next_ = false;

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
        float shadow_pad = 18.0f;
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
        D2D1_RECT_F pre_rect{};
        float sep_y = 0.0f;
        std::vector<ItemLayout> items;
        bool show_pager = false;
        float pager_x = 0.0f;
        float pager_y = 0.0f;
        float pager_h = 0.0f;
    };

    static float get_dpi_scale(HWND hwnd) {
        using GetDpiForWindowFn = UINT(WINAPI*)(HWND);
        static auto fn = reinterpret_cast<GetDpiForWindowFn>(
            GetProcAddress(GetModuleHandleW(L"user32.dll"), "GetDpiForWindow"));
        UINT dpi = (fn && hwnd) ? fn(hwnd) : 96u;
        return std::clamp(static_cast<float>(dpi) / 96.0f, 1.0f, 2.5f);
    }

    bool ensure_resources() {
        if (!hwnd_) {
            WNDCLASSEXW wc{};
            wc.cbSize = sizeof(wc);
            wc.lpfnWndProc = DefWindowProcW;
            wc.hInstance = g_hInst;
            wc.lpszClassName = L"FlowIMECandidateWindowD2D";
            RegisterClassExW(&wc);

            hwnd_ = CreateWindowExW(
                WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
                L"FlowIMECandidateWindowD2D",
                L"",
                WS_POPUP,
                0, 0, 10, 10,
                nullptr, nullptr, g_hInst, nullptr
            );
            if (!hwnd_) return false;
        }
        if (!d2d_factory_) {
            if (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d_factory_))) return false;
        }
        if (!dwrite_factory_) {
            if (FAILED(DWriteCreateFactory(
                    DWRITE_FACTORY_TYPE_SHARED,
                    __uuidof(IDWriteFactory),
                    reinterpret_cast<IUnknown**>(&dwrite_factory_)))) {
                return false;
            }
        }
        if (!dc_rt_) {
            D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                96.0f, 96.0f,
                D2D1_RENDER_TARGET_USAGE_NONE,
                D2D1_FEATURE_LEVEL_DEFAULT
            );
            if (FAILED(d2d_factory_->CreateDCRenderTarget(&props, &dc_rt_))) return false;
        }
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
        p.top_rim = dark ? rgba_f(255, 255, 255, 0.12f) : rgba_f(255, 255, 255, 0.78f);
        p.keycap_bg = dark ? rgba_f(46, 48, 56, 1.0f) : rgba_f(254, 254, 254, 1.0f);
        p.keycap_border = dark ? rgba_f(255, 255, 255, 0.11f) : rgba_f(0, 0, 0, 0.08f);
        p.keycap_lip = dark ? rgba_f(0, 0, 0, 0.78f) : rgba_f(184, 190, 200, 1.0f);

        switch (app.visual_style) {
            case 1: // wechatFresh / Super-Pill
                p.bg = dark ? rgba_f(24, 26, 31, std::min(1.0f, op * 0.95f)) : rgba_f(255, 255, 255, std::min(1.0f, op * 0.96f));
                p.border = dark ? rgba_f(255, 255, 255, 0.14f) : rgba_f(0, 0, 0, 0.085f);
                p.text = dark ? rgba_f(255, 255, 255, 0.94f) : rgba_f(20, 22, 26, 0.90f);
                p.sub = dark ? rgba_f(255, 255, 255, 0.48f) : rgba_f(0, 0, 0, 0.44f);
                p.pre_text = dark ? rgba_f(255, 255, 255, 0.80f) : rgba_f(0, 0, 0, 0.70f);
                p.sep = dark ? rgba_f(255, 255, 255, 0.10f) : rgba_f(0, 0, 0, 0.07f);
                break;
            case 2: // minimalFlat / 3D Keycaps
                p.bg = dark ? rgba_f(25, 26, 30, op) : rgba_f(229, 232, 237, op);
                p.border = dark ? rgba_f(255, 255, 255, 0.14f) : rgba_f(0, 0, 0, 0.12f);
                p.text = dark ? rgba_f(255, 255, 255, 0.94f) : rgba_f(24, 26, 30, 0.90f);
                p.sub = dark ? rgba_f(255, 255, 255, 0.48f) : rgba_f(0, 0, 0, 0.45f);
                p.pre_text = dark ? rgba_f(255, 255, 255, 0.78f) : rgba_f(0, 0, 0, 0.68f);
                p.sep = dark ? rgba_f(255, 255, 255, 0.10f) : rgba_f(0, 0, 0, 0.08f);
                break;
            case 3: // warmPaper
                p.bg = dark ? rgba_f(34, 29, 23, op) : rgba_f(247, 241, 227, op);
                p.border = dark ? rgba_f(92, 77, 59, 0.95f) : rgba_f(214, 199, 173, 0.95f);
                p.top_rim = dark ? rgba_f(255, 238, 214, 0.08f) : rgba_f(255, 255, 255, 0.65f);
                p.text = dark ? rgba_f(240, 227, 207, 1.0f) : rgba_f(59, 46, 33, 1.0f);
                p.sub = dark ? rgba_f(184, 166, 143, 0.78f) : rgba_f(115, 94, 71, 0.68f);
                p.pre_text = dark ? rgba_f(223, 208, 186, 0.92f) : rgba_f(91, 72, 52, 0.88f);
                p.sep = dark ? rgba_f(214, 199, 173, 0.16f) : rgba_f(140, 118, 86, 0.18f);
                break;
            case 4: // compactGeek
                p.bg = dark ? rgba_f(22, 25, 30, op) : rgba_f(246, 248, 250, op);
                p.border = dark ? rgba_f(255, 255, 255, 0.15f) : rgba_f(0, 0, 0, 0.11f);
                p.text = dark ? rgba_f(255, 255, 255, 0.94f) : rgba_f(20, 24, 30, 0.90f);
                p.sub = dark ? rgba_f(255, 255, 255, 0.48f) : rgba_f(0, 0, 0, 0.44f);
                p.pre_text = dark ? rgba_f(255, 255, 255, 0.78f) : rgba_f(0, 0, 0, 0.68f);
                p.sep = dark ? rgba_f(255, 255, 255, 0.10f) : rgba_f(0, 0, 0, 0.075f);
                break;
            case 5: // claudeEditorial
                p.bg = dark ? rgba_f(24, 23, 21, op) : rgba_f(250, 249, 245, op);
                p.border = dark ? rgba_f(49, 47, 43, 1.0f) : rgba_f(230, 223, 216, 1.0f);
                p.top_rim = dark ? rgba_f(255, 250, 242, 0.07f) : rgba_f(255, 255, 255, 0.85f);
                p.text = dark ? rgba_f(250, 249, 245, 1.0f) : rgba_f(20, 20, 19, 1.0f);
                p.sub = dark ? rgba_f(160, 157, 150, 0.90f) : rgba_f(108, 106, 100, 0.86f);
                p.pre_text = dark ? rgba_f(216, 212, 204, 0.92f) : rgba_f(74, 72, 66, 0.88f);
                p.sep = dark ? rgba_f(255, 255, 255, 0.10f) : rgba_f(20, 20, 19, 0.08f);
                break;
            case 0:
            default: // macOSNative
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
            if (SUCCEEDED(layout->GetMetrics(&m))) {
                w = m.widthIncludingTrailingWhitespace;
            }
            layout->Release();
        }
        return w;
    }

    Layout compute_layout(float scale) const {
        const auto& app = appearance_;
        const bool is_geek = (app.visual_style == 4);
        const bool is_keycap = (app.visual_style == 2);
        const bool is_serif = (app.visual_style == 3 || app.visual_style == 5);
        const bool is_vertical = (app.layout == 1);
        const bool is_inline_pill = (app.visual_style == 1 && !is_vertical);
        const bool show_pre = app.show_preedit_in_panel && !preedit_.empty();

        Layout lo{};
        lo.scale = scale;
        lo.shadow_pad = 16.0f * scale;
        lo.show_pre = show_pre;
        lo.is_inline_pill = is_inline_pill;
        lo.is_vertical = is_vertical;
        lo.font_px = static_cast<float>(std::clamp(app.font_size, 13.0, 22.0)) * scale;
        lo.pre_px = std::max(11.5f * scale, lo.font_px - 2.3f * scale);
        lo.num_px = std::max(10.8f * scale, lo.font_px - 3.0f * scale);

        const std::wstring& cand_fam = is_serif ? font_serif_ : font_sans_;
        IDWriteTextFormat* preFmt = make_format(font_ui_, lo.pre_px, DWRITE_FONT_WEIGHT_MEDIUM);
        IDWriteTextFormat* numFmt = make_format(font_ui_, lo.num_px, DWRITE_FONT_WEIGHT_REGULAR);
        IDWriteTextFormat* candFmt = make_format(cand_fam, lo.font_px, DWRITE_FONT_WEIGHT_REGULAR);
        IDWriteTextFormat* actFmt = make_format(cand_fam, lo.font_px, DWRITE_FONT_WEIGHT_MEDIUM);

        lo.pad_x = (is_geek ? 7.0f : (is_inline_pill ? 10.0f : 10.0f)) * scale;
        lo.pad_y = (is_geek ? 6.0f : 8.0f) * scale;
        lo.item_h = lo.font_px + (is_geek ? 10.0f : 13.0f) * scale;

        const float item_pad_x = (is_geek ? 7.5f : (is_inline_pill ? 11.0f : 9.5f)) * scale;
        const float num_gap = (is_geek ? 4.5f : 5.5f) * scale;
        const float item_gap = (is_geek ? 3.5f : (is_keycap ? 6.0f : 5.0f)) * scale;
        const float max_word_w = (is_vertical ? 300.0f : 220.0f) * scale;

        float pre_w = show_pre ? measure_text_w(preedit_, preFmt) : 0.0f;
        float pre_h = lo.pre_px + 5.0f * scale;
        float row_y = lo.pad_y;

        if (show_pre && !is_inline_pill) {
            lo.pre_rect = D2D1::RectF(lo.pad_x + 4.0f * scale, lo.pad_y, lo.pad_x + 4.0f * scale + pre_w + 8.0f * scale, lo.pad_y + pre_h);
            lo.sep_y = lo.pad_y + pre_h + 4.5f * scale;
            row_y = lo.sep_y + 6.0f * scale;
        }

        lo.show_pager = (has_prev_ || has_next_);
        const float pager_w = 34.0f * scale;

        if (is_vertical) {
            float max_item_w = std::max(pre_w + 20.0f * scale, 176.0f * scale);
            std::vector<float> num_ws(items_.size(), 0.0f);
            for (size_t i = 0; i < items_.size(); ++i) {
                std::wstring num = flowwin::format_cand_index(app.number_style, i);
                float nw = measure_text_w(num, numFmt);
                num_ws[i] = nw;
                float ww = std::min(measure_text_w(items_[i], i == highlighted_ ? actFmt : candFmt), max_word_w);
                float iw = item_pad_x * 2.0f + (nw > 0 ? (nw + num_gap) : 0.0f) + ww + 8.0f * scale;
                max_item_w = std::max(max_item_w, iw);
            }
            float content_w = std::min(max_item_w, 380.0f * scale);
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
            if (lo.show_pager) {
                lo.pager_x = lo.pad_x + content_w - pager_w;
                lo.pager_y = cy + 2.0f * scale;
                lo.pager_h = 18.0f * scale;
                cy += 20.0f * scale;
            }
            lo.panel_w = content_w + lo.pad_x * 2.0f;
            lo.panel_h = cy - 3.0f * scale + lo.pad_y + (is_keycap ? 2.5f * scale : 0.0f);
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
            if (lo.show_pager) {
                lo.pager_x = cx + 6.0f * scale;
                lo.pager_y = row_y;
                lo.pager_h = lo.item_h;
                cx = lo.pager_x + pager_w;
            }
            float min_pre_w = (show_pre && !is_inline_pill) ? (pre_w + lo.pad_x * 2.0f + 16.0f * scale) : 0.0f;
            lo.panel_w = std::clamp(std::max(cx + lo.pad_x, min_pre_w), 116.0f * scale, 860.0f * scale);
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

    void draw_chevron(float cx, float cy, float size, bool right, ID2D1SolidColorBrush* brush, float stroke) {
        ID2D1PathGeometry* geo = nullptr;
        ID2D1GeometrySink* sink = nullptr;
        if (FAILED(d2d_factory_->CreatePathGeometry(&geo)) || !geo) return;
        if (SUCCEEDED(geo->Open(&sink)) && sink) {
            float dx = right ? size * 0.45f : -size * 0.45f;
            sink->BeginFigure(D2D1::Point2F(cx - dx, cy - size * 0.72f), D2D1_FIGURE_BEGIN_HOLLOW);
            sink->AddLine(D2D1::Point2F(cx + dx, cy));
            sink->AddLine(D2D1::Point2F(cx - dx, cy + size * 0.72f));
            sink->EndFigure(D2D1_FIGURE_END_OPEN);
            sink->Close();
            sink->Release();
            ID2D1StrokeStyle* ss = nullptr;
            D2D1_STROKE_STYLE_PROPERTIES ssp = D2D1::StrokeStyleProperties(
                D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_CAP_STYLE_ROUND, D2D1_LINE_JOIN_ROUND);
            d2d_factory_->CreateStrokeStyle(&ssp, nullptr, 0, &ss);
            dc_rt_->DrawGeometry(geo, brush, stroke, ss);
            safe_release(ss);
        }
        geo->Release();
    }

    void render_layered(const Layout& lo, int win_x, int win_y, int win_w, int win_h) {
        HDC screenDC = GetDC(nullptr);
        HDC memDC = CreateCompatibleDC(screenDC);
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = win_w;
        bmi.bmiHeader.biHeight = -win_h; // top-down 32-bit BGRA
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP dib = CreateDIBSection(screenDC, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0);
        HGDIOBJ oldBmp = SelectObject(memDC, dib);

        RECT bindRc{0, 0, win_w, win_h};
        if (SUCCEEDED(dc_rt_->BindDC(memDC, &bindRc))) {
            const auto& app = appearance_;
            const Palette pal = resolve_palette(app);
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
            dc_rt_->CreateSolidColorBrush(pal.bg, &br);

            // 1. Soft multi-layer ambient + contact drop shadow (Apple NSPanel feel)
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
                    lo.panel_radius + spread * 0.45f
                );
                dc_rt_->FillRoundedRectangle(sr, br);
            }

            // 2. Main rounded panel surface + subtle inner top specular highlight + hairline border
            D2D1_ROUNDED_RECT panelRR = D2D1::RoundedRect(
                D2D1::RectF(ox, oy, ox + lo.panel_w, oy + lo.panel_h),
                lo.panel_radius, lo.panel_radius);
            br->SetColor(pal.bg);
            dc_rt_->FillRoundedRectangle(panelRR, br);

            // Subtle inner 0.75px specular rim
            D2D1_ROUNDED_RECT innerRim = D2D1::RoundedRect(
                D2D1::RectF(ox + 1.0f, oy + 1.0f, ox + lo.panel_w - 1.0f, oy + lo.panel_h - 1.0f),
                std::max(1.0f, lo.panel_radius - 1.0f), std::max(1.0f, lo.panel_radius - 1.0f));
            br->SetColor(pal.top_rim);
            dc_rt_->DrawRoundedRectangle(innerRim, br, 0.8f);

            // Outer anti-aliased curved border
            D2D1_ROUNDED_RECT borderRR = D2D1::RoundedRect(
                D2D1::RectF(ox + 0.5f, oy + 0.5f, ox + lo.panel_w - 0.5f, oy + lo.panel_h - 0.5f),
                std::max(1.0f, lo.panel_radius - 0.5f), std::max(1.0f, lo.panel_radius - 0.5f));
            br->SetColor(pal.border);
            dc_rt_->DrawRoundedRectangle(borderRR, br, 1.0f);

            // Text formats
            IDWriteTextFormat* preFmt = make_format(font_ui_, lo.pre_px, DWRITE_FONT_WEIGHT_MEDIUM,
                lo.is_inline_pill ? DWRITE_TEXT_ALIGNMENT_CENTER : DWRITE_TEXT_ALIGNMENT_LEADING);
            IDWriteTextFormat* numFmt = make_format(font_ui_, lo.num_px, DWRITE_FONT_WEIGHT_REGULAR);
            IDWriteTextFormat* candFmt = make_format(cand_fam, lo.font_px, DWRITE_FONT_WEIGHT_REGULAR);
            IDWriteTextFormat* actFmt = make_format(cand_fam, lo.font_px, DWRITE_FONT_WEIGHT_MEDIUM);

            // 3. Preedit header or inline super-pill badge
            if (lo.show_pre) {
                D2D1_RECT_F pr = D2D1::RectF(ox + lo.pre_rect.left, oy + lo.pre_rect.top,
                                             ox + lo.pre_rect.right, oy + lo.pre_rect.bottom);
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

            // 4. Candidates
            for (size_t i = 0; i < lo.items.size(); ++i) {
                const auto& ir = lo.items[i];
                const bool sel = (i == highlighted_);
                D2D1_RECT_F bx = D2D1::RectF(ox + ir.box.left, oy + ir.box.top, ox + ir.box.right, oy + ir.box.bottom);

                if (is_keycap) {
                    if (!sel) {
                        D2D1_RECT_F lip = bx;
                        lip.top += 2.2f * sc;
                        lip.bottom += 2.2f * sc;
                        br->SetColor(pal.keycap_lip);
                        dc_rt_->FillRoundedRectangle(D2D1::RoundedRect(lip, lo.pill_radius, lo.pill_radius), br);
                    }
                    br->SetColor(sel ? pal.accent : pal.keycap_bg);
                    dc_rt_->FillRoundedRectangle(D2D1::RoundedRect(bx, lo.pill_radius, lo.pill_radius), br);
                    if (!sel) {
                        br->SetColor(pal.keycap_border);
                        dc_rt_->DrawRoundedRectangle(D2D1::RoundedRect(bx, lo.pill_radius, lo.pill_radius), br, 0.9f);
                    }
                } else if (sel) {
                    br->SetColor(pal.accent);
                    dc_rt_->FillRoundedRectangle(D2D1::RoundedRect(bx, lo.pill_radius, lo.pill_radius), br);
                }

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

            // 5. Crisp vector chevrons
            if (lo.show_pager) {
                float px = ox + lo.pager_x;
                float cy = oy + lo.pager_y + lo.pager_h * 0.5f;
                if (!lo.is_vertical) {
                    br->SetColor(pal.sep);
                    dc_rt_->DrawLine(D2D1::Point2F(px, oy + lo.pager_y + 5.0f * sc),
                                     D2D1::Point2F(px, oy + lo.pager_y + lo.pager_h - 5.0f * sc), br, 0.85f);
                }
                D2D1_COLOR_F onCol = pal.text; onCol.a = 0.78f;
                D2D1_COLOR_F offCol = pal.sub; offCol.a = 0.28f;
                br->SetColor(has_prev_ ? onCol : offCol);
                draw_chevron(px + 12.0f * sc, cy, 4.2f * sc, false, br, 1.45f * sc);
                br->SetColor(has_next_ ? onCol : offCol);
                draw_chevron(px + 24.5f * sc, cy, 4.2f * sc, true, br, 1.45f * sc);
            }

            safe_release(preFmt);
            safe_release(numFmt);
            safe_release(candFmt);
            safe_release(actFmt);
            safe_release(br);

            HRESULT hr = dc_rt_->EndDraw();
            if (hr == D2DERR_RECREATE_TARGET) {
                safe_release(dc_rt_);
            }
        }

        POINT ptDst{win_x, win_y};
        SIZE szWnd{win_w, win_h};
        POINT ptSrc{0, 0};
        BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
        UpdateLayeredWindow(hwnd_, screenDC, &ptDst, &szWnd, memDC, &ptSrc, 0, &bf, ULW_ALPHA);
        ShowWindow(hwnd_, SW_SHOWNOACTIVATE);

        SelectObject(memDC, oldBmp);
        DeleteObject(dib);
        DeleteDC(memDC);
        ReleaseDC(nullptr, screenDC);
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

// Synchronous read-only EditSession to obtain the real screen caret rectangle from TSF
class GetCaretRectEditSession : public ITfEditSession {
public:
    GetCaretRectEditSession(ITfContext* ctx, RECT* out_rc, bool* out_ok)
        : ctx_(ctx), out_rc_(out_rc), out_ok_(out_ok), ref_(1) {
        if (ctx_) ctx_->AddRef();
    }
    ~GetCaretRectEditSession() { if (ctx_) ctx_->Release(); }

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
        if (!ctx_ || !out_rc_ || !out_ok_) return S_OK;
        TF_SELECTION sel{};
        ULONG fetched = 0;
        if (SUCCEEDED(ctx_->GetSelection(ec, TF_DEFAULT_SELECTION, 1, &sel, &fetched)) && fetched > 0 && sel.range) {
            ITfContextView* view = nullptr;
            if (SUCCEEDED(ctx_->GetActiveView(&view)) && view) {
                RECT rc{};
                BOOL clipped = FALSE;
                if (SUCCEEDED(view->GetTextExt(ec, sel.range, &rc, &clipped))) {
                    if (rc.left != 0 || rc.top != 0 || rc.right != 0 || rc.bottom != 0) {
                        *out_rc_ = rc;
                        *out_ok_ = true;
                    }
                }
                view->Release();
            }
            sel.range->Release();
        }
        return S_OK;
    }

private:
    ITfContext* ctx_;
    RECT* out_rc_;
    bool* out_ok_;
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
            RECT caret_rc = resolve_caret_rect(pic);
            cand_win_.show(resp, caret_rc);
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

    RECT resolve_caret_rect(ITfContext* pic) {
        // 1. Primary: real TSF text caret via ITfContextView::GetTextExt
        if (pic) {
            RECT rc{};
            bool ok = false;
            auto* es = new GetCaretRectEditSession(pic, &rc, &ok);
            HRESULT hrSession = S_OK;
            pic->RequestEditSession(client_id_, es, TF_ES_SYNC | TF_ES_READ, &hrSession);
            es->Release();
            if (ok) {
                if (rc.bottom <= rc.top) rc.bottom = rc.top + 20;
                return rc;
            }
        }
        // 2. Secondary: Win32 GUI caret (classic controls, terminals, Scintilla)
        GUITHREADINFO gti{sizeof(gti)};
        if (GetGUIThreadInfo(0, &gti) && gti.hwndCaret &&
            (gti.rcCaret.right > gti.rcCaret.left || gti.rcCaret.bottom > gti.rcCaret.top)) {
            POINT tl{gti.rcCaret.left, gti.rcCaret.top};
            POINT br{gti.rcCaret.right, gti.rcCaret.bottom};
            ClientToScreen(gti.hwndCaret, &tl);
            ClientToScreen(gti.hwndCaret, &br);
            if (br.y <= tl.y) br.y = tl.y + 20;
            return RECT{tl.x, tl.y, br.x, br.y};
        }
        // 3. Final fallback: mouse cursor
        POINT pt{};
        GetCursorPos(&pt);
        return RECT{pt.x, pt.y, pt.x + 2, pt.y + 20};
    }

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
