#include <windows.h>
#include "launcher_picker.hpp"
#include <algorithm>
#include <filesystem>
#include <set>
#include <string>
#include <vector>

namespace {
constexpr int inject = 100, refresh = 101, process_list = 102, remote_box = 103;
struct Entry { DWORD pid; std::wstring label; };
struct Picker { HWND list{}, remote{}; DWORD selected{}; bool remote_hub{}; };

BOOL CALLBACK add_process(HWND hwnd, LPARAM context) {
    if (!IsWindowVisible(hwnd) || GetWindow(hwnd, GW_OWNER)) return TRUE;
    DWORD pid = 0;
    GetWindowThreadProcessId(hwnd, &pid);
    if (!pid || pid == GetCurrentProcessId()) return TRUE;
    const HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE, pid);
    if (!process) return TRUE;
    wchar_t image[32768]{};
    DWORD len = static_cast<DWORD>(std::size(image));
    BOOL wow = TRUE;
    const bool valid = IsWow64Process(process, &wow) && !wow &&
        QueryFullProcessImageNameW(process, 0, image, &len);
    CloseHandle(process);
    if (!valid) return TRUE;
    wchar_t title[512]{};
    if (!GetWindowTextW(hwnd, title, static_cast<int>(std::size(title)))) return TRUE;
    auto& entries = *reinterpret_cast<std::vector<Entry>*>(context);
    entries.push_back({pid, std::filesystem::path(image).filename().wstring() + L"  [" +
        std::to_wstring(pid) + L"]   " + title});
    return TRUE;
}
void load(HWND list) {
    SendMessageW(list, LB_RESETCONTENT, 0, 0);
    std::vector<Entry> entries;
    EnumWindows(add_process, reinterpret_cast<LPARAM>(&entries));
    std::sort(entries.begin(), entries.end(), [](const Entry& a, const Entry& b) {
        return _wcsicmp(a.label.c_str(), b.label.c_str()) < 0;
    });
    std::set<DWORD> seen;
    for (const auto& entry : entries) {
        if (!seen.insert(entry.pid).second) continue;
        const auto index = SendMessageW(list, LB_ADDSTRING, 0, reinterpret_cast<LPARAM>(entry.label.c_str()));
        if (index >= 0) SendMessageW(list, LB_SETITEMDATA, index, entry.pid);
    }
}
LRESULT CALLBACK picker_proc(HWND window, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_NCCREATE) {
        const auto& create = *reinterpret_cast<CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create.lpCreateParams));
    }
    auto* context = reinterpret_cast<Picker*>(GetWindowLongPtrW(window, GWLP_USERDATA));
    if (!context) return DefWindowProcW(window, message, wp, lp);
    auto& picker = *context;
    switch (message) {
    case WM_CREATE: {
        const auto module = GetModuleHandleW(nullptr);
        auto control = [&](const wchar_t* cls, const wchar_t* text, DWORD style,
                           int x, int y, int w, int h, int id) {
            auto hwnd = CreateWindowExW(0, cls, text, WS_CHILD | WS_VISIBLE | style, x, y, w, h,
                window, reinterpret_cast<HMENU>(static_cast<INT_PTR>(id)), module, nullptr);
            SendMessageW(hwnd, WM_SETFONT, reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)), TRUE);
            return hwnd;
        };
        control(L"STATIC", L"Select the emulator process / Sélectionne le processus de l’émulateur",
                0, 16, 16, 584, 24, 0);
        picker.list = control(L"LISTBOX", L"", WS_TABSTOP | WS_BORDER | WS_VSCROLL | LBS_NOTIFY |
            LBS_NOINTEGRALHEIGHT, 16, 46, 584, 256, process_list);
        // RemoteHub.dll: the Hub without its window, driven from the game's own menu.
        picker.remote = control(L"BUTTON", L"Remote Hub, controlled from the game's menu / "
            L"Hub à distance, piloté depuis le menu du jeu", WS_TABSTOP | BS_AUTOCHECKBOX, 16, 312, 584, 24, remote_box);
        SendMessageW(picker.remote, BM_SETCHECK, picker.remote_hub ? BST_CHECKED : BST_UNCHECKED, 0);
        control(L"BUTTON", L"Refresh / Actualiser", WS_TABSTOP, 16, 348, 160, 31, refresh);
        control(L"BUTTON", L"Load Hub / Ouvrir le Hub", WS_TABSTOP | BS_DEFPUSHBUTTON,
            405, 348, 195, 31, inject);
        load(picker.list);
        return 0;
    }
    case WM_COMMAND:
        if (LOWORD(wp) == refresh) load(picker.list);
        if (LOWORD(wp) == inject || (LOWORD(wp) == process_list && HIWORD(wp) == LBN_DBLCLK)) {
            const auto index = SendMessageW(picker.list, LB_GETCURSEL, 0, 0);
            if (index != LB_ERR) {
                picker.selected = static_cast<DWORD>(SendMessageW(picker.list, LB_GETITEMDATA, index, 0));
                picker.remote_hub = SendMessageW(picker.remote, BM_GETCHECK, 0, 0) == BST_CHECKED;
                DestroyWindow(window);
            }
        }
        return 0;
    case WM_DESTROY:
        PostQuitMessage(0);
        return 0;
    }
    return DefWindowProcW(window, message, wp, lp);
}
}

DWORD pick_process(bool& remote) {
    const auto module = GetModuleHandleW(nullptr);
    constexpr wchar_t cls_name[] = L"ModRelayLauncher";
    WNDCLASSW cls{};
    cls.lpfnWndProc = picker_proc;
    cls.hInstance = module;
    cls.lpszClassName = cls_name;
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hbrBackground = GetSysColorBrush(COLOR_WINDOW);
    if (!RegisterClassW(&cls)) return 0;
    Picker picker;
    picker.remote_hub = remote;
    auto hwnd = CreateWindowExW(0, cls_name, L"ModRelay Launcher", WS_OVERLAPPED | WS_CAPTION |
        WS_SYSMENU, CW_USEDEFAULT, CW_USEDEFAULT, 634, 428, nullptr, nullptr, module, &picker);
    if (!hwnd) return 0;
    ShowWindow(hwnd, SW_SHOW);
    MSG message{};
    while (GetMessageW(&message, nullptr, 0, 0) > 0)
        if (!IsDialogMessageW(hwnd, &message)) {
            TranslateMessage(&message);
            DispatchMessageW(&message);
        }
    remote = picker.remote_hub;
    return picker.selected;
}
