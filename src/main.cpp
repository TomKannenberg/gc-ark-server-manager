#include <windows.h>
#include <dwmapi.h>
#include <d3d11.h>
#include <shlobj.h>
#include <tchar.h>
#include <cstdio>
#include <cstdlib>
#include <cstring>

#include "imgui.h"
#include "backends/imgui_impl_win32.h"
#include "backends/imgui_impl_dx11.h"

#include "ui_app.hpp"

#pragma comment(lib, "dwmapi.lib")

static ID3D11Device* g_pd3dDevice = nullptr;
static ID3D11DeviceContext* g_pd3dDeviceContext = nullptr;
static IDXGISwapChain* g_pSwapChain = nullptr;
static ID3D11RenderTargetView* g_mainRenderTargetView = nullptr;

static void EnableDebugConsoleIfRequested() {
    const char* env = std::getenv("ARKSM_DEBUG_CONSOLE");
    if (!env || !*env || std::strcmp(env, "0") == 0) return;
    AllocConsole();
    FILE* fp = nullptr;
    freopen_s(&fp, "CONOUT$", "w", stdout);
    freopen_s(&fp, "CONOUT$", "w", stderr);
    freopen_s(&fp, "CONIN$", "r", stdin);
    SetConsoleOutputCP(CP_UTF8);
    SetConsoleTitleA("ARKServerManager Debug");
    setvbuf(stdout, nullptr, _IONBF, 0);
    setvbuf(stderr, nullptr, _IONBF, 0);
    std::fprintf(stdout, "Debug console enabled.\n");
    std::fflush(stdout);
}

static bool FileExists(const char* path) {
    DWORD attr = GetFileAttributesA(path);
    return (attr != INVALID_FILE_ATTRIBUTES) && !(attr & FILE_ATTRIBUTE_DIRECTORY);
}

static std::string GetAppDataDir() {
    char path[MAX_PATH] = {};
    if (SUCCEEDED(SHGetFolderPathA(nullptr, CSIDL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, path))) {
        std::string dir = std::string(path) + "\\ARKServerManager";
        CreateDirectoryA(dir.c_str(), nullptr);
        return dir;
    }
    return ".";
}

#ifndef DWMWA_WINDOW_CORNER_PREFERENCE
#define DWMWA_WINDOW_CORNER_PREFERENCE 33
#endif
#ifndef DWMWCP_ROUND
#define DWMWCP_ROUND 2
#endif

struct WindowDragState {
    bool wasDragged = false;
    bool mouseRecent = false;
    DWORD lastTime = 0;
    DWORD doubleClickTime = GetDoubleClickTime();
    POINT lastMousePos = {};
    bool restoredFromMax = false;
};

static void SetRoundedEdges(HWND hwnd, int width, int height) {
    constexpr unsigned char kRoundedEdge = 10;
    HRGN rgn = CreateRoundRectRgn(0, 0, width, height, kRoundedEdge, kRoundedEdge);
    SetWindowRgn(hwnd, rgn, TRUE);
}

static void RenderBlur(HWND hwnd) {
    struct ACCENTPOLICY {
        int na;
        int nf;
        int nc;
        int nA;
    };
    struct WINCOMPATTRDATA {
        int na;
        PVOID pd;
        ULONG ul;
    };

    HMODULE user32 = LoadLibraryA("user32.dll");
    if (!user32) return;
    using SetWindowCompositionAttributeFn = BOOL(WINAPI*)(HWND, WINCOMPATTRDATA*);
    auto setAttr = reinterpret_cast<SetWindowCompositionAttributeFn>(
        GetProcAddress(user32, "SetWindowCompositionAttribute"));
    if (setAttr) {
        ACCENTPOLICY policy = { 3, 0, 0, 0 };
        WINCOMPATTRDATA data = { 19, &policy, sizeof(ACCENTPOLICY) };
        setAttr(hwnd, &data);
    }
    FreeLibrary(user32);
}

static void EnableWindowEffects(HWND hwnd) {
    SetWindowLong(hwnd, GWL_STYLE, GetWindowLong(hwnd, GWL_STYLE) & (WS_SYSMENU));
    SetWindowLongA(hwnd, GWL_EXSTYLE, GetWindowLong(hwnd, GWL_EXSTYLE) | WS_EX_LAYERED);
    constexpr BYTE kWindowAlpha = 250;
    SetLayeredWindowAttributes(hwnd, RGB(0, 0, 0), kWindowAlpha, LWA_ALPHA);

    RenderBlur(hwnd);

    MARGINS margins = { -1 };
    DwmExtendFrameIntoClientArea(hwnd, &margins);

    int pref = DWMWCP_ROUND;
    DwmSetWindowAttribute(hwnd, DWMWA_WINDOW_CORNER_PREFERENCE, &pref, sizeof(int));
}

static void HandleWindowDrag(HWND hwnd, float titleBarHeight, bool titleBarHovered) {
    static WindowDragState drag;
    if (titleBarHovered && ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left)) {
        if (IsZoomed(hwnd)) {
            ShowWindow(hwnd, SW_RESTORE);
        } else {
            ShowWindow(hwnd, SW_MAXIMIZE);
        }
        drag.wasDragged = false;
        drag.mouseRecent = false;
        return;
    }
    POINT cursorpos;
    GetCursorPos(&cursorpos);
    bool dragging = ImGui::IsMouseDown(ImGuiMouseButton_Left);
    if (!dragging) {
        drag.restoredFromMax = false;
    }

    if (IsZoomed(hwnd) && titleBarHovered && dragging &&
        ImGui::IsMouseDragging(ImGuiMouseButton_Left, 2.0f) && !drag.restoredFromMax) {
        WINDOWPLACEMENT wp = { sizeof(wp) };
        GetWindowPlacement(hwnd, &wp);
        RECT maxRect;
        GetWindowRect(hwnd, &maxRect);
        float maxWidth = static_cast<float>(maxRect.right - maxRect.left);
        float frac = maxWidth > 0.0f ? (cursorpos.x - maxRect.left) / maxWidth : 0.5f;

        int normalWidth = wp.rcNormalPosition.right - wp.rcNormalPosition.left;
        int normalHeight = wp.rcNormalPosition.bottom - wp.rcNormalPosition.top;

        ShowWindow(hwnd, SW_RESTORE);

        MONITORINFO mi = { sizeof(mi) };
        HMONITOR mon = MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST);
        GetMonitorInfo(mon, &mi);

        int newLeft = static_cast<int>(cursorpos.x - frac * normalWidth);
        int newTop = static_cast<int>(cursorpos.y - titleBarHeight * 0.5f);
        if (newLeft < mi.rcWork.left) newLeft = mi.rcWork.left;
        if (newLeft > mi.rcWork.right - normalWidth) newLeft = mi.rcWork.right - normalWidth;
        if (newTop < mi.rcWork.top) newTop = mi.rcWork.top;
        if (newTop > mi.rcWork.bottom - normalHeight) newTop = mi.rcWork.bottom - normalHeight;

        SetWindowPos(hwnd, nullptr, newLeft, newTop, 0, 0, SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE);
        drag.lastMousePos = cursorpos;
        drag.restoredFromMax = true;
    }
    POINT client = cursorpos;
    ScreenToClient(hwnd, &client);

    bool isWindowDragged = dragging;
    if (isWindowDragged) {
        if (!drag.mouseRecent && !drag.wasDragged && titleBarHovered && client.y < static_cast<LONG>(titleBarHeight)) {
            drag.wasDragged = true;
            drag.lastTime = GetTickCount();
        } else if (drag.wasDragged || (GetTickCount() - drag.lastTime) <= drag.doubleClickTime) {
            drag.wasDragged = true;
        } else {
            isWindowDragged = false;
            drag.mouseRecent = true;
        }
    } else {
        drag.wasDragged = false;
        drag.mouseRecent = false;
    }

    if (isWindowDragged && drag.wasDragged) {
        POINT currentPos;
        GetCursorPos(&currentPos);

        int dx = currentPos.x - drag.lastMousePos.x;
        int dy = currentPos.y - drag.lastMousePos.y;

        RECT windowRect;
        GetWindowRect(hwnd, &windowRect);
        SetWindowPos(
            hwnd,
            nullptr,
            windowRect.left + dx,
            windowRect.top + dy,
            0,
            0,
            SWP_NOSIZE | SWP_NOZORDER
        );

        drag.lastMousePos = currentPos;
    } else {
        GetCursorPos(&drag.lastMousePos);
    }
}

static void ApplyObsidianStyle() {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding = ImVec2(14.0f, 12.0f);
    style.FramePadding = ImVec2(10.0f, 6.0f);
    style.CellPadding = ImVec2(10.0f, 6.0f);
    style.ItemSpacing = ImVec2(10.0f, 8.0f);
    style.ItemInnerSpacing = ImVec2(8.0f, 6.0f);
    style.ScrollbarSize = 14.0f;
    style.GrabMinSize = 12.0f;

    style.WindowRounding = 16.0f;
    style.ChildRounding = 14.0f;
    style.FrameRounding = 10.0f;
    style.PopupRounding = 14.0f;
    style.ScrollbarRounding = 12.0f;
    style.GrabRounding = 10.0f;
    style.TabRounding = 10.0f;

    style.WindowBorderSize = 1.0f;
    style.FrameBorderSize = 1.0f;
    style.PopupBorderSize = 1.0f;
    style.TabBorderSize = 1.0f;

    ImVec4 text = ImVec4(0.95f, 0.94f, 1.00f, 1.00f);
    ImVec4 muted = ImVec4(0.78f, 0.73f, 1.00f, 0.86f);
    ImVec4 panel = ImVec4(0.07f, 0.05f, 0.12f, 0.94f);
    ImVec4 panelAlt = ImVec4(0.08f, 0.05f, 0.14f, 0.90f);
    ImVec4 border = ImVec4(0.25f, 0.12f, 0.45f, 0.50f);
    ImVec4 accent = ImVec4(0.49f, 0.23f, 0.93f, 0.90f);
    ImVec4 accentSoft = ImVec4(0.62f, 0.34f, 0.97f, 0.70f);
    ImVec4 accentGlow = ImVec4(0.13f, 0.82f, 0.93f, 0.45f);

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text] = text;
    colors[ImGuiCol_TextDisabled] = ImVec4(0.62f, 0.55f, 0.78f, 0.78f);
    colors[ImGuiCol_WindowBg] = ImVec4(0.04f, 0.03f, 0.08f, 0.98f);
    colors[ImGuiCol_ChildBg] = ImVec4(0.05f, 0.04f, 0.10f, 0.88f);
    colors[ImGuiCol_PopupBg] = ImVec4(0.06f, 0.04f, 0.12f, 0.98f);
    colors[ImGuiCol_Border] = border;
    colors[ImGuiCol_BorderShadow] = ImVec4(0, 0, 0, 0);

    colors[ImGuiCol_FrameBg] = panel;
    colors[ImGuiCol_FrameBgHovered] = ImVec4(0.14f, 0.08f, 0.24f, 0.95f);
    colors[ImGuiCol_FrameBgActive] = ImVec4(0.18f, 0.10f, 0.30f, 0.98f);

    colors[ImGuiCol_TitleBg] = ImVec4(0.07f, 0.05f, 0.13f, 0.95f);
    colors[ImGuiCol_TitleBgActive] = ImVec4(0.10f, 0.06f, 0.18f, 0.98f);
    colors[ImGuiCol_TitleBgCollapsed] = ImVec4(0.04f, 0.03f, 0.08f, 0.80f);
    colors[ImGuiCol_MenuBarBg] = ImVec4(0.06f, 0.04f, 0.12f, 0.95f);

    colors[ImGuiCol_ScrollbarBg] = ImVec4(0.04f, 0.03f, 0.08f, 0.70f);
    colors[ImGuiCol_ScrollbarGrab] = ImVec4(0.36f, 0.20f, 0.62f, 0.60f);
    colors[ImGuiCol_ScrollbarGrabHovered] = ImVec4(0.46f, 0.26f, 0.76f, 0.70f);
    colors[ImGuiCol_ScrollbarGrabActive] = ImVec4(0.55f, 0.30f, 0.88f, 0.85f);

    colors[ImGuiCol_CheckMark] = ImVec4(0.82f, 0.74f, 1.00f, 1.00f);
    colors[ImGuiCol_SliderGrab] = accentSoft;
    colors[ImGuiCol_SliderGrabActive] = accent;

    colors[ImGuiCol_Button] = ImVec4(0.15f, 0.09f, 0.26f, 0.90f);
    colors[ImGuiCol_ButtonHovered] = ImVec4(0.22f, 0.12f, 0.36f, 0.95f);
    colors[ImGuiCol_ButtonActive] = ImVec4(0.30f, 0.16f, 0.48f, 1.00f);

    colors[ImGuiCol_Header] = ImVec4(0.16f, 0.10f, 0.26f, 0.90f);
    colors[ImGuiCol_HeaderHovered] = ImVec4(0.22f, 0.12f, 0.36f, 0.95f);
    colors[ImGuiCol_HeaderActive] = ImVec4(0.28f, 0.14f, 0.44f, 1.00f);

    colors[ImGuiCol_Separator] = ImVec4(0.23f, 0.12f, 0.38f, 0.60f);
    colors[ImGuiCol_SeparatorHovered] = ImVec4(0.38f, 0.18f, 0.62f, 0.80f);
    colors[ImGuiCol_SeparatorActive] = accent;

    colors[ImGuiCol_ResizeGrip] = ImVec4(0.24f, 0.14f, 0.40f, 0.35f);
    colors[ImGuiCol_ResizeGripHovered] = ImVec4(0.38f, 0.20f, 0.66f, 0.60f);
    colors[ImGuiCol_ResizeGripActive] = ImVec4(0.46f, 0.24f, 0.78f, 0.80f);

    colors[ImGuiCol_Tab] = ImVec4(0.10f, 0.06f, 0.18f, 0.88f);
    colors[ImGuiCol_TabHovered] = ImVec4(0.22f, 0.12f, 0.36f, 0.95f);
    colors[ImGuiCol_TabActive] = ImVec4(0.18f, 0.10f, 0.30f, 1.00f);
    colors[ImGuiCol_TabUnfocused] = ImVec4(0.08f, 0.05f, 0.14f, 0.80f);
    colors[ImGuiCol_TabUnfocusedActive] = ImVec4(0.12f, 0.07f, 0.20f, 0.90f);

    colors[ImGuiCol_TableHeaderBg] = ImVec4(0.10f, 0.06f, 0.18f, 0.95f);
    colors[ImGuiCol_TableBorderStrong] = ImVec4(0.20f, 0.12f, 0.36f, 0.60f);
    colors[ImGuiCol_TableBorderLight] = ImVec4(0.14f, 0.09f, 0.24f, 0.50f);
    colors[ImGuiCol_TableRowBg] = ImVec4(0.05f, 0.04f, 0.10f, 0.80f);
    colors[ImGuiCol_TableRowBgAlt] = ImVec4(0.06f, 0.04f, 0.12f, 0.90f);

    colors[ImGuiCol_TextSelectedBg] = ImVec4(0.37f, 0.20f, 0.65f, 0.50f);
    colors[ImGuiCol_NavHighlight] = accentGlow;
    // Docking colors not available in older ImGui builds.
}

static void DrawObsidianBackground() {
    ImGuiViewport* vp = ImGui::GetMainViewport();
    ImDrawList* bg = ImGui::GetBackgroundDrawList();
    ImVec2 p0 = vp->Pos;
    ImVec2 p1 = ImVec2(vp->Pos.x + vp->Size.x, vp->Pos.y + vp->Size.y);

    ImU32 cTop = ImColor(6, 4, 12, 255);
    ImU32 cBot = ImColor(10, 6, 20, 255);
    bg->AddRectFilledMultiColor(p0, p1, cTop, cTop, cBot, cBot);

    auto glow = [&](ImVec2 center, float radius, ImVec4 color) {
        for (int i = 0; i < 6; ++i) {
            float t = 1.0f - (i / 6.0f);
            float r = radius * (0.30f + t * 0.70f);
            ImVec4 col = color;
            col.w *= t * 0.35f;
            bg->AddCircleFilled(center, r, ImColor(col));
        }
    };

    glow(ImVec2(p0.x + vp->Size.x * 0.18f, p0.y + vp->Size.y * 0.18f), vp->Size.x * 0.28f, ImVec4(0.66f, 0.35f, 0.96f, 1.0f));
    glow(ImVec2(p0.x + vp->Size.x * 0.84f, p0.y + vp->Size.y * 0.26f), vp->Size.x * 0.22f, ImVec4(0.13f, 0.82f, 0.93f, 0.8f));
    glow(ImVec2(p0.x + vp->Size.x * 0.40f, p0.y + vp->Size.y * 0.86f), vp->Size.x * 0.32f, ImVec4(0.49f, 0.23f, 0.93f, 0.8f));
}

static void CreateRenderTarget() {
    ID3D11Texture2D* pBackBuffer = nullptr;
    g_pSwapChain->GetBuffer(0, IID_PPV_ARGS(&pBackBuffer));
    g_pd3dDevice->CreateRenderTargetView(pBackBuffer, nullptr, &g_mainRenderTargetView);
    if (pBackBuffer) pBackBuffer->Release();
}

static void CleanupRenderTarget() {
    if (g_mainRenderTargetView) {
        g_mainRenderTargetView->Release();
        g_mainRenderTargetView = nullptr;
    }
}

static bool CreateDeviceD3D(HWND hWnd) {
    DXGI_SWAP_CHAIN_DESC sd = {};
    sd.BufferCount = 2;
    sd.BufferDesc.Width = 0;
    sd.BufferDesc.Height = 0;
    sd.BufferDesc.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
    sd.BufferDesc.RefreshRate.Numerator = 60;
    sd.BufferDesc.RefreshRate.Denominator = 1;
    sd.Flags = DXGI_SWAP_CHAIN_FLAG_ALLOW_MODE_SWITCH;
    sd.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    sd.OutputWindow = hWnd;
    sd.SampleDesc.Count = 1;
    sd.SampleDesc.Quality = 0;
    sd.Windowed = TRUE;
    sd.SwapEffect = DXGI_SWAP_EFFECT_DISCARD;

    UINT createDeviceFlags = 0;
    D3D_FEATURE_LEVEL featureLevel;
    const D3D_FEATURE_LEVEL featureLevelArray[2] = { D3D_FEATURE_LEVEL_11_0, D3D_FEATURE_LEVEL_10_0 };
    HRESULT res = D3D11CreateDeviceAndSwapChain(
        nullptr,
        D3D_DRIVER_TYPE_HARDWARE,
        nullptr,
        createDeviceFlags,
        featureLevelArray,
        2,
        D3D11_SDK_VERSION,
        &sd,
        &g_pSwapChain,
        &g_pd3dDevice,
        &featureLevel,
        &g_pd3dDeviceContext);

    if (res != S_OK) return false;

    CreateRenderTarget();
    return true;
}

static void CleanupDeviceD3D() {
    CleanupRenderTarget();
    if (g_pSwapChain) { g_pSwapChain->Release(); g_pSwapChain = nullptr; }
    if (g_pd3dDeviceContext) { g_pd3dDeviceContext->Release(); g_pd3dDeviceContext = nullptr; }
    if (g_pd3dDevice) { g_pd3dDevice->Release(); g_pd3dDevice = nullptr; }
}

extern LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

static LRESULT WINAPI WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam)) return true;

    switch (msg) {
        case WM_ERASEBKGND: {
            HDC hdc = (HDC)wParam;
            RECT rect;
            GetClientRect(hWnd, &rect);
            HBRUSH hBrush = CreateSolidBrush(RGB(0, 0, 0));
            LOGBRUSH logBrush;
            GetObject(hBrush, sizeof(LOGBRUSH), &logBrush);
            logBrush.lbColor = RGB(0, 0, 0);
            logBrush.lbStyle = BS_SOLID;
            logBrush.lbHatch = 0;
            HBRUSH hTransparentBrush = CreateBrushIndirect(&logBrush);
            FillRect(hdc, &rect, hTransparentBrush);
            DeleteObject(hBrush);
            DeleteObject(hTransparentBrush);
            return 1;
        }
        case WM_SIZE:
            if (g_pd3dDevice != nullptr && wParam != SIZE_MINIMIZED) {
                CleanupRenderTarget();
                g_pSwapChain->ResizeBuffers(0, (UINT)LOWORD(lParam), (UINT)HIWORD(lParam), DXGI_FORMAT_UNKNOWN, 0);
                CreateRenderTarget();
            }
            SetRoundedEdges(hWnd, (int)LOWORD(lParam), (int)HIWORD(lParam));
            return 0;
        case WM_SYSCOMMAND:
            if ((wParam & 0xfff0) == SC_KEYMENU) return 0;
            break;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProc(hWnd, msg, wParam, lParam);
}

static void HandleWindowResize(HWND hwnd, float minWidth, float minHeight) {
    if (IsZoomed(hwnd)) return;
    ImGuiViewport* vp = ImGui::GetMainViewport();
    const float edge = 6.0f;
    ImGuiIO& io = ImGui::GetIO();
    RECT rc;
    GetWindowRect(hwnd, &rc);
    float width = static_cast<float>(rc.right - rc.left);
    float height = static_cast<float>(rc.bottom - rc.top);

    auto applyResize = [&](float dw, float dh) {
        float newW = width + dw;
        float newH = height + dh;
        if (newW < minWidth) newW = minWidth;
        if (newH < minHeight) newH = minHeight;
        SetWindowPos(hwnd, nullptr, rc.left, rc.top,
                     static_cast<int>(newW), static_cast<int>(newH),
                     SWP_NOZORDER | SWP_NOACTIVATE);
    };
    auto applyResizeLeft = [&](float dx) {
        float newW = width - dx;
        if (newW < minWidth) {
            dx = width - minWidth;
            newW = minWidth;
        }
        int newLeft = rc.left + static_cast<int>(dx);
        SetWindowPos(hwnd, nullptr, newLeft, rc.top,
                     static_cast<int>(newW), static_cast<int>(height),
                     SWP_NOZORDER | SWP_NOACTIVATE);
    };

    ImVec2 mouse = io.MousePos;
    float leftEdge = vp->Pos.x;
    float rightEdge = vp->Pos.x + vp->Size.x;
    float bottomEdge = vp->Pos.y + vp->Size.y;
    bool onLeft = mouse.x >= leftEdge && mouse.x <= leftEdge + edge;
    bool onRight = mouse.x >= rightEdge - edge && mouse.x <= rightEdge;
    bool onBottom = mouse.y >= bottomEdge - edge && mouse.y <= bottomEdge;
    bool onCorner = onRight && onBottom;

    static bool resizing = false;
    static int resizeMode = 0; // 1=right, 2=bottom, 3=corner, 4=left

    if (!resizing && ImGui::IsMouseClicked(ImGuiMouseButton_Left) &&
        !ImGui::IsAnyItemActive() && (onLeft || onRight || onBottom)) {
        resizing = true;
        resizeMode = onCorner ? 3 : (onRight ? 1 : (onLeft ? 4 : 2));
    }
    if (!ImGui::IsMouseDown(ImGuiMouseButton_Left)) {
        resizing = false;
        resizeMode = 0;
    }

    if (resizing) {
        if (resizeMode == 4) {
            applyResizeLeft(io.MouseDelta.x);
            return;
        }
        float dw = (resizeMode == 1 || resizeMode == 3) ? io.MouseDelta.x : 0.0f;
        float dh = (resizeMode == 2 || resizeMode == 3) ? io.MouseDelta.y : 0.0f;
        applyResize(dw, dh);
    } else {
        if (onCorner) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNWSE);
        else if (onRight) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        else if (onLeft) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        else if (onBottom) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeNS);
    }
}

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, PWSTR, int) {
    EnableDebugConsoleIfRequested();
    WNDCLASSEX wc = {
        sizeof(WNDCLASSEX),
        CS_CLASSDC,
        WndProc,
        0L,
        0L,
        hInstance,
        nullptr,
        nullptr,
        nullptr,
        nullptr,
        _T("ARKServerManager"),
        nullptr
    };
    RegisterClassEx(&wc);
    HWND hwnd = CreateWindowEx(
        0,
        wc.lpszClassName,
        _T("ARK Server Manager"),
        WS_POPUP,
        100,
        100,
        1400,
        840,
        nullptr,
        nullptr,
        wc.hInstance,
        nullptr);

    EnableWindowEffects(hwnd);

    if (!CreateDeviceD3D(hwnd)) {
        CleanupDeviceD3D();
        UnregisterClass(wc.lpszClassName, wc.hInstance);
        return 1;
    }

    ShowWindow(hwnd, SW_SHOWDEFAULT);
    UpdateWindow(hwnd);

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    (void)io;
    static std::string iniPath = GetAppDataDir() + "\\imgui.ini";
    io.IniFilename = iniPath.c_str();
    const char* fontPath = "C:\\Windows\\Fonts\\segoeui.ttf";
    if (FileExists(fontPath)) {
        io.Fonts->AddFontFromFileTTF(fontPath, 16.0f);
    }
    ApplyObsidianStyle();

    ImGui_ImplWin32_Init(hwnd);
    ImGui_ImplDX11_Init(g_pd3dDevice, g_pd3dDeviceContext);

    UiApp app;
    app.setWindowHandle(hwnd);

    bool done = false;
    while (!done) {
        MSG msg;
        while (PeekMessage(&msg, nullptr, 0U, 0U, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessage(&msg);
            if (msg.message == WM_QUIT) done = true;
        }
        if (done) break;

        ImGui_ImplDX11_NewFrame();
        ImGui_ImplWin32_NewFrame();
        ImGui::NewFrame();

        DrawObsidianBackground();
        app.render();
        HandleWindowDrag(hwnd, app.titleBarHeight(), app.titleBarHovered());
        HandleWindowResize(hwnd, 960.0f, 640.0f);

        ImGui::Render();
        const float clear_color_with_alpha[4] = { 0.08f, 0.09f, 0.11f, 1.00f };
        g_pd3dDeviceContext->OMSetRenderTargets(1, &g_mainRenderTargetView, nullptr);
        g_pd3dDeviceContext->ClearRenderTargetView(g_mainRenderTargetView, clear_color_with_alpha);
        ImGui_ImplDX11_RenderDrawData(ImGui::GetDrawData());
        g_pSwapChain->Present(1, 0);
    }

    ImGui_ImplDX11_Shutdown();
    ImGui_ImplWin32_Shutdown();
    ImGui::DestroyContext();

    CleanupDeviceD3D();
    DestroyWindow(hwnd);
    UnregisterClass(wc.lpszClassName, wc.hInstance);

    return 0;
}
