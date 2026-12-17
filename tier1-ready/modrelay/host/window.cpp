#include <windows.h>
#include <atomic>
#include "ui/hub_ui.hpp"
#include "ui/window.hpp"
#include "guest_memory.hpp"

namespace {
std::atomic<bool> open{false};
DWORD WINAPI ui_thread(void* argument) {
    struct OpenGuard { ~OpenGuard() { open = false; } } guard;
    const auto module = static_cast<HMODULE>(argument);
    wchar_t path[32768]{};
    const auto length = GetModuleFileNameW(module, path, static_cast<DWORD>(std::size(path)));
    if (!length || length >= std::size(path)) return 1;
    const auto directory = std::filesystem::path(path).parent_path();
    try {
        modrelay::host::initialize_hub_ui(directory);
        const int result = modrelay::host::run_window(module,
            {L"ModRelayHubWindow", L"ModRelay", 1180, 850, {540, 420}},
            [&](float width, float height) { modrelay::host::run_hub_ui(directory, width, height); });
        modrelay::host::close_hub_ui();
        return result;
    } catch (...) {
        modrelay::host::close_hub_ui();
        return 1;
    }
}
}

extern "C" __declspec(dllexport) DWORD WINAPI OpenHubWindow(void*) {
    if (open.exchange(true)) return 0;
    // The remote Hub (RemoteHub) already runs in this process.
    if (!modrelay::host::claim_hub_process()) {
        open = false;
        return ERROR_ALREADY_EXISTS;
    }
    HMODULE module = nullptr;
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
            GET_MODULE_HANDLE_EX_FLAG_PIN, reinterpret_cast<LPCWSTR>(&OpenHubWindow), &module)) {
        open = false;
        return GetLastError();
    }
    const HANDLE worker = CreateThread(nullptr, 0, ui_thread, module, 0, nullptr);
    if (!worker) {
        open = false;
        return GetLastError();
    }
    CloseHandle(worker);
    return 0;
}
