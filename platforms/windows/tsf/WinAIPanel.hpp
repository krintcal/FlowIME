#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>

#include <algorithm>
#include <atomic>
#include <cmath>
#include <fstream>
#include <functional>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "flowime/json_util.hpp"
#include "../common/WinShared.hpp"
#include "../common/WinJson.hpp"
#include "../common/WinHttp.hpp"

namespace flowtsf {

struct AITemplate {
    const wchar_t* label;
    const char* name_utf8;
    const char* system_prompt;
};

inline const std::vector<AITemplate>& default_ai_templates() {
    static const std::vector<AITemplate> kTemplates = {
        {L"润色优化", "润色优化",
         "请将下面文本润色得更加自然、专业、简洁，保持原意不变。仅直接输出润色后的结果，不要附加解释。"},
        {L"中英互译", "中英互译",
         "如果输入以中文为主请译为地道英文，如果以英文为主请译为流畅中文，准确保留专业术语。仅直接输出译文，不要解释。"},
        {L"临床病历整理", "临床病历整理",
         "请将下面临床记录整理为规范的中文病历或 SOAP 要点（主诉/现病史/体征与评估/诊疗计划），仅输出整理结果。"},
        {L"专业要点提炼", "专业要点提炼",
         "请将下面内容提炼为简洁清晰的分点总结，保留关键专业术语与数据，直接输出结果。"},
    };
    return kTemplates;
}

struct WinAIConfig {
    bool enabled = false;
    std::string provider = "ollama";
    std::string endpoint = "http://127.0.0.1:11434/api/chat";
    std::string model = "qwen2.5:7b";
    std::string api_key;
};

inline WinAIConfig load_ai_config(const std::string& user_dir) {
    WinAIConfig cfg;
    if (user_dir.empty()) return cfg;
    std::ifstream ifs(flowwin::utf8_to_fs_path(user_dir + "\\ai_config.json"), std::ios::binary);
    if (!ifs.is_open()) return cfg;
    std::ostringstream ss;
    ss << ifs.rdbuf();
    const std::string raw = ss.str();
    flowwin::JsonVal root;
    flowwin::JsonParser parser(raw);
    if (!parser.parse(root) || root.type != flowwin::JsonVal::Type::Obj) return cfg;
    cfg.enabled = root.boolean("enabled", false);
    cfg.provider = root.str("provider", "ollama");
    cfg.endpoint = root.str("endpoint", "http://127.0.0.1:11434/api/chat");
    cfg.model = root.str("model", "qwen2.5:7b");
    cfg.api_key = root.str("apiKey", "");
    return cfg;
}

inline std::string read_clipboard_utf8() {
    if (!OpenClipboard(nullptr)) return {};
    std::string out;
    HANDLE h = GetClipboardData(CF_UNICODETEXT);
    if (h) {
        const auto* ptr = static_cast<const wchar_t*>(GlobalLock(h));
        if (ptr) {
            out = flowwin::wide_to_utf8(ptr);
            GlobalUnlock(h);
        }
    }
    CloseClipboard();
    return out;
}

// Lightweight native Direct2D floating panel for opt-in AI quick actions (Ctrl+Alt+A).
// Matches macOS AIActionPanel 1:1; 100% offline unless user enables AI and explicitly invokes Ctrl+Alt+A.
class WinAIPanel {
public:
    std::function<void(const std::string&)> on_accept;

    ~WinAIPanel() { destroy(); }

    void set_hinstance(HINSTANCE inst, std::atomic<long>* dll_ref = nullptr) {
        hinst_ = inst;
        dll_ref_ = dll_ref;
    }

    bool is_visible() const { return visible_ && hwnd_ != nullptr; }

    bool show(const std::string& source_utf8, const RECT& caret_rc, const flowwin::WinAppearance& app,
              const std::string& user_dir) {
        cfg_ = load_ai_config(user_dir);
        if (!cfg_.enabled) return false;
        if (!ensure_resources()) return false;

        std::string trimmed = source_utf8;
        while (!trimmed.empty() && (trimmed.back() == '\r' || trimmed.back() == '\n' || trimmed.back() == ' ')) {
            trimmed.pop_back();
        }
        size_t lead = 0;
        while (lead < trimmed.size() && (trimmed[lead] == '\r' || trimmed[lead] == '\n' || trimmed[lead] == ' ')) {
            ++lead;
        }
        if (lead > 0) trimmed.erase(0, lead);
        if (trimmed.empty() || trimmed.size() > 6000) return false;

        source_utf8_ = std::move(trimmed);
        result_utf8_.clear();
        error_w_.clear();
        active_tpl_name_.clear();
        loading_ = false;
        ++request_gen_;
        app_ = app;
        caret_rc_ = caret_rc;
        visible_ = true;
        render();
        return true;
    }

    void hide() {
        visible_ = false;
        loading_ = false;
        ++request_gen_;
        result_utf8_.clear();
        error_w_.clear();
        if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
    }

    void destroy() {
        if (shared_) {
            std::lock_guard<std::mutex> lock(shared_->mu);
            shared_->alive = false;
            shared_->target = nullptr;
        }
        hide();
        if (hwnd_) {
            DestroyWindow(hwnd_);
            hwnd_ = nullptr;
            std::lock_guard<std::mutex> lock(class_mu_);
            if (--class_users_ == 0) UnregisterClassW(kClassName, hinst_);
        }
        if (dc_rt_) { dc_rt_->Release(); dc_rt_ = nullptr; }
        if (dwrite_) { dwrite_->Release(); dwrite_ = nullptr; }
        if (d2d_) { d2d_->Release(); d2d_ = nullptr; }
    }

    // Returns true if key is handled while AI panel is visible.
    bool handle_key(WPARAM vk, bool execute) {
        if (!is_visible()) return false;
        if (vk == VK_ESCAPE) {
            if (execute) hide();
            return true;
        }
        if (vk == VK_RETURN) {
            if (execute && !loading_ && !result_utf8_.empty()) {
                std::string accepted = result_utf8_;
                hide();
                if (on_accept) on_accept(accepted);
            }
            return true;
        }
        if (vk >= '1' && vk <= '4') {
            const size_t idx = static_cast<size_t>(vk - '1');
            if (execute && !loading_ && result_utf8_.empty() && idx < default_ai_templates().size()) {
                trigger_template(idx);
            }
            return true;
        }
        return true; // modal while open
    }

private:
    static constexpr wchar_t kClassName[] = L"FlowIMEAIActionPanelD2D";
    static constexpr UINT WM_APP_AI_DONE = WM_APP + 21;

    struct PendingResult {
        uint64_t gen = 0;
        bool ok = false;
        std::string text;
        std::string error;
    };

    struct SharedState {
        std::mutex mu;
        bool alive = false;
        HWND target = nullptr;
        PendingResult pending{};
    };

    inline static std::mutex class_mu_;
    inline static unsigned class_users_ = 0;

    HINSTANCE hinst_ = nullptr;
    std::atomic<long>* dll_ref_ = nullptr;
    HWND hwnd_ = nullptr;
    ID2D1Factory* d2d_ = nullptr;
    IDWriteFactory* dwrite_ = nullptr;
    ID2D1DCRenderTarget* dc_rt_ = nullptr;

    std::shared_ptr<SharedState> shared_ = std::make_shared<SharedState>();
    bool visible_ = false;
    bool loading_ = false;
    uint64_t request_gen_ = 0;

    WinAIConfig cfg_{};
    flowwin::WinAppearance app_{};
    RECT caret_rc_{100, 100, 102, 120};
    std::string source_utf8_;
    std::string result_utf8_;
    std::wstring error_w_;
    std::wstring active_tpl_name_;

    static float query_monitor_scale(HMONITOR mon) {
        using GetDpiForMonitorFn = HRESULT (WINAPI*)(HMONITOR, int, UINT*, UINT*);
        static const auto fn = []() -> GetDpiForMonitorFn {
            HMODULE m = LoadLibraryW(L"shcore.dll");
            return m ? reinterpret_cast<GetDpiForMonitorFn>(GetProcAddress(m, "GetDpiForMonitor")) : nullptr;
        }();
        if (fn && mon) {
            UINT x = 0, y = 0;
            if (SUCCEEDED(fn(mon, 0, &x, &y)) && x > 0) return static_cast<float>(x) / 96.0f;
        }
        return 1.0f;
    }

    static std::string extract_ai_content(const std::string& resp_json) {
        flowwin::JsonVal root;
        flowwin::JsonParser parser(resp_json);
        if (!parser.parse(root) || root.type != flowwin::JsonVal::Type::Obj) return {};
        // Ollama: { "message": { "content": "..." } }
        if (const auto* msg = root.get("message")) {
            std::string c = msg->str("content");
            if (!c.empty()) return c;
        }
        // OpenAI-compatible: { "choices": [ { "message": { "content": "..." } } ] }
        if (const auto* choices = root.get("choices"); choices && choices->type == flowwin::JsonVal::Type::Arr && !choices->arr.empty()) {
            if (const auto* msg = choices->arr[0].get("message")) {
                std::string c = msg->str("content");
                if (!c.empty()) return c;
            }
        }
        return {};
    }

    void trigger_template(size_t idx) {
        const auto& tpl = default_ai_templates()[idx];
        loading_ = true;
        error_w_.clear();
        result_utf8_.clear();
        active_tpl_name_ = tpl.label;
        const uint64_t gen = ++request_gen_;
        render();

        const WinAIConfig cfg = cfg_;
        const std::string input = source_utf8_;
        const std::string sys_prompt = tpl.system_prompt;
        auto state = shared_;
        std::atomic<long>* dll_ref = dll_ref_;
        if (dll_ref) ++(*dll_ref);

        std::thread([state, dll_ref, gen, cfg, input, sys_prompt]() {
            struct DllRefGuard {
                std::atomic<long>* ref;
                ~DllRefGuard() { if (ref) --(*ref); }
            } guard{dll_ref};

            std::wstring headers = L"Content-Type: application/json\r\n";
            if (cfg.provider == "openai" && !cfg.api_key.empty()) {
                headers += L"Authorization: Bearer " + flowwin::utf8_to_wide(cfg.api_key) + L"\r\n";
            }
            std::ostringstream body;
            body << "{\"model\":\"" << flowime::json_escape(cfg.model)
                 << "\",\"stream\":false,\"messages\":["
                 << "{\"role\":\"system\",\"content\":\"" << flowime::json_escape(sys_prompt) << "\"},"
                 << "{\"role\":\"user\",\"content\":\"" << flowime::json_escape(input) << "\"}"
                 << "]}";
            int status = 0;
            std::string resp_body, err;
            const bool net_ok = flowwin::winhttp_request(
                L"POST", cfg.endpoint, headers, body.str(), status, resp_body, err, 256 * 1024, 30000);
            PendingResult pr;
            pr.gen = gen;
            if (!net_ok || status < 200 || status >= 300) {
                pr.ok = false;
                pr.error = !err.empty() ? err : ("HTTP " + std::to_string(status));
            } else {
                pr.text = extract_ai_content(resp_body);
                if (pr.text.empty()) {
                    pr.ok = false;
                    pr.error = "模型返回为空或响应格式无法识别";
                } else {
                    pr.ok = true;
                }
            }
            HWND target = nullptr;
            {
                std::lock_guard<std::mutex> lock(state->mu);
                if (!state->alive || !state->target) return;
                state->pending = std::move(pr);
                target = state->target;
            }
            PostMessageW(target, WM_APP_AI_DONE, 0, 0);
        }).detach();
    }

    bool ensure_resources() {
        if (!hwnd_) {
            {
                std::lock_guard<std::mutex> lock(class_mu_);
                if (!class_users_) {
                    WNDCLASSEXW wc{};
                    wc.cbSize = sizeof(wc);
                    wc.lpfnWndProc = wnd_proc;
                    wc.hInstance = hinst_;
                    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
                    wc.lpszClassName = kClassName;
                    if (!RegisterClassExW(&wc)) return false;
                }
                ++class_users_;
            }
            hwnd_ = CreateWindowExW(
                WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_LAYERED,
                kClassName, L"", WS_POPUP, 0, 0, 10, 10,
                nullptr, nullptr, hinst_, this);
            if (!hwnd_) {
                std::lock_guard<std::mutex> lock(class_mu_);
                if (--class_users_ == 0) UnregisterClassW(kClassName, hinst_);
                return false;
            }
            {
                std::lock_guard<std::mutex> lock(shared_->mu);
                shared_->alive = true;
                shared_->target = hwnd_;
            }
        }
        if (!d2d_ && (FAILED(D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &d2d_)) || !d2d_)) return false;
        if (!dwrite_ && (FAILED(DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED, __uuidof(IDWriteFactory),
                                                    reinterpret_cast<IUnknown**>(&dwrite_))) || !dwrite_)) return false;
        if (!dc_rt_) {
            D2D1_RENDER_TARGET_PROPERTIES props = D2D1::RenderTargetProperties(
                D2D1_RENDER_TARGET_TYPE_DEFAULT,
                D2D1::PixelFormat(DXGI_FORMAT_B8G8R8A8_UNORM, D2D1_ALPHA_MODE_PREMULTIPLIED),
                96.0f, 96.0f);
            if (FAILED(d2d_->CreateDCRenderTarget(&props, &dc_rt_)) || !dc_rt_) return false;
        }
        return d2d_ && dwrite_ && dc_rt_;
    }

    void render() {
        if (!visible_ || !ensure_resources()) return;
        const POINT anchor{caret_rc_.left, caret_rc_.top};
        const HMONITOR mon = MonitorFromPoint(anchor, MONITOR_DEFAULTTONEAREST);
        const float sc = query_monitor_scale(mon);

        const std::wstring model_w = flowwin::utf8_to_wide(cfg_.model);
        const std::wstring badge = (cfg_.provider == "ollama" ? L"本地 Ollama · " : L"自定义 API · ") + model_w;

        std::wstring header, body, footer;
        if (loading_) {
            header = L"✨ AI 处理中（" + active_tpl_name_ + L"）· " + badge;
            body = L"正在生成，请稍候…";
            footer = L"Esc 取消";
        } else if (!error_w_.empty()) {
            header = L"⚠ AI 调用失败 · " + badge;
            body = error_w_;
            footer = L"按 1-4 重试 · Esc 关闭";
        } else if (!result_utf8_.empty()) {
            header = L"✓ " + active_tpl_name_ + L" · " + badge;
            body = flowwin::utf8_to_wide(result_utf8_);
            footer = L"Enter 直接上屏 · Esc 取消";
        } else {
            header = L"✨ FlowIME AI 快捷增强 · " + badge;
            std::wstring prev = flowwin::utf8_to_wide(source_utf8_);
            if (prev.size() > 48) prev = prev.substr(0, 48) + L"…";
            body = L"待处理：「" + prev + L"」\n\n[1] 润色优化   [2] 中英互译   [3] 临床病历整理   [4] 专业要点提炼";
            footer = L"按数字键 1-4 执行 · Esc 取消";
        }

        const float pad = 12.0f * sc;
        const float panel_w = 420.0f * sc;
        const float inner_w = panel_w - 28.0f * sc;

        IDWriteTextFormat* hdrFmt = nullptr;
        IDWriteTextFormat* bodyFmt = nullptr;
        IDWriteTextFormat* ftrFmt = nullptr;
        dwrite_->CreateTextFormat(L"Microsoft YaHei UI", nullptr, DWRITE_FONT_WEIGHT_SEMI_BOLD,
                                  DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 12.0f * sc, L"zh-CN", &hdrFmt);
        dwrite_->CreateTextFormat(L"Microsoft YaHei UI", nullptr, DWRITE_FONT_WEIGHT_REGULAR,
                                  DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 13.5f * sc, L"zh-CN", &bodyFmt);
        dwrite_->CreateTextFormat(L"Microsoft YaHei UI", nullptr, DWRITE_FONT_WEIGHT_REGULAR,
                                  DWRITE_FONT_STYLE_NORMAL, DWRITE_FONT_STRETCH_NORMAL, 11.0f * sc, L"zh-CN", &ftrFmt);
        if (!hdrFmt || !bodyFmt || !ftrFmt) {
            if (hdrFmt) hdrFmt->Release();
            if (bodyFmt) bodyFmt->Release();
            if (ftrFmt) ftrFmt->Release();
            return;
        }
        bodyFmt->SetWordWrapping(DWRITE_WORD_WRAPPING_WRAP);

        float body_h = 56.0f * sc;
        IDWriteTextLayout* lay = nullptr;
        if (SUCCEEDED(dwrite_->CreateTextLayout(body.c_str(), static_cast<UINT32>(body.size()),
                                                bodyFmt, inner_w, 240.0f * sc, &lay)) && lay) {
            DWRITE_TEXT_METRICS m{};
            if (SUCCEEDED(lay->GetMetrics(&m))) body_h = std::clamp(m.height + 4.0f * sc, 28.0f * sc, 240.0f * sc);
            lay->Release();
        }

        const float hdr_h = 20.0f * sc;
        const float ftr_h = 18.0f * sc;
        const float panel_h = 14.0f * sc + hdr_h + 8.0f * sc + body_h + 10.0f * sc + ftr_h + 12.0f * sc;
        const int win_w = static_cast<int>(std::ceil(panel_w + pad * 2.0f));
        const int win_h = static_cast<int>(std::ceil(panel_h + pad * 2.0f));

        int win_x = caret_rc_.left - static_cast<int>(std::lround(pad));
        int win_y = caret_rc_.bottom + static_cast<int>(8.0f * sc) - static_cast<int>(std::lround(pad));
        MONITORINFO mi{sizeof(mi)};
        if (GetMonitorInfoW(mon, &mi)) {
            if (win_y + win_h > mi.rcWork.bottom) win_y = caret_rc_.top - win_h;
            win_x = std::clamp(win_x, static_cast<int>(mi.rcWork.left),
                               std::max(static_cast<int>(mi.rcWork.left), static_cast<int>(mi.rcWork.right) - win_w));
            win_y = std::clamp(win_y, static_cast<int>(mi.rcWork.top),
                               std::max(static_cast<int>(mi.rcWork.top), static_cast<int>(mi.rcWork.bottom) - win_h));
        }

        HDC screen = GetDC(nullptr);
        HDC mem = screen ? CreateCompatibleDC(screen) : nullptr;
        BITMAPINFO bmi{};
        bmi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bmi.bmiHeader.biWidth = win_w;
        bmi.bmiHeader.biHeight = -win_h;
        bmi.bmiHeader.biPlanes = 1;
        bmi.bmiHeader.biBitCount = 32;
        bmi.bmiHeader.biCompression = BI_RGB;
        void* bits = nullptr;
        HBITMAP bmp = (screen && mem) ? CreateDIBSection(screen, &bmi, DIB_RGB_COLORS, &bits, nullptr, 0) : nullptr;
        HGDIOBJ old = (mem && bmp && bits) ? SelectObject(mem, bmp) : nullptr;

        HRESULT hr = E_FAIL;
        if (old && old != HGDI_ERROR) {
            RECT bindRc{0, 0, win_w, win_h};
            hr = dc_rt_->BindDC(mem, &bindRc);
            if (SUCCEEDED(hr)) {
                const bool dark = flowwin::resolve_is_dark(app_);
                const flowwin::Rgb8 acc = flowwin::resolve_accent_rgb(app_);
                const float r = 12.0f * sc;

                dc_rt_->BeginDraw();
                dc_rt_->SetAntialiasMode(D2D1_ANTIALIAS_MODE_PER_PRIMITIVE);
                dc_rt_->SetTextAntialiasMode(D2D1_TEXT_ANTIALIAS_MODE_GRAYSCALE);
                dc_rt_->Clear(D2D1::ColorF(0, 0, 0, 0));

                ID2D1SolidColorBrush* br = nullptr;
                hr = dc_rt_->CreateSolidColorBrush(D2D1::ColorF(0, 0, 0, 0.12f), &br);
                if (SUCCEEDED(hr) && br) {
                    // Ambient shadow
                    for (int i = 0; i < 3; ++i) {
                        float sp = (7.0f - i * 2.2f) * sc;
                        br->SetColor(D2D1::ColorF(0, 0, 0, (dark ? 0.14f : 0.06f) * (i + 1) * 0.45f));
                        dc_rt_->FillRoundedRectangle(D2D1::RoundedRect(
                            D2D1::RectF(pad - sp * 0.5f, pad + 3.0f * sc - sp * 0.3f,
                                        pad + panel_w + sp * 0.5f, pad + panel_h + 3.0f * sc + sp * 0.5f),
                            r + sp * 0.35f, r + sp * 0.35f), br);
                    }
                    // Main card
                    D2D1_ROUNDED_RECT rr = D2D1::RoundedRect(D2D1::RectF(pad, pad, pad + panel_w, pad + panel_h), r, r);
                    br->SetColor(dark ? D2D1::ColorF(26 / 255.0f, 27 / 255.0f, 31 / 255.0f, 0.96f)
                                      : D2D1::ColorF(252 / 255.0f, 252 / 255.0f, 253 / 255.0f, 0.97f));
                    dc_rt_->FillRoundedRectangle(rr, br);
                    br->SetColor(D2D1::ColorF(acc.r / 255.0f, acc.g / 255.0f, acc.b / 255.0f, dark ? 0.45f : 0.35f));
                    dc_rt_->DrawRoundedRectangle(rr, br, 1.1f);

                    float cy = pad + 14.0f * sc;
                    br->SetColor(D2D1::ColorF(acc.r / 255.0f, acc.g / 255.0f, acc.b / 255.0f, 1.0f));
                    dc_rt_->DrawText(header.c_str(), static_cast<UINT32>(header.size()), hdrFmt,
                                     D2D1::RectF(pad + 14.0f * sc, cy, pad + panel_w - 14.0f * sc, cy + hdr_h), br);
                    cy += hdr_h + 8.0f * sc;

                    br->SetColor(dark ? D2D1::ColorF(238 / 255.0f, 240 / 255.0f, 245 / 255.0f, 0.95f)
                                      : D2D1::ColorF(28 / 255.0f, 30 / 255.0f, 36 / 255.0f, 0.94f));
                    dc_rt_->DrawText(body.c_str(), static_cast<UINT32>(body.size()), bodyFmt,
                                     D2D1::RectF(pad + 14.0f * sc, cy, pad + panel_w - 14.0f * sc, cy + body_h),
                                     br, D2D1_DRAW_TEXT_OPTIONS_CLIP);
                    cy += body_h + 10.0f * sc;

                    br->SetColor(dark ? D2D1::ColorF(165 / 255.0f, 170 / 255.0f, 180 / 255.0f, 0.78f)
                                      : D2D1::ColorF(105 / 255.0f, 110 / 255.0f, 120 / 255.0f, 0.85f));
                    dc_rt_->DrawText(footer.c_str(), static_cast<UINT32>(footer.size()), ftrFmt,
                                     D2D1::RectF(pad + 14.0f * sc, cy, pad + panel_w - 14.0f * sc, cy + ftr_h), br);
                    br->Release();
                }
                const HRESULT draw = dc_rt_->EndDraw();
                if (FAILED(draw)) hr = draw;
                if (hr == D2DERR_RECREATE_TARGET) { dc_rt_->Release(); dc_rt_ = nullptr; }
            }
            if (SUCCEEDED(hr)) {
                POINT ptDst{win_x, win_y};
                SIZE szWnd{win_w, win_h};
                POINT ptSrc{0, 0};
                BLENDFUNCTION bf{AC_SRC_OVER, 0, 255, AC_SRC_ALPHA};
                if (UpdateLayeredWindow(hwnd_, screen, &ptDst, &szWnd, mem, &ptSrc, 0, &bf, ULW_ALPHA)) {
                    SetWindowPos(hwnd_, HWND_TOPMOST, 0, 0, 0, 0,
                                 SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
                }
            }
            SelectObject(mem, old);
        }
        if (bmp) DeleteObject(bmp);
        if (mem) DeleteDC(mem);
        if (screen) ReleaseDC(nullptr, screen);
        hdrFmt->Release();
        bodyFmt->Release();
        ftrFmt->Release();
    }

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) try {
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        if (msg == WM_MOUSEACTIVATE) return MA_NOACTIVATE;
        if (msg == WM_DPICHANGED) return 0;
        auto* self = reinterpret_cast<WinAIPanel*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_APP_AI_DONE && self && self->shared_) {
            PendingResult pr;
            {
                std::lock_guard<std::mutex> lock(self->shared_->mu);
                if (!self->shared_->alive) return 0;
                pr = std::move(self->shared_->pending);
            }
            if (self->visible_ && pr.gen == self->request_gen_) {
                self->loading_ = false;
                if (pr.ok) {
                    self->result_utf8_ = std::move(pr.text);
                    self->error_w_.clear();
                } else {
                    self->result_utf8_.clear();
                    self->error_w_ = flowwin::utf8_to_wide(pr.error);
                }
                self->render();
            }
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wp, lp);
    } catch (...) {
        return DefWindowProcW(hwnd, msg, wp, lp);
    }
};

} // namespace flowtsf
