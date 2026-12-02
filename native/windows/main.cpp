#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <memory>
#include <string>
#include "pact_game.h"
#include "pact_present.h"

namespace {
void configure(PactGame* game) {
    wchar_t directory[MAX_PATH]{}, locale[LOCALE_NAME_MAX_LENGTH]{};
    std::string utf8;
    if (SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr, SHGFP_TYPE_CURRENT, directory))) {
        const std::wstring path = std::wstring(directory) + L"\\NEMESIS-PACT";
        int size = WideCharToMultiByte(CP_UTF8, 0, path.c_str(), int(path.size()), nullptr, 0, nullptr, nullptr);
        utf8.resize(size);
        WideCharToMultiByte(CP_UTF8, 0, path.c_str(), int(path.size()), utf8.data(), size, nullptr, nullptr);
    }
    GetUserDefaultLocaleName(locale, LOCALE_NAME_MAX_LENGTH);
    pact_game_configure(game, utf8.c_str(), std::wcsncmp(locale, L"ja", 2) == 0 ? "ja" : "en");
}
struct App {
    PactGame* game = nullptr;
    std::array<bool, 256> keys{};
    bool xr = false;
    bool closing = false;
    std::string lastLog;
};

void logMessage(void* context, const char* message) {
    auto& app = *static_cast<App*>(context);
    app.lastLog = message;
    OutputDebugStringA(message);
    OutputDebugStringA("\n");
    std::fprintf(stderr, "%s\n", message);
    std::fflush(stderr);
}
void input(void* context, const char* action, float x, float y) {
    pact_game_event(static_cast<App*>(context)->game, action, x, y);
}
bool inCombat(void* user) { return pact_game_in_combat(static_cast<App*>(user)->game); }
bool isButton(void* user, float u, float v) { return pact_game_is_button(static_cast<App*>(user)->game,u,v); }
bool relativeHand(void* user) { return pact_game_uses_relative_hand(static_cast<App*>(user)->game); }

void key(App& app, unsigned code, bool down) {
    if (code >= app.keys.size() || app.keys[code] == down) return;
    app.keys[code] = down;
    const auto& k = app.keys;
    const float x = float(k['D'] || k[VK_RIGHT]) - float(k['A'] || k[VK_LEFT]);
    const float y = float(k['S'] || k[VK_DOWN]) - float(k['W'] || k[VK_UP]);
    input(&app, "move", x, y);
    if (!down) return;
    switch (code) {
    case 'W': case VK_UP: input(&app, "up", 0, 0); break;
    case 'S': case VK_DOWN: input(&app, "down", 0, 0); break;
    case 'A': case VK_LEFT: input(&app, "left", 0, 0); break;
    case 'D': case VK_RIGHT: input(&app, "right", 0, 0); break;
    case VK_RETURN: input(&app, "accept", 0, 0); break;
    case VK_ESCAPE: input(&app, "back", 0, 0); break;
    case 'E': input(&app, "parry", 0, 0); break;
    case VK_SPACE: input(&app, "dash", 0, 0); break;
    case 'F': input(&app, "nova", 0, 0); break;
    case 'Q': input(&app, "pact", 0, 0); break;
    case 'R': input(&app, "parley", 0, 0); break;
    case 'P': input(&app, "pause", 0, 0); break;
    }
}

void pointer(App& app, HWND window, LPARAM position, bool press) {
    RECT r;
    GetClientRect(window, &r);
    const int width = pact_game_width(app.game), height = pact_game_height(app.game);
    const float scale = std::min(float(r.right) / width, float(r.bottom) / height);
    if (scale <= 0) return;
    const float x = (GET_X_LPARAM(position) - (r.right - scale * width) * 0.5f) / (scale * width);
    const float y = (GET_Y_LPARAM(position) - (r.bottom - scale * height) * 0.5f) / (scale * height);
    if (x < 0 || x > 1 || y < 0 || y > 1) {
        input(&app, "aim", -1, -1);
        return;
    }
    input(&app, "aim", x, y);
    if (press) {
        input(&app, "click", x, y);
        input(&app, "fire", 1, 0);
    }
}

LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_NCCREATE) {
        SetWindowLongPtr(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(
            reinterpret_cast<CREATESTRUCT*>(l)->lpCreateParams));
    }
    auto* app = reinterpret_cast<App*>(GetWindowLongPtr(window, GWLP_USERDATA));
    if (!app) return DefWindowProc(window, message, w, l);
    switch (message) {
    case WM_CLOSE: app->closing = true; return 0;
    case WM_ERASEBKGND: return 1;
    case WM_KEYDOWN: case WM_KEYUP: key(*app, unsigned(w), message == WM_KEYDOWN); return 0;
    case WM_LBUTTONDOWN: SetCapture(window); pointer(*app, window, l, true); return 0;
    case WM_MOUSEMOVE: pointer(*app, window, l, false); return 0;
    case WM_LBUTTONUP: ReleaseCapture(); input(app, "fire", 0, 0); return 0;
    case WM_CAPTURECHANGED: input(app, "fire", 0, 0); return 0;
    case WM_RBUTTONDOWN: input(app, "parry", 0, 0); return 0;
    case WM_KILLFOCUS:
        app->keys.fill(false);
        input(app, "move", 0, 0);
        input(app, "fire", 0, 0);
        if (!app->xr) input(app, "suspend", 0, 0);
        return 0;
    }
    return DefWindowProc(window, message, w, l);
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    App app;
    unsigned long frameLimit = 0;
    int argumentCount;
    auto** arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
    for (int i = 1; arguments && i < argumentCount; ++i) {
        if (!std::wcscmp(arguments[i], L"--xr")) app.xr = true;
        else if (!std::wcscmp(arguments[i], L"--frames") && i + 1 < argumentCount) {
            frameLimit = std::wcstoul(arguments[++i], nullptr, 10);
        }
    }
    LocalFree(arguments);
    SetProcessDPIAware();
    std::unique_ptr<PactGame, decltype(&pact_game_destroy)> game(pact_game_create(), pact_game_destroy);
    if (!game) return 1;
    configure(game.get());
    app.game = game.get();
    WNDCLASS wc{};
    wc.lpfnWndProc = procedure;
    wc.hInstance = instance;
    wc.lpszClassName = L"NemesisPactVulkan";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    if (!RegisterClass(&wc)) return 1;
    DWORD style = WS_OVERLAPPEDWINDOW;
    RECT area{0, 0, 1024, 640};
    AdjustWindowRect(&area, style, FALSE);
    HWND window = CreateWindow(wc.lpszClassName, app.xr ? L"NEMESIS PACT | OpenXR" : L"NEMESIS PACT | Vulkan",
                               style, CW_USEDEFAULT, CW_USEDEFAULT, area.right - area.left,
                               area.bottom - area.top, nullptr, nullptr, instance, &app);
    if (!window) return 1;
    ShowWindow(window, app.xr ? SW_SHOWMINNOACTIVE : show);
    PactConfig config{app.xr, window, instance, nullptr, input, &app, logMessage, inCombat, isButton, relativeHand};
    auto* presenter = pact_create(&config);
    bool success = presenter != nullptr;
    if (success && app.xr) pact_game_configure_xr(game.get(),pact_supports_passthrough(presenter),
                                                  pact_supports_opaque(presenter),pact_supports_gaze(presenter));
    if (!success && !frameLimit) {
        const auto why = (app.xr ? std::string("OpenXR startup failed.\n") : std::string("Vulkan startup failed.\n")) + app.lastLog;
        MessageBoxA(window, why.c_str(), "NEMESIS PACT", MB_OK | MB_ICONERROR);
    }
    using Clock = std::chrono::steady_clock;
    auto previous = Clock::now();
    unsigned long frames = 0;
    while (success && !app.closing && !pact_game_wants_exit(game.get())) {
        MSG message;
        while (PeekMessage(&message, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&message);
            DispatchMessage(&message);
        }
        if (app.closing) break;
        if (!app.xr && IsIconic(window)) {
            WaitMessage();
            previous = Clock::now();
            continue;
        }
        const auto now = Clock::now();
        if (app.xr) {
            if (pact_game_take_gaze_request(game.get())) pact_game_gaze_permission(game.get(),true);
            pact_set_xr_preferences(presenter,pact_game_wants_room(game.get()),pact_game_wants_ui_gaze(game.get()));
        }
        pact_game_update(game.get(), std::min(std::chrono::duration<float>(now - previous).count(), 0.1f));
        previous = now;
        uint32_t count = 0;
        const auto* vertices = pact_game_vertices(game.get(), &count);
        success = pact_frame_vertices(presenter, vertices, count, pact_game_width(game.get()), pact_game_height(game.get()));
        if (frameLimit && ++frames >= frameLimit) break;
    }
    if (presenter) pact_destroy(presenter);
    DestroyWindow(window);
    return success ? 0 : 1;
}
