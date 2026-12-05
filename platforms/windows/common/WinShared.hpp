#pragma once

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <shlobj.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>

namespace flowwin {

inline std::wstring utf8_to_wide(std::string_view s) {
    if (s.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), nullptr, 0);
    if (n <= 0) return L"";
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()), out.data(), n);
    return out;
}

inline std::string wide_to_utf8(std::wstring_view w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), nullptr, 0, nullptr, nullptr);
    if (n <= 0) return "";
    std::string out(static_cast<size_t>(n), '\0');
    WideCharToMultiByte(CP_UTF8, 0, w.data(), static_cast<int>(w.size()), out.data(), n, nullptr, nullptr);
    return out;
}

inline std::filesystem::path utf8_to_fs_path(std::string_view utf8) {
    return std::filesystem::path(utf8_to_wide(utf8));
}

inline std::string fs_path_to_utf8(const std::filesystem::path& p) {
    return wide_to_utf8(p.wstring());
}

inline std::string get_module_dir(HMODULE mod = nullptr) {
    wchar_t buf[MAX_PATH] = {};
    DWORD len = GetModuleFileNameW(mod, buf, MAX_PATH);
    std::wstring ws(buf, len);
    auto slash = ws.find_last_of(L"\\/");
    if (slash != std::wstring::npos) ws.resize(slash);
    return wide_to_utf8(ws);
}

inline std::string get_default_appdata_dir(HMODULE mod = nullptr) {
    PWSTR appData = nullptr;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData)) && appData) {
        std::wstring ws = std::wstring(appData) + L"\\FlowIME";
        CoTaskMemFree(appData);
        return wide_to_utf8(ws);
    }
    return get_module_dir(mod) + "\\user_data";
}

inline std::string get_custom_data_dir_reg() {
    wchar_t buf[1024] = {};
    DWORD sz = sizeof(buf);
    if (RegGetValueW(
            HKEY_CURRENT_USER,
            L"Software\\FlowIME",
            L"DataDir",
            RRF_RT_REG_SZ,
            nullptr,
            buf,
            &sz) == ERROR_SUCCESS) {
        std::wstring ws(buf);
        while (!ws.empty() && (ws.back() == L'\\' || ws.back() == L'/')) ws.pop_back();
        if (!ws.empty()) return wide_to_utf8(ws);
    }
    return "";
}

inline bool set_custom_data_dir_reg(const std::string& utf8_dir) {
    HKEY hKey = nullptr;
    if (RegCreateKeyExW(
            HKEY_CURRENT_USER,
            L"Software\\FlowIME",
            0, nullptr, REG_OPTION_NON_VOLATILE,
            KEY_WRITE, nullptr, &hKey, nullptr) != ERROR_SUCCESS) {
        return false;
    }
    bool ok = false;
    if (utf8_dir.empty()) {
        LSTATUS st = RegDeleteValueW(hKey, L"DataDir");
        ok = (st == ERROR_SUCCESS || st == ERROR_FILE_NOT_FOUND);
    } else {
        std::wstring w = utf8_to_wide(utf8_dir);
        while (!w.empty() && (w.back() == L'\\' || w.back() == L'/')) w.pop_back();
        ok = (RegSetValueExW(
                  hKey, L"DataDir", 0, REG_SZ,
                  reinterpret_cast<const BYTE*>(w.c_str()),
                  static_cast<DWORD>((w.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS);
    }
    RegCloseKey(hKey);
    return ok;
}

inline bool is_portable_mode(HMODULE mod = nullptr) {
    std::error_code ec;
    auto mod_dir = utf8_to_fs_path(get_module_dir(mod));
    return std::filesystem::exists(mod_dir / L"portable.txt", ec) ||
           std::filesystem::is_directory(mod_dir / L"user_data", ec);
}

inline std::string get_user_data_dir(HMODULE mod = nullptr) {
    std::string dir = get_custom_data_dir_reg();
    if (dir.empty()) {
        if (is_portable_mode(mod)) {
            dir = get_module_dir(mod) + "\\user_data";
        } else {
            dir = get_default_appdata_dir(mod);
        }
    }
    std::error_code ec;
    std::filesystem::create_directories(utf8_to_fs_path(dir), ec);
    return dir;
}

inline bool migrate_user_data_dir(const std::string& old_dir, const std::string& new_dir, std::string& out_err) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::path src = utf8_to_fs_path(old_dir);
    fs::path dst = utf8_to_fs_path(new_dir);
    if (dst.empty()) {
        out_err = "目标目录不能为空";
        return false;
    }
    fs::create_directories(dst, ec);
    if (ec) {
        out_err = "无法创建目标目录：" + ec.message();
        return false;
    }
    // Verify write permission in dst
    {
        fs::path probe = dst / L".flowime_write_test";
        std::ofstream ofs(probe, std::ios::trunc);
        if (!ofs.is_open()) {
            out_err = "目标目录不可写，请更换目录或检查权限";
            return false;
        }
        ofs << "ok";
        ofs.close();
        fs::remove(probe, ec);
    }

    if (fs::exists(src, ec) && !fs::equivalent(src, dst, ec)) {
        const wchar_t* files[] = {L"config.ini", L"appearance.ini", L"user.db", L"user.db-wal", L"user.db-shm"};
        for (const wchar_t* f : files) {
            fs::path sf = src / f;
            if (fs::exists(sf, ec)) {
                fs::copy_file(sf, dst / f, fs::copy_options::overwrite_existing, ec);
                ec.clear();
            }
        }
        const wchar_t* dirs[] = {L"packs", L"sync", L"backups"};
        for (const wchar_t* d : dirs) {
            fs::path sd = src / d;
            if (fs::is_directory(sd, ec)) {
                fs::create_directories(dst / d, ec);
                fs::copy(sd, dst / d,
                         fs::copy_options::recursive | fs::copy_options::overwrite_existing, ec);
                ec.clear();
            }
        }
    }
    return true;
}

inline bool is_windows_dark_theme() {
    DWORD val = 1;
    DWORD sz = sizeof(val);
    if (RegGetValueW(
            HKEY_CURRENT_USER,
            L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
            L"AppsUseLightTheme",
            RRF_RT_REG_DWORD,
            nullptr,
            &val,
            &sz) == ERROR_SUCCESS) {
        return val == 0;
    }
    return false;
}

inline uint64_t get_file_mtime_u64(const std::string& utf8_path) {
    WIN32_FILE_ATTRIBUTE_DATA fad{};
    if (!GetFileAttributesExW(utf8_to_wide(utf8_path).c_str(), GetFileExInfoStandard, &fad)) {
        return 0;
    }
    return (static_cast<uint64_t>(fad.ftLastWriteTime.dwHighDateTime) << 32) |
           static_cast<uint64_t>(fad.ftLastWriteTime.dwLowDateTime);
}

// Cross-platform appearance schema matching macOS FlowSkinPayload 1:1
struct WinAppearance {
    int visual_style = 0;        // 0=macOSNative, 1=wechatFresh(pill), 2=minimalFlat(keycap), 3=warmPaper, 4=compactGeek, 5=claudeEditorial
    int theme = 0;               // 0=wechatGreen, 1=appleBlue, 2=minimalGraphite, 3=sakuraPink, 4=amberGold, 5=claudeCoral
    bool use_custom_accent = false;
    double custom_r = 0.03;
    double custom_g = 0.76;
    double custom_b = 0.38;
    int appearance_mode = 0;     // 0=system, 1=light, 2=dark
    int layout = 0;              // 0=horizontal, 1=vertical
    int number_style = 0;        // 0=1 2 3, 1=1. 2. 3., 2=① ② ③, 3=hidden
    double font_size = 15.5;
    double corner_radius = 12.0;
    double panel_opacity = 0.94;
    bool show_preedit_in_panel = true;
};

struct Rgb8 {
    uint8_t r;
    uint8_t g;
    uint8_t b;
};

inline Rgb8 resolve_accent_rgb(const WinAppearance& a) {
    if (a.use_custom_accent) {
        auto clamp255 = [](double v) -> uint8_t {
            double c = std::clamp(v, 0.0, 1.0);
            return static_cast<uint8_t>(std::lround(c * 255.0));
        };
        return {clamp255(a.custom_r), clamp255(a.custom_g), clamp255(a.custom_b)};
    }
    switch (a.theme) {
        case 1: return {10, 122, 255};  // Apple Blue
        case 2: return {87, 92, 102};   // Graphite
        case 3: return {237, 92, 138};  // Sakura Pink
        case 4: return {230, 143, 31};  // Amber Gold
        case 5: return {204, 120, 92};  // Claude Terracotta Coral #cc785c
        case 0:
        default: return {7, 193, 96};   // WeChat Green
    }
}

inline bool resolve_is_dark(const WinAppearance& a) {
    if (a.appearance_mode == 1) return false;
    if (a.appearance_mode == 2) return true;
    return is_windows_dark_theme();
}

inline std::wstring format_cand_index(int number_style, size_t idx) {
    switch (number_style) {
        case 1: return std::to_wstring(idx + 1) + L".";
        case 2: {
            static const wchar_t* kCircled[9] = {L"①", L"②", L"③", L"④", L"⑤", L"⑥", L"⑦", L"⑧", L"⑨"};
            return idx < 9 ? std::wstring(kCircled[idx]) : L"·";
        }
        case 3: return L"";
        case 0:
        default: return std::to_wstring(idx + 1);
    }
}

inline WinAppearance load_appearance(const std::string& user_dir) {
    WinAppearance a;
    std::ifstream ifs(utf8_to_fs_path(user_dir + "\\appearance.ini"));
    if (!ifs.is_open()) return a;
    std::string line;
    while (std::getline(ifs, line)) {
        auto eq = line.find('=');
        if (eq == std::string::npos) continue;
        std::string k = line.substr(0, eq);
        std::string v = line.substr(eq + 1);
        while (!v.empty() && (v.back() == '\r' || v.back() == '\n')) v.pop_back();
        try {
            if (k == "visualStyle") a.visual_style = std::clamp(std::stoi(v), 0, 5);
            else if (k == "theme") a.theme = std::clamp(std::stoi(v), 0, 5);
            else if (k == "useCustomAccent") a.use_custom_accent = (v == "1" || v == "true");
            else if (k == "customR") a.custom_r = std::clamp(std::stod(v), 0.0, 1.0);
            else if (k == "customG") a.custom_g = std::clamp(std::stod(v), 0.0, 1.0);
            else if (k == "customB") a.custom_b = std::clamp(std::stod(v), 0.0, 1.0);
            else if (k == "appearanceMode") a.appearance_mode = std::clamp(std::stoi(v), 0, 2);
            else if (k == "layout") a.layout = std::clamp(std::stoi(v), 0, 1);
            else if (k == "numberStyle") a.number_style = std::clamp(std::stoi(v), 0, 3);
            else if (k == "fontSize") a.font_size = std::clamp(std::stod(v), 12.0, 24.0);
            else if (k == "cornerRadius") a.corner_radius = std::clamp(std::stod(v), 4.0, 20.0);
            else if (k == "panelOpacity") a.panel_opacity = std::clamp(std::stod(v), 0.65, 1.0);
            else if (k == "showPreeditInPanel") a.show_preedit_in_panel = (v == "1" || v == "true");
        } catch (...) {}
    }
    return a;
}

inline bool save_appearance(const std::string& user_dir, const WinAppearance& a) {
    std::error_code ec;
    std::filesystem::create_directories(utf8_to_fs_path(user_dir), ec);
    std::ofstream ofs(utf8_to_fs_path(user_dir + "\\appearance.ini"), std::ios::trunc);
    if (!ofs.is_open()) return false;
    ofs << "visualStyle=" << a.visual_style << "\n"
        << "theme=" << a.theme << "\n"
        << "useCustomAccent=" << (a.use_custom_accent ? 1 : 0) << "\n"
        << "customR=" << a.custom_r << "\n"
        << "customG=" << a.custom_g << "\n"
        << "customB=" << a.custom_b << "\n"
        << "appearanceMode=" << a.appearance_mode << "\n"
        << "layout=" << a.layout << "\n"
        << "numberStyle=" << a.number_style << "\n"
        << "fontSize=" << a.font_size << "\n"
        << "cornerRadius=" << a.corner_radius << "\n"
        << "panelOpacity=" << a.panel_opacity << "\n"
        << "showPreeditInPanel=" << (a.show_preedit_in_panel ? 1 : 0) << "\n";
    return ofs.good();
}

inline std::string appearance_to_json(const WinAppearance& a) {
    std::ostringstream oss;
    oss << "{\"version\":1"
        << ",\"visualStyle\":" << a.visual_style
        << ",\"theme\":" << a.theme
        << ",\"useCustomAccent\":" << (a.use_custom_accent ? "true" : "false")
        << ",\"customR\":" << a.custom_r
        << ",\"customG\":" << a.custom_g
        << ",\"customB\":" << a.custom_b
        << ",\"appearanceMode\":" << a.appearance_mode
        << ",\"layout\":" << a.layout
        << ",\"numberStyle\":" << a.number_style
        << ",\"fontSize\":" << a.font_size
        << ",\"cornerRadius\":" << a.corner_radius
        << ",\"panelOpacity\":" << a.panel_opacity
        << ",\"showPreeditInPanel\":" << (a.show_preedit_in_panel ? "true" : "false")
        << "}";
    return oss.str();
}

} // namespace flowwin
