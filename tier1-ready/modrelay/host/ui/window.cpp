#include <windows.h>
#include <filesystem>
#include <wrl/client.h>
#include <d3d11.h>
#include "imgui.h"
#include "imgui_impl_dx11.h"
#include "imgui_impl_win32.h"
#include "window.hpp"
#include "ui_theme.hpp"

extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND, UINT, WPARAM, LPARAM);

void modrelay::host::notification_sound() { MessageBeep(MB_OK); }

namespace {
using Microsoft::WRL::ComPtr;

struct Window {
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> context;
    ComPtr<IDXGISwapChain> swap;
    ComPtr<ID3D11RenderTargetView> target;
    UINT width{}, height{};
    bool closing = false;
    POINT minimum{};

    bool make_target() {
        ComPtr<ID3D11Texture2D> buffer;
        return SUCCEEDED(swap->GetBuffer(0, IID_PPV_ARGS(buffer.GetAddressOf()))) &&
            SUCCEEDED(device->CreateRenderTargetView(buffer.Get(), nullptr, &target));
    }
    bool create_device(HWND hwnd) {
        DXGI_SWAP_CHAIN_DESC desc{};
        desc.BufferCount = 2;
        desc.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
        desc.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
        desc.OutputWindow = hwnd;
        desc.SampleDesc.Count = 1;
        desc.Windowed = TRUE;
        desc.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;
        auto create = [&](D3D_DRIVER_TYPE type) {
            return D3D11CreateDeviceAndSwapChain(nullptr, type, nullptr, 0, nullptr, 0,
                D3D11_SDK_VERSION, &desc, swap.ReleaseAndGetAddressOf(),
                device.ReleaseAndGetAddressOf(), nullptr, context.ReleaseAndGetAddressOf());
        };
        return (SUCCEEDED(create(D3D_DRIVER_TYPE_HARDWARE)) ||
            SUCCEEDED(create(D3D_DRIVER_TYPE_WARP))) && make_target();
    }
    bool resize() {
        if (!width || !height) return true;
        context->OMSetRenderTargets(0, nullptr, nullptr);
        target.Reset();
        const auto result = swap->ResizeBuffers(0, width, height, DXGI_FORMAT_UNKNOWN, 0);
        width = height = 0;
        return SUCCEEDED(result) && make_target();
    }
};

LRESULT CALLBACK window_proc(HWND hwnd, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_NCCREATE) {
        const auto* create = reinterpret_cast<const CREATESTRUCTW*>(lp);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(create->lpCreateParams));
    }
    auto* window = reinterpret_cast<Window*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
    if (ImGui::GetCurrentContext() && ImGui_ImplWin32_WndProcHandler(hwnd, message, wp, lp))
        return 1;
    switch (message) {
    case WM_GETMINMAXINFO: {
        auto& minimum = reinterpret_cast<MINMAXINFO*>(lp)->ptMinTrackSize;
        if (window) minimum = window->minimum;
        return 0;
    }
    case WM_SIZE:
        if (window && wp != SIZE_MINIMIZED) {
            window->width = LOWORD(lp);
            window->height = HIWORD(lp);
        }
        return 0;
    case WM_CLOSE:
        if (window) window->closing = true;
        return 0;
    case WM_SYSCOMMAND:
        if ((wp & 0xfff0) == SC_KEYMENU) return 0;
        break;
    }
    return DefWindowProcW(hwnd, message, wp, lp);
}

}

int modrelay::host::run_window(HMODULE module, const WindowOptions& options, const std::function<void(float, float)>& draw) {
    WNDCLASSW cls{};
    cls.lpfnWndProc = window_proc;
    cls.hInstance = module;
    cls.lpszClassName = options.class_name;
    cls.hCursor = LoadCursorW(nullptr, IDC_ARROW);
    cls.hIcon = LoadIconW(module, MAKEINTRESOURCEW(106));
    if (!RegisterClassW(&cls) && GetLastError() != ERROR_CLASS_ALREADY_EXISTS) return 1;
    Window state;
    state.minimum = options.minimum;
    const int width = std::min(options.width, GetSystemMetrics(SM_CXSCREEN) - 20);
    const int height = std::min(options.height, GetSystemMetrics(SM_CYSCREEN) - 70);
    const auto hwnd = CreateWindowExW(0, options.class_name, options.title, WS_OVERLAPPEDWINDOW,
        CW_USEDEFAULT, CW_USEDEFAULT, width, height, nullptr, nullptr, module, &state);
    if (!hwnd) return 1;
    if (!state.create_device(hwnd)) {
        DestroyWindow(hwnd);
        return 1;
    }

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGui::GetIO().IniFilename = nullptr;
    ImGui::GetIO().ConfigFlags |= ImGuiConfigFlags_NavEnableKeyboard;
    modrelay_ui::fonts(module);
    modrelay_ui::load_art(module, state.device.Get());
    const bool win32 = ImGui_ImplWin32_Init(hwnd);
    const bool dx11 = win32 && ImGui_ImplDX11_Init(state.device.Get(), state.context.Get());
    bool rendered = dx11;
    if (dx11) {
        try {
            ShowWindow(hwnd, SW_SHOWNORMAL);
            while (!state.closing) {
                MSG msg{};
                while (PeekMessageW(&msg, hwnd, 0, 0, PM_REMOVE)) {
                    TranslateMessage(&msg);
                    DispatchMessageW(&msg);
                }
                if (state.closing || !state.resize()) break;
                if (IsIconic(hwnd)) { Sleep(50); continue; }
                ImGui_ImplDX11_NewFrame();
                ImGui_ImplWin32_NewFrame();
                ImGui::NewFrame();
                const auto size = ImGui::GetIO().DisplaySize;
                draw(size.x, size.y);
                ImGui::Render();
                constexpr float clear[]{0.94f, 0.92f, 0.87f, 1.f};
                state.context->OMSetRenderTargets(1, state.target.GetAddressOf(), nullptr);
                state.context->ClearRenderTargetView(state.target.Get(), clear);
                ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
                const auto result = state.swap->Present(1, 0);
                if (FAILED(result)) break;
                if (result == DXGI_STATUS_OCCLUDED) Sleep(50);
            }
        } catch (...) {
            rendered = false;
            OutputDebugStringW(L"ModRelay window rendering failed.");
        }

        ImGui_ImplDX11_Shutdown();
    }
    if (win32) ImGui_ImplWin32_Shutdown();
    modrelay_ui::cleanup_art();
    ImGui::DestroyContext();
    DestroyWindow(hwnd);
    return rendered ? 0 : 1;
}
