// ChromaForge - modal editor host (Win32) for the After Effects plug-in
#include "EditorHost.h"

#include "../app/App.h"

#include <algorithm>
#include <commctrl.h>
#include <windowsx.h>

namespace cf {
namespace host {
namespace {

constexpr wchar_t kHostClass[] = L"ChromaForgeEditorHost";
constexpr UINT_PTR kTickTimer = 1;

App* g_app = nullptr;
bool g_registered = false;

int dpiForWindow(HWND hwnd) {
    typedef UINT(WINAPI* GetDpiForWindowFn)(HWND);
    static GetDpiForWindowFn fn = nullptr;
    static bool looked = false;
    if (!looked) {
        looked = true;
        if (HMODULE user32 = GetModuleHandleW(L"user32.dll"))
            fn = reinterpret_cast<GetDpiForWindowFn>(
                reinterpret_cast<void*>(GetProcAddress(user32, "GetDpiForWindow")));
    }
    if (fn) {
        UINT dpi = fn(hwnd);
        if (dpi > 0) return int(dpi);
    }
    HDC dc = GetDC(hwnd);
    int dpi = dc ? GetDeviceCaps(dc, LOGPIXELSX) : 96;
    if (dc) ReleaseDC(hwnd, dc);
    return dpi > 0 ? dpi : 96;
}

void paintWindow(HWND hwnd) {
    PAINTSTRUCT ps{};
    HDC dc = BeginPaint(hwnd, &ps);
    RECT rc{};
    GetClientRect(hwnd, &rc);
    const int w = std::max(1L, rc.right - rc.left);
    const int h = std::max(1L, rc.bottom - rc.top);

    HDC mem = CreateCompatibleDC(dc);
    HBITMAP bmp = CreateCompatibleBitmap(dc, w, h);
    HGDIOBJ old = SelectObject(mem, bmp);
    if (g_app) g_app->paint(mem, w, h);
    BitBlt(dc, 0, 0, w, h, mem, 0, 0, SRCCOPY);
    SelectObject(mem, old);
    DeleteObject(bmp);
    DeleteDC(mem);
    EndPaint(hwnd, &ps);
}

LRESULT CALLBACK hostProc(HWND hwnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
        case WM_PAINT:
            paintWindow(hwnd);
            return 0;

        case WM_ERASEBKGND:
            return 1;

        case WM_SIZE:
            if (g_app) g_app->resize(LOWORD(lParam), HIWORD(lParam));
            return 0;

        case WM_TIMER:
            if (wParam == kTickTimer && g_app) g_app->timer();
            return 0;

        case kPreviewReadyMessage:
            if (g_app) g_app->onPreviewReady();
            return 0;

        case WM_MOUSEMOVE:
            if (g_app) {
                TRACKMOUSEEVENT tme{sizeof(tme), TME_LEAVE, hwnd, 0};
                TrackMouseEvent(&tme);
                g_app->mouseMove(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam),
                                 (wParam & MK_LBUTTON) != 0);
            }
            return 0;

        case WM_MOUSELEAVE:
            if (g_app) g_app->mouseLeave();
            return 0;

        case WM_LBUTTONDOWN:
            if (g_app) {
                SetFocus(hwnd);
                SetCapture(hwnd);
                ULONGLONG now = GetTickCount64();
                POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                bool dbl = (now - g_app->lastClickTime() < 400) &&
                           std::abs(p.x - g_app->lastClickPos().x) < 5 &&
                           std::abs(p.y - g_app->lastClickPos().y) < 5;
                g_app->noteClick(now, p);
                g_app->mouseDown(p.x, p.y, dbl);
            }
            return 0;

        case WM_LBUTTONUP:
            if (g_app) {
                g_app->mouseUp(GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam));
                ReleaseCapture();
            }
            return 0;

        case WM_MOUSEWHEEL:
            if (g_app) {
                POINT p{GET_X_LPARAM(lParam), GET_Y_LPARAM(lParam)};
                ScreenToClient(hwnd, &p);
                g_app->mouseWheel(p.x, p.y, GET_WHEEL_DELTA_WPARAM(wParam));
            }
            return 0;

        case WM_KEYDOWN:
            if (g_app) {
                const bool ctrl = (GetKeyState(VK_CONTROL) & 0x8000) != 0;
                const bool shift = (GetKeyState(VK_SHIFT) & 0x8000) != 0;
                g_app->keyDown(int(wParam), ctrl, shift);
            }
            return 0;

        case WM_KEYUP:
            if (g_app) g_app->keyUp(int(wParam));
            return 0;

        case WM_CHAR:
            if (g_app) g_app->charInput(wchar_t(wParam));
            return 0;

        case WM_CLOSE:
            DestroyWindow(hwnd);
            return 0;

        case WM_DESTROY:
            KillTimer(hwnd, kTickTimer);
            g_app = nullptr;
            return 0;

        default:
            break;
    }
    return DefWindowProcW(hwnd, msg, wParam, lParam);
}

std::wstring depthLabel(int bpc) {
    switch (bpc) {
        case 8: return L"8 BPC";
        case 16: return L"16 BPC";
        case 32: return L"32 BPC";
        default: return L"";
    }
}

} // namespace

bool runEditor(const EditorRequest& request, const Chain& initial, Chain& result,
               std::wstring& error) {
    error.clear();

    if (!g_registered) {
        WNDCLASSEXW wc{};
        wc.cbSize = sizeof(wc);
        wc.style = CS_HREDRAW | CS_VREDRAW;
        wc.lpfnWndProc = hostProc;
        wc.hInstance = GetModuleHandleW(nullptr);
        wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        wc.hIcon = LoadIconW(nullptr, IDI_APPLICATION);
        wc.hIconSm = wc.hIcon;
        wc.lpszClassName = kHostClass;
        if (!RegisterClassExW(&wc)) {
            error = L"Could not register the ChromaForge editor window class.";
            return false;
        }
        g_registered = true;
    }

    HWND owner = request.owner;
    int screenW = GetSystemMetrics(SM_CXSCREEN);
    int screenH = GetSystemMetrics(SM_CYSCREEN);
    int w = std::max(1100, screenW);
    int h = std::max(700, screenH);

    HWND hwnd = CreateWindowExW(WS_EX_APPWINDOW, kHostClass, request.title.c_str(),
                                WS_OVERLAPPEDWINDOW | WS_CLIPCHILDREN, CW_USEDEFAULT, CW_USEDEFAULT,
                                w, h, owner, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (!hwnd) {
        error = L"Could not create the ChromaForge editor window.";
        return false;
    }

    App app;
    g_app = &app;
    app.setEmbedded(true);
    app.setDpi(dpiForWindow(hwnd));
    if (!app.init(hwnd)) {
        g_app = nullptr;
        DestroyWindow(hwnd);
        error = L"The ChromaForge editor could not be initialised.";
        return false;
    }

    RECT rc{};
    GetClientRect(hwnd, &rc);
    app.resize(int(rc.right - rc.left), int(rc.bottom - rc.top));

    if (!request.frame.empty()) {
        app.setEmbeddedSource(request.frame, request.bpc);
    } else {
        Image placeholder(1920, 1080, PixelFormat::F32);
        placeholder.clear(0.02f, 0.02f, 0.02f, 1.0f);
        app.setEmbeddedSource(placeholder, request.bpc);
        app.setStatusText(L"Unable to retrieve the current frame from After Effects. Try Reload Frame.");
    }
    app.setEmbeddedChain(initial);
    for (const auto& effect : initial.effects) {
        if (!effect.unavailableJson.empty()) {
            app.setStatusText(L"This project contains unavailable effects. Their settings remain saved; remove their Missing Effect cards to discard them.");
            break;
        }
    }
    app.setFrameProvider(request.refetch);
    app.setDepthLabel(depthLabel(request.bpc));

    if (owner) EnableWindow(owner, FALSE);
    SetTimer(hwnd, kTickTimer, 33, nullptr);
    // Open maximised directly - the editor is a workspace, not a dialog.
    ShowWindow(hwnd, SW_SHOWMAXIMIZED);
    UpdateWindow(hwnd);

    MSG msg{};
    while (IsWindow(hwnd) && GetMessageW(&msg, nullptr, 0, 0) > 0) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    const bool applied = app.editorResult() == App::EditorResult::Applied;
    if (applied) result = app.chain();

    g_app = nullptr;
    if (IsWindow(hwnd)) DestroyWindow(hwnd);
    if (owner) {
        EnableWindow(owner, TRUE);
        SetForegroundWindow(owner);
    }
    return applied;
}

} // namespace host
} // namespace cf
