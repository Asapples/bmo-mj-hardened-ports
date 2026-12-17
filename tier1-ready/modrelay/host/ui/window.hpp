#pragma once
#ifdef _WIN32
#include <windows.h>
#else
using HMODULE = void*;
struct POINT { long x, y; };
#endif
#include <functional>

namespace modrelay::host {
inline HMODULE window_module() {
#ifdef _WIN32
    return GetModuleHandleW(nullptr);
#else
    return nullptr;
#endif
}
struct WindowOptions {
    const wchar_t* class_name;
    const wchar_t* title;
    int width, height;
    POINT minimum;
};
int run_window(HMODULE module, const WindowOptions&, const std::function<void(float, float)>& draw);
void notification_sound();
}
