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

// Modern Windows 11 Acrylic + DWM Rounded Corners + GDI+ Anti-Aliased Candidate Window (6 visual styles + H/V layout)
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
            100, 100, 360, 72,
            nullptr, nullptr, g_hInst, this
        );
        apply_win11_material();
    }

    void apply_win11_material() {
        if (!hwnd_) return;
        BOOL dark = flowwin::resolve_is_dark(appearance_) ? TRUE : FALSE;
        DwmSetWindowAttribute(hwnd_, 20, &dark, sizeof(dark));
        DWORD corner = (appearance_.visual_style == 4) ? 3u : 2u; // 3=RoundSmall, 2=Round
        DwmSetWindowAttribute(hwnd_, 33, &corner, sizeof(corner));
        DWORD backdrop = (appearance_.visual_style == 0) ? 3u : 1u; // Acrylic for Native, None for opaque paper/editorial
        DwmSetWindowAttribute(hwnd_, 38, &backdrop, sizeof(backdrop));
        BYTE alpha = static_cast<BYTE>(std::clamp(std::lround(appearance_.panel_opacity * 255.0), 185L, 255L));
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

        const bool show_pre = appearance_.show_preedit_in_panel && !preedit_.empty();
        const bool is_inline_pill = (appearance_.visual_style == 1 && appearance_.layout == 0);
        const bool is_vertical = (appearance_.layout == 1);
        const int font_px = std::clamp(static_cast<int>(std::lround(appearance_.font_size * 1.15)), 14, 28);
        const int pre_px = std::max(12, font_px - 3);
        const wchar_t* face = (appearance_.visual_style == 3 || appearance_.visual_style == 5)
                                  ? L"NSimSun"
                                  : L"Microsoft YaHei UI";

        HDC hdc = GetDC(hwnd_);
        HFONT font = CreateFontW(-font_px, 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                 OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
        HFONT preFont = CreateFontW(-pre_px, 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                    OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
        HGDIOBJ old = SelectObject(hdc, font);

        SIZE pre_sz{};
        if (show_pre) {
            SelectObject(hdc, preFont);
            GetTextExtentPoint32W(hdc, preedit_.c_str(), static_cast<int>(preedit_.size()), &pre_sz);
            SelectObject(hdc, font);
        }

        int width = 180;
        int height = 46;
        const int pad_x = (appearance_.visual_style == 4) ? 8 : 12;
        const int item_h = font_px + (appearance_.visual_style == 4 ? 10 : 14);

        if (is_vertical) {
            int max_w = std::max<int>(pre_sz.cx + 32, 160);
            for (size_t i = 0; i < items_.size(); ++i) {
                std::wstring num = flowwin::format_cand_index(appearance_.number_style, i);
                std::wstring label = num.empty() ? items_[i] : (num + L"  " + items_[i]);
                SIZE sz{};
                GetTextExtentPoint32W(hdc, label.c_str(), static_cast<int>(label.size()), &sz);
                max_w = std::max<int>(max_w, std::min<int>(sz.cx, 320) + 44);
            }
            width = std::clamp(max_w, 170, 420);
            height = (show_pre ? (pre_px + 20) : 10) + static_cast<int>(items_.size()) * (item_h + 4) + ((has_prev_ || has_next_) ? 22 : 8);
        } else {
            int row_w = pad_x * 2;
            if (is_inline_pill && show_pre) {
                row_w += pre_sz.cx + 26;
            }
            for (size_t i = 0; i < items_.size(); ++i) {
                std::wstring num = flowwin::format_cand_index(appearance_.number_style, i);
                std::wstring label = num.empty() ? items_[i] : (num + L" " + items_[i]);
                SIZE sz{};
                GetTextExtentPoint32W(hdc, label.c_str(), static_cast<int>(label.size()), &sz);
                row_w += std::min<int>(sz.cx, 240) + (appearance_.visual_style == 4 ? 18 : 26);
            }
            if (has_prev_ || has_next_) row_w += 40;
            width = std::clamp(std::max<int>({row_w + 8, show_pre && !is_inline_pill ? pre_sz.cx + 40 : 0, 180}), 180, 860);
            height = (show_pre && !is_inline_pill) ? (pre_px + 22 + item_h + 14) : (item_h + 16);
        }

        SelectObject(hdc, old);
        DeleteObject(font);
        DeleteObject(preFont);
        ReleaseDC(hwnd_, hdc);

        MONITORINFO mi{sizeof(mi)};
        POINT anchor{x, y};
        HMONITOR mon = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
        int px = x;
        int py = y + 24;
        if (GetMonitorInfoW(mon, &mi)) {
            if (px + width > mi.rcWork.right - 8) px = mi.rcWork.right - width - 8;
            if (px < mi.rcWork.left + 8) px = mi.rcWork.left + 8;
            if (py + height > mi.rcWork.bottom - 8) py = y - height - 8;
        }

        SetWindowPos(hwnd_, HWND_TOPMOST, px, py, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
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
            const bool dark = flowwin::resolve_is_dark(app);
            const Rgb8 acc = flowwin::resolve_accent_rgb(app);
            const bool is_inline_pill = (app.visual_style == 1 && app.layout == 0);
            const bool is_keycap = (app.visual_style == 2);
            const bool is_paper = (app.visual_style == 3);
            const bool is_geek = (app.visual_style == 4);
            const bool is_claude = (app.visual_style == 5);
            const bool is_vertical = (app.layout == 1);
            const bool show_pre = app.show_preedit_in_panel && !self->preedit_.empty();

            COLORREF bgCol = dark ? RGB(30, 32, 36) : RGB(251, 252, 254);
            COLORREF borderCol = dark ? RGB(66, 70, 78) : RGB(224, 228, 234);
            COLORREF textCol = dark ? RGB(240, 242, 246) : RGB(28, 30, 34);
            COLORREF subTextCol = dark ? RGB(175, 180, 190) : RGB(96, 102, 112);

            if (is_paper) {
                bgCol = dark ? RGB(43, 38, 33) : RGB(248, 243, 232);
                borderCol = dark ? RGB(92, 77, 59) : RGB(214, 199, 173);
                textCol = dark ? RGB(241, 233, 218) : RGB(45, 36, 28);
                subTextCol = dark ? RGB(180, 165, 144) : RGB(122, 106, 86);
            } else if (is_claude) {
                bgCol = dark ? RGB(30, 29, 27) : RGB(250, 249, 245);
                borderCol = dark ? RGB(54, 51, 47) : RGB(230, 223, 216);
                textCol = dark ? RGB(240, 238, 232) : RGB(20, 20, 19);
                subTextCol = dark ? RGB(166, 160, 150) : RGB(118, 112, 104);
            } else if (is_keycap) {
                bgCol = dark ? RGB(28, 29, 33) : RGB(236, 238, 242);
                borderCol = dark ? RGB(62, 65, 74) : RGB(208, 212, 220);
            }

            HBRUSH bg = CreateSolidBrush(bgCol);
            FillRect(memDC, &rc, bg);
            DeleteObject(bg);

            Gdiplus::Graphics g(memDC);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);

            Gdiplus::Pen borderPen(Gdiplus::Color(255, GetRValue(borderCol), GetGValue(borderCol), GetBValue(borderCol)), 1.0f);
            g.DrawRectangle(&borderPen, 0.5f, 0.5f, static_cast<float>(w - 1), static_cast<float>(h - 1));

            SetBkMode(memDC, TRANSPARENT);
            const int font_px = std::clamp(static_cast<int>(std::lround(app.font_size * 1.15)), 14, 28);
            const int pre_px = std::max(12, font_px - 3);
            const int num_px = std::max(11, font_px - 4);
            const wchar_t* face = (is_paper || is_claude) ? L"NSimSun" : L"Microsoft YaHei UI";

            HFONT preFont = CreateFontW(-pre_px, 0, 0, 0, FW_MEDIUM, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            HFONT candFont = CreateFontW(-font_px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                         OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
            HFONT activeFont = CreateFontW(-font_px, 0, 0, 0, FW_SEMIBOLD, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                           OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, face);
            HFONT numFont = CreateFontW(-num_px, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                        OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Consolas");

            const int pad_x = is_geek ? 8 : 12;
            const int item_h = font_px + (is_geek ? 10 : 14);
            const float item_r = is_geek ? 4.0f : (is_inline_pill ? item_h * 0.5f : std::min<float>(static_cast<float>(app.corner_radius * 0.65), 10.0f));

            int rowY = 8;
            if (show_pre && !is_inline_pill) {
                HGDIOBJ oldF = SelectObject(memDC, preFont);
                SetTextColor(memDC, subTextCol);
                TextOutW(memDC, pad_x + 2, 7, self->preedit_.c_str(), static_cast<int>(self->preedit_.size()));
                SelectObject(memDC, oldF);

                Gdiplus::Pen sepPen(dark ? Gdiplus::Color(28, 255, 255, 255) : Gdiplus::Color(20, 0, 0, 0), 1.0f);
                g.DrawLine(&sepPen, static_cast<float>(pad_x), static_cast<float>(pre_px + 14),
                           static_cast<float>(w - pad_x), static_cast<float>(pre_px + 14));
                rowY = pre_px + 20;
            }

            auto draw_item = [&](size_t i, int x0, int y0, int itemW, int itemH) {
                bool sel = (i == self->highlighted_);
                std::wstring numStr = flowwin::format_cand_index(app.number_style, i);
                const std::wstring& word = self->items_[i];

                if (is_keycap) {
                    Gdiplus::GraphicsPath shadow;
                    add_rounded_rect(shadow, static_cast<float>(x0), static_cast<float>(y0 + 2),
                                     static_cast<float>(itemW), static_cast<float>(itemH), 6.0f);
                    Gdiplus::SolidBrush shBrush(dark ? Gdiplus::Color(120, 0, 0, 0) : Gdiplus::Color(55, 0, 0, 0));
                    g.FillPath(&shBrush, &shadow);

                    Gdiplus::GraphicsPath cap;
                    add_rounded_rect(cap, static_cast<float>(x0), static_cast<float>(y0),
                                     static_cast<float>(itemW), static_cast<float>(itemH - 1), 6.0f);
                    Gdiplus::SolidBrush capBrush(sel ? Gdiplus::Color(255, acc.r, acc.g, acc.b)
                                                     : (dark ? Gdiplus::Color(255, 48, 50, 56) : Gdiplus::Color(255, 255, 255, 255)));
                    g.FillPath(&capBrush, &cap);
                } else if (sel) {
                    Gdiplus::GraphicsPath pill;
                    add_rounded_rect(pill, static_cast<float>(x0), static_cast<float>(y0),
                                     static_cast<float>(itemW), static_cast<float>(itemH), item_r);
                    Gdiplus::SolidBrush accBrush(Gdiplus::Color(255, acc.r, acc.g, acc.b));
                    g.FillPath(&accBrush, &pill);
                }

                int tx = x0 + 9;
                if (!numStr.empty()) {
                    SelectObject(memDC, numFont);
                    SIZE nsz{};
                    GetTextExtentPoint32W(memDC, numStr.c_str(), static_cast<int>(numStr.size()), &nsz);
                    SetTextColor(memDC, sel ? RGB(240, 248, 255) : subTextCol);
                    TextOutW(memDC, tx, y0 + (itemH - num_px) / 2, numStr.c_str(), static_cast<int>(numStr.size()));
                    tx += nsz.cx + 6;
                }

                SelectObject(memDC, sel ? activeFont : candFont);
                SetTextColor(memDC, sel ? RGB(255, 255, 255) : textCol);
                RECT textRc{tx, y0 + (itemH - font_px) / 2 - 1, x0 + itemW - 8, y0 + itemH};
                DrawTextW(memDC, word.c_str(), static_cast<int>(word.size()), &textRc,
                          DT_LEFT | DT_SINGLELINE | DT_END_ELLIPSIS | DT_NOPREFIX);
            };

            if (is_vertical) {
                int cy = rowY;
                for (size_t i = 0; i < self->items_.size(); ++i) {
                    draw_item(i, pad_x, cy, w - pad_x * 2, item_h);
                    cy += item_h + 4;
                }
                if (self->has_prev_ || self->has_next_) {
                    SelectObject(memDC, preFont);
                    SetTextColor(memDC, subTextCol);
                    std::wstring pg = std::wstring(self->has_prev_ ? L"‹ 上页  " : L"") +
                                      std::wstring(self->has_next_ ? L"下页 ›" : L"");
                    TextOutW(memDC, pad_x + 4, cy, pg.c_str(), static_cast<int>(pg.size()));
                }
            } else {
                int curX = pad_x;
                if (is_inline_pill && show_pre) {
                    SelectObject(memDC, preFont);
                    SIZE psz{};
                    GetTextExtentPoint32W(memDC, self->preedit_.c_str(), static_cast<int>(self->preedit_.size()), &psz);
                    int badgeW = psz.cx + 16;
                    Gdiplus::GraphicsPath bp;
                    add_rounded_rect(bp, static_cast<float>(curX), static_cast<float>(rowY + 2),
                                     static_cast<float>(badgeW), static_cast<float>(item_h - 4), (item_h - 4) * 0.5f);
                    Gdiplus::SolidBrush bb(Gdiplus::Color(38, acc.r, acc.g, acc.b));
                    g.FillPath(&bb, &bp);
                    SetTextColor(memDC, RGB(acc.r, acc.g, acc.b));
                    TextOutW(memDC, curX + 8, rowY + (item_h - pre_px) / 2, self->preedit_.c_str(), static_cast<int>(self->preedit_.size()));
                    curX += badgeW + 8;
                }

                for (size_t i = 0; i < self->items_.size(); ++i) {
                    bool sel = (i == self->highlighted_);
                    std::wstring numStr = flowwin::format_cand_index(app.number_style, i);
                    const std::wstring& word = self->items_[i];
                    SIZE nsz{};
                    if (!numStr.empty()) {
                        SelectObject(memDC, numFont);
                        GetTextExtentPoint32W(memDC, numStr.c_str(), static_cast<int>(numStr.size()), &nsz);
                    }
                    SelectObject(memDC, sel ? activeFont : candFont);
                    SIZE wsz{};
                    GetTextExtentPoint32W(memDC, word.c_str(), static_cast<int>(word.size()), &wsz);
                    int clampedW = std::min<int>(wsz.cx, 240);
                    int itemW = 10 + (numStr.empty() ? 0 : (nsz.cx + 6)) + clampedW + 10;
                    draw_item(i, curX, rowY, itemW, item_h);
                    curX += itemW + (is_geek ? 3 : 5);
                }

                if (self->has_prev_ || self->has_next_) {
                    Gdiplus::Pen divPen(dark ? Gdiplus::Color(28, 255, 255, 255) : Gdiplus::Color(20, 0, 0, 0), 1.0f);
                    g.DrawLine(&divPen, static_cast<float>(curX + 2), static_cast<float>(rowY + 4),
                               static_cast<float>(curX + 2), static_cast<float>(rowY + item_h - 4));
                    SelectObject(memDC, candFont);
                    SetTextColor(memDC, self->has_prev_ ? textCol : subTextCol);
                    TextOutW(memDC, curX + 10, rowY + (item_h - font_px) / 2 - 1, L"‹", 1);
                    SetTextColor(memDC, self->has_next_ ? textCol : subTextCol);
                    TextOutW(memDC, curX + 24, rowY + (item_h - font_px) / 2 - 1, L"›", 1);
                }
            }

            BitBlt(hdc, 0, 0, w, h, memDC, 0, 0, SRCCOPY);

            DeleteObject(preFont);
            DeleteObject(candFont);
            DeleteObject(activeFont);
            DeleteObject(numFont);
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
