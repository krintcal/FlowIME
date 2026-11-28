// FlowIME Windows Visual Settings & Live Typing Playground (Native Win32 App)
// Shares the exact same cross-platform C++20 Core (flowime.dll) & CRDT sync format as macOS!

#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <shlobj.h>
#include <string>
#include <vector>
#include "flowime_c.h"

namespace {

enum ControlIds {
    ID_PINYIN_INPUT = 101,
    ID_CAND_DISPLAY = 102,
    ID_COMMIT_BTN   = 103,
    ID_OUTPUT_BOX   = 104,
    ID_SCHEMA_COMBO = 105,
    ID_AUTOSPACE    = 106,
    ID_EN_MIXED     = 107,
    ID_IMPORT_BTN   = 108,
    ID_SYNC_BTN     = 109,
    ID_STATUS_BAR   = 110,
};

FlowEngineHandle* g_engine = nullptr;
HWND g_hPinyin = nullptr, g_hCand = nullptr, g_hOut = nullptr;
HWND g_hSchema = nullptr, g_hAutoSpace = nullptr, g_hEnMixed = nullptr, g_hStatus = nullptr;

std::wstring utf8_to_wide(const char* s) {
    if (!s || !*s) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s, -1, nullptr, 0);
    if (n <= 1) return L"";
    std::wstring out(static_cast<size_t>(n - 1), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s, -1, out.data(), n);
    return out;
}

std::string wide_to_utf8(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, nullptr, 0, nullptr, nullptr);
    if (n <= 1) return "";
    std::string out(static_cast<size_t>(n - 1), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.c_str(), -1, out.data(), n, nullptr, nullptr);
    return out;
}

std::string get_exe_dir() {
    wchar_t buf[MAX_PATH] = {};
    GetModuleFileNameW(nullptr, buf, MAX_PATH);
    std::wstring ws(buf);
    auto p = ws.find_last_of(L"\\/");
    if (p != std::wstring::npos) ws.resize(p);
    return wide_to_utf8(ws);
}

std::string get_user_dir() {
    PWSTR appData = nullptr;
    std::string dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData))) {
        dir = wide_to_utf8(appData) + "\\FlowIME";
        CoTaskMemFree(appData);
    } else {
        dir = get_exe_dir() + "\\user_data";
    }
    CreateDirectoryA(dir.c_str(), nullptr);
    return dir;
}

void refresh_playground() {
    if (!g_engine) return;
    wchar_t buf[256] = {};
    GetWindowTextW(g_hPinyin, buf, 255);
    std::string raw = wide_to_utf8(buf);

    FlowResponseC* r0 = flow_engine_reset(g_engine);
    flow_response_free(r0);
    flow_engine_set_chinese_mode(g_engine, true, false);

    if (raw.empty()) {
        SetWindowTextW(g_hCand, L"候选预览：输入拼音（例如 woyongmacoskaifapython / weixinshurufa / v12*34）");
        return;
    }

    FlowResponseC* last = nullptr;
    for (char c : raw) {
        if (last) flow_response_free(last);
        char s[2] = {c, 0};
        last = flow_engine_handle_key(g_engine, FLOW_KEY_CHAR, 0, s);
    }

    std::wstring line;
    if (last && last->preedit_display) {
        line += L"[" + utf8_to_wide(last->preedit_display) + L"]   ";
    }
    if (last) {
        for (size_t i = 0; i < last->candidate_count; ++i) {
            line += std::to_wstring(i + 1) + L". " + utf8_to_wide(last->candidates[i].text) + L"   ";
        }
        flow_response_free(last);
    }
    SetWindowTextW(g_hCand, line.c_str());
}

void push_config_from_ui() {
    if (!g_engine) return;
    FlowConfigC cfg = flow_engine_get_config(g_engine);
    LRESULT idx = SendMessageW(g_hSchema, CB_GETCURSEL, 0, 0);
    if (idx >= 0) cfg.schema = static_cast<uint32_t>(idx);
    cfg.auto_space = (SendMessageW(g_hAutoSpace, BM_GETCHECK, 0, 0) == BST_CHECKED);
    cfg.english_mixed = (SendMessageW(g_hEnMixed, BM_GETCHECK, 0, 0) == BST_CHECKED);
    flow_engine_set_config(g_engine, cfg);
    flow_engine_flush(g_engine);
    refresh_playground();
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_CREATE: {
            HFONT uiFont = CreateFontW(-15, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                       OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            auto make_ctrl = [&](const wchar_t* cls, const wchar_t* txt, DWORD style, int x, int y, int w, int h, int id) {
                HWND c = CreateWindowExW(0, cls, txt, WS_CHILD | WS_VISIBLE | style, x, y, w, h, hwnd, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), nullptr, nullptr);
                SendMessageW(c, WM_SETFONT, reinterpret_cast<WPARAM>(uiFont), TRUE);
                return c;
            };

            make_ctrl(L"STATIC", L"清流输入法 FlowIME v2.0 · Windows 可视化设置与实时演练场", 0, 20, 16, 640, 24, 0);
            make_ctrl(L"STATIC", L"拼音方案：", 0, 20, 56, 80, 24, 0);
            g_hSchema = make_ctrl(L"COMBOBOX", L"", CBS_DROPDOWNLIST | WS_VSCROLL, 100, 52, 180, 140, ID_SCHEMA_COMBO);
            SendMessageW(g_hSchema, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"全拼"));
            SendMessageW(g_hSchema, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"小鹤双拼"));
            SendMessageW(g_hSchema, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"自然码双拼"));
            SendMessageW(g_hSchema, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"微软双拼"));
            SendMessageW(g_hSchema, CB_ADDSTRING, 0, reinterpret_cast<LPARAM>(L"搜狗双拼"));

            g_hAutoSpace = make_ctrl(L"BUTTON", L"中英文自动空格", BS_AUTOCHECKBOX, 300, 54, 150, 24, ID_AUTOSPACE);
            g_hEnMixed   = make_ctrl(L"BUTTON", L"句中中英混输", BS_AUTOCHECKBOX, 465, 54, 150, 24, ID_EN_MIXED);

            make_ctrl(L"STATIC", L"实时演练输入：", 0, 20, 98, 110, 24, 0);
            g_hPinyin = make_ctrl(L"EDIT", L"", WS_BORDER | ES_AUTOHSCROLL, 130, 94, 420, 28, ID_PINYIN_INPUT);
            make_ctrl(L"BUTTON", L"上屏首选", BS_PUSHBUTTON, 560, 94, 100, 28, ID_COMMIT_BTN);

            g_hCand = make_ctrl(L"STATIC", L"候选预览：在此输入拼音体验 187 万词库 + 3-gram 解码", 0, 20, 136, 640, 28, ID_CAND_DISPLAY);
            g_hOut  = make_ctrl(L"EDIT", L"", WS_BORDER | ES_MULTILINE | ES_AUTOVSCROLL | WS_VSCROLL, 20, 174, 640, 120, ID_OUTPUT_BOX);

            make_ctrl(L"BUTTON", L"导入词库 (.scel / .dict.yaml / .txt)...", BS_PUSHBUTTON, 20, 312, 260, 32, ID_IMPORT_BTN);
            make_ctrl(L"BUTTON", L"CRDT 多端目录同步", BS_PUSHBUTTON, 296, 312, 180, 32, ID_SYNC_BTN);

            g_hStatus = make_ctrl(L"STATIC", L"就绪：C++20 FDICT003 跨平台引擎已加载", 0, 20, 360, 640, 24, ID_STATUS_BAR);

            FlowConfigC cfg = flow_engine_get_config(g_engine);
            SendMessageW(g_hSchema, CB_SETCURSEL, cfg.schema, 0);
            SendMessageW(g_hAutoSpace, BM_SETCHECK, cfg.auto_space ? BST_CHECKED : BST_UNCHECKED, 0);
            SendMessageW(g_hEnMixed, BM_SETCHECK, cfg.english_mixed ? BST_CHECKED : BST_UNCHECKED, 0);
            return 0;
        }
        case WM_COMMAND: {
            int id = LOWORD(wp);
            int code = HIWORD(wp);
            if (id == ID_PINYIN_INPUT && code == EN_CHANGE) {
                refresh_playground();
            } else if (id == ID_SCHEMA_COMBO && code == CBN_SELCHANGE) {
                push_config_from_ui();
            } else if (id == ID_AUTOSPACE || id == ID_EN_MIXED) {
                push_config_from_ui();
            } else if (id == ID_COMMIT_BTN) {
                FlowResponseC* r = flow_engine_select_candidate(g_engine, 0);
                if (r && r->commit_text) {
                    wchar_t cur[4096] = {};
                    GetWindowTextW(g_hOut, cur, 4095);
                    std::wstring next = std::wstring(cur) + utf8_to_wide(r->commit_text);
                    SetWindowTextW(g_hOut, next.c_str());
                    SetWindowTextW(g_hPinyin, L"");
                }
                flow_response_free(r);
            } else if (id == ID_IMPORT_BTN) {
                wchar_t fileBuf[MAX_PATH] = {};
                OPENFILENAMEW ofn{};
                ofn.lStructSize = sizeof(ofn);
                ofn.hwndOwner = hwnd;
                ofn.lpstrFilter = L"Lexicon Files (*.scel;*.yaml;*.txt;*.tsv)\0*.scel;*.yaml;*.txt;*.tsv\0All Files (*.*)\0*.*\0";
                ofn.lpstrFile = fileBuf;
                ofn.nMaxFile = MAX_PATH;
                ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST;
                if (GetOpenFileNameW(&ofn)) {
                    std::string p = wide_to_utf8(fileBuf);
                    FlowImportResultC* rep = flow_engine_import_lexicon(g_engine, p.c_str(), "导入词库包", true);
                    if (rep) {
                        std::wstring msg = rep->success
                            ? (L"导入成功：" + std::to_wstring(rep->imported_count) + L" 条词条（自动注音 " + std::to_wstring(rep->auto_annotated_count) + L" 条）")
                            : (L"导入失败：" + utf8_to_wide(rep->error_message));
                        SetWindowTextW(g_hStatus, msg.c_str());
                        flow_import_result_free(rep);
                    }
                }
            } else if (id == ID_SYNC_BTN) {
                std::string syncDir = get_user_dir() + "\\sync";
                char* js = flow_engine_sync_directory_json(g_engine, syncDir.c_str());
                if (js) {
                    SetWindowTextW(g_hStatus, (L"同步完成：" + utf8_to_wide(syncDir.c_str())).c_str());
                    flow_string_free(js);
                }
            }
            return 0;
        }
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
    std::string dataDir = get_exe_dir() + "\\data";
    std::string userDir = get_user_dir();
    g_engine = flow_engine_create(dataDir.c_str(), userDir.c_str());

    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInst;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_BTNFACE + 1);
    wc.lpszClassName = L"FlowIMESettingsMainWnd";
    RegisterClassExW(&wc);

    HWND hwnd = CreateWindowExW(
        0, L"FlowIMESettingsMainWnd", L"清流输入法 FlowIME v2.0 · 设置面板",
        WS_OVERLAPPEDWINDOW & ~WS_MAXIMIZEBOX,
        CW_USEDEFAULT, CW_USEDEFAULT, 700, 440,
        nullptr, nullptr, hInst, nullptr
    );
    ShowWindow(hwnd, nCmdShow);
    UpdateWindow(hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_engine) flow_engine_destroy(g_engine);
    return 0;
}
