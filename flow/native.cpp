#define QS_FLOW
#include "../main.cpp"

// This build is loaded by Flow's managed plugin. All Win32 callbacks and
// commands run on a private message loop, separate from the WPF dispatcher.
namespace {
const wchar_t* const className = L"QuickSwitch.Flow.92eb4036";
constexpr UINT_PTR retry = 40;
HANDLE instanceLock;
std::atomic<HWND> endpoint{nullptr};
std::atomic<int> status{0};
std::atomic<int> desired{0};
std::atomic<bool> closing{false};
HANDLE loopThread;

void deactivate() {
    ++generation;
    if (hook) { UnhookWinEvent(hook); hook = nullptr; }
    if (registered) { UnregisterHotKey(host,hotkey); registered = false; }
    for (UINT_PTR id=discover; id<=manualJump; ++id) KillTimer(host,id);
    KillTimer(host,retry);
    state = {};
    jumpOnReturn = nullptr;
    if (instanceLock) { CloseHandle(instanceLock); instanceLock = nullptr; }
    status = 0;
}

void activate() {
    const int mode=desired.load();
    if (mode==0) {
        deactivate();
        trace(ui(L"Plugin disabled",L"Плагин отключён"));
        return;
    }
    autoswitch=mode==2;
    if (!autoswitch) { KillTimer(host,automatic); state.visited=false; }
    if (!hook) {
        instanceLock=CreateMutexW(nullptr,FALSE,L"Local\\QuickSwitch-TC-92eb4036");
        if (!instanceLock || GetLastError()==ERROR_ALREADY_EXISTS) {
            if (instanceLock) CloseHandle(instanceLock);
            instanceLock=nullptr;
            if(status.exchange(-1)!=-1) trace(ui(L"Waiting for standalone Quick Switch to close",L"Ожидание закрытия отдельной копии Quick Switch"));
            SetTimer(host,retry,2000,[](HWND,UINT,UINT_PTR,DWORD){ activate(); });
            return;
        }
        KillTimer(host,retry);
        hook=SetWinEventHook(EVENT_SYSTEM_FOREGROUND,EVENT_SYSTEM_FOREGROUND,
                             nullptr,onChange,0,0,WINEVENT_OUTOFCONTEXT);
        if (!hook) {
            deactivate();
            trace(ui(L"Could not monitor window changes",L"Не удалось включить отслеживание окон"));
            status=-2;
            return;
        }
        foreground(GetForegroundWindow());
    }
    status=mode;
    trace(autoswitch ? ui(L"Automatic switching and Ctrl+G enabled",L"Автопереход и Ctrl+G включены") : ui(L"Manual mode (Ctrl+G)",L"Ручной режим Ctrl+G"));
}

LRESULT flowControl(WPARAM action) {
    if (action==1) { activate(); return 1; }
    if (action==2 && hook) {
        if (!state.remembered || GetWindowThreadProcessId(state.remembered,nullptr)!=state.thread ||
            !IsWindowVisible(state.remembered)) return 0;
        jumpOnReturn=state.remembered;
        jumpDeadline=GetTickCount64()+2000;
        trace(ui(L"Jump from Flow Launcher",L"Переход из Flow Launcher"));
        if (current()) recognize(state.dialog);
        return 1;
    }
    return 0;
}

unsigned __stdcall loop(void*) {
    HMODULE module=nullptr;
    GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS|GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                       reinterpret_cast<LPCWSTR>(&procedure),&module);
    WNDCLASSW wc={};
    wc.lpfnWndProc=procedure;
    wc.hInstance=module;
    wc.lpszClassName=className;
    if (!RegisterClassW(&wc)) { status=-2; return 1; }
    host=CreateWindowW(className,L"",0,0,0,0,0,HWND_MESSAGE,nullptr,module,nullptr);
    if (host) {
        endpoint=host;
        if (!closing) activate();
        MSG msg;
        while (!closing && GetMessageW(&msg,nullptr,0,0)>0) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        endpoint=nullptr;
        deactivate();
        if (IsWindow(host)) DestroyWindow(host);
        for(auto& slot: jobs) slot=nullptr;
        host=nullptr;
    } else status=-2;
    UnregisterClassW(className,module);
    return 0;
}
}

// Calls are serialized by the managed plugin. The module stays loaded while
// asynchronous Explorer/drive requests finish, even if Flow disposes the plugin.
extern "C" __declspec(dllexport) int QSLanguage(int value) {
    language=value;
    return useRussian(value) ? 2 : 1;
}
extern "C" __declspec(dllexport) int QSMode(int mode) {
    desired=mode;
    if (loopThread && WaitForSingleObject(loopThread,0)==WAIT_OBJECT_0) {
        CloseHandle(loopThread);
        loopThread=nullptr;
    }
    if (!loopThread) {
        if (!mode) return 0;
        closing=false;
        status=0;
        loopThread=reinterpret_cast<HANDLE>(_beginthreadex(nullptr,0,loop,nullptr,0,nullptr));
        if (!loopThread) status=-2;
    } else if (HWND h=endpoint.load()) {
        PostMessageW(h,flowCommand,1,0);
    }
    return status;
}
extern "C" __declspec(dllexport) int QSStatus() { return status; }
extern "C" __declspec(dllexport) int QSJump() {
    HWND h=endpoint.load();
    DWORD_PTR ok=0;
    return h && SendMessageTimeoutW(h,flowCommand,2,0,SMTO_ABORTIFHUNG|SMTO_ERRORONEXIT,350,&ok) && ok;
}
extern "C" __declspec(dllexport) void QSHistory(wchar_t* buffer, int length) {
    if (!buffer || length<1) return;
    *buffer=0;
    AcquireSRWLockShared(&traceLock);
    unsigned count=entries<ARRAYSIZE(history)?entries:ARRAYSIZE(history);
    for (unsigned i=0;i<count;++i)
        StringCchCatW(buffer,length,history[(entries-1-i)%ARRAYSIZE(history)]);
    ReleaseSRWLockShared(&traceLock);
}
extern "C" __declspec(dllexport) void QSStop() {
    closing=true;
    if (HWND h=endpoint.load()) PostMessageW(h,WM_NULL,0,0);
    if (loopThread && WaitForSingleObject(loopThread,1200)==WAIT_OBJECT_0) {
        CloseHandle(loopThread);
        loopThread=nullptr;
    }
}
