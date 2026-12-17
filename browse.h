#pragma once
#include "folders.h"
#include <atomic>
#include <commctrl.h>
#include <oleacc.h>

namespace qs {
enum class BrowseResult { inactive, selected, unavailable, notFound, interrupted };

struct FolderTree {
    HWND dialog;
    HWND tree;
    const std::atomic<ULONG>& generation;
    ULONG token;
    ULONGLONG deadline;
    Com<IAccessible> accessible;
    LPARAM original = 0;

    bool active() const {
        return generation.load() == token && GetTickCount64() < deadline &&
#ifndef QS_TEST
            GetForegroundWindow() == dialog &&
#endif
            IsWindowEnabled(dialog) && IsWindowVisible(tree) && IsChild(dialog,tree);
    }
    // Only scalar item handles and IDs cross the process boundary. The shell
    // owns the tree. MSAA marshals its item names to this thread.
    LRESULT send(UINT message, WPARAM w, LPARAM l) const {
        DWORD_PTR value = 0;
        if (active() && SendMessageTimeoutW(tree,message,w,l,
                SMTO_ABORTIFHUNG|SMTO_ERRORONEXIT,350,&value)) return (LRESULT)value;
        return 0;
    }
    LPARAM item(UINT relation, LPARAM parent=0) const {
        return send(TVM_GETNEXTITEM,relation,parent);
    }
    bool untouched() const {
        return active() && item(TVGN_CARET)==original && active();
    }
    bool matches(LPARAM node, const wchar_t* raw, const wchar_t* display, bool drive) {
        VARIANT child = {};
        child.vt = VT_I4;
        child.lVal = (LONG)send(TVM_MAPHTREEITEMTOACCID,(WPARAM)node,0);
        if (child.lVal <= 0) return false;
        BSTR name = nullptr;
        if (FAILED(accessible->get_accName(child,&name)) || !name) return false;
        bool found = (raw && !_wcsicmp(name,raw)) ||
                     (display && *display && !_wcsicmp(name,display));
        if (!found && drive) {
            wchar_t marker[] = L"(C:)";
            marker[1] = raw[0];
            found = StrStrIW(name,marker)!=nullptr;
        }
        SysFreeString(name);
        return found;
    }
    LPARAM descend(LPARAM parent, const wchar_t* raw, const wchar_t* display,
                   bool drive=false) {
        if (!parent || !untouched()) return 0;
        if (!(send(TVM_GETITEMSTATE,(WPARAM)parent,TVIS_EXPANDED) & TVIS_EXPANDED))
            send(TVM_EXPAND,TVE_EXPAND,parent);
        // The namespace control can populate children asynchronously.
        ULONGLONG until = GetTickCount64()+800;
        do {
            for (LPARAM it=item(TVGN_CHILD,parent); it && active(); it=item(TVGN_NEXT,it)) {
                if (matches(it,raw,display,drive)) return it;
            }
            if (!untouched()) return 0;
            Sleep(40);
        } while (GetTickCount64() < until);
        return 0;
    }
    BrowseResult select(const wchar_t* path) {
        if (!fileSystemPath(path) || path[1]!=L':') return BrowseResult::unavailable;
        if (!active() || FAILED(AccessibleObjectFromWindow(tree,OBJID_CLIENT,
                             IID_IAccessible,(void**)&accessible.p)) || !accessible.p)
            return BrowseResult::unavailable;
        original = item(TVGN_CARET);
        LPARAM root = item(TVGN_ROOT);
        PIDLIST_ABSOLUTE computer = nullptr;
        if (!root || FAILED(SHGetSpecialFolderLocation(nullptr,CSIDL_DRIVES,&computer)) ||
            !computer) return BrowseResult::unavailable;
        SHFILEINFOW info = {};
        SHGetFileInfoW(reinterpret_cast<LPCWSTR>(computer),0,&info,sizeof(info),
                       SHGFI_PIDL | SHGFI_DISPLAYNAME);
        CoTaskMemFree(computer);
        if (!*info.szDisplayName) return BrowseResult::unavailable;
        LPARAM pc = matches(root,nullptr,info.szDisplayName,false) ? root :
                    descend(root,nullptr,info.szDisplayName);
        wchar_t drive[] = {path[0], L':', 0};
        Path prefix = {path[0], L':', L'\\', 0};
        info = {};
        SHGetFileInfoW(prefix,0,&info,sizeof(info),SHGFI_DISPLAYNAME);
        LPARAM node = descend(pc,drive,info.szDisplayName,true);
        // Walk the real drive path. Avoid guessing by leaf name among pinned
        // locations, where multiple entries can have the same caption.
        size_t used = 3;
        while (node && path[used]) {
            size_t count = wcscspn(path+used,L"\\");
            if (!count || used+count>=capacity) return BrowseResult::notFound;
            wmemcpy(prefix+used,path+used,count);
            prefix[used+count] = 0;
            info = {};
            SHGetFileInfoW(prefix,0,&info,sizeof(info),SHGFI_DISPLAYNAME);
            node = descend(node,prefix+used,info.szDisplayName);
            used += count;
            if (path[used]) {
                if (used+1>=capacity) return BrowseResult::notFound;
                prefix[used++] = L'\\';
                prefix[used] = 0;
            }
        }
        if (!untouched()) return BrowseResult::interrupted;
        if (!node) return BrowseResult::notFound;
        if (node != original) send(TVM_SELECTITEM,TVGN_CARET,node);
        if (item(TVGN_CARET) != node) return BrowseResult::notFound;
        send(TVM_ENSUREVISIBLE,0,node);
        return BrowseResult::selected;
    }
};
}
