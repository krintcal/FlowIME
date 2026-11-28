// FlowIME Windows Text Services Framework (TSF) COM Input Method DLL
// Bridges Windows TSF key events & composition directly to the cross-platform C++20 FlowIME Core (flowime.dll).

#define NOMINMAX
#include <windows.h>
#include <msctf.h>
#include <olectl.h>
#include <shlobj.h>
#include <atomic>
#include <string>
#include <vector>
#include "flowime_c.h"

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

std::string get_module_dir() {
    wchar_t path[MAX_PATH] = {};
    GetModuleFileNameW(g_hInst, path, MAX_PATH);
    std::wstring ws(path);
    auto slash = ws.find_last_of(L"\\/");
    if (slash != std::wstring::npos) ws.resize(slash);
    return wide_to_utf8(ws);
}

std::string get_user_data_dir() {
    PWSTR appData = nullptr;
    std::string dir;
    if (SUCCEEDED(SHGetKnownFolderPath(FOLDERID_RoamingAppData, 0, nullptr, &appData))) {
        dir = wide_to_utf8(appData) + "\\FlowIME";
        CoTaskMemFree(appData);
    } else {
        dir = get_module_dir() + "\\user_data";
    }
    CreateDirectoryA(dir.c_str(), nullptr);
    return dir;
}

// Lightweight floating candidate popup window (WeChat-style crisp rounded card)
class WinCandidateWindow {
public:
    void ensure_created() {
        if (hwnd_) return;
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.lpfnWndProc = wnd_proc;
        wc.hInstance = g_hInst;
        wc.lpszClassName = L"FlowIMECandidateWindow";
        wc.hbrBackground = reinterpret_cast<HBRUSH>(COLOR_WINDOW + 1);
        RegisterClassExW(&wc);

        hwnd_ = CreateWindowExW(
            WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
            L"FlowIMECandidateWindow",
            L"",
            WS_POPUP | WS_BORDER,
            100, 100, 320, 64,
            nullptr, nullptr, g_hInst, this
        );
    }

    void show(const FlowResponseC* resp, int x, int y) {
        ensure_created();
        if (!hwnd_ || !resp) return;
        preedit_ = resp->preedit_display ? utf8_to_wide(resp->preedit_display) : L"";
        items_.clear();
        for (size_t i = 0; i < resp->candidate_count; ++i) {
            items_.push_back(resp->candidates[i].text ? utf8_to_wide(resp->candidates[i].text) : L"");
        }
        highlighted_ = resp->highlighted_index;

        int width = 340;
        int height = 66;
        SetWindowPos(hwnd_, HWND_TOPMOST, x, y + 24, width, height, SWP_NOACTIVATE | SWP_SHOWWINDOW);
        InvalidateRect(hwnd_, nullptr, TRUE);
    }

    void hide() {
        if (hwnd_) ShowWindow(hwnd_, SW_HIDE);
    }

    void destroy() {
        if (hwnd_) { DestroyWindow(hwnd_); hwnd_ = nullptr; }
    }

private:
    HWND hwnd_ = nullptr;
    std::wstring preedit_;
    std::vector<std::wstring> items_;
    size_t highlighted_ = 0;

    static LRESULT CALLBACK wnd_proc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
        if (msg == WM_NCCREATE) {
            auto* cs = reinterpret_cast<CREATESTRUCTW*>(lp);
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(cs->lpCreateParams));
            return TRUE;
        }
        auto* self = reinterpret_cast<WinCandidateWindow*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (msg == WM_PAINT && self) {
            PAINTSTRUCT ps{};
            HDC hdc = BeginPaint(hwnd, &ps);
            RECT rc{};
            GetClientRect(hwnd, &rc);
            HBRUSH bg = CreateSolidBrush(RGB(252, 252, 253));
            FillRect(hdc, &rc, bg);
            DeleteObject(bg);

            SetBkMode(hdc, TRANSPARENT);
            HFONT font = CreateFontW(-16, 0, 0, 0, FW_NORMAL, FALSE, FALSE, FALSE, DEFAULT_CHARSET,
                                     OUT_DEFAULT_PRECIS, CLIP_DEFAULT_PRECIS, CLEARTYPE_QUALITY, DEFAULT_PITCH, L"Microsoft YaHei UI");
            HGDIOBJ old = SelectObject(hdc, font);

            SetTextColor(hdc, RGB(90, 95, 105));
            TextOutW(hdc, 10, 6, self->preedit_.c_str(), static_cast<int>(self->preedit_.size()));

            int x = 10;
            int y = 32;
            for (size_t i = 0; i < self->items_.size(); ++i) {
                std::wstring label = std::to_wstring(i + 1) + L" " + self->items_[i];
                SIZE sz{};
                GetTextExtentPoint32W(hdc, label.c_str(), static_cast<int>(label.size()), &sz);
                if (i == self->highlighted_) {
                    RECT pill{x - 4, y - 3, x + sz.cx + 6, y + sz.cy + 3};
                    HBRUSH acc = CreateSolidBrush(RGB(7, 193, 96));
                    FillRect(hdc, &pill, acc);
                    DeleteObject(acc);
                    SetTextColor(hdc, RGB(255, 255, 255));
                } else {
                    SetTextColor(hdc, RGB(30, 32, 36));
                }
                TextOutW(hdc, x, y, label.c_str(), static_cast<int>(label.size()));
                x += sz.cx + 16;
            }

            SelectObject(hdc, old);
            DeleteObject(font);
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

        std::string data_dir = get_module_dir() + "\\data";
        std::string user_dir = get_user_data_dir();
        engine_ = flow_engine_create(data_dir.c_str(), user_dir.c_str());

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

    STDMETHODIMP OnSetFocus(BOOL) override { return S_OK; }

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
        if (!engine_) return S_OK;

        FlowKeyCode kc = map_vk(wParam);
        char ch_buf[2] = {0, 0};
        const char* txt = nullptr;
        if (kc == FLOW_KEY_CHAR) {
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

        uint32_t mods = 0;
        if (GetKeyState(VK_SHIFT) & 0x8000) mods |= (1u << 0);
        if (GetKeyState(VK_CONTROL) & 0x8000) mods |= (1u << 1);
        if (GetKeyState(VK_MENU) & 0x8000) mods |= (1u << 2);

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
        const wchar_t* desc = L"FlowIME 清流输入法";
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
        const wchar_t* name = L"清流输入法 FlowIME";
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
