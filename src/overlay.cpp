#include "overlay.h"
#include <windowsx.h>
#include "gui.h"
#include "java_bridge.h"
#include <windows.h>
#include <d2d1.h>
#include <dwrite.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include "esp.h"
#include <cmath> // ← add this line

typedef struct
{
    int cxLeftWidth;
    int cxRightWidth;
    int cyTopHeight;
    int cyBottomHeight;
} MY_MARGINS;

typedef HRESULT(WINAPI *DwmExtendFrameIntoClientArea_t)(HWND, const MY_MARGINS *);
static DwmExtendFrameIntoClientArea_t pDwmExtend = nullptr;

static ID2D1Factory *g_d2dFactory = nullptr;
static ID2D1HwndRenderTarget *g_renderTarget = nullptr;
static IDWriteFactory *g_dwriteFactory = nullptr;
static IDWriteTextFormat *g_textFormat = nullptr;
static IDWriteTextFormat *g_titleFormat = nullptr;
static ID2D1SolidColorBrush *g_whiteBrush = nullptr;
static ID2D1SolidColorBrush *g_bgBrush = nullptr;
static ID2D1SolidColorBrush *g_accentBrush = nullptr;
static ID2D1SolidColorBrush *g_dimBrush = nullptr;

static HWND g_overlayHwnd = nullptr;
static HWND g_mcHwnd = nullptr;
static bool g_running = true;
static bool g_backtickWasDown = false;

static BOOL CALLBACK EnumWindowsProc(HWND hwnd, LPARAM lParam)
{
    DWORD pid;
    GetWindowThreadProcessId(hwnd, &pid);
    if (pid == GetCurrentProcessId() && IsWindowVisible(hwnd) && hwnd != g_overlayHwnd)
    {
        char title[256];
        GetWindowTextA(hwnd, title, sizeof(title));
        if (strlen(title) > 0)
        {
            *((HWND *)lParam) = hwnd;
            return FALSE;
        }
    }
    return TRUE;
}

static HWND FindMinecraftWindow()
{
    HWND result = nullptr;
    EnumWindows(EnumWindowsProc, (LPARAM)&result);
    return result;
}

static bool InitD2D(HWND hwnd)
{
    HRESULT hr;

    hr = D2D1CreateFactory(D2D1_FACTORY_TYPE_SINGLE_THREADED, &g_d2dFactory);
    if (FAILED(hr))
        return false;

    hr = DWriteCreateFactory(DWRITE_FACTORY_TYPE_SHARED,
                             __uuidof(IDWriteFactory), reinterpret_cast<IUnknown **>(&g_dwriteFactory));
    if (FAILED(hr))
        return false;

    hr = g_dwriteFactory->CreateTextFormat(L"Consolas", nullptr,
                                           DWRITE_FONT_WEIGHT_BOLD, DWRITE_FONT_STYLE_NORMAL,
                                           DWRITE_FONT_STRETCH_NORMAL, 14.0f, L"en-us", &g_textFormat);
    if (FAILED(hr))
        return false;

    hr = g_dwriteFactory->CreateTextFormat(L"Segoe UI", nullptr,
                                           DWRITE_FONT_WEIGHT_SEMI_BOLD, DWRITE_FONT_STYLE_NORMAL,
                                           DWRITE_FONT_STRETCH_NORMAL, 11.0f, L"en-us", &g_titleFormat);
    if (FAILED(hr))
        return false;

    RECT rc;
    GetClientRect(hwnd, &rc);

    hr = g_d2dFactory->CreateHwndRenderTarget(
        D2D1::RenderTargetProperties(D2D1_RENDER_TARGET_TYPE_DEFAULT,
                                     D2D1::PixelFormat(DXGI_FORMAT_UNKNOWN, D2D1_ALPHA_MODE_PREMULTIPLIED)),
        D2D1::HwndRenderTargetProperties(hwnd,
                                         D2D1::SizeU(rc.right - rc.left, rc.bottom - rc.top),
                                         D2D1_PRESENT_OPTIONS_IMMEDIATELY),
        &g_renderTarget);
    if (FAILED(hr))
        return false;
    g_renderTarget->SetDpi(96.0f, 96.0f);
    g_renderTarget->CreateSolidColorBrush(D2D1::ColorF(1.0f, 1.0f, 1.0f, 0.95f), &g_whiteBrush);
    g_renderTarget->CreateSolidColorBrush(D2D1::ColorF(0.05f, 0.05f, 0.1f, 0.65f), &g_bgBrush);
    g_renderTarget->CreateSolidColorBrush(D2D1::ColorF(0.35f, 0.65f, 1.0f, 0.95f), &g_accentBrush);
    g_renderTarget->CreateSolidColorBrush(D2D1::ColorF(0.7f, 0.7f, 0.75f, 0.6f), &g_dimBrush);

    return true;
}

// Render the HUD elements (coordinates etc)
static const char *YawToFacing(float yaw)
{
    float y = fmodf(yaw, 360.0f);
    if (y < 0)
        y += 360.0f;
    // MC yaw: 0=South, 90=West, 180=North, 270=East
    if (y >= 315 || y < 45)
        return "South (+Z)";
    if (y >= 45 && y < 135)
        return "West (-X)";
    if (y >= 135 && y < 225)
        return "North (-Z)";
    return "East (+X)";
}

static void RenderHUD()
{
    if (!g_renderTarget)
        return;

    // Coordinates HUD
    Module *coordMod = FindModule("Coordinates");
    if (coordMod && coordMod->enabled)
    {
        PlayerCoords coords = JavaBridge_GetCoords();

        float left = 12.0f;
        float top = 12.0f;

        if (coords.valid)
        {
            float boxW = 210.0f;
            float boxH = 148.0f;

            D2D1_ROUNDED_RECT bg = D2D1::RoundedRect(
                D2D1::RectF(left, top, left + boxW, top + boxH), 6.0f, 6.0f);
            g_renderTarget->FillRoundedRectangle(bg, g_bgBrush);

            g_renderTarget->FillRectangle(
                D2D1::RectF(left + 1, top + 6, left + 3.5f, top + boxH - 6), g_accentBrush);

            // Title
            const wchar_t *title = L"Position";
            g_renderTarget->DrawText(title, (UINT32)wcslen(title), g_titleFormat,
                                     D2D1::RectF(left + 12, top + 5, left + boxW - 5, top + 20), g_dimBrush);

            // Separator
            g_renderTarget->FillRectangle(
                D2D1::RectF(left + 10, top + 22, left + boxW - 10, top + 22.5f), g_dimBrush);

            float tl = left + 12.0f;
            float tr = left + boxW - 5.0f;

            // XYZ
            wchar_t line1[64], line2[64], line3[64];
            swprintf(line1, 64, L"X  %.1f", coords.x);
            swprintf(line2, 64, L"Y  %.1f", coords.y);
            swprintf(line3, 64, L"Z  %.1f", coords.z);

            g_renderTarget->DrawText(line1, (UINT32)wcslen(line1), g_textFormat,
                                     D2D1::RectF(tl, top + 28, tr, top + 44), g_whiteBrush);
            g_renderTarget->DrawText(line2, (UINT32)wcslen(line2), g_textFormat,
                                     D2D1::RectF(tl, top + 46, tr, top + 62), g_whiteBrush);
            g_renderTarget->DrawText(line3, (UINT32)wcslen(line3), g_textFormat,
                                     D2D1::RectF(tl, top + 64, tr, top + 80), g_whiteBrush);

            // Separator 2
            g_renderTarget->FillRectangle(
                D2D1::RectF(left + 10, top + 84, left + boxW - 10, top + 84.5f), g_dimBrush);

            // Pitch & Yaw
            wchar_t pitchLine[64], yawLine[64];
            swprintf(pitchLine, 64, L"Pitch  %.1f", coords.pitch);
            swprintf(yawLine, 64, L"Yaw    %.1f", coords.yaw);

            g_renderTarget->DrawText(pitchLine, (UINT32)wcslen(pitchLine), g_textFormat,
                                     D2D1::RectF(tl, top + 90, tr, top + 106), g_whiteBrush);
            g_renderTarget->DrawText(yawLine, (UINT32)wcslen(yawLine), g_textFormat,
                                     D2D1::RectF(tl, top + 108, tr, top + 124), g_whiteBrush);

            // Facing direction
            const char *facing = YawToFacing(coords.yaw);
            wchar_t facingLine[64];
            swprintf(facingLine, 64, L"Face   %hs", facing);
            g_renderTarget->DrawText(facingLine, (UINT32)wcslen(facingLine), g_titleFormat,
                                     D2D1::RectF(tl, top + 128, tr, top + 142), g_dimBrush);
        }
        else
        {
            D2D1_ROUNDED_RECT bg = D2D1::RoundedRect(
                D2D1::RectF(left, top, left + 190, top + 32), 6.0f, 6.0f);
            g_renderTarget->FillRoundedRectangle(bg, g_bgBrush);

            const wchar_t *text = L"Waiting for world...";
            g_renderTarget->DrawText(text, (UINT32)wcslen(text), g_textFormat,
                                     D2D1::RectF(left + 10, top + 7, left + 185, top + 28), g_accentBrush);
        }
    }
    ESP_Render(g_renderTarget, g_dwriteFactory);
}

static void Render()
{
    if (!g_renderTarget)
        return;

    g_renderTarget->BeginDraw();
    g_renderTarget->Clear(D2D1::ColorF(0, 0, 0, 0));

    RenderHUD();
    Gui_Render(g_renderTarget, g_dwriteFactory);

    g_renderTarget->EndDraw();

    Gui_ResetInputState(); // <--- ADD THIS
}

static void UpdateOverlayPosition()
{
    if (!g_mcHwnd || !IsWindow(g_mcHwnd))
    {
        g_mcHwnd = FindMinecraftWindow();
        if (!g_mcHwnd)
            return;
    }

    // Use client area, not window rect — avoids title bar offset
    RECT clientRect;
    GetClientRect(g_mcHwnd, &clientRect);

    POINT topLeft = {0, 0};
    ClientToScreen(g_mcHwnd, &topLeft);

    int w = clientRect.right - clientRect.left;
    int h = clientRect.bottom - clientRect.top;

    SetWindowPos(g_overlayHwnd, HWND_TOPMOST,
                 topLeft.x, topLeft.y, w, h, SWP_NOACTIVATE);

    if (g_renderTarget)
        g_renderTarget->Resize(D2D1::SizeU(w, h));
}

// Update click-through style based on GUI state
static void UpdateClickThrough()
{
    LONG_PTR exStyle = GetWindowLongPtrW(g_overlayHwnd, GWL_EXSTYLE);

    if (Gui_IsOpen())
    {
        // GUI open: capture mouse clicks (remove WS_EX_TRANSPARENT)
        exStyle &= ~WS_EX_TRANSPARENT;
        SetWindowLongPtrW(g_overlayHwnd, GWL_EXSTYLE, exStyle);
        // Bring overlay to front
        SetForegroundWindow(g_overlayHwnd);
    }
    else
    {
        // GUI closed: click-through
        exStyle |= WS_EX_TRANSPARENT;
        SetWindowLongPtrW(g_overlayHwnd, GWL_EXSTYLE, exStyle);
    }
}

static LRESULT CALLBACK WndProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    if (msg == WM_DESTROY)
    {
        g_running = false;
        PostQuitMessage(0);
        return 0;
    }

    if (Gui_IsOpen())
    {
        switch (msg)
        {
        case WM_LBUTTONDOWN:
            Gui_HandleMouse(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), true);
            return 0;
        case WM_LBUTTONUP:
            Gui_HandleMouse(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam), false);
            return 0;
        case WM_MOUSEMOVE:
        {
            // Update position only, don't change button state
            g_gui.mouseX = GET_X_LPARAM(lParam);
            g_gui.mouseY = GET_Y_LPARAM(lParam);
            return 0;
        }
        case WM_MOUSEWHEEL:
        {
            short delta = GET_WHEEL_DELTA_WPARAM(wParam);
            g_gui.scrollOffset -= delta / 4.0f;
            if (g_gui.scrollOffset < 0)
                g_gui.scrollOffset = 0;
            if (g_gui.scrollOffset > g_gui.maxScroll)
                g_gui.scrollOffset = g_gui.maxScroll;
            return 0;
        }
        }
    }

    if (msg == WM_PAINT)
    {
        Render();
        ValidateRect(hwnd, NULL);
        return 0;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

void Overlay_Run()
{
    typedef void *DPI_AWARENESS_CONTEXT_T;
    typedef DPI_AWARENESS_CONTEXT_T(WINAPI * SetThreadDpiAwarenessContext_t)(DPI_AWARENESS_CONTEXT_T);
    HMODULE user32 = GetModuleHandleA("user32.dll");
    if (user32)
    {
        auto fn = (SetThreadDpiAwarenessContext_t)GetProcAddress(user32, "SetThreadDpiAwarenessContext");
        if (fn)
        {
            fn((DPI_AWARENESS_CONTEXT_T)-4); // -4 = PER_MONITOR_AWARE_V2
        }
    }
    // Initialize GUI
    Gui_Init();

    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.style = CS_HREDRAW | CS_VREDRAW;
    wc.lpfnWndProc = WndProc;
    wc.hInstance = GetModuleHandle(NULL);
    wc.lpszClassName = L"MCOverlayWnd";
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    RegisterClassExW(&wc);

    g_overlayHwnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TRANSPARENT | WS_EX_TOPMOST | WS_EX_TOOLWINDOW,
        L"MCOverlayWnd", L"", WS_POPUP,
        0, 0, 800, 600, NULL, NULL, GetModuleHandle(NULL), NULL);
    if (!g_overlayHwnd)
        return;

    HMODULE dwm = LoadLibraryA("dwmapi.dll");
    if (dwm)
    {
        pDwmExtend = (DwmExtendFrameIntoClientArea_t)GetProcAddress(dwm, "DwmExtendFrameIntoClientArea");
        if (pDwmExtend)
        {
            MY_MARGINS m = {-1, -1, -1, -1};
            pDwmExtend(g_overlayHwnd, &m);
        }
    }

    SetLayeredWindowAttributes(g_overlayHwnd, 0, 255, LWA_ALPHA);

    if (!InitD2D(g_overlayHwnd))
    {
        MessageBoxA(NULL, "Direct2D init failed!", "MC Overlay", MB_OK);
        return;
    }

    g_mcHwnd = FindMinecraftWindow();
    ShowWindow(g_overlayHwnd, SW_SHOWNOACTIVATE);

    MSG msg;
    while (g_running)
    {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE))
        {
            if (msg.message == WM_QUIT)
            {
                g_running = false;
                break;
            }
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        // Backtick (`) toggle — VK_OEM_3
        bool backtickDown = (GetAsyncKeyState(VK_OEM_3) & 0x8000) != 0;
        if (backtickDown && !g_backtickWasDown)
        {
            Gui_Toggle();
            UpdateClickThrough();
        }
        g_backtickWasDown = backtickDown;

        // END key to unload
        if ((GetAsyncKeyState(VK_END) & 0x8000) || (GetAsyncKeyState(VK_DELETE) & 0x8000))
        {
            g_running = false;
            break;
        }

        UpdateOverlayPosition();
        ESP_ReadEntities();
        ESP_ProjectEntities();
        Render();
        Sleep(16);
    }

    // Cleanup
    if (g_dimBrush)
        g_dimBrush->Release();
    if (g_accentBrush)
        g_accentBrush->Release();
    if (g_whiteBrush)
        g_whiteBrush->Release();
    if (g_bgBrush)
        g_bgBrush->Release();
    if (g_titleFormat)
        g_titleFormat->Release();
    if (g_textFormat)
        g_textFormat->Release();
    if (g_renderTarget)
        g_renderTarget->Release();
    if (g_dwriteFactory)
        g_dwriteFactory->Release();
    if (g_d2dFactory)
        g_d2dFactory->Release();

    DestroyWindow(g_overlayHwnd);
    UnregisterClassW(L"MCOverlayWnd", GetModuleHandle(NULL));
    g_overlayHwnd = nullptr;
}