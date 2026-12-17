#include "switch.h"
#include "browse.h"
#include <process.h>

namespace {
using namespace qs;
// 0 follows Windows, 1 selects English and 2 selects Russian.
std::atomic<int> language{0};
bool useRussian(int choice) {
    return choice==2 || (choice==0 && PRIMARYLANGID(GetUserDefaultUILanguage())==LANG_RUSSIAN);
}
const wchar_t* ui(const wchar_t* en,const wchar_t* ru) {
    return useRussian(language.load()) ? ru : en;
}
constexpr UINT trayEvent = WM_APP + 1, resolved = WM_APP + 2;
constexpr UINT_PTR discover = 1, automatic = 2, focus = 3, restore = 4, manualJump = 5;
constexpr int hotkey = 1;
HWND host;
HWINEVENTHOOK hook;
#ifndef QS_FLOW
UINT explorerRestart;
NOTIFYICONDATAW icon = {};
#else
constexpr UINT flowCommand = WM_APP + 3;
LRESULT flowControl(WPARAM action);
SRWLOCK traceLock = SRWLOCK_INIT;
HWND jumpOnReturn;
ULONGLONG jumpDeadline;
#endif
SwitchState state;
TcQuery tc;
bool autoswitch = true, registered = false;
int attempts;
int keyWait;
int waitReady;
std::atomic<ULONG> generation{0};
HWND oldFocus;
Controls controls;
Path destination;

// Short in-memory trace. Only fixed messages and local timestamps.
wchar_t history[20][128] = {};
unsigned entries;
void trace(const wchar_t* event) {
#ifdef QS_FLOW
    AcquireSRWLockExclusive(&traceLock);
#endif
    SYSTEMTIME t;
    GetLocalTime(&t);
    auto& line = history[entries++ % ARRAYSIZE(history)];
    StringCchPrintfW(line,ARRAYSIZE(line),L"%02u:%02u:%02u.%03u   %s\r\n",
        t.wHour,t.wMinute,t.wSecond,t.wMilliseconds,event);
#ifdef QS_FLOW
    ReleaseSRWLockExclusive(&traceLock);
#endif
}
#ifdef QS_FLOW
void notice(const wchar_t* text) { trace(text); }
#else
wchar_t iniPath[MAX_PATH]={};
void loadLanguage() {
    DWORD len=GetModuleFileNameW(nullptr,iniPath,MAX_PATH);
    if (!len || len>=MAX_PATH || !PathRemoveFileSpecW(iniPath) ||
        !PathAppendW(iniPath,L"QuickSwitch.ini")) {
        iniPath[0]=0;
        return;
    }
    UINT value=GetPrivateProfileIntW(L"QuickSwitch",L"Language",0,iniPath);
    language=value<=2 ? value : 0;
}
void diagnostics() {
    wchar_t text[3000] = {};
    unsigned count = (entries < ARRAYSIZE(history)) ? entries : ARRAYSIZE(history);
    for (unsigned i=entries-count; i<entries; ++i)
        StringCchCatW(text,ARRAYSIZE(text),history[i % ARRAYSIZE(history)]);
    MessageBoxW(host, *text ? text : ui(L"No events yet.",L"Переходов пока не было."),
                ui(L"Quick Switch 1.3 — Recent events",L"Quick Switch 1.3 — последние события"), MB_OK | MB_SETFOREGROUND);
}
void notice(const wchar_t* text) {
    icon.uFlags = NIF_INFO;
    icon.dwInfoFlags = NIIF_INFO | NIIF_NOSOUND;
    StringCchCopyW(icon.szInfoTitle, ARRAYSIZE(icon.szInfoTitle), L"Quick Switch");
    StringCchCopyW(icon.szInfo, ARRAYSIZE(icon.szInfo), text);
    Shell_NotifyIconW(NIM_MODIFY, &icon);
}
void addIcon() {
    icon.cbSize = sizeof(icon);
    icon.hWnd = host;
    icon.uID = 1;
    icon.uFlags = NIF_ICON | NIF_MESSAGE | NIF_TIP;
    icon.uCallbackMessage = trayEvent;
    icon.hIcon = LoadIconW(GetModuleHandleW(nullptr), MAKEINTRESOURCEW(1));
    StringCchCopyW(icon.szTip, ARRAYSIZE(icon.szTip), L"Quick Switch 1.3  •  Ctrl+G");
    Shell_NotifyIconW(NIM_ADD, &icon);
}
void menu() {
    HMENU m = CreatePopupMenu();
    HMENU languages=CreatePopupMenu();
    AppendMenuW(languages,MF_STRING,10,ui(L"Use Windows language",L"Как в Windows"));
    AppendMenuW(languages,MF_STRING,11,L"English");
    AppendMenuW(languages,MF_STRING,12,L"Русский");
    CheckMenuRadioItem(languages,10,12,10+language.load(),MF_BYCOMMAND);
    AppendMenuW(m, MF_STRING | (autoswitch ? MF_CHECKED : 0), 1, ui(L"Switch automatically on return",L"Автопереход при возврате"));
    AppendMenuW(m, MF_STRING | MF_GRAYED, 0, ui(L"Switch manually in a dialog   Ctrl+G",L"Перейти вручную в диалоге   Ctrl+G"));
    AppendMenuW(m, MF_STRING, 3, ui(L"Diagnostics…",L"Диагностика…"));
    AppendMenuW(m,MF_POPUP,reinterpret_cast<UINT_PTR>(languages),ui(L"Language",L"Язык"));
    AppendMenuW(m, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(m, MF_STRING, 2, ui(L"Exit",L"Выход"));
    POINT p;
    GetCursorPos(&p);
    SetForegroundWindow(host);
    int cmd = TrackPopupMenu(m, TPM_RETURNCMD | TPM_RIGHTBUTTON | TPM_BOTTOMALIGN,
                             p.x,p.y,0,host,nullptr);
    DestroyMenu(m);
    PostMessageW(host, WM_NULL, 0, 0);
    if (cmd == 1) { autoswitch = !autoswitch; state.visited = false; }
    if (cmd == 2) DestroyWindow(host);
    if (cmd == 3) diagnostics();
    if (cmd>=10 && cmd<=12) {
        language=cmd-10;
        wchar_t value[]={static_cast<wchar_t>(L'0'+cmd-10),0};
        if (!iniPath[0] || !WritePrivateProfileStringW(L"QuickSwitch",L"Language",value,iniPath))
            notice(ui(L"Language changed for this session. Could not save QuickSwitch.ini.",
                      L"Язык изменён до перезапуска. Не удалось сохранить QuickSwitch.ini."));
        trace(ui(L"Language changed",L"Язык изменён"));
    }
}
#endif

BOOL CALLBACK findManager(HWND h, LPARAM data) {
    if (!IsWindowVisible(h) || !isManager(h)) return TRUE;
    *reinterpret_cast<HWND*>(data) = h;
    return FALSE;
}
bool current() {
    return state.dialog &&
#ifndef QS_TEST
           GetForegroundWindow() == state.dialog &&
#endif
           IsWindowEnabled(state.dialog) && IsWindowVisible(state.dialog);
}
struct Request {
    HWND recipient;
    HWND manager;
    HWND dialog;
    HWND tree;
    BrowseResult browse;
#ifdef QS_TEST
    HDESK desktop;
#endif
    ULONG token;
    bool manual;
    ULONGLONG started;
    Path path;
};
// A slow response from a previous activation must not block the next one.
Request* jobs[4] = {};

// Explorer COM and checking network drives must not stall the notification area.
unsigned __stdcall resolve(void* arg) {
    auto* job = static_cast<Request*>(arg);
#ifdef QS_TEST
    SetThreadDesktop(job->desktop);
#endif
    if (!job->path[0] && !isClass(job->manager, L"TTOTAL_CMD")) {
        HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
        if (SUCCEEDED(hr)) {
            if (!explorerFolder(job->manager, job->path)) job->path[0] = 0;
            CoUninitialize();
        }
    }
    DWORD attr = fileSystemPath(job->path) ? GetFileAttributesW(job->path) : INVALID_FILE_ATTRIBUTES;
    if (attr == INVALID_FILE_ATTRIBUTES || !(attr & FILE_ATTRIBUTE_DIRECTORY)) job->path[0] = 0;
    if (job->tree && job->path[0]) {
        job->browse = BrowseResult::unavailable;
        if (GetTickCount64()-job->started < 2500 && SUCCEEDED(CoInitializeEx(nullptr,COINIT_APARTMENTTHREADED))) {
            {
                FolderTree browser{job->dialog,job->tree,generation,job->token,job->started+6500,{}};
                job->browse = browser.select(job->path);
            }
            CoUninitialize();
        }
    }
    if (!PostMessageW(job->recipient, resolved, 0, reinterpret_cast<LPARAM>(job))) free(job);
    return 0;
}
void start(bool manual) {
    KillTimer(host, automatic);
    if (!current() || !controls.scan(state.dialog)) return;
    Request** slot = nullptr;
    for (auto& entry : jobs) if (!entry) { slot = &entry; break; }
    if (!slot) { trace(ui(L"Waiting for previous requests",L"Ожидание предыдущих запросов")); return; }
    KillTimer(host, focus);
    KillTimer(host, restore);
    if (!isManager(state.manager)) {
        if (!manual) {
            state.visited = false;
            trace(ui(L"File manager closed",L"Окно менеджера закрыто"));
            return;
        }
        state.manager = nullptr;
        EnumWindows(findManager, reinterpret_cast<LPARAM>(&state.manager));
    }
    if (!state.manager) {
        trace(ui(L"No file manager window",L"Нет окна файлового менеджера"));
        if (manual) notice(ui(L"Open a folder in Total Commander or File Explorer first.",L"Сначала откройте папку в Total Commander или Проводнике."));
        return;
    }
    auto* job = static_cast<Request*>(calloc(1,sizeof(Request)));
    if (!job) return;
    job->recipient = host;
    job->manager = state.manager;
    job->dialog = state.dialog;
    job->tree = controls.tree;
#ifdef QS_TEST
    job->desktop = GetThreadDesktop(GetCurrentThreadId());
#endif
    job->token = ++generation;
    job->manual = manual;
    job->started = GetTickCount64();
    if (isClass(job->manager, L"TTOTAL_CMD")) tc.request(host, job->manager, job->path);
    *slot = job;
    HANDLE thread = reinterpret_cast<HANDLE>(_beginthreadex(nullptr,0,resolve,job,0,nullptr));
    if (thread) CloseHandle(thread);
    else { *slot = nullptr; free(job); trace(ui(L"Could not start the request",L"Не удалось запустить запрос")); }
}
void ready(const Request& job) {
    if (job.token != generation || !current()) { trace(ui(L"The active window changed during the request",L"Окно сменилось во время запроса")); return; }
    if (job.browse != BrowseResult::inactive) {
        state.visited = false;
        if (job.browse == BrowseResult::selected) trace(ui(L"Folder selected in the tree",L"Папка выделена в дереве"));
        else if (job.browse == BrowseResult::interrupted) trace(ui(L"Folder selection interrupted",L"Выбор в дереве прерван"));
        else {
            trace(job.browse == BrowseResult::notFound ? ui(L"Folder not found in the tree",L"Папка не найдена в дереве") :
                                                         ui(L"Folder tree or path unavailable",L"Дерево или путь недоступны"));
            if (job.manual) notice(ui(L"Could not find the folder under This PC. Check that the folder is visible in this dialog.",L"Не удалось найти папку в дереве «Этот компьютер». Проверьте, что она доступна в этом окне."));
        }
        return;
    }
    if (GetTickCount64()-job.started > 2500) {
        trace(ui(L"Request took more than 2.5 seconds",L"Ответ занял больше 2,5 с"));
        state.visited = false;
        return;
    }
    if (!job.path[0]) {
        state.visited = false;
        trace(ui(L"Could not get an accessible folder",L"Не удалось получить доступную папку"));
        if(job.manual) notice(ui(L"Path unavailable. Choose a regular folder and check that both apps run at the same privilege level.",L"Путь недоступен. Выберите обычную папку и проверьте, что программы запущены с одинаковыми правами."));
        return;
    }
    if (!controls.scan(state.dialog) || controls.tree) { trace(ui(L"Address bar unavailable",L"Адресная строка недоступна")); return; }
    oldFocus = focusIn(state.dialog);
    if (IsChild(controls.address, oldFocus) && isClass(oldFocus,L"Edit") && IsWindowVisible(oldFocus)) {
        if (!job.manual) {
            trace(ui(L"Address is being edited",L"Адрес уже редактируется"));
            state.visited = false;
            return;
        }
    } else if (!focusAddress(controls)) { trace(ui(L"Address bar is not ready",L"Адресная строка не готова")); return; }
    StringCchCopyW(destination, capacity, job.path);
    attempts = 0;
    SetTimer(host, focus, 15, nullptr);
}
void enableShortcut() {
    static bool warned;
    if (!registered) {
        registered = RegisterHotKey(host,hotkey,MOD_CONTROL | MOD_NOREPEAT,'G');
        if (!registered && !warned) {
            warned = true;
            notice(ui(L"Ctrl+G is already in use. Check other apps for conflicting shortcuts.",L"Ctrl+G уже занято. Отключите это сочетание в другой программе."));
        }
    }
}
void recognize(HWND h) {
    bool back = state.recognize(h);
    enableShortcut();
#ifdef QS_FLOW
    const bool explicitJump = h == jumpOnReturn && GetTickCount64() <= jumpDeadline;
    jumpOnReturn = nullptr;
    if (explicitJump) {
        state.visited = false;
        SetTimer(host,manualJump,35,nullptr);
        return;
    }
#endif
    if (back && autoswitch) {
        trace(ui(L"Returned to the dialog",L"Возврат в диалог"));
        SetTimer(host,automatic,85,nullptr);
    } else {
        state.visited = false;
        trace(autoswitch ? ui(L"No file manager visit before this dialog",L"Диалог без перехода из менеджера") : ui(L"Automatic switching is off",L"Автопереход выключен"));
    }
}
void foreground(HWND h) {
    if (!h || h == state.previous || isClass(h,L"MultitaskingViewFrame") ||
        isClass(h,L"TaskSwitcherWnd") || isClass(h,L"XamlExplorerHostIslandWindow") ||
        isClass(h,L"Shell_TrayWnd") || isClass(h,L"Shell_SecondaryTrayWnd")) return;
    ++generation;
    keyWait = waitReady = 0;
    for (UINT_PTR id = discover; id <= manualJump; ++id) KillTimer(host,id);
    if (registered) { UnregisterHotKey(host,hotkey); registered = false; }
    state.change(h);
    if (isManager(h)) {
        trace(isClass(h,L"TTOTAL_CMD") ? L"Total Commander" : ui(L"File Explorer",L"Проводник"));
    } else if (controls.scan(h)) {
        recognize(h);
    } else if (isClass(h,L"#32770")) {
        attempts = 0;
        SetTimer(host,discover,75,nullptr);
    }
}
void CALLBACK onChange(HWINEVENTHOOK,DWORD,HWND h,LONG,LONG,DWORD,DWORD) {
    foreground(h);
}
void timer(UINT_PTR id) {
    if (id == discover) {
        if (state.previous == GetForegroundWindow() && controls.scan(state.previous)) {
            recognize(state.previous);
        } else if (++attempts < 24) return;
    } else if (id == automatic || id == manualJump) {
        // Let go of Alt+Tab / Ctrl+G before the address bar handles Enter.
        if (!state.dialog || (id == automatic && (!state.visited || !autoswitch))) {
            KillTimer(host,id);
            return;
        }
        if (!current() || !controls.scan(state.dialog) || !controls.visible()) {
            if (++waitReady < (id == automatic ? 10 : 45)) return;
            trace(ui(L"Dialog did not become active in time",L"Диалог не успел активироваться"));
        } else if ((GetAsyncKeyState(VK_CONTROL) | GetAsyncKeyState(VK_MENU)) & 0x8000) {
            if (++keyWait < (id == automatic ? 18 : 85)) return;
            trace(ui(L"Ctrl or Alt is still pressed",L"Ctrl или Alt осталась нажатой"));
        } else {
            trace(id == manualJump ? L"Ctrl+G" : ui(L"Automatic switch",L"Автопереход"));
            start(id == manualJump);
        }
        keyWait = 0;
    } else if (id == focus && current()) {
        if (navigate(state.dialog, controls, destination)) {
            state.visited = false;
            trace(ui(L"Path sent to the address bar",L"Путь передан в адресную строку"));
            attempts = 0;
            SetTimer(host,restore,50,nullptr);
        } else if (++attempts < 30) {
            if (attempts == 10 && IsWindowVisible(controls.crumbs) &&
                focusIn(state.dialog) == oldFocus) focusAddress(controls);
            return;
        } else {
            state.visited = false;
            trace(ui(L"Could not enter the path",L"Не удалось ввести адрес"));
        }
    } else if (id == restore && current()) {
        HWND now = focusIn(state.dialog);
        if (!IsWindowVisible(controls.crumbs) && ++attempts < 12) return;
        if (controls.filename && oldFocus == controls.filename && now != oldFocus &&
            IsChild(state.dialog, oldFocus) && IsWindowVisible(oldFocus) &&
            (IsChild(controls.address,now) || !now || isClass(now,L"DirectUIHWND")))
            PostMessageW(state.dialog,WM_NEXTDLGCTL,reinterpret_cast<WPARAM>(oldFocus),TRUE);
    }
    KillTimer(host,id);
}
LRESULT CALLBACK procedure(HWND h,UINT msg,WPARAM w,LPARAM l) {
#ifdef QS_FLOW
    if (msg == flowCommand) return flowControl(w);
#else
    if (explorerRestart && msg == explorerRestart) { addIcon(); return 0; }
#endif
    switch (msg) {
        case WM_COPYDATA: return tc.receive(w,l);
        case WM_HOTKEY:
            if(w == hotkey && registered) {
                KillTimer(host, automatic);
                state.visited = false;
                keyWait = waitReady = 0;
                SetTimer(host,manualJump,15,nullptr);
            }
            return 0;
        case WM_TIMER: timer(w); return 0;
#ifndef QS_FLOW
        case trayEvent:
            if(l == WM_RBUTTONUP || l == WM_LBUTTONUP) menu();
            return 0;
#endif
        case resolved: {
            auto* job = reinterpret_cast<Request*>(l);
            for (auto& entry : jobs) if (job && job == entry) {
                entry = nullptr;
                ready(*job);
                free(job);
                break;
            }
            return 0;
        }
        case WM_DESTROY:
            ++generation;
            if (registered) UnregisterHotKey(h,hotkey);
            if (hook) UnhookWinEvent(hook);
#ifndef QS_FLOW
            Shell_NotifyIconW(NIM_DELETE,&icon);
#endif
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(h,msg,w,l);
}
}

#if !defined(QS_TEST) && !defined(QS_FLOW)
int WINAPI wWinMain(HINSTANCE instance,HINSTANCE,PWSTR,int) {
    HANDLE mutex = CreateMutexW(nullptr,FALSE,L"Local\\QuickSwitch-TC-92eb4036");
    if (!mutex || GetLastError() == ERROR_ALREADY_EXISTS) return 0;
    loadLanguage();
    WNDCLASSW wc = {};
    wc.lpfnWndProc = procedure;
    wc.hInstance = instance;
    wc.lpszClassName = L"QuickSwitch-TC-92eb4036";
    if (!RegisterClassW(&wc)) return 1;
    host = CreateWindowW(wc.lpszClassName,L"Quick Switch",0,0,0,0,0,nullptr,nullptr,instance,nullptr);
    if (!host) return 1;
    explorerRestart = RegisterWindowMessageW(L"TaskbarCreated");
    hook = SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,nullptr,
                           onChange,0,0,WINEVENT_OUTOFCONTEXT);
    if (!hook) return 1;
    addIcon();
    trace(ui(L"Quick Switch 1.3 started",L"Quick Switch 1.3 запущен"));
    foreground(GetForegroundWindow());
    MSG msg;
    while (GetMessageW(&msg,nullptr,0,0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }
    CloseHandle(mutex);
    return 0;
}
#endif

