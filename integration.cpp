#define QS_TEST
#include "main.cpp"
#include <stdio.h>
#include <assert.h>

namespace {
wchar_t title[128];
const wchar_t* source = L"C:\\Windows\\";
int requests = 0;
LRESULT CALLBACK manager(HWND h, UINT m, WPARAM w, LPARAM l) {
    if (m == WM_COPYDATA) {
        auto* data = reinterpret_cast<COPYDATASTRUCT*>(l);
        assert(data->dwData == MAKEWORD('G','W') && data->cbData == 3);
        assert(!memcmp(data->lpData,"SP",3));
        ++requests;
        COPYDATASTRUCT reply = { MAKEWORD('R','W'),
            (DWORD)((wcslen(source)+1)*sizeof(wchar_t)), (void*)source };
        return SendMessageW((HWND)w,WM_COPYDATA,(WPARAM)h,(LPARAM)&reply);
    }
    return DefWindowProcW(h,m,w,l);
}
struct Dialog { HDESK desk; bool save; };
unsigned __stdcall show(void* param) {
    auto& options = *static_cast<Dialog*>(param);
    if (!SetThreadDesktop(options.desk)) return 1;
    CoInitialize(NULL);
    IFileDialog* dialog = nullptr;
    HRESULT hr = CoCreateInstance(options.save ? CLSID_FileSaveDialog : CLSID_FileOpenDialog,
                                  nullptr,CLSCTX_INPROC_SERVER,IID_PPV_ARGS(&dialog));
    if (dialog) {
        dialog->SetTitle(title);
        dialog->SetOptions(FOS_DONTADDTORECENT|FOS_FORCEFILESYSTEM);
        dialog->SetFileName(L"KEEP.txt");
        hr = dialog->Show(NULL);
        dialog->Release();
    }
    CoUninitialize();
    return hr == HRESULT_FROM_WIN32(ERROR_CANCELLED) ? 0 : 1;
}
void pump(int ms) {
    ULONGLONG end = GetTickCount64()+ms;
    while(GetTickCount64()<end) {
        MSG msg;
        while(PeekMessageW(&msg,NULL,0,0,PM_REMOVE)) DispatchMessageW(&msg);
        Sleep(5);
    }
}
bool check(HWND h, const wchar_t* expected) {
    Controls c;
    if (!c.scan(h)) return false;
    wchar_t folder[512]={},file[512]={};
    SendMessageW(c.crumbs,WM_GETTEXT,512,(LPARAM)folder);
    SendMessageW(c.filename,WM_GETTEXT,512,(LPARAM)file);
    const wchar_t* match=StrStrIW(folder,expected);
    bool path = match && (match[wcslen(expected)] == 0 || !wcscmp(match+wcslen(expected),L"\\"));
    bool filename = !wcscmp(file,L"KEEP.txt");
    printf("  Address: %ls, focus id=%d, old=%d, tries=%d\n",folder,GetDlgCtrlID(focusIn(h)),GetDlgCtrlID(oldFocus),attempts);
    printf("  path=%d filename=%d queries=%d\n",path,filename,requests);
    return path && filename;
}
bool waitForFolder(HWND h, const wchar_t* expected) {
    ULONGLONG start=GetTickCount64();
    while(GetTickCount64()-start < 2800) {
        pump(25);
        Controls c;
        if (!c.scan(h) || !IsWindowVisible(c.crumbs) || focusIn(h)!=c.filename) continue;
        wchar_t folder[512]={};
        SendMessageW(c.crumbs,WM_GETTEXT,512,(LPARAM)folder);
        const wchar_t* found=StrStrIW(folder,expected);
        if (found && !_wcsicmp(found,expected)) { pump(75); break; }
    }
    printf("  elapsed=%llu ms\n",GetTickCount64()-start);
    return check(h,expected);
}
bool runDialog(HDESK desk, HWND tcWindow, bool save) {
    printf("Testing %s\n",save?"Save":"Open");
    Dialog options={desk,save};
    HANDLE th=(HANDLE)_beginthreadex(NULL,0,show,&options,0,NULL);
    HWND h=nullptr;
    Controls c;
    for(int i=0; i<100; i++){
        Sleep(100); h=FindWindowW(L"#32770",title);
        if(h && c.scan(h) && c.filename && IsWindowVisible(c.crumbs)) break;
    }
    if(!h || !c.filename) {
        printf("Dialog not ready %p %p %p\n",h,c.address,c.crumbs);
        if(h) EnumChildWindows(h,[](HWND child,LPARAM)->BOOL{
            wchar_t cls[128]={};GetClassNameW(child,cls,128);
            if(isClass(child,L"Edit") || isClass(child,L"ComboBox"))
                printf("%ls id %d visible %d\n",cls,GetDlgCtrlID(child),IsWindowVisible(child));
            return TRUE;
        },0);
    }
    if (!h) return false;
    pump(300);
    requests=0;
    source=L"C:\\Windows\\";
    onChange(NULL,EVENT_SYSTEM_FOREGROUND,tcWindow,0,0,0,0);
    foreground(h);
    pump(180);
    bool ok = requests == 0 && registered;
    printf("  no initial jump=%d shortcut registered=%d\n",requests==0,registered);
    foreground(tcWindow);
    foreground(h);
    pump(1500);
    ok = check(h,L"C:\\Windows") && requests==1 && ok;
    source=L"C:\\Windows\\System32\\";
    SendMessageW(host,WM_HOTKEY,hotkey,MAKELPARAM(MOD_CONTROL,'G'));
    pump(1500);
    ok = check(h,L"System32") && requests==2 && ok;
    HWND intermediate=CreateWindowW(L"Static",L"Owner",WS_POPUP,0,0,0,0,NULL,NULL,NULL,NULL);
    for (int n=0; n<10; ++n) {
        const wchar_t* expected=(n%2==0) ? L"C:\\Windows\\System32\\drivers" : L"C:\\Windows\\System32";
        source=expected;
        int before=requests;
        if (n%4==2) foreground(intermediate);
        foreground(tcWindow);
        if (n%4==0) foreground(intermediate);
        foreground(h);
        printf("  case %d, intermediate=%d, before=%d\n",n,n%2==0,before);
        ok=waitForFolder(h,expected) && requests==before+1 && ok;
    }
    int before = requests;
    source=L"C:\\Windows\\System32\\drivers";
    foreground(tcWindow);
    foreground(h);
    pump(20);
    foreground(intermediate);
    foreground(h);
    printf("  interrupted return\n");
    ok = waitForFolder(h,source) && requests==before+1 && ok;
    // Neither an unrelated popup nor disabled automatic mode should move us.
    before=requests;
    source=L"C:\\Windows";
    foreground(intermediate);
    foreground(h);
    pump(200);
    autoswitch=false;
    foreground(tcWindow);
    foreground(h);
    pump(200);
    autoswitch=true;
    printf("  no spurious requests=%d\n",requests==before);
    ok=ok && requests==before;
    DestroyWindow(intermediate);
    foreground(tcWindow);
    ok = ok && !registered;
    PostMessageW(h,WM_CLOSE,0,0);
    WaitForSingleObject(th,2000);
    DWORD code=1;
    GetExitCodeThread(th,&code);
    CloseHandle(th);
    return ok && code==0;
}
}
int wmain() {
    setvbuf(stdout,nullptr,_IONBF,0);
    loadLanguage();
    language=1;
    assert(!wcscmp(ui(L"Exit",L"Выход"),L"Exit"));
    language=2;
    assert(!wcscmp(ui(L"Exit",L"Выход"),L"Выход"));
    language=0;
    assert(useRussian(0)==(PRIMARYLANGID(GetUserDefaultUILanguage())==LANG_RUSSIAN));
    assert(fileSystemPath(L"C:\\"));
    assert(fileSystemPath(L"\\\\server\\share\\folder"));
    assert(!fileSystemPath(L"\\\\Plugin"));
    assert(!fileSystemPath(L"ftp://example"));
    assert(!fileSystemPath(L"not a folder"));
    assert(!fileSystemPath(L"C:\\*.txt"));
    swprintf(title,128,L"QS-test-%lu",GetCurrentProcessId());
    HDESK desk=CreateDesktopW(title,NULL,NULL,0,GENERIC_ALL,NULL);
    if(!desk||!SetThreadDesktop(desk))return 1;
    WNDCLASSW wc={};
    wc.lpfnWndProc=procedure;wc.hInstance=GetModuleHandle(NULL);wc.lpszClassName=title;
    if(!RegisterClassW(&wc))return 1;
    host=CreateWindowW(title,L"",0,0,0,0,0,NULL,NULL,wc.hInstance,NULL);
    wc.lpszClassName=L"TTOTAL_CMD";wc.lpfnWndProc=manager;
    if(!RegisterClassW(&wc))return 1;
    HWND tcWindow=CreateWindowW(wc.lpszClassName,L"Unpinned: C:\\",0,0,0,0,0,NULL,NULL,wc.hInstance,NULL);
    if(!host||!tcWindow)return 1;
    language=1;
    bool ok=runDialog(desk,tcWindow,true);
    language=2;
    ok=runDialog(desk,tcWindow,false) && ok;
    printf("%s\n",ok?"PASS":"FAIL");
    return ok?0:1;
}

