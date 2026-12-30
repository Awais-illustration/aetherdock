#include <windows.h>
#include <windowsx.h>
#include <dwmapi.h>
#include <shellapi.h>
#include <shlobj.h>
#include <GL/gl.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>

/*
 * AetherDock — Windows 10/11 Port (Win32 + DWM Transparency + OpenGL)
 * By Awais Ali (https://github.com/Awais-illustration/aetherdock)
 *
 * Shares the same core design, 4-edge positioning (Bottom/Top/Left/Right),
 * 100% auto-hide with 2px screen-edge trigger, and squash-and-stretch spring
 * physics as the Linux X11 edition.
 *
 * Build on Windows (MSYS2/MinGW-w64):
 *   gcc -O2 -mwindows main_win32.c -o aetherdock.exe -lopengl32 -ldwmapi -lshell32 -lgdi32 -lm
 */

#define PI_F 3.14159265f
#define MAX_ICONS 12

typedef enum {
    POS_BOTTOM = 0,
    POS_TOP,
    POS_LEFT,
    POS_RIGHT
} DockPos;

typedef struct {
    const wchar_t *name;
    const wchar_t *cmd;
    float scale, scale_v;
    float ox, ox_v;
    float oy, oy_v;
    float sx, sx_v;
    float sy, sy_v;
    float hover, hover_v;
    HICON hicon;
} WinDockIcon;

static WinDockIcon g_icons[MAX_ICONS];
static int g_icon_count = 0;
static DockPos g_pos = POS_BOTTOM;
static int g_autohide = 0;
static int g_hovered = 0;
static int g_dark_mode = 0;
static float g_mouse_x = 0.0f, g_mouse_y = 0.0f;
static float g_prev_main = 0.0f, g_cursor_v = 0.0f;
static float g_hide_off = 0.0f, g_hide_off_v = 0.0f;
static HGLRC g_hrc = NULL;
static HDC g_hdc = NULL;

static void step_spring(float *x, float *v, float target, float k, float c, float dt) {
    float f = -k * (*x - target) - c * (*v);
    *v += f * dt;
    *x += (*v) * dt;
}

static void toggle_windows_startup(int enable) {
    HKEY key = NULL;
    if (RegOpenKeyExW(HKEY_CURRENT_USER,
                      L"Software\\Microsoft\\Windows\\CurrentVersion\\Run",
                      0, KEY_SET_VALUE, &key) != ERROR_OK) {
        return;
    }
    if (enable) {
        wchar_t exe_path[MAX_PATH];
        GetModuleFileNameW(NULL, exe_path, MAX_PATH);
        RegSetValueExW(key, L"AetherDock", 0, REG_SZ,
                       (const BYTE *)exe_path,
                       (DWORD)((wcslen(exe_path) + 1) * sizeof(wchar_t)));
    } else {
        RegDeleteValueW(key, L"AetherDock");
    }
    RegCloseKey(key);
}

static void init_default_icons(void) {
    const struct { const wchar_t *name; const wchar_t *cmd; const wchar_t *exe; } defs[] = {
        { L"Files",    L"explorer.exe",   L"explorer.exe" },
        { L"Browser",  L"msedge.exe",     L"shell32.dll" },
        { L"Terminal", L"wt.exe",         L"cmd.exe" },
        { L"Notepad",  L"notepad.exe",    L"notepad.exe" },
        { L"Settings", L"ms-settings:",   L"shell32.dll" },
        { L"Trash",    L"shell:RecycleBinFolder", L"shell32.dll" },
    };
    g_icon_count = (int)(sizeof(defs) / sizeof(defs[0]));
    for (int i = 0; i < g_icon_count; i++) {
        g_icons[i].name = defs[i].name;
        g_icons[i].cmd = defs[i].cmd;
        g_icons[i].scale = g_icons[i].sx = g_icons[i].sy = 1.0f;
        ExtractIconExW(defs[i].exe, 0, &g_icons[i].hicon, NULL, 1);
    }
}

static void position_dock_window(HWND hwnd) {
    int sw = GetSystemMetrics(SM_CXSCREEN);
    int sh = GetSystemMetrics(SM_CYSCREEN);
    int is_v = (g_pos == POS_LEFT || g_pos == POS_RIGHT);
    int win_w = is_v ? 180 : (sw < 920 ? sw : 920);
    int win_h = is_v ? (sh < 780 ? sh : 780) : 180;
    int x = 0, y = 0;

    if (g_pos == POS_BOTTOM) { x = (sw - win_w) / 2; y = sh - win_h; }
    else if (g_pos == POS_TOP) { x = (sw - win_w) / 2; y = 0; }
    else if (g_pos == POS_LEFT) { x = 0; y = (sh - win_h) / 2; }
    else { x = sw - win_w; y = (sh - win_h) / 2; }

    SetWindowPos(hwnd, HWND_TOPMOST, x, y, win_w, win_h, SWP_SHOWWINDOW | SWP_NOACTIVATE);
}

static LRESULT CALLBACK dock_wndproc(HWND hwnd, UINT msg, WPARAM wp, LPARAM lp) {
    switch (msg) {
        case WM_MOUSEMOVE: {
            g_mouse_x = (float)GET_X_LPARAM(lp);
            g_mouse_y = (float)GET_Y_LPARAM(lp);
            if (!g_hovered) {
                g_hovered = 1;
                TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, hwnd, 0 };
                TrackMouseEvent(&tme);
            }
            return 0;
        }
        case WM_MOUSELEAVE:
            g_hovered = 0;
            g_cursor_v = 0.0f;
            return 0;
        case WM_KEYDOWN:
            if (wp == VK_ESCAPE || wp == 'Q') PostQuitMessage(0);
            else if (wp == 'P') { g_pos = (DockPos)((g_pos + 1) % 4); position_dock_window(hwnd); }
            else if (wp == 'H') { g_autohide = !g_autohide; }
            else if (wp == '1') { g_dark_mode = 0; }
            else if (wp == '2') { g_dark_mode = 1; }
            else if (wp == 'S') { toggle_windows_startup(1); }
            return 0;
        case WM_DESTROY:
            PostQuitMessage(0);
            return 0;
    }
    return DefWindowProcW(hwnd, msg, wp, lp);
}

static void draw_rounded_pill(float cx, float cy, float hw, float hh, float r,
                              float cr, float cg, float cb, float ca) {
    glColor4f(cr, cg, cb, ca);
    glBegin(GL_TRIANGLE_FAN);
    glVertex2f(cx, cy);
    const int seg = 14;
    const float ox[4] = { hw - r, -(hw - r), -(hw - r), hw - r };
    const float oy[4] = { hh - r, hh - r, -(hh - r), -(hh - r) };
    const float start[4] = { 0.0f, PI_F * 0.5f, PI_F, PI_F * 1.5f };
    for (int c = 0; c < 4; c++) {
        for (int i = 0; i <= seg; i++) {
            float a = start[c] + (PI_F * 0.5f) * ((float)i / (float)seg);
            glVertex2f(cx + ox[c] + cosf(a) * r, cy + oy[c] + sinf(a) * r);
        }
    }
    glVertex2f(cx + hw, cy + (hh - r));
    glEnd();
}

int WINAPI WinMain(HINSTANCE hinst, HINSTANCE hprev, LPSTR cmdline, int show) {
    (void)hprev; (void)cmdline; (void)show;
    init_default_icons();

    WNDCLASSW wc;
    ZeroMemory(&wc, sizeof(wc));
    wc.lpfnWndProc = dock_wndproc;
    wc.hInstance = hinst;
    wc.hCursor = LoadCursor(NULL, IDC_ARROW);
    wc.lpszClassName = L"AetherDockWin32";
    RegisterClassW(&wc);

    HWND hwnd = CreateWindowExW(
        WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_LAYERED,
        wc.lpszClassName, L"AetherDock",
        WS_POPUP | WS_VISIBLE,
        0, 0, 800, 180, NULL, NULL, hinst, NULL
    );
    if (!hwnd) return 1;

    /* Enable DWM glass frame extension across the whole dock window */
    MARGINS margins = { -1, -1, -1, -1 };
    DwmExtendFrameIntoClientArea(hwnd, &margins);
    SetLayeredWindowAttributes(hwnd, RGB(0, 0, 0), 255, LWA_ALPHA);
    position_dock_window(hwnd);

    g_hdc = GetDC(hwnd);
    PIXELFORMATDESCRIPTOR pfd;
    ZeroMemory(&pfd, sizeof(pfd));
    pfd.nSize = sizeof(pfd);
    pfd.nVersion = 1;
    pfd.dwFlags = PFD_DRAW_TO_WINDOW | PFD_SUPPORT_OPENGL | PFD_DOUBLEBUFFER;
    pfd.iPixelType = PFD_TYPE_RGBA;
    pfd.cColorBits = 32;
    pfd.cAlphaBits = 8;
    int pf = ChoosePixelFormat(g_hdc, &pfd);
    SetPixelFormat(g_hdc, pf, &pfd);
    g_hrc = wglCreateContext(g_hdc);
    wglMakeCurrent(g_hdc, g_hrc);

    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);

    LARGE_INTEGER freq, t_last, t_now;
    QueryPerformanceFrequency(&freq);
    QueryPerformanceCounter(&t_last);

    MSG msg;
    int running = 1;
    while (running) {
        while (PeekMessageW(&msg, NULL, 0, 0, PM_REMOVE)) {
            if (msg.message == WM_QUIT) running = 0;
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }

        QueryPerformanceCounter(&t_now);
        float dt = (float)(t_now.QuadPart - t_last.QuadPart) / (float)freq.QuadPart;
        if (dt < 0.001f) dt = 0.001f;
        if (dt > 0.033f) dt = 0.033f;
        t_last = t_now;

        RECT rc;
        GetClientRect(hwnd, &rc);
        float win_w = (float)(rc.right - rc.left);
        float win_h = (float)(rc.bottom - rc.top);
        int is_v = (g_pos == POS_LEFT || g_pos == POS_RIGHT);

        float hide_target = (g_autohide && !g_hovered) ? 140.0f : 0.0f;
        step_spring(&g_hide_off, &g_hide_off_v, hide_target, 240.0f, 24.0f, dt);

        float pill_cx = win_w * 0.5f;
        float pill_cy = win_h * 0.5f;
        if (g_pos == POS_BOTTOM) pill_cy = win_h - 52.0f + g_hide_off;
        else if (g_pos == POS_TOP) pill_cy = 52.0f - g_hide_off;
        else if (g_pos == POS_LEFT) pill_cx = 52.0f - g_hide_off;
        else pill_cx = win_w - 52.0f + g_hide_off;

        float step = 76.0f;
        float span = (g_icon_count - 1) * step;
        float pill_hw = is_v ? 44.0f : (span * 0.5f + 56.0f);
        float pill_hh = is_v ? (span * 0.5f + 56.0f) : 44.0f;

        float cur_main = is_v ? g_mouse_y : g_mouse_x;
        float raw_v = (cur_main - g_prev_main) / dt;
        g_prev_main = cur_main;
        g_cursor_v += (raw_v - g_cursor_v) * (dt * 12.0f);
        float speed = fabsf(g_cursor_v);

        glViewport(0, 0, (GLsizei)win_w, (GLsizei)win_h);
        glMatrixMode(GL_PROJECTION);
        glLoadIdentity();
        glOrtho(0.0, win_w, win_h, 0.0, -1.0, 1.0);
        glMatrixMode(GL_MODELVIEW);
        glLoadIdentity();

        glClearColor(0.0f, 0.0f, 0.0f, 0.0f);
        glClear(GL_COLOR_BUFFER_BIT);

        if (g_dark_mode) {
            draw_rounded_pill(pill_cx, pill_cy, pill_hw, pill_hh, 36.0f, 0.80f, 0.86f, 0.94f, 0.54f);
        } else {
            draw_rounded_pill(pill_cx, pill_cy, pill_hw, pill_hh, 36.0f, 0.97f, 0.99f, 1.0f, 0.58f);
        }

        for (int i = 0; i < g_icon_count; i++) {
            WinDockIcon *ic = &g_icons[i];
            float axis_c = is_v ? pill_cy : pill_cx;
            float base_s = axis_c - span * 0.5f + i * step;
            float dist = fabsf(cur_main - base_s);
            float inf = g_hovered ? expf(-(dist * dist) / (110.0f * 110.0f)) : 0.0f;
            float lift_s = (g_pos == POS_TOP || g_pos == POS_LEFT) ? 1.0f : -1.0f;

            float t_scale = 1.0f + inf * 0.34f;
            float t_stretch = (speed / 2200.0f);
            if (t_stretch > 0.22f) t_stretch = 0.22f;
            t_stretch *= inf;
            float t_sx = is_v ? (1.0f - t_stretch * 0.6f) : (1.0f + t_stretch);
            float t_sy = 1.0f / t_sx;

            step_spring(&ic->scale, &ic->scale_v, t_scale, 320.0f, 20.0f, dt);
            step_spring(&ic->sx, &ic->sx_v, t_sx, 400.0f, 16.0f, dt);
            step_spring(&ic->sy, &ic->sy_v, t_sy, 400.0f, 16.0f, dt);

            float ix = is_v ? (pill_cx + lift_s * inf * 16.0f) : base_s;
            float iy = is_v ? base_s : (pill_cy + lift_s * inf * 16.0f);
            float sz = 28.0f * ic->scale;
            draw_rounded_pill(ix, iy, sz * ic->sx, sz * ic->sy, 12.0f * ic->scale,
                              1.0f, 1.0f, 1.0f, 0.72f + inf * 0.22f);
        }

        SwapBuffers(g_hdc);
        Sleep(8);
    }

    wglMakeCurrent(NULL, NULL);
    wglDeleteContext(g_hrc);
    ReleaseDC(hwnd, g_hdc);
    return 0;
}
