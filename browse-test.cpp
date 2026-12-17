#define QS_TEST
#include "main.cpp"
#include <commctrl.h>
#include <oleacc.h>
#include <stdio.h>
using namespace qs;
static int CALLBACK callback(HWND h,UINT m,LPARAM data,LPARAM){
    if (m==BFFM_INITIALIZED) SetWindowTextW(h,L"QS-folder-test");
    if (m==BFFM_SELCHANGED) {
        wchar_t path[MAX_PATH]={};
        SHGetPathFromIDListW((PCIDLIST_ABSOLUTE)data,path);
        int id = !_wcsicmp(path,L"C:\\Windows") ? 1 :
                 !_wcsicmp(path,L"C:\\Windows\\System32") ? 2 :
                 !_wcsicmp(path,L"C:\\Windows\\System32\\drivers") ? 3 : 0;
        SetPropW(h,L"QS-selection",(HANDLE)(INT_PTR)(id+1));
    }
    return 0;
}

HWND tcWindow;
const wchar_t* folder;
int queries;
LRESULT CALLBACK respond(HWND h,UINT msg,WPARAM w,LPARAM l){
    if(msg==WM_COPYDATA) {
        ++queries;
        COPYDATASTRUCT data={MAKEWORD('R','W'),(DWORD)((wcslen(folder)+1)*sizeof(wchar_t)),(void*)folder};
        return SendMessageW((HWND)w,msg,(WPARAM)h,(LPARAM)&data);
    }
    return DefWindowProcW(h,msg,w,l);
}
void pump(int ms) {
    ULONGLONG end=GetTickCount64()+ms;
    do {
        MSG msg;
        while(PeekMessageW(&msg,nullptr,0,0,PM_REMOVE)) DispatchMessageW(&msg);
        Sleep(5);
    } while(GetTickCount64()<end);
}
bool verify(HWND h,int expected,bool modern) {
    auto start=GetTickCount64();
    int before=queries;
    do {
        pump(20);
    } while((queries==before||jobs[0]) && GetTickCount64()-start<8500);
    // New-style Windows dialogs may defer BFFM_SELCHANGED until confirmation.
    // Check the actual PIDL returned by our child process for both variants.
    pump(225);
    int actual=(int)(INT_PTR)GetPropW(h,L"QS-selection")-1;
    bool selected=entries && wcsstr(history[(entries-1)%ARRAYSIZE(history)],ui(L"Folder selected in the tree",L"Папка выделена в дереве"));
    printf("folder=%d selected=%d queries=%d time=%llu open=%d\n",expected,selected,queries-before,
           GetTickCount64()-start,IsWindowVisible(h));
    return selected && (modern || actual==expected) && queries==before+1 && IsWindowVisible(h);
}
bool test(wchar_t* desk, bool modern){
    wchar_t exe[MAX_PATH],command[1024];
    GetModuleFileNameW(nullptr,exe,MAX_PATH);
    swprintf(command,1024,L"\"%ls\" %ls",exe,modern?L"new":L"classic");
    STARTUPINFOW si={};si.cb=sizeof(si);si.lpDesktop=desk;
    PROCESS_INFORMATION pi={};
    if(!CreateProcessW(exe,command,nullptr,nullptr,FALSE,0,nullptr,nullptr,&si,&pi))return false;
    CloseHandle(pi.hThread);
    HWND h=nullptr;
    for(int i=0;i<100 && (!h||!IsWindowVisible(h));++i) {
        Sleep(70); h=FindWindowW(L"#32770",L"QS-folder-test");
    }
    Sleep(300);
    Controls c;
    bool ok = h && c.scan(h) && c.tree && c.visible();
    printf("modern=%d recognized=%d\n",modern,ok);
    if (ok) {
        queries=0;
        folder=L"C:\\Windows\\";
        onChange(nullptr,EVENT_SYSTEM_FOREGROUND,tcWindow,0,0,0,0);
        foreground(h);
        pump(250);
        ok=registered && !queries;
        foreground(tcWindow);
        foreground(h);
        ok=verify(h,1,modern) && ok;
        folder=L"C:\\Windows\\System32";
        SendMessageW(host,WM_HOTKEY,hotkey,MAKELPARAM(MOD_CONTROL,'G'));
        ok=verify(h,2,modern) && ok;
        folder=L"C:\\Windows\\System32\\drivers\\";
        foreground(tcWindow);
        foreground(h);
        ok=verify(h,3,modern) && ok;
        foreground(tcWindow);
    }
    DWORD testPid=0;
    if (h && GetWindowThreadProcessId(h,&testPid) && testPid==pi.dwProcessId)
        PostMessageW(h,WM_COMMAND,IDOK,(LPARAM)GetDlgItem(h,IDOK));
    if(WaitForSingleObject(pi.hProcess,3000)!=WAIT_OBJECT_0) { TerminateProcess(pi.hProcess,1);ok=false; }
    DWORD code=1;
    GetExitCodeProcess(pi.hProcess,&code);
    if(code!=0 || WaitForSingleObject(pi.hProcess,0)!=WAIT_OBJECT_0)ok=false;
    CloseHandle(pi.hProcess);
    return ok;
}
int wmain(int argc,wchar_t** argv){
    setvbuf(stdout,nullptr,_IONBF,0);
    if(argc>1){
        OleInitialize(nullptr);
        BROWSEINFOW bi={}; bi.lpszTitle=L"Adding subfolders disabled";
        bi.ulFlags=BIF_RETURNONLYFSDIRS | BIF_NONEWFOLDERBUTTON;
        if(!wcscmp(argv[1],L"new"))bi.ulFlags |= BIF_NEWDIALOGSTYLE;
        bi.lpfn=callback;
        auto item=SHBrowseForFolderW(&bi);
        wchar_t path[MAX_PATH]={};
        if(item)SHGetPathFromIDListW(item,path);
        printf("Test app returned expected folder: %d\n",!_wcsicmp(path,L"C:\\Windows\\System32\\drivers"));
        CoTaskMemFree(item);
        OleUninitialize();
        return _wcsicmp(path,L"C:\\Windows\\System32\\drivers")?1:0;
    }
    wchar_t name[128];
    loadLanguage();
    swprintf(name,128,L"QS-browse-%lu",GetCurrentProcessId());
    HDESK desk=CreateDesktopW(name,nullptr,nullptr,0,GENERIC_ALL,nullptr);
    if(!desk||!SetThreadDesktop(desk))return 1;
    WNDCLASSW wc={};
    wc.lpfnWndProc=procedure;wc.hInstance=GetModuleHandle(nullptr);wc.lpszClassName=name;
    if(!RegisterClassW(&wc)) return 1;
    host=CreateWindowW(name,L"",0,0,0,0,0,nullptr,nullptr,wc.hInstance,nullptr);
    wc.lpfnWndProc=respond;wc.lpszClassName=L"TTOTAL_CMD";
    if(!RegisterClassW(&wc)) return 1;
    tcWindow=CreateWindowW(wc.lpszClassName,L"",0,0,0,0,0,nullptr,nullptr,wc.hInstance,nullptr);
    if (!host || !tcWindow) return 1;
    language=1;
    bool ok=test(name,true);
    language=2;
    ok=test(name,false)&&ok;
    printf("%s\n",ok?"PASS":"FAIL");
    return ok?0:1;
}
