// FlowIME Windows Modern Settings & Live Typing Playground (Win32 + Embedded Edge WebView2)
// Shares the exact same cross-platform C++20 Core (flowime.dll), skin JSON format, and CRDT sync format as macOS.

#define NOMINMAX
#include <windows.h>
#include <commdlg.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <shobjidl.h>
#include <WebView2.h>
#include <shlwapi.h>
#include <winhttp.h>
#include <wrl.h>

#include <algorithm>
#include <atomic>
#include <charconv>
#include <climits>
#include <deque>
#include <limits>
#include <memory>
#include <mutex>
#include <cmath>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <string_view>
#include <thread>
#include <tuple>
#include <vector>

#include "flowime_c.h"
#include "flowime/json_util.hpp"
#include "flowime/utf8_path.hpp"
#include "../common/WinShared.hpp"
#include "../common/WinJson.hpp"
#include "../common/WinHttp.hpp"
#include "settings_ui_embed.hpp"

namespace {

using flowime::json_escape;
using flowwin::JsonParser;
using flowwin::JsonVal;
using flowwin::WinAppearance;
using flowwin::is_semver_newer;
using flowwin::utf8_to_fs_path;
using flowwin::utf8_to_wide;
using flowwin::wide_to_utf8;
using flowwin::winhttp_request;

// ---------- App State ----------
constexpr UINT WM_TRAYICON = WM_APP + 10;
HWND g_hwnd = nullptr;
NOTIFYICONDATAW g_nid{};
bool g_trayAdded = false;
UINT g_taskbar_created = 0;
constexpr UINT WM_APP_ASYNC_JSON = WM_APP + 2;
constexpr char kCurrentVersion[] = "0.20.0";
std::atomic<bool> g_windowAlive{false};
std::mutex g_asyncJsonMutex;
std::deque<std::string> g_asyncJsonQueue;
constexpr wchar_t kSettingsUrl[] = L"https://flowime-settings.invalid/index.html";

void post_async_json(HWND target, std::string json) {
    if (!target || !g_windowAlive.load()) return;
    {
        std::lock_guard<std::mutex> lock(g_asyncJsonMutex);
        if (g_asyncJsonQueue.size() >= 64) g_asyncJsonQueue.pop_front();
        g_asyncJsonQueue.push_back(std::move(json));
    }
    PostMessageW(target, WM_APP_ASYNC_JSON, 0, 0);
}
FlowEngineHandle* g_engine = nullptr;
ICoreWebView2Controller* g_webviewController = nullptr;
ICoreWebView2* g_webview = nullptr;
std::string g_installDir;
std::string g_dataDir;
std::string g_userDir;
std::string g_syncDir;
WinAppearance g_appearance{};

void post_json(const std::string& utf8_json) {
    if (!g_webview) return;
    std::wstring w = utf8_to_wide(utf8_json);
    g_webview->PostWebMessageAsJson(w.c_str());
}

void send_toast(const std::string& msg, bool is_error = false) {
    std::ostringstream oss;
    oss << "{\"type\":\"toast\",\"message\":\"" << json_escape(msg)
        << "\",\"isError\":" << (is_error ? "true" : "false") << "}";
    post_json(oss.str());
}

std::string take_c_json(char* p, const char* fallback = "[]") {
    if (!p) return fallback;
    std::string s(p);
    flow_string_free(p);
    return s.empty() ? std::string(fallback) : s;
}

std::string config_to_json(const FlowConfigC& c) {
    std::ostringstream oss;
    oss << "{\"schema\":" << c.schema
        << ",\"fuzzyFlags\":" << c.fuzzy_flags
        << ",\"pageSize\":" << c.page_size
        << ",\"chineseMode\":" << (c.chinese_mode ? "true" : "false")
        << ",\"autoSpace\":" << (c.auto_space ? "true" : "false")
        << ",\"smartPunctuation\":" << (c.smart_punctuation ? "true" : "false")
        << ",\"autoPairQuotes\":" << (c.auto_pair_quotes ? "true" : "false")
        << ",\"englishMixed\":" << (c.english_mixed ? "true" : "false")
        << ",\"emojiSuggestions\":" << (c.emoji_suggestions ? "true" : "false")
        << ",\"typoCorrection\":" << (c.typo_correction ? "true" : "false")
        << ",\"bracketSelect\":" << (c.bracket_select ? "true" : "false")
        << ",\"shiftMode\":" << c.shift_mode
        << ",\"clipboardEnabled\":" << (c.clipboard_enabled ? "true" : "false")
        << ",\"rerankerEnabled\":" << (c.reranker_enabled ? "true" : "false")
        << ",\"nextWordPrediction\":" << (c.next_word_prediction ? "true" : "false")
        << ",\"escAutoEnglish\":" << (c.esc_auto_english ? "true" : "false")
        << ",\"auxCodeEnabled\":" << (c.aux_code_enabled ? "true" : "false")
        << ",\"commaPeriodPaging\":" << (c.comma_period_paging ? "true" : "false")
        << ",\"chinesePunctuation\":" << (c.chinese_punctuation ? "true" : "false")
        << ",\"traditionalChinese\":" << (c.traditional_chinese ? "true" : "false")
        << "}";
    return oss.str();
}

std::string storage_mode_label() {
    if (!flowwin::get_custom_data_dir_reg().empty()) return "自定义数据目录";
    if (flowwin::is_portable_mode(nullptr)) return "便携模式（随程序目录）";
    return "默认 AppData 目录";
}

std::string detect_onedrive_sync_dir() {
    for (const wchar_t* env : {L"OneDriveConsumer", L"OneDriveCommercial", L"OneDrive"}) {
        wchar_t buf[MAX_PATH] = {};
        DWORD n = GetEnvironmentVariableW(env, buf, MAX_PATH);
        if (n > 0 && n < MAX_PATH) {
            return wide_to_utf8(buf) + "\\FlowIME-Sync";
        }
    }
    return "";
}

std::string detect_icloud_sync_dir() {
    namespace fs = std::filesystem;
    wchar_t buf[MAX_PATH] = {};
    DWORD n = GetEnvironmentVariableW(L"USERPROFILE", buf, MAX_PATH);
    if (n == 0 || n >= MAX_PATH) return "";
    const fs::path home(buf);
    std::error_code ec;
    for (const wchar_t* sub : {L"iCloudDrive", L"iCloud Drive"}) {
        fs::path root = home / sub;
        if (fs::is_directory(root, ec) && !ec) {
            return wide_to_utf8((root / L"FlowIME-Sync").wstring());
        }
        ec.clear();
    }
    return "";
}

bool is_wow64_tsf_registered() {
    DWORD bytes = 0;
    return RegGetValueW(
        HKEY_LOCAL_MACHINE,
        L"SOFTWARE\\WOW6432Node\\Classes\\CLSID\\{B8E5F412-9C7A-4D81-A342-61E9F4D8C101}\\InprocServer32",
        nullptr, RRF_RT_REG_SZ, nullptr, nullptr, &bytes) == ERROR_SUCCESS && bytes > sizeof(wchar_t);
}

bool is_wow64_dll_present() {
    std::error_code ec;
    return std::filesystem::exists(utf8_to_fs_path(g_installDir + "\\x86\\FlowIMETSF.dll"), ec);
}

std::string list_running_apps_json() {
    std::set<std::string> apps;
    struct Ctx { std::set<std::string>* out; };
    Ctx ctx{&apps};
    EnumWindows([](HWND hwnd, LPARAM lp) -> BOOL {
        if (!IsWindowVisible(hwnd) || GetWindowTextLengthW(hwnd) == 0) return TRUE;
        DWORD pid = 0;
        GetWindowThreadProcessId(hwnd, &pid);
        if (!pid) return TRUE;
        HANDLE proc = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
        if (!proc) return TRUE;
        wchar_t path[MAX_PATH] = {};
        DWORD sz = MAX_PATH;
        if (QueryFullProcessImageNameW(proc, 0, path, &sz) && sz > 0) {
            std::string name = wide_to_utf8(std::filesystem::path(path).filename().wstring());
            for (char& ch : name) {
                if (ch >= 'A' && ch <= 'Z') ch = static_cast<char>(ch - 'A' + 'a');
            }
            if (!name.empty() && name != "flowimesettings.exe" && name != "explorer.exe" &&
                name != "applicationframehost.exe" && name != "textinputhost.exe") {
                reinterpret_cast<Ctx*>(lp)->out->insert(std::move(name));
            }
        }
        CloseHandle(proc);
        return TRUE;
    }, reinterpret_cast<LPARAM>(&ctx));

    std::ostringstream oss;
    oss << "[";
    bool first = true;
    for (const auto& name : apps) {
        if (!first) oss << ",";
        first = false;
        oss << "\"" << json_escape(name) << "\"";
    }
    oss << "]";
    return oss.str();
}

void push_full_state(const std::string& user_word_query = "") {
    if (!g_engine) return;
    FlowConfigC cfg = flow_engine_get_config(g_engine);
    std::string syncCfgJson = take_c_json(flow_engine_get_sync_config_json(g_engine), "{\"syncDir\":\"\",\"autoSyncEnabled\":false,\"intervalMinutes\":5}");
    std::string activeCtxJson = take_c_json(flow_engine_get_active_context_json(g_engine), "{\"domain\":\"general\",\"label\":\"通用语境\",\"packBoost\":0,\"boostEnglishMixed\":false,\"enabled\":true}");
    std::string aiCfgJson = "{\"enabled\":false,\"provider\":\"ollama\",\"endpoint\":\"http://127.0.0.1:11434/api/chat\",\"model\":\"qwen2.5:7b\",\"apiKey\":\"\"}";
    {
        std::ifstream aifs(utf8_to_fs_path(g_userDir + "\\ai_config.json"), std::ios::binary);
        if (aifs.is_open()) {
            std::ostringstream ss;
            ss << aifs.rdbuf();
            if (!ss.str().empty()) aiCfgJson = ss.str();
        }
    }
    JsonVal sc;
    JsonParser scp(syncCfgJson);
    if (scp.parse(sc)) {
        std::string savedDir = sc.str("syncDir");
        if (!savedDir.empty()) g_syncDir = savedDir;
    }
    std::string oneDriveDir = detect_onedrive_sync_dir();
    std::string iCloudDir = detect_icloud_sync_dir();
    std::string stats = take_c_json(flow_engine_get_stats_json(g_engine), "{}");
    std::string typing = take_c_json(flow_engine_get_typing_stats_json(g_engine), "{}");
    std::string packs = take_c_json(flow_engine_list_packs_json(g_engine), "[]");
    std::string userWords = take_c_json(flow_engine_search_user_words_json(g_engine, user_word_query.c_str(), 200), "[]");
    std::string blocked = take_c_json(flow_engine_list_blocked_words_json(g_engine), "[]");
    std::string snippets = take_c_json(flow_engine_list_snippets_json(g_engine), "[]");
    std::string appRules = take_c_json(flow_engine_list_app_modes_json(g_engine), "[]");

    std::ostringstream oss;
    oss << "{\"type\":\"fullState\""
        << ",\"config\":" << config_to_json(cfg)
        << ",\"syncConfig\":" << syncCfgJson
        << ",\"activeContext\":" << activeCtxJson
        << ",\"aiConfig\":" << aiCfgJson
        << ",\"oneDriveSyncDir\":\"" << json_escape(oneDriveDir) << "\""
        << ",\"iCloudSyncDir\":\"" << json_escape(iCloudDir) << "\""
        << ",\"wow64\":{\"available\":" << (is_wow64_dll_present() ? "true" : "false")
        << ",\"registered\":" << (is_wow64_tsf_registered() ? "true" : "false") << "}"
        << ",\"runningApps\":" << list_running_apps_json()
        << ",\"appearance\":" << flowwin::appearance_to_json(g_appearance)
        << ",\"paths\":{\"installDir\":\"" << json_escape(g_installDir)
        << "\",\"userDir\":\"" << json_escape(g_userDir)
        << "\",\"syncDir\":\"" << json_escape(g_syncDir)
        << "\",\"mode\":\"" << json_escape(storage_mode_label()) << "\"}"
        << ",\"stats\":" << stats
        << ",\"typingStats\":" << typing
        << ",\"packs\":" << packs
        << ",\"userWords\":" << userWords
        << ",\"blockedWords\":" << blocked
        << ",\"snippets\":" << snippets
        << ",\"appRules\":" << appRules
        << "}";
    post_json(oss.str());
}

bool migrate_user_data_dir(const std::string& old_dir, const std::string& new_dir, std::string& error) {
    namespace fs = std::filesystem;
    const auto src = utf8_to_fs_path(old_dir);
    const auto dst = utf8_to_fs_path(new_dir);
    if (!src.is_absolute() || !dst.is_absolute()) {
        error = "数据目录必须是绝对路径";
        return false;
    }
    std::error_code ec;
    fs::create_directories(dst, ec);
    if (!ec && fs::equivalent(src, dst, ec)) return true;
    if (ec) { error = ec.message(); return false; }

    const auto probe = flowime::temporary_sibling(dst / L".flowime_write_test");
    std::ofstream out(probe, std::ios::binary);
    out << "ok";
    out.close();
    fs::remove(probe, ec);
    if (!out || ec) { error = "目标目录不可写"; return false; }

    constexpr const wchar_t* dirs[] = {L"packs", L"sync", L"backups"};
    auto overlaps = [&](const fs::path& tree, const fs::path& other) {
        if (!fs::exists(tree, ec) || ec) return false;
        for (auto ancestor = other; !ancestor.empty(); ancestor = ancestor.parent_path()) {
            if (fs::equivalent(tree, ancestor, ec)) return true;
            if (ec || ancestor == ancestor.parent_path()) break;
        }
        return false;
    };
    for (const auto* name : dirs) {
        if (overlaps(src / name, dst) || overlaps(dst / name, src) || ec) {
            error = "源目录和目标目录的子目录重叠";
            return false;
        }
    }

    for (const auto* name : {L"config.ini", L"appearance.ini"}) {
        if (fs::exists(src / name, ec)) {
            fs::copy_file(src / name, dst / name, fs::copy_options::overwrite_existing, ec);
        }
        if (ec) { error = ec.message(); return false; }
    }
    for (const auto* name : dirs) {
        if (fs::exists(src / name, ec)) {
            fs::copy(src / name, dst / name, fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
        }
        if (ec) { error = ec.message(); return false; }
    }

    const auto source_db = src / L"user.db";
    if (!fs::exists(source_db, ec)) {
        if (ec) error = ec.message();
        return !ec;
    }
    const auto destination_db = dst / L"user.db";
    if (fs::exists(destination_db, ec) && fs::equivalent(source_db, destination_db, ec)) {
        error = "源目录和目标目录指向同一个词库文件";
        return false;
    }
    if (ec) { error = ec.message(); return false; }
    if (flow_database_backup(flowwin::fs_path_to_utf8(source_db).c_str(),
                             flowwin::fs_path_to_utf8(destination_db).c_str())) return true;
    error = "无法创建用户词库快照";
    return false;
}

void reinit_engine_for_current_dir() {
    if (g_engine) {
        flow_engine_flush(g_engine);
        flow_engine_destroy(g_engine);
        g_engine = nullptr;
    }
    g_userDir = flowwin::get_user_data_dir(nullptr);
    g_syncDir = g_userDir + "\\sync";
    g_engine = flow_engine_create(g_dataDir.c_str(), g_userDir.c_str());
    g_appearance = flowwin::load_appearance(g_userDir);
}

bool pick_folder_dialog(HWND owner, const wchar_t* title, std::string& out_utf8) {
    IFileOpenDialog* dlg = nullptr;
    if (FAILED(CoCreateInstance(CLSID_FileOpenDialog, nullptr, CLSCTX_INPROC_SERVER, IID_PPV_ARGS(&dlg))) || !dlg) {
        return false;
    }
    DWORD opts = 0;
    dlg->GetOptions(&opts);
    dlg->SetOptions(opts | FOS_PICKFOLDERS | FOS_FORCEFILESYSTEM | FOS_PATHMUSTEXIST);
    if (title) dlg->SetTitle(title);

    bool ok = false;
    if (SUCCEEDED(dlg->Show(owner))) {
        IShellItem* item = nullptr;
        if (SUCCEEDED(dlg->GetResult(&item)) && item) {
            PWSTR pszPath = nullptr;
            if (SUCCEEDED(item->GetDisplayName(SIGDN_FILESYSPATH, &pszPath)) && pszPath) {
                out_utf8 = wide_to_utf8(pszPath);
                CoTaskMemFree(pszPath);
                ok = !out_utf8.empty();
            }
            item->Release();
        }
    }
    dlg->Release();
    return ok;
}

bool open_file_dialog(HWND owner, const wchar_t* filter, const wchar_t* title, std::string& out_utf8) {
    wchar_t buf[1024] = {};
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter;
    ofn.lpstrTitle = title;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = 1024;
    ofn.Flags = OFN_FILEMUSTEXIST | OFN_PATHMUSTEXIST | OFN_NOCHANGEDIR;
    if (!GetOpenFileNameW(&ofn)) return false;
    out_utf8 = wide_to_utf8(buf);
    return !out_utf8.empty();
}

bool save_file_dialog(HWND owner, const wchar_t* filter, const wchar_t* default_name, const wchar_t* def_ext, std::string& out_utf8) {
    wchar_t buf[1024] = {};
    if (default_name) wcsncpy_s(buf, default_name, _TRUNCATE);
    OPENFILENAMEW ofn{};
    ofn.lStructSize = sizeof(ofn);
    ofn.hwndOwner = owner;
    ofn.lpstrFilter = filter;
    ofn.lpstrFile = buf;
    ofn.nMaxFile = 1024;
    ofn.lpstrDefExt = def_ext;
    ofn.Flags = OFN_OVERWRITEPROMPT | OFN_NOCHANGEDIR;
    if (!GetSaveFileNameW(&ofn)) return false;
    out_utf8 = wide_to_utf8(buf);
    return !out_utf8.empty();
}

void send_playground_response(const FlowResponseC* resp, const std::string& committed = "") {
    std::ostringstream oss;
    oss << "{\"type\":\"playground\",\"commit\":\"" << json_escape(committed)
        << "\",\"preedit\":\"" << json_escape((resp && resp->preedit_display) ? resp->preedit_display : "")
        << "\",\"candidates\":[";
    if (resp && resp->candidates) {
        for (size_t i = 0; i < resp->candidate_count; ++i) {
            if (i > 0) oss << ",";
            oss << "\"" << json_escape(resp->candidates[i].text ? resp->candidates[i].text : "") << "\"";
        }
    }
    oss << "]}";
    post_json(oss.str());
}

void apply_appearance_from_json(const JsonVal& obj) {
    g_appearance.visual_style = std::clamp(obj.integer("visualStyle", g_appearance.visual_style), 0, 5);
    g_appearance.theme = std::clamp(obj.integer("theme", g_appearance.theme), 0, 5);
    g_appearance.use_custom_accent = obj.boolean("useCustomAccent", g_appearance.use_custom_accent);
    g_appearance.custom_r = std::clamp(obj.num("customR", g_appearance.custom_r), 0.0, 1.0);
    g_appearance.custom_g = std::clamp(obj.num("customG", g_appearance.custom_g), 0.0, 1.0);
    g_appearance.custom_b = std::clamp(obj.num("customB", g_appearance.custom_b), 0.0, 1.0);
    g_appearance.appearance_mode = std::clamp(obj.integer("appearanceMode", g_appearance.appearance_mode), 0, 2);
    g_appearance.layout = std::clamp(obj.integer("layout", g_appearance.layout), 0, 1);
    g_appearance.number_style = std::clamp(obj.integer("numberStyle", g_appearance.number_style), 0, 3);
    g_appearance.font_size = std::clamp(obj.num("fontSize", g_appearance.font_size), 12.0, 24.0);
    g_appearance.corner_radius = std::clamp(obj.num("cornerRadius", g_appearance.corner_radius), 4.0, 20.0);
    g_appearance.panel_opacity = std::clamp(obj.num("panelOpacity", g_appearance.panel_opacity), 0.65, 1.0);
    g_appearance.show_preedit_in_panel = obj.boolean("showPreeditInPanel", g_appearance.show_preedit_in_panel);
    flowwin::save_appearance(g_userDir, g_appearance);
}

void handle_web_message(const std::string& raw_json) {
    JsonVal root;
    JsonParser parser(raw_json);
    if (!parser.parse(root) || root.type != JsonVal::Type::Obj) return;

    std::string action = root.str("action");
    if (action == "init") {
        if (g_engine) flow_engine_reload_from_disk(g_engine);
        g_appearance = flowwin::load_appearance(g_userDir);
        push_full_state();
        return;
    }

    if (action == "setConfig") {
        if (!g_engine) return;
        const JsonVal* cj = root.get("config");
        if (!cj || cj->type != JsonVal::Type::Obj) return;
        FlowConfigC cfg = flow_engine_get_config(g_engine);
        cfg.schema = cj->u32("schema", cfg.schema);
        cfg.fuzzy_flags = cj->u32("fuzzyFlags", cfg.fuzzy_flags);
        cfg.page_size = std::clamp(cj->u32("pageSize", cfg.page_size), 3u, 9u);
        cfg.auto_space = cj->boolean("autoSpace", cfg.auto_space);
        cfg.smart_punctuation = cj->boolean("smartPunctuation", cfg.smart_punctuation);
        cfg.auto_pair_quotes = cj->boolean("autoPairQuotes", cfg.auto_pair_quotes);
        cfg.english_mixed = cj->boolean("englishMixed", cfg.english_mixed);
        cfg.emoji_suggestions = cj->boolean("emojiSuggestions", cfg.emoji_suggestions);
        cfg.typo_correction = cj->boolean("typoCorrection", cfg.typo_correction);
        cfg.bracket_select = cj->boolean("bracketSelect", cfg.bracket_select);
        cfg.shift_mode = cj->u32("shiftMode", cfg.shift_mode);
        cfg.reranker_enabled = cj->boolean("rerankerEnabled", cfg.reranker_enabled);
        cfg.next_word_prediction = cj->boolean("nextWordPrediction", cfg.next_word_prediction);
        cfg.esc_auto_english = cj->boolean("escAutoEnglish", cfg.esc_auto_english);
        cfg.aux_code_enabled = cj->boolean("auxCodeEnabled", cfg.aux_code_enabled);
        cfg.comma_period_paging = cj->boolean("commaPeriodPaging", cfg.comma_period_paging);
        cfg.chinese_punctuation = cj->boolean("chinesePunctuation", cfg.chinese_punctuation);
        cfg.traditional_chinese = cj->boolean("traditionalChinese", cfg.traditional_chinese);
        flow_engine_set_config(g_engine, cfg);
        flow_engine_flush(g_engine);
        return;
    }

    if (action == "setAppearance") {
        const JsonVal* aj = root.get("appearance");
        if (aj && aj->type == JsonVal::Type::Obj) {
            apply_appearance_from_json(*aj);
        }
        return;
    }

    if (action == "exportSkin") {
        std::string outPath;
        if (save_file_dialog(g_hwnd, L"FlowIME Skin (*.json)\0*.json\0All Files (*.*)\0*.*\0", L"flowime_skin.json", L"json", outPath)) {
            std::ofstream ofs(utf8_to_fs_path(outPath), std::ios::binary | std::ios::trunc);
            if (ofs.is_open()) {
                ofs << flowwin::appearance_to_json(g_appearance);
                send_toast("已导出皮肤配置：" + outPath);
            } else {
                send_toast("导出皮肤失败，请检查目录写权限", true);
            }
        }
        return;
    }

    if (action == "importSkin") {
        std::string inPath;
        if (open_file_dialog(g_hwnd, L"FlowIME Skin (*.json)\0*.json\0All Files (*.*)\0*.*\0", L"导入皮肤配置 (.json)", inPath)) {
            std::ifstream ifs(utf8_to_fs_path(inPath), std::ios::binary);
            std::ostringstream ss;
            ss << ifs.rdbuf();
            JsonVal skin;
            const std::string skin_json = ss.str();
        JsonParser sp(skin_json);
            if (sp.parse(skin) && skin.type == JsonVal::Type::Obj) {
                apply_appearance_from_json(skin);
                push_full_state();
                send_toast("已导入并应用皮肤配置");
            } else {
                send_toast("皮肤 JSON 格式无效", true);
            }
        }
        return;
    }

    if (action == "playgroundType") {
        if (!g_engine) return;
        std::string raw = root.str("text");
        FlowResponseC* r0 = flow_engine_reset(g_engine);
        flow_response_free(r0);
        const bool saved_mode = flow_engine_get_chinese_mode(g_engine);
        flow_engine_set_session_chinese_mode(g_engine, true);
        if (raw.empty()) {
            flow_engine_set_session_chinese_mode(g_engine, saved_mode);
            send_playground_response(nullptr);
            return;
        }
        FlowResponseC* last = nullptr;
        for (char c : raw) {
            if (last) flow_response_free(last);
            char s[2] = {c, 0};
            last = flow_engine_handle_key(g_engine, FLOW_KEY_CHAR, 0, s);
        }
        flow_engine_set_session_chinese_mode(g_engine, saved_mode);
        send_playground_response(last);
        if (last) flow_response_free(last);
        return;
    }

    if (action == "playgroundSelect") {
        if (!g_engine) return;
        size_t idx = static_cast<size_t>(std::max(0, root.integer("index", 0)));
        FlowResponseC* r = flow_engine_select_candidate(g_engine, idx);
        std::string committed = (r && r->commit_text) ? r->commit_text : "";
        send_playground_response(r, committed);
        if (r) flow_response_free(r);
        return;
    }

    if (action == "installBuiltinPack") {
        if (!g_engine) return;
        std::string file = root.str("file");
        std::string name = root.str("name");
        namespace fs = std::filesystem;
        std::error_code ec;
        const auto file_path = utf8_to_fs_path(file);
        if (file_path.empty() || file_path.has_root_path() || file_path.filename() != file_path ||
            file_path.extension() != L".txt" || file.find(':') != std::string::npos) return;
        fs::path p1 = utf8_to_fs_path(g_dataDir + "\\packs\\" + file);
        fs::path p2 = utf8_to_fs_path(g_installDir + "\\..\\..\\data\\packs\\" + file);
        fs::path target = fs::exists(p1, ec) ? p1 : p2;
        if (!fs::exists(target, ec)) {
            send_toast("未找到内置词包文件：" + file, true);
            return;
        }
        // Remember older packs and remove them after the replacement is installed.
        std::string packsJson = take_c_json(flow_engine_list_packs_json(g_engine), "[]");
        JsonVal arr;
        JsonParser pp(packsJson);
        FlowImportResultC* rep = flow_engine_import_lexicon(g_engine, flowwin::fs_path_to_utf8(target).c_str(), name.c_str(), true);
        if (rep) {
            if (rep->success) {
                bool removed = true;
                if (pp.parse(arr) && arr.type == JsonVal::Type::Arr) {
                    for (const auto& item : arr.arr) {
                        if (!item.boolean("isSystem", false) && item.str("name") == name) {
                            if (!flow_engine_remove_pack(g_engine, item.str("id").c_str())) removed = false;
                        }
                    }
                }
                flow_engine_flush(g_engine);
                push_full_state();
                if (removed) send_toast("已安装「" + name + "」：" + std::to_string(rep->imported_count) + " 条词条");
                else send_toast("新词包已安装，旧词包清理失败", true);
            } else {
                send_toast(std::string("安装失败：") + (rep->error_message ? rep->error_message : "未知错误"), true);
            }
            flow_import_result_free(rep);
        } else send_toast("安装词包失败", true);
        return;
    }

    if (action == "importPackDialog") {
        if (!g_engine) return;
        std::string p;
        if (open_file_dialog(g_hwnd, L"词库文件 (*.scel;*.yaml;*.txt;*.tsv)\0*.scel;*.yaml;*.txt;*.tsv\0All Files (*.*)\0*.*\0", L"导入词库文件", p)) {
            std::string stem = flowwin::fs_path_to_utf8(utf8_to_fs_path(p).stem());
            FlowImportResultC* rep = flow_engine_import_lexicon(g_engine, p.c_str(), stem.c_str(), true);
            if (rep) {
                if (rep->success) {
                    flow_engine_flush(g_engine);
                    push_full_state();
                    send_toast("导入成功：" + std::to_string(rep->imported_count) + " 条（自动注音 " + std::to_string(rep->auto_annotated_count) + " 条）");
                } else {
                    send_toast(std::string("导入失败：") + (rep->error_message ? rep->error_message : "未知错误"), true);
                }
                flow_import_result_free(rep);
            }
        }
        return;
    }

    if (action == "togglePack") {
        if (!g_engine) return;
        flow_engine_set_pack_enabled(g_engine, root.str("id").c_str(), root.boolean("enabled", true));
        flow_engine_flush(g_engine);
        push_full_state();
        return;
    }

    if (action == "removePack") {
        if (!g_engine) return;
        flow_engine_remove_pack(g_engine, root.str("id").c_str());
        flow_engine_flush(g_engine);
        push_full_state();
        send_toast("已删除词库包");
        return;
    }

    if (action == "searchUserWords") {
        if (!g_engine) return;
        std::string items = take_c_json(flow_engine_search_user_words_json(g_engine, root.str("query").c_str(), 200), "[]");
        post_json("{\"type\":\"userWords\",\"items\":" + items + "}");
        return;
    }

    if (action == "addUserWord") {
        if (!g_engine) return;
        bool ok = flow_engine_add_user_word(g_engine, root.str("word").c_str(), root.str("pinyin").c_str());
        if (ok) {
            flow_engine_flush(g_engine);
            push_full_state(root.str("query"));
            send_toast("已添加个人词：" + root.str("word"));
        } else {
            send_toast("添加失败：请填写有效的汉字或拼音", true);
        }
        return;
    }

    if (action == "pinUserWord") {
        if (!g_engine) return;
        flow_engine_set_user_word_pinned(g_engine, root.str("pinyin").c_str(), root.str("word").c_str(), root.boolean("pinned", true));
        flow_engine_flush(g_engine);
        push_full_state(root.str("query"));
        return;
    }

    if (action == "deleteUserWord") {
        if (!g_engine) return;
        flow_engine_delete_user_word(g_engine, root.str("pinyin").c_str(), root.str("word").c_str());
        flow_engine_flush(g_engine);
        push_full_state(root.str("query"));
        return;
    }

    if (action == "unblockWord") {
        if (!g_engine) return;
        flow_engine_unblock_word(g_engine, root.str("pinyin").c_str(), root.str("word").c_str());
        flow_engine_flush(g_engine);
        push_full_state();
        send_toast("已恢复词条：" + root.str("word"));
        return;
    }

    if (action == "pruneUserWords") {
        if (!g_engine) return;
        uint64_t n = flow_engine_prune_stale_user_words(g_engine, root.integer("days", 30));
        flow_engine_flush(g_engine);
        push_full_state();
        send_toast(n > 0 ? ("已清理 " + std::to_string(n) + " 条 30 天未用低频词") : "暂无需要清理的低频词");
        return;
    }

    if (action == "exportBackup") {
        if (!g_engine) return;
        std::string outPath;
        if (save_file_dialog(g_hwnd, L"JSON Backup (*.json)\0*.json\0All Files (*.*)\0*.*\0", L"flowime_user_backup.json", L"json", outPath)) {
            std::string json = take_c_json(flow_engine_export_backup_json(g_engine), "{}");
            std::ofstream ofs(utf8_to_fs_path(outPath), std::ios::binary | std::ios::trunc);
            if (ofs.is_open()) {
                ofs << json;
                send_toast("个人词库备份已导出至：" + outPath);
            } else {
                send_toast("导出失败，请检查目录写权限", true);
            }
        }
        return;
    }

    if (action == "upsertSnippet") {
        if (!g_engine) return;
        flow_engine_upsert_snippet(g_engine, root.str("code").c_str(), root.str("expansion").c_str(), root.boolean("isDynamic", false));
        flow_engine_flush(g_engine);
        push_full_state();
        send_toast("已保存短语：" + root.str("code"));
        return;
    }

    if (action == "deleteSnippet") {
        if (!g_engine) return;
        flow_engine_delete_snippet(g_engine, root.str("code").c_str(), root.str("expansion").c_str());
        flow_engine_flush(g_engine);
        push_full_state();
        return;
    }

    if (action == "setAppRule") {
        if (!g_engine) return;
        flow_engine_set_app_mode_rule(g_engine, root.str("bundleId").c_str(), root.boolean("chineseMode", false));
        flow_engine_flush(g_engine);
        push_full_state();
        send_toast("已保存应用规则：" + root.str("bundleId"));
        return;
    }

    if (action == "deleteAppRule") {
        if (!g_engine) return;
        flow_engine_delete_app_mode_rule(g_engine, root.str("bundleId").c_str());
        flow_engine_flush(g_engine);
        push_full_state();
        return;
    }

    if (action == "openFolder") {
        std::string target = root.str("target");
        std::string path = g_userDir;
        if (target == "install") path = g_installDir;
        else if (target == "packs") path = g_userDir + "\\packs";
        std::error_code ec;
        std::filesystem::create_directories(utf8_to_fs_path(path), ec);
        ShellExecuteW(g_hwnd, L"open", utf8_to_wide(path).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        return;
    }

    if (action == "openUrl") {
        std::string url = root.str("url");
        if (url.rfind("https://", 0) == 0) {
            ShellExecuteW(g_hwnd, L"open", utf8_to_wide(url).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
        }
        return;
    }

    if (action == "changeDataDir" || action == "resetDataDir") {
        const bool reset = action == "resetDataDir";
        std::string target;
        if (reset) target = flowwin::get_default_user_data_dir();
        else if (!pick_folder_dialog(g_hwnd, L"选择新的 FlowIME 用户数据目录", target)) return;
        if (!g_hwnd) return;
        if (g_engine && !flow_engine_flush_checked(g_engine)) {
            send_toast("无法保存当前用户词库", true);
            return;
        }
        std::string error;
        if (!migrate_user_data_dir(g_userDir, target, error)) {
            send_toast("迁移失败：" + error, true);
            return;
        }
        auto migrated = std::unique_ptr<FlowEngineHandle, decltype(&flow_engine_destroy)>(
            flow_engine_create(g_dataDir.c_str(), target.c_str()), flow_engine_destroy);
        if (!migrated) {
            send_toast("无法打开迁移后的数据目录：" + target, true);
            return;
        }
        if (!flowwin::set_custom_data_dir_reg(reset ? "" : target)) {
            send_toast("无法更新数据目录设置", true);
            return;
        }
        flow_engine_destroy(g_engine);
        g_engine = migrated.release();
        g_userDir = flowwin::get_user_data_dir();
        g_syncDir = g_userDir + "\\sync";
        g_appearance = flowwin::load_appearance(g_userDir);
        push_full_state();
        send_toast("已切换数据目录：" + g_userDir);
        return;
    }

    if (action == "pickSyncDir") {
        std::string picked;
        if (pick_folder_dialog(g_hwnd, L"选择 CRDT 多端同步目录（如 OneDrive / iCloud Drive / 坚果云目录）", picked)) {
            g_syncDir = picked;
            if (g_engine) {
                std::string scJson = take_c_json(flow_engine_get_sync_config_json(g_engine), "{}");
                JsonVal sc; JsonParser sp(scJson); sp.parse(sc);
                flow_engine_set_sync_config(g_engine, g_syncDir.c_str(), sc.boolean("autoSyncEnabled", false), sc.u32("intervalMinutes", 5));
            }
            push_full_state();
        }
        return;
    }

    if (action == "setSyncConfig") {
        if (!g_engine) return;
        std::string dir = root.str("syncDir", g_syncDir);
        bool enabled = root.boolean("autoSyncEnabled", false);
        uint32_t interval = std::clamp(root.u32("intervalMinutes", 5), 1u, 1440u);
        if (!dir.empty()) g_syncDir = dir;
        flow_engine_set_sync_config(g_engine, dir.c_str(), enabled, interval);
        push_full_state();
        return;
    }

    if (action == "setContextAdaptive") {
        if (!g_engine) return;
        flow_engine_set_context_adaptive(g_engine, root.boolean("enabled", true));
        flow_engine_flush(g_engine);
        push_full_state();
        return;
    }

    if (action == "saveAiConfig") {
        std::ostringstream oss;
        oss << "{\"enabled\":" << (root.boolean("enabled", false) ? "true" : "false")
            << ",\"provider\":\"" << json_escape(root.str("provider", "ollama"))
            << "\",\"endpoint\":\"" << json_escape(root.str("endpoint", "http://127.0.0.1:11434/api/chat"))
            << "\",\"model\":\"" << json_escape(root.str("model", "qwen2.5:7b"))
            << "\",\"apiKey\":\"" << json_escape(root.str("apiKey", "")) << "\"}";
        const auto path = utf8_to_fs_path(g_userDir + "\\ai_config.json");
        std::ofstream ofs(path, std::ios::binary | std::ios::trunc);
        if (ofs.is_open()) {
            ofs << oss.str();
            ofs.close();
            send_toast("AI 快捷增强配置已保存在本机（不参与多端同步）");
        }
        return;
    }

    if (action == "testAi") {
        const std::string endpoint = root.str("endpoint");
        const std::string model = root.str("model", "qwen2.5:7b");
        const std::string provider = root.str("provider", "ollama");
        const std::string apiKey = root.str("apiKey");
        HWND target = g_hwnd;
        std::thread([target, endpoint, model, provider, apiKey]() {
            std::wstring headers = L"Content-Type: application/json\r\n";
            if (provider == "openai" && !apiKey.empty()) {
                headers += L"Authorization: Bearer " + utf8_to_wide(apiKey) + L"\r\n";
            }
            const std::string req_body = "{\"model\":\"" + json_escape(model) +
                "\",\"stream\":false,\"messages\":[{\"role\":\"user\",\"content\":\"Reply OK\"}]}";
            int status = 0;
            std::string resp_body, err;
            const bool ok = winhttp_request(L"POST", endpoint, headers, req_body, status, resp_body, err) &&
                            status >= 200 && status < 300;
            if (!ok && err.empty()) err = "HTTP " + std::to_string(status);
            std::ostringstream oss;
            oss << "{\"type\":\"aiTestResult\",\"ok\":" << (ok ? "true" : "false")
                << ",\"status\":" << status
                << ",\"error\":\"" << json_escape(err) << "\"}";
            post_async_json(target, oss.str());
        }).detach();
        return;
    }

    if (action == "refreshRunningApps") {
        post_json("{\"type\":\"runningApps\",\"items\":" + list_running_apps_json() + "}");
        return;
    }

    if (action == "registerWow64") {
        const std::string x86_dll = g_installDir + "\\x86\\FlowIMETSF.dll";
        std::error_code ec;
        if (!std::filesystem::exists(utf8_to_fs_path(x86_dll), ec)) {
            send_toast("未找到 x86\\FlowIMETSF.dll，请先更新到 v0.20+ 完整版", true);
            return;
        }
        const std::wstring params = L"/s \"" + utf8_to_wide(x86_dll) + L"\"";
        HINSTANCE res = ShellExecuteW(g_hwnd, L"runas", L"C:\\Windows\\SysWOW64\\regsvr32.exe",
                                      params.c_str(), nullptr, SW_HIDE);
        if (reinterpret_cast<INT_PTR>(res) > 32) {
            send_toast("已请求管理员注册 32 位 WoW64 TSF 支持，请点击刷新确认状态");
        } else {
            send_toast("未完成 32 位注册（已取消或权限不足）", true);
        }
        return;
    }

    if (action == "checkUpdates") {
        HWND target = g_hwnd;
        std::thread([target]() {
            int status = 0;
            std::string resp_body, err;
            const bool net_ok = winhttp_request(
                L"GET",
                "https://api.github.com/repos/krintcal/FlowIME/releases/latest",
                L"Accept: application/vnd.github+json\r\n",
                "", status, resp_body, err);
            std::ostringstream oss;
            if (!net_ok || status != 200) {
                if (err.empty()) err = "HTTP " + std::to_string(status);
                oss << "{\"type\":\"updateResult\",\"ok\":false,\"error\":\"" << json_escape(err) << "\"}";
            } else {
                JsonVal rel;
                JsonParser rp(resp_body);
                if (rp.parse(rel) && rel.type == JsonVal::Type::Obj) {
                    const std::string tag = rel.str("tag_name");
                    const std::string html_url = rel.str("html_url", "https://github.com/krintcal/FlowIME/releases");
                    std::string setup_url = html_url;
                    if (const auto* assets = rel.get("assets"); assets && assets->type == JsonVal::Type::Arr) {
                        for (const auto& a : assets->arr) {
                            const std::string aname = a.str("name");
                            if (aname.find("Windows-x64-Setup.exe") != std::string::npos) {
                                const std::string dl = a.str("browser_download_url");
                                if (!dl.empty()) { setup_url = dl; break; }
                            }
                        }
                    }
                    const bool newer = !tag.empty() && is_semver_newer(tag, kCurrentVersion);
                    oss << "{\"type\":\"updateResult\",\"ok\":true,\"hasUpdate\":" << (newer ? "true" : "false")
                        << ",\"latestTag\":\"" << json_escape(tag)
                        << "\",\"current\":\"v" << kCurrentVersion
                        << "\",\"downloadUrl\":\"" << json_escape(setup_url)
                        << "\",\"url\":\"" << json_escape(html_url) << "\"}";
                } else {
                    oss << "{\"type\":\"updateResult\",\"ok\":false,\"error\":\"解析版本信息失败\"}";
                }
            }
            post_async_json(target, oss.str());
        }).detach();
        return;
    }

    if (action == "syncAppearance") {
        namespace fs = std::filesystem;
        std::string dir = root.str("syncDir", g_syncDir);
        if (dir.empty()) {
            send_toast("请先绑定同步目录（如 iCloud Drive 或 OneDrive）", true);
            return;
        }
        std::error_code ec;
        const fs::path sync_root = utf8_to_fs_path(dir);
        fs::create_directories(sync_root, ec);
        const fs::path cloud_file = sync_root / L"flowime_appearance.json";
        const std::string local_ini = g_userDir + "\\appearance.ini";
        const uint64_t cloud_mtime = flowwin::get_file_mtime_u64(flowwin::fs_path_to_utf8(cloud_file));
        const uint64_t local_mtime = flowwin::get_file_mtime_u64(local_ini);

        if (cloud_mtime > local_mtime) {
            std::ifstream ifs(cloud_file, std::ios::binary);
            if (ifs.is_open()) {
                std::ostringstream ss;
                ss << ifs.rdbuf();
                if (!ifs.bad()) {
                    const std::string json = ss.str();
                    JsonVal skin;
                    JsonParser sp(json);
                    if (sp.parse(skin) && skin.type == JsonVal::Type::Obj) {
                        apply_appearance_from_json(skin);
                        push_full_state();
                        send_toast("已从同步目录拉取最新外观皮肤");
                        return;
                    }
                }
            }
            send_toast("云端外观皮肤较新但读取或解析失败，已中止同步以防覆盖", true);
            return;
        }
        const fs::path tmp_file = sync_root / L"flowime_appearance.json.tmp";
        std::ofstream ofs(tmp_file, std::ios::binary | std::ios::trunc);
        if (ofs.is_open()) {
            ofs << flowwin::appearance_to_json(g_appearance);
            ofs.flush();
            const bool write_ok = !ofs.fail();
            ofs.close();
            if (write_ok && !ofs.fail() &&
                MoveFileExW(tmp_file.c_str(), cloud_file.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH)) {
                send_toast("已将当前外观皮肤推送至同步目录");
                return;
            }
            fs::remove(tmp_file, ec);
        }
        send_toast("外观同步失败，请检查同步目录权限或磁盘空间", true);
        return;
    }

    if (action == "bindICloud") {
        if (!g_engine) return;
        std::string ic = detect_icloud_sync_dir();
        if (ic.empty()) {
            send_toast("未检测到本机 iCloud Drive，请先在 Microsoft Store 安装「iCloud」并开启云盘，或点「选择…」手动指定", true);
            return;
        }
        g_syncDir = ic;
        flow_engine_set_sync_config(g_engine, g_syncDir.c_str(), true, 5);
        std::string repJson = take_c_json(flow_engine_sync_directory_json(g_engine, g_syncDir.c_str()), "{}");
        JsonVal rep; JsonParser rp(repJson);
        push_full_state();
        if (rp.parse(rep) && rep.boolean("success", false)) {
            send_toast("已绑定 iCloud Drive 并开启静默同步（合并 " + std::to_string(rep.integer("importedOps")) + " 条）");
        } else {
            send_toast("已绑定 iCloud Drive 目录，但首次同步失败：" + rep.str("message", ""), true);
        }
        return;
    }

    if (action == "bindOneDrive") {
        if (!g_engine) return;
        std::string od = detect_onedrive_sync_dir();
        if (od.empty()) {
            send_toast("未检测到本机 OneDrive 目录，请点击「选择…」手动指定", true);
            return;
        }
        g_syncDir = od;
        flow_engine_set_sync_config(g_engine, g_syncDir.c_str(), true, 5);
        std::string repJson = take_c_json(flow_engine_sync_directory_json(g_engine, g_syncDir.c_str()), "{}");
        JsonVal rep; JsonParser rp(repJson);
        push_full_state();
        if (rp.parse(rep) && rep.boolean("success", false)) {
            send_toast("已绑定 OneDrive 并开启静默同步（合并 " + std::to_string(rep.integer("importedOps")) + " 条）");
        } else {
            send_toast("已绑定 OneDrive 目录，但首次同步失败：" + rep.str("message", ""), true);
        }
        return;
    }

    if (action == "runSync") {
        if (!g_engine) return;
        std::string dir = root.str("syncDir", g_syncDir);
        if (dir.empty()) dir = g_userDir + "\\sync";
        g_syncDir = dir;
        std::string scJson = take_c_json(flow_engine_get_sync_config_json(g_engine), "{}");
        JsonVal sc; JsonParser sp(scJson); sp.parse(sc);
        flow_engine_set_sync_config(g_engine, g_syncDir.c_str(), sc.boolean("autoSyncEnabled", false), sc.u32("intervalMinutes", 5));
        std::string repJson = take_c_json(flow_engine_sync_directory_json(g_engine, dir.c_str()), "{}");
        JsonVal rep;
        JsonParser rp(repJson);
        if (rp.parse(rep) && rep.boolean("success", false)) {
            push_full_state();
            send_toast("同步完成：导出 " + std::to_string(rep.integer("exportedOps")) +
                       " 条，合并 " + std::to_string(rep.integer("importedOps")) + " 条");
        } else {
            send_toast("同步失败：" + rep.str("message", "请检查目录权限"), true);
        }
        return;
    }

    if (action == "winDrag") {
        ReleaseCapture();
        SendMessageW(g_hwnd, WM_NCLBUTTONDOWN, HTCAPTION, 0);
        return;
    }

    if (action == "winMinimize") {
        ShowWindow(g_hwnd, SW_MINIMIZE);
        return;
    }

    if (action == "winMaximize") {
        ShowWindow(g_hwnd, IsZoomed(g_hwnd) ? SW_RESTORE : SW_MAXIMIZE);
        return;
    }

    if (action == "winClose") {
        PostMessageW(g_hwnd, WM_CLOSE, 0, 0);
        return;
    }

    if (action == "resetTypingStats") {
        if (!g_engine) return;
        flow_engine_reset_typing_stats(g_engine);
        flow_engine_flush(g_engine);
        push_full_state();
        send_toast("打字统计已清零");
        return;
    }
}

// ---------- Minimal COM Handlers for Edge WebView2 (zero WRL dependency) ----------
using Microsoft::WRL::Callback;
using Microsoft::WRL::ComPtr;

bool trusted_url(LPCWSTR url) {
    return url && std::wstring_view(url) == kSettingsUrl;
}

HRESULT configure_webview(HWND owner, ICoreWebView2Environment* env, ICoreWebView2Controller* controller) {
    ComPtr<ICoreWebView2> view;
    HRESULT hr = controller->get_CoreWebView2(view.GetAddressOf());
    if (FAILED(hr) || !view) return FAILED(hr) ? hr : E_FAIL;

    ComPtr<ICoreWebView2Controller2> background;
    if (SUCCEEDED(controller->QueryInterface(IID_PPV_ARGS(background.GetAddressOf())))) {
        bool dark = flowwin::is_windows_dark_theme();
        background->put_DefaultBackgroundColor(dark ? COREWEBVIEW2_COLOR{255, 21, 22, 24}
                                                     : COREWEBVIEW2_COLOR{255, 246, 247, 249});
    }
    ComPtr<ICoreWebView2Controller4> drop;
    if (SUCCEEDED(controller->QueryInterface(IID_PPV_ARGS(drop.GetAddressOf())))) {
        hr = drop->put_AllowExternalDrop(FALSE);
        if (FAILED(hr)) return hr;
    }

    ComPtr<ICoreWebView2Settings> settings;
    hr = view->get_Settings(settings.GetAddressOf());
    if (FAILED(hr) || !settings) return FAILED(hr) ? hr : E_FAIL;
    settings->put_AreDefaultContextMenusEnabled(FALSE);
    settings->put_AreDevToolsEnabled(FALSE);
    settings->put_IsStatusBarEnabled(FALSE);
    settings->put_IsZoomControlEnabled(FALSE);

    EventRegistrationToken token{};
    auto navigation = Callback<ICoreWebView2NavigationStartingEventHandler>(
        [owner](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
            LPWSTR uri = nullptr;
            const bool allowed = g_hwnd == owner && SUCCEEDED(args->get_Uri(&uri)) && trusted_url(uri);
            CoTaskMemFree(uri);
            return allowed ? S_OK : args->put_Cancel(TRUE);
        });
    auto frames = Callback<ICoreWebView2NavigationStartingEventHandler>(
        [](ICoreWebView2*, ICoreWebView2NavigationStartingEventArgs* args) -> HRESULT {
            return args->put_Cancel(TRUE);
        });
    auto windows = Callback<ICoreWebView2NewWindowRequestedEventHandler>(
        [](ICoreWebView2*, ICoreWebView2NewWindowRequestedEventArgs* args) -> HRESULT {
            return args->put_Handled(TRUE);
        });
    if (!navigation || !frames || !windows) return E_OUTOFMEMORY;
    if (FAILED(hr = view->add_NavigationStarting(navigation.Get(), &token)) ||
        FAILED(hr = view->add_FrameNavigationStarting(frames.Get(), &token)) ||
        FAILED(hr = view->add_NewWindowRequested(windows.Get(), &token))) return hr;

    ComPtr<ICoreWebView2_18> external;
    if (SUCCEEDED(view.As(&external))) {
        auto schemes = Callback<ICoreWebView2LaunchingExternalUriSchemeEventHandler>(
            [](ICoreWebView2*, ICoreWebView2LaunchingExternalUriSchemeEventArgs* args) -> HRESULT {
                return args->put_Cancel(TRUE);
            });
        if (!schemes) return E_OUTOFMEMORY;
        hr = external->add_LaunchingExternalUriScheme(schemes.Get(), &token);
        if (FAILED(hr)) return hr;
    }

    auto resources = Callback<ICoreWebView2WebResourceRequestedEventHandler>(
        [environment = ComPtr<ICoreWebView2Environment>(env)](
            ICoreWebView2*, ICoreWebView2WebResourceRequestedEventArgs* args) -> HRESULT {
            ComPtr<ICoreWebView2WebResourceRequest> request;
            LPWSTR uri = nullptr;
            if (SUCCEEDED(args->get_Request(request.GetAddressOf())) && request) request->get_Uri(&uri);
            const bool embedded = trusted_url(uri);
            CoTaskMemFree(uri);

            ComPtr<IStream> stream;
            if (embedded) {
                const auto html = flowwin::get_embedded_settings_html();
                stream.Attach(SHCreateMemStream(reinterpret_cast<const BYTE*>(html.data()),
                                                static_cast<UINT>(html.size())));
            }
            ComPtr<ICoreWebView2WebResourceResponse> response;
            const bool ok = embedded && stream;
            HRESULT result = environment->CreateWebResourceResponse(
                stream.Get(), ok ? 200 : 403, ok ? L"OK" : L"Forbidden",
                L"Content-Type: text/html; charset=utf-8\r\n"
                L"Content-Security-Policy: default-src 'none'; script-src 'unsafe-inline'; "
                L"style-src 'unsafe-inline'; img-src data:; base-uri 'none'; form-action 'none'\r\n",
                response.GetAddressOf());
            return SUCCEEDED(result) ? args->put_Response(response.Get()) : result;
        });
    auto messages = Callback<ICoreWebView2WebMessageReceivedEventHandler>(
        [owner](ICoreWebView2* sender, ICoreWebView2WebMessageReceivedEventArgs* args) -> HRESULT {
            if (!g_hwnd || g_hwnd != owner || sender != g_webview) return S_OK;
            LPWSTR source = nullptr;
            const bool allowed = SUCCEEDED(args->get_Source(&source)) && trusted_url(source);
            CoTaskMemFree(source);
            if (!allowed) return S_OK;
            LPWSTR raw = nullptr;
            const HRESULT result = args->get_WebMessageAsJson(&raw);
            std::unique_ptr<wchar_t, decltype(&CoTaskMemFree)> text(raw, CoTaskMemFree);
            if (SUCCEEDED(result) && raw) {
                try { handle_web_message(wide_to_utf8(raw)); }
                catch (...) { return E_FAIL; }
            }
            return S_OK;
        });
    if (!resources || !messages) return E_OUTOFMEMORY;
    if (FAILED(hr = view->AddWebResourceRequestedFilter(L"*", COREWEBVIEW2_WEB_RESOURCE_CONTEXT_ALL)) ||
        FAILED(hr = view->add_WebResourceRequested(resources.Get(), &token)) ||
        FAILED(hr = view->add_WebMessageReceived(messages.Get(), &token))) return hr;

    RECT bounds{};
    GetClientRect(owner, &bounds);
    if (FAILED(hr = controller->put_Bounds(bounds)) || FAILED(hr = view->Navigate(kSettingsUrl))) return hr;
    g_webview = view.Detach();
    g_webviewController = controller;
    controller->AddRef();
    return S_OK;
}

void start_webview(HWND owner) {
    auto failure = [owner] {
        if (g_hwnd == owner) {
            MessageBoxW(owner, L"无法初始化 FlowIME 设置。请确认已安装 Microsoft Edge WebView2 Runtime。",
                        L"FlowIME", MB_ICONERROR);
        }
    };
    auto environment = Callback<ICoreWebView2CreateCoreWebView2EnvironmentCompletedHandler>(
        [owner, failure](HRESULT hr, ICoreWebView2Environment* env) -> HRESULT {
            if (g_hwnd != owner) return S_OK;
            if (FAILED(hr) || !env) { failure(); return S_OK; }
            auto completed = Callback<ICoreWebView2CreateCoreWebView2ControllerCompletedHandler>(
                [owner, failure, environment = ComPtr<ICoreWebView2Environment>(env)](
                    HRESULT status, ICoreWebView2Controller* controller) -> HRESULT {
                    if (g_hwnd != owner) {
                        if (controller) controller->Close();
                        return S_OK;
                    }
                    if (FAILED(status) || !controller || FAILED(configure_webview(owner, environment.Get(), controller))) {
                        if (controller) controller->Close();
                        failure();
                    }
                    return S_OK;
                });
            if (!completed || FAILED(env->CreateCoreWebView2Controller(owner, completed.Get()))) failure();
            return S_OK;
        });
    // Keep throwaway WebView2 browser cache outside user_data so backups/migrations stay tiny (~1-5 MB)
    std::wstring cache;
    wchar_t tmp_buf[MAX_PATH] = {};
    if (GetTempPathW(MAX_PATH, tmp_buf) > 0) {
        cache = std::wstring(tmp_buf) + L"FlowIME_WebView2";
    } else {
        cache = utf8_to_wide(g_userDir + "\\webview2_cache");
    }
    if (!environment || FAILED(CreateCoreWebView2EnvironmentWithOptions(
            nullptr, cache.c_str(), nullptr, environment.Get()))) failure();
}

LRESULT CALLBACK MainWndProc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    if (g_taskbar_created && msg == g_taskbar_created) {
        g_trayAdded = Shell_NotifyIconW(NIM_ADD, &g_nid) != FALSE;
        return 0;
    }
    switch (msg) {
        case WM_NCCALCSIZE: {
            if (wp == TRUE) {
                auto* params = reinterpret_cast<NCCALCSIZE_PARAMS*>(lp);
                const LONG origTop = params->rgrc[0].top;
                DefWindowProcW(hwnd, msg, wp, lp);
                if (IsZoomed(hwnd)) {
                    int by = GetSystemMetrics(SM_CYSIZEFRAME) + GetSystemMetrics(SM_CXPADDEDBORDER);
                    params->rgrc[0].top = origTop + by;
                } else {
                    params->rgrc[0].top = origTop;
                }
                return 0;
            }
            break;
        }
        case WM_SIZE:
            if (g_webviewController) {
                RECT rc{};
                GetClientRect(hwnd, &rc);
                g_webviewController->put_Bounds(rc);
            }
            if (g_webview) {
                post_json(std::string("{\"type\":\"winState\",\"maximized\":") + (IsZoomed(hwnd) ? "true}" : "false}"));
            }
            return 0;
        case WM_GETMINMAXINFO: {
            auto* mmi = reinterpret_cast<MINMAXINFO*>(lp);
            mmi->ptMinTrackSize.x = 860;
            mmi->ptMinTrackSize.y = 580;
            return 0;
        }
        case WM_TRAYICON: {
            if (lp == WM_LBUTTONDBLCLK || lp == WM_LBUTTONUP) {
                ShowWindow(hwnd, SW_RESTORE);
                SetForegroundWindow(hwnd);
            } else if (lp == WM_RBUTTONUP) {
                HMENU menu = CreatePopupMenu();
                if (!menu) return 0;
                AppendMenuW(menu, MF_STRING, 1, L"打开 FlowIME 设置");
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING, 2, L"切换中文 / 英文标点");
                AppendMenuW(menu, MF_STRING, 3, L"切换简体 / 繁体输出");
                AppendMenuW(menu, MF_STRING, 4, L"打开用户数据目录");
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
                AppendMenuW(menu, MF_STRING, 5, L"退出 FlowIME 设置");
                POINT pt{};
                GetCursorPos(&pt);
                SetForegroundWindow(hwnd);
                UINT cmd = TrackPopupMenuEx(menu, TPM_RETURNCMD | TPM_NONOTIFY | TPM_RIGHTBUTTON, pt.x, pt.y, hwnd, nullptr);
                DestroyMenu(menu);
                if (cmd == 1) {
                    ShowWindow(hwnd, SW_RESTORE);
                    SetForegroundWindow(hwnd);
                } else if (cmd == 2 && g_engine) {
                    FlowConfigC cfg = flow_engine_get_config(g_engine);
                    cfg.chinese_punctuation = !cfg.chinese_punctuation;
                    flow_engine_set_config(g_engine, cfg);
                    flow_engine_flush(g_engine);
                    push_full_state();
                } else if (cmd == 3 && g_engine) {
                    FlowConfigC cfg = flow_engine_get_config(g_engine);
                    cfg.traditional_chinese = !cfg.traditional_chinese;
                    flow_engine_set_config(g_engine, cfg);
                    flow_engine_flush(g_engine);
                    push_full_state();
                } else if (cmd == 4) {
                    ShellExecuteW(hwnd, L"open", utf8_to_wide(g_userDir).c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                } else if (cmd == 5) {
                    PostMessageW(hwnd, WM_CLOSE, 0, 0);
                }
            }
            return 0;
        }
        case WM_APP_ASYNC_JSON: {
            std::deque<std::string> pending;
            {
                std::lock_guard<std::mutex> lock(g_asyncJsonMutex);
                pending.swap(g_asyncJsonQueue);
            }
            if (g_webview) {
                for (const auto& payload : pending) post_json(payload);
            }
            return 0;
        }
        case WM_DESTROY:
            g_windowAlive.store(false);
            {
                std::lock_guard<std::mutex> lock(g_asyncJsonMutex);
                g_asyncJsonQueue.clear();
            }
            g_hwnd = nullptr;
            if (g_trayAdded) { Shell_NotifyIconW(NIM_DELETE, &g_nid); g_trayAdded = false; }
            if (g_webview) { g_webview->Release(); g_webview = nullptr; }
            if (g_webviewController) { g_webviewController->Close(); g_webviewController->Release(); g_webviewController = nullptr; }
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

} // namespace

int WINAPI wWinMain(HINSTANCE hInst, HINSTANCE, PWSTR, int nCmdShow) {
    SetProcessDpiAwarenessContext(DPI_AWARENESS_CONTEXT_PER_MONITOR_AWARE_V2);
    if (FAILED(CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED))) return 1;

    g_installDir = flowwin::get_module_dir(nullptr);
    g_dataDir = g_installDir + "\\data";
    reinit_engine_for_current_dir();

    HICON hIconBig = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(101), IMAGE_ICON, 48, 48, LR_DEFAULTCOLOR));
    HICON hIconSm = static_cast<HICON>(LoadImageW(hInst, MAKEINTRESOURCEW(101), IMAGE_ICON, 16, 16, LR_DEFAULTCOLOR));
    const bool dark = flowwin::is_windows_dark_theme();
    WNDCLASSEXW wc{};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = MainWndProc;
    wc.hInstance = hInst;
    wc.hIcon = hIconBig ? hIconBig : LoadIconW(hInst, MAKEINTRESOURCEW(101));
    wc.hIconSm = hIconSm ? hIconSm : wc.hIcon;
    wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    wc.hbrBackground = CreateSolidBrush(dark ? RGB(21, 22, 24) : RGB(246, 247, 249));
    wc.lpszClassName = L"FlowIMESettingsMainWnd";
    if (!RegisterClassExW(&wc)) {
        if (wc.hbrBackground) DeleteObject(wc.hbrBackground);
        if (hIconBig) DestroyIcon(hIconBig);
        if (hIconSm) DestroyIcon(hIconSm);
        flow_engine_destroy(g_engine);
        CoUninitialize();
        return 1;
    }

    g_hwnd = CreateWindowExW(
        0,
        L"FlowIMESettingsMainWnd",
        L"FlowIME",
        WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, 1020, 720,
        nullptr, nullptr, hInst, nullptr
    );
    if (!g_hwnd) {
        UnregisterClassW(wc.lpszClassName, hInst);
        if (hIconBig) DestroyIcon(hIconBig);
        if (hIconSm) DestroyIcon(hIconSm);
        flow_engine_destroy(g_engine);
        CoUninitialize();
        return 1;
    }
    g_windowAlive.store(true);
    if (wc.hIcon) SendMessageW(g_hwnd, WM_SETICON, ICON_BIG, reinterpret_cast<LPARAM>(wc.hIcon));
    if (wc.hIconSm) SendMessageW(g_hwnd, WM_SETICON, ICON_SMALL, reinterpret_cast<LPARAM>(wc.hIconSm));

    g_taskbar_created = RegisterWindowMessageW(L"TaskbarCreated");
    // Add system tray icon for quick access
    g_nid.cbSize = sizeof(g_nid);
    g_nid.hWnd = g_hwnd;
    g_nid.uID = 1;
    g_nid.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = wc.hIconSm ? wc.hIconSm : wc.hIcon;
    wcsncpy_s(g_nid.szTip, L"FlowIME · 流光拼音", _TRUNCATE);
    g_trayAdded = (Shell_NotifyIconW(NIM_ADD, &g_nid) != FALSE);

    BOOL useDark = dark ? TRUE : FALSE;
    DwmSetWindowAttribute(g_hwnd, 20, &useDark, sizeof(useDark));
    DWORD corner = 2;
    DwmSetWindowAttribute(g_hwnd, 33, &corner, sizeof(corner));
    MARGINS margins{0, 0, 0, 1};
    DwmExtendFrameIntoClientArea(g_hwnd, &margins);
    SetWindowPos(g_hwnd, nullptr, 0, 0, 0, 0, SWP_FRAMECHANGED | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);

    ShowWindow(g_hwnd, nCmdShow);
    UpdateWindow(g_hwnd);

    start_webview(g_hwnd);

    MSG msg{};
    while (GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    if (g_engine) {
        flow_engine_flush(g_engine);
        flow_engine_destroy(g_engine);
        g_engine = nullptr;
    }
    UnregisterClassW(wc.lpszClassName, hInst);
    if (hIconBig) DestroyIcon(hIconBig);
    if (hIconSm) DestroyIcon(hIconSm);
    CoUninitialize();
    return 0;
}
