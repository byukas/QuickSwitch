#pragma once
#include <windows.h>
#include <wchar.h>
#include <shlobj.h>
#include <exdisp.h>
#include <shlguid.h>
#include <shlwapi.h>
#include <strsafe.h>

namespace qs {
constexpr size_t capacity = 32768;
using Path = wchar_t[capacity];

inline bool isClass(HWND h, const wchar_t* cls) {
    wchar_t text[128];
    return h && GetClassNameW(h, text, ARRAYSIZE(text)) && !_wcsicmp(text, cls);
}

inline bool isManager(HWND h) {
    return isClass(h, L"TTOTAL_CMD") || isClass(h, L"CabinetWClass") ||
           isClass(h, L"ExploreWClass");
}

// TC accepts a narrow query even when GW asks for a UTF-16 response.
// SP is the live source directory. No tab enumeration or saved paths.
struct TcQuery {
    HWND target = nullptr;
    wchar_t* output = nullptr;

    bool receive(WPARAM sender, LPARAM data) {
        const auto* cds = reinterpret_cast<const COPYDATASTRUCT*>(data);
        if (!target || !output || !cds || cds->dwData != MAKEWORD('R','W') ||
            !cds->lpData || cds->cbData < 2 || cds->cbData > sizeof(Path) ||
            cds->cbData % sizeof(wchar_t)) return false;
        if (sender && reinterpret_cast<HWND>(sender) != target) {
            DWORD a = 0, b = 0;
            GetWindowThreadProcessId(reinterpret_cast<HWND>(sender), &a);
            GetWindowThreadProcessId(target, &b);
            if (!a || a != b) return false;
        }
        const auto* src = static_cast<const wchar_t*>(cds->lpData);
        size_t count = cds->cbData / sizeof(wchar_t);
        if (src[count-1] == 0) --count;
        if (!count || count >= capacity || wmemchr(src, 0, count)) return false;
        wmemcpy(output, src, count);
        output[count] = 0;
        output = nullptr;
        return true;
    }

    bool request(HWND listener, HWND tc, Path& result) {
        result[0] = 0;
        char command[] = "SP";
        COPYDATASTRUCT request = { MAKEWORD('G','W'), sizeof(command), command };
        DWORD_PTR unused = 0;
        target = tc;
        output = result;
        // Do not set SMTO_BLOCK: TC sends WM_COPYDATA back synchronously.
        SendMessageTimeoutW(tc, WM_COPYDATA, reinterpret_cast<WPARAM>(listener),
            reinterpret_cast<LPARAM>(&request), SMTO_ABORTIFHUNG | SMTO_ERRORONEXIT,
            450, &unused);
        target = nullptr;
        output = nullptr;
        return result[0] != 0;
    }
};

template<class T> struct Com {
    T* p = nullptr;
    ~Com() { if (p) p->Release(); }
    T* operator->() const { return p; }
    Com() = default;
    Com(const Com&) = delete;
    Com& operator=(const Com&) = delete;
};

inline bool explorerFolder(HWND explorer, Path& result) {
    Com<IShellWindows> windows;
    if (FAILED(CoCreateInstance(CLSID_ShellWindows, nullptr, CLSCTX_ALL,
                                IID_PPV_ARGS(&windows.p)))) return false;
    long count = 0;
    windows->get_Count(&count);
    for (long i = 0; i < count; i++) {
        VARIANT index = {};
        index.vt = VT_I4;
        index.lVal = i;
        Com<IDispatch> disp;
        Com<IWebBrowser2> web;
        SHANDLE_PTR handle = 0;
        if (windows->Item(index, &disp.p) != S_OK || !disp.p ||
            FAILED(disp->QueryInterface(IID_PPV_ARGS(&web.p))) ||
            FAILED(web->get_HWND(&handle)) || reinterpret_cast<HWND>(handle) != explorer)
            continue;

        Com<IServiceProvider> provider;
        Com<IShellBrowser> browser;
        HWND tab = nullptr;
        if (FAILED(web->QueryInterface(IID_PPV_ARGS(&provider.p))) ||
            FAILED(provider->QueryService(SID_STopLevelBrowser, IID_PPV_ARGS(&browser.p))) ||
            FAILED(browser->GetWindow(&tab))) continue;
        // Multiple Windows 11 tabs can report the same top-level HWND.
        HWND first = FindWindowExW(explorer, nullptr, L"ShellTabWindowClass", nullptr);
        if (first && tab != first && (tab != explorer ||
            FindWindowExW(explorer, first, L"ShellTabWindowClass", nullptr))) continue;

        BSTR url = nullptr;
        if (SUCCEEDED(web->get_LocationURL(&url)) && url) {
            DWORD length = capacity;
            bool ok = !_wcsnicmp(url,L"file:",5) &&
                      SUCCEEDED(PathCreateFromUrlW(url,result,&length,0));
            SysFreeString(url);
            if (ok) return true;
        }

        Com<IShellView> view;
        Com<IFolderView> folder;
        Com<IPersistFolder2> persist;
        PIDLIST_ABSOLUTE pidl = nullptr;
        if (FAILED(browser->QueryActiveShellView(&view.p)) || !view.p ||
            FAILED(view->QueryInterface(IID_PPV_ARGS(&folder.p))) ||
            FAILED(folder->GetFolder(IID_PPV_ARGS(&persist.p))) ||
            FAILED(persist->GetCurFolder(&pidl)) || !pidl) continue;
        bool ok = SHGetPathFromIDListEx(pidl, result, capacity, GPFIDL_DEFAULT);
        CoTaskMemFree(pidl);
        return ok;
    }
    return false;
}

inline bool fileSystemPath(const wchar_t* path) {
    if (!path || !*path || wcspbrk(path, L"*?\"<>|\r\n")) return false;
    if (path[0] == '\\' && path[1] == '\\') {
        const wchar_t* share = wcschr(path+2, '\\');
        return share && share > path+2 && share[1] && share[1] != '\\' &&
               path[2] != '.' && !wcschr(path, ':');
    }
    return ((path[0] >= 'A' && path[0] <= 'Z') || (path[0] >= 'a' && path[0] <= 'z')) &&
           path[1] == ':' && path[2] == '\\' && !wcschr(path+2, ':');
}

struct Controls {
    HWND tree = nullptr;
    HWND address = nullptr;
    HWND crumbs = nullptr;
    HWND filename = nullptr;
    static BOOL CALLBACK find(HWND h, LPARAM data) {
        auto& c = *reinterpret_cast<Controls*>(data);
        if (isClass(h, L"Address Band Root")) c.address = h;
        if (isClass(h, L"ToolbarWindow32") && isClass(GetParent(h), L"Breadcrumb Parent"))
            c.crumbs = h;
        if ((GetDlgCtrlID(h) == 1001 || GetDlgCtrlID(h) == 1148) && isClass(h, L"Edit") &&
            isClass(GetParent(h), L"ComboBox") && IsWindowVisible(h)) c.filename = h;
        return TRUE;
    }
    bool scan(HWND h) {
        *this = {};
        if (!isClass(h, L"#32770") || !GetDlgItem(h, IDOK)) return false;
        // SHBrowseForFolder has two layouts. Match the shell controls, not
        // translated window titles or generic trees in application settings.
        if (GetDlgItem(h, IDCANCEL) && isClass(GetDlgItem(h,14146),L"Static")) {
            HWND pane = FindWindowExW(h,nullptr,L"SHBrowseForFolder ShellNameSpace Control",nullptr);
            HWND candidate = pane ? GetDlgItem(pane,100) : GetDlgItem(h,14145);
            if (isClass(candidate,L"SysTreeView32")) {
                tree = candidate;
                return true;
            }
        }
        if (!FindWindowExW(h, nullptr, L"DUIViewWndClassName", nullptr)) return false;
        EnumChildWindows(h, find, reinterpret_cast<LPARAM>(this));
        return address && crumbs && IsChild(address, crumbs);
    }
    bool visible() const { return IsWindowVisible(tree ? tree : address); }
};

inline HWND focusIn(HWND dialog) {
    GUITHREADINFO info = {};
    info.cbSize = sizeof(info);
    if (!GetGUIThreadInfo(GetWindowThreadProcessId(dialog, nullptr), &info) ||
        !IsChild(dialog, info.hwndFocus)) return nullptr;
    return info.hwndFocus;
}

inline bool focusAddress(const Controls& controls) {
    RECT rc;
    HWND toolbar = controls.crumbs;
    if (!IsWindowVisible(toolbar) || !GetClientRect(toolbar, &rc)) return false;
    // Outside the last breadcrumb, even when a deep path fills the bar.
    LPARAM pos = MAKELPARAM(rc.right + 1, rc.bottom / 2);
    return PostMessageW(toolbar, WM_LBUTTONDOWN, MK_LBUTTON, pos) &&
           PostMessageW(toolbar, WM_LBUTTONUP, 0, pos);
}

inline bool navigate(HWND dialog, const Controls& c, const wchar_t* path) {
    HWND edit = focusIn(dialog);
    if (!isClass(edit, L"Edit") || !IsChild(c.address, edit) ||
        GetDlgCtrlID(edit) != 41477 || !IsWindowVisible(edit)) return false;
    DWORD_PTR ok = 0;
    if (!SendMessageTimeoutW(edit, WM_SETTEXT, 0, reinterpret_cast<LPARAM>(path),
                            SMTO_ABORTIFHUNG, 250, &ok) || !ok ||
        focusIn(dialog) != edit || !IsChild(c.address, edit)) return false;
    // This is the address edit only. Never submit a file name or press OK.
    if (!PostMessageW(edit, WM_KEYDOWN, VK_RETURN, 0x001C0001)) return false;
    PostMessageW(edit, WM_KEYUP, VK_RETURN, 0xC01C0001);
    return true;
}
}

