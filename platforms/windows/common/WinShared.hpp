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

inline std::wstring get_module_path(HMODULE mod) {
    for (DWORD capacity = MAX_PATH; capacity <= 32768; capacity = std::min(capacity * 2, 32768ul)) {
        std::wstring path(capacity, L'\0');
        DWORD count = GetModuleFileNameW(mod, path.data(), capacity);
        if (!count) return {};
        if (count < capacity) {
            path.resize(count);
            return path;
        }
        if (capacity == 32768) break;
    }
    return {};
}

inline std::string get_module_dir(HMODULE mod = nullptr) {
    return fs_path_to_utf8(std::filesystem::path(get_module_path(mod)).parent_path());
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

inline void trim_directory(std::wstring& path) {
    const auto root_length = std::filesystem::path(path).root_path().native().size();
    while (path.size() > root_length && (path.back() == L'\\' || path.back() == L'/')) path.pop_back();
}

inline std::string get_custom_data_dir_reg() {
    DWORD bytes = 0;
    if (RegGetValueW(HKEY_CURRENT_USER, L"Software\\FlowIME", L"DataDir",
                     RRF_RT_REG_SZ, nullptr, nullptr, &bytes) != ERROR_SUCCESS) return {};
    while (bytes >= sizeof(wchar_t) && bytes <= 32768 * sizeof(wchar_t)) {
        std::wstring path(bytes / sizeof(wchar_t) + 1, L'\0');
        bytes = static_cast<DWORD>(path.size() * sizeof(wchar_t));
        const LSTATUS result = RegGetValueW(HKEY_CURRENT_USER, L"Software\\FlowIME", L"DataDir",
                                            RRF_RT_REG_SZ, nullptr, path.data(), &bytes);
        if (result == ERROR_MORE_DATA) continue;
        if (result != ERROR_SUCCESS) break;
        const auto terminator = path.find(L'\0');
        if (terminator == std::wstring::npos) break;
        path.resize(terminator);
        trim_directory(path);
        if (std::filesystem::path(path).is_absolute()) return wide_to_utf8(path);
        break;
    }
    return {};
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
        trim_directory(w);
        ok = std::filesystem::path(w).is_absolute() && (RegSetValueExW(
                  hKey, L"DataDir", 0, REG_SZ,
                  reinterpret_cast<const BYTE*>(w.c_str()),
                  static_cast<DWORD>((w.size() + 1) * sizeof(wchar_t))) == ERROR_SUCCESS);
    }
    RegCloseKey(hKey);
    return ok;
}

inline std::filesystem::path resolve_install_root_path(HMODULE mod = nullptr) {
    std::error_code ec;
    auto mod_dir = utf8_to_fs_path(get_module_dir(mod));
    if (mod_dir.filename() == L"x86" || mod_dir.filename() == L"X86") {
        auto parent = mod_dir.parent_path();
        if (!parent.empty() && std::filesystem::is_directory(parent / L"data", ec)) {
            return parent;
        }
    }
    return mod_dir;
}

inline std::string resolve_data_dir(HMODULE mod = nullptr) {
    return fs_path_to_utf8(resolve_install_root_path(mod) / L"data");
}

inline bool is_portable_mode(HMODULE mod = nullptr) {
    std::error_code ec;
    auto root = resolve_install_root_path(mod);
    return std::filesystem::exists(root / L"portable.txt", ec) ||
           std::filesystem::is_directory(root / L"user_data", ec);
}

inline std::string get_default_user_data_dir(HMODULE mod = nullptr) {
    return is_portable_mode(mod) ? fs_path_to_utf8(resolve_install_root_path(mod) / L"user_data")
                                 : get_default_appdata_dir(mod);
}

inline std::string get_user_data_dir(HMODULE mod = nullptr) {
    std::string dir = get_custom_data_dir_reg();
    if (dir.empty()) dir = get_default_user_data_dir(mod);
    std::error_code ec;
    std::filesystem::create_directories(utf8_to_fs_path(dir), ec);
    return dir;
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
            auto clamped = [&](double low, double high, double fallback) {
                double value = std::stod(v);
                return std::isfinite(value) ? std::clamp(value, low, high) : fallback;
            };
            if (k == "visualStyle") a.visual_style = std::clamp(std::stoi(v), 0, 5);
            else if (k == "theme") a.theme = std::clamp(std::stoi(v), 0, 5);
            else if (k == "useCustomAccent") a.use_custom_accent = (v == "1" || v == "true");
            else if (k == "customR") a.custom_r = clamped(0.0, 1.0, a.custom_r);
            else if (k == "customG") a.custom_g = clamped(0.0, 1.0, a.custom_g);
            else if (k == "customB") a.custom_b = clamped(0.0, 1.0, a.custom_b);
            else if (k == "appearanceMode") a.appearance_mode = std::clamp(std::stoi(v), 0, 2);
            else if (k == "layout") a.layout = std::clamp(std::stoi(v), 0, 1);
            else if (k == "numberStyle") a.number_style = std::clamp(std::stoi(v), 0, 3);
            else if (k == "fontSize") a.font_size = clamped(12.0, 24.0, a.font_size);
            else if (k == "cornerRadius") a.corner_radius = clamped(4.0, 20.0, a.corner_radius);
            else if (k == "panelOpacity") a.panel_opacity = clamped(0.65, 1.0, a.panel_opacity);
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
