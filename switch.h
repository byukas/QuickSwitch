#pragma once
#include "folders.h"

namespace qs {
// An owner window, task switcher or popup can take focus on either leg.
// Only recognizing a different file dialog replaces the remembered one.
struct SwitchState {
    HWND dialog = nullptr;
    HWND manager = nullptr;
    HWND previous = nullptr;
    HWND remembered = nullptr;
    DWORD thread = 0;
    bool visited = false;

    void change(HWND h) {
        previous = h;
        dialog = nullptr;
        if (remembered && GetWindowThreadProcessId(remembered,nullptr) != thread) {
            remembered = nullptr;
            visited = false;
        }
        if (isManager(h)) {
            manager = h;
            visited = remembered != nullptr;
        }
    }

    bool recognize(HWND h) {
        if (h != previous) return false;
        dialog = h;
        if (remembered != h) {
            remembered = h;
            thread = GetWindowThreadProcessId(h,nullptr);
            visited = false;
        }
        return visited;
    }
};
}
