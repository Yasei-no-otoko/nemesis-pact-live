#include <windows.h>
#include <windowsx.h>
#include <shellapi.h>
#include <shlobj.h>
#include <xinput.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <memory>
#include <string>
#include "pact_game.h"
#include "desktop_input.h"
#include "desktop_renderer.h"
#include "pact_present.h"
#include "../flat_input.h"
#include "../flat_viewport.h"

namespace {
using Clock = std::chrono::steady_clock;

// Hold an exclusive, empty lock file for the lifetime of this pilot. Let
// Windows release the handle after a crash. The file itself may remain.
struct PilotLock {
    HANDLE handle = INVALID_HANDLE_VALUE;
    ~PilotLock() {
        if (handle != INVALID_HANDLE_VALUE) CloseHandle(handle);
    }
};

bool configure(PactGame* game, std::wstring path, PilotLock& lock, bool quiet) {
    wchar_t directory[MAX_PATH]{}, locale[LOCALE_NAME_MAX_LENGTH]{};
    std::string utf8;
    if (path.empty() && SUCCEEDED(SHGetFolderPathW(nullptr, CSIDL_LOCAL_APPDATA, nullptr,
                                                  SHGFP_TYPE_CURRENT, directory)))
        path = std::wstring(directory) + L"\\NEMESIS-PACT";
    GetUserDefaultLocaleName(locale, LOCALE_NAME_MAX_LENGTH);
    const bool japanese = std::wcsncmp(locale, L"ja", 2) == 0;
    if (!path.empty()) {
        std::error_code ec;
        std::filesystem::create_directories(path, ec);
        if (!ec) {
            const auto file = std::filesystem::path(path) / L"pilot.lock";
            lock.handle = CreateFileW(file.c_str(), GENERIC_WRITE, 0, nullptr, OPEN_ALWAYS,
                                      FILE_ATTRIBUTE_NORMAL, nullptr);
        }
        const bool inUse = !ec && lock.handle == INVALID_HANDLE_VALUE && GetLastError() == ERROR_SHARING_VIOLATION;
        if (lock.handle == INVALID_HANDLE_VALUE) {
            if (!quiet) {
                const wchar_t* message = inUse
                    ? (japanese ? L"このセーブデータは使用中です。起動中のゲームを閉じてください。"
                                : L"This save is in use. Close the other game window first.")
                    : (japanese ? L"保存先に書き込めません。空き容量とアクセス権を確認してください。"
                                : L"Cannot access the save folder. Check free space and write access.");
                MessageBoxW(nullptr, message, L"NEMESIS PACT", MB_OK | MB_ICONWARNING);
            }
            return false;
        }
        int size = WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path.c_str(), int(path.size()),
                                       nullptr, 0, nullptr, nullptr);
        if (!size) return false;
        utf8.resize(size);
        if (!WideCharToMultiByte(CP_UTF8, WC_ERR_INVALID_CHARS, path.c_str(), int(path.size()),
                                 utf8.data(), size, nullptr, nullptr)) return false;
    }
    if (utf8.empty()) return false;
    pact_game_configure(game, utf8.c_str(), japanese ? "ja" : "en");
    return true;
}

struct PadSlot {
    bool connected = false;
    pact::PadState last;
};
struct App {
    PactGame* game = nullptr;
    pact::FlatInput controls;
    pact::DesktopInputGuard guard;
    std::array<PadSlot, XUSER_MAX_COUNT> pads{};
    int activePad = -1;
    Clock::time_point probeAt{};
    bool focused = false;
    bool fullscreen = false;
    WINDOWPLACEMENT placement{};
    LONG_PTR windowStyle = WS_OVERLAPPEDWINDOW;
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

void toggleFullscreen(App& app, HWND window) {
    if (app.xr) return;
    constexpr UINT flags = SWP_FRAMECHANGED | SWP_NOOWNERZORDER | SWP_NOACTIVATE;
    if (app.fullscreen) {
        SetWindowLongPtrW(window, GWL_STYLE, app.windowStyle);
        SetWindowPlacement(window, &app.placement);
        SetWindowPos(window, nullptr, 0, 0, 0, 0, flags | SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER);
    } else {
        app.placement.length = sizeof(WINDOWPLACEMENT);
        MONITORINFO display{};
        display.cbSize = sizeof(MONITORINFO);
        if (!GetWindowPlacement(window, &app.placement) ||
            !GetMonitorInfoW(MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST), &display)) return;
        if (!IsWindowVisible(window)) app.placement.showCmd = SW_HIDE;
        app.windowStyle = GetWindowLongPtrW(window, GWL_STYLE);
        const auto borderless = (app.windowStyle & ~LONG_PTR(WS_OVERLAPPEDWINDOW | WS_MAXIMIZE)) | WS_POPUP;
        SetWindowLongPtrW(window, GWL_STYLE, borderless);
        const auto& r = display.rcMonitor;
        SetWindowPos(window, HWND_TOP, r.left, r.top, r.right - r.left, r.bottom - r.top, flags);
    }
    app.fullscreen = !app.fullscreen;
}

pact::PadState readPad(const XINPUT_GAMEPAD& g) {
    const auto axis = [](SHORT value) { return value / (value < 0 ? 32768.f : 32767.f); };
    const auto pressed = [&](WORD mask) { return (g.wButtons & mask) != 0; };
    pact::PadState p;
    p.lx = axis(g.sThumbLX);
    p.ly = -axis(g.sThumbLY);
    p.rx = axis(g.sThumbRX);
    p.ry = -axis(g.sThumbRY);
    p.left = pressed(XINPUT_GAMEPAD_DPAD_LEFT);
    p.right = pressed(XINPUT_GAMEPAD_DPAD_RIGHT);
    p.up = pressed(XINPUT_GAMEPAD_DPAD_UP);
    p.down = pressed(XINPUT_GAMEPAD_DPAD_DOWN);
    p.a = pressed(XINPUT_GAMEPAD_A);
    p.b = pressed(XINPUT_GAMEPAD_B);
    p.x = pressed(XINPUT_GAMEPAD_X);
    p.y = pressed(XINPUT_GAMEPAD_Y);
    p.lb = pressed(XINPUT_GAMEPAD_LEFT_SHOULDER);
    p.start = pressed(XINPUT_GAMEPAD_START);
    return p;
}

void pollPads(App& app, Clock::time_point now) {
    if (!app.focused) return;
    // An empty XInput slot can be slow to probe. Poll connected pads every
    // frame and rescan empty slots occasionally or on a device notification.
    const bool probe = now >= app.probeAt;
    if (probe) app.probeAt = now + std::chrono::milliseconds(750);
    for (int i = 0; i < XUSER_MAX_COUNT; ++i) {
        auto& slot = app.pads[i];
        if (!slot.connected && !probe) continue;
        XINPUT_STATE state{};
        if (XInputGetState(i, &state) != ERROR_SUCCESS) {
            if (app.activePad == i) {
                app.guard.disconnected(app.game, app.controls, app.focused);
                app.activePad = -1;
            }
            slot = {};
            continue;
        }
        const auto current = readPad(state.Gamepad);
        // Pick the first pad actually used. A connected but idle device in
        // slot zero must not prevent a Steam Input virtual pad from playing.
        if (!slot.connected) {
            if (app.activePad == i) app.controls.padBaseline(current);
        } else if (app.activePad == -1 && current.engaged() && !slot.last.engaged()) {
            app.activePad = i;
            app.controls.padBaseline(slot.last);
        }
        if (app.activePad == i) app.guard.pad(app.game, app.controls, slot.last, current);
        slot = {true, current};
    }
}

void activateKeyboard(App& app) {
    if (!app.xr && !app.controls.usingKeyboard()) {
        app.keys.fill(false);
        app.controls.keyboard();
    }
}

void key(App& app, unsigned code, bool down) {
    if (code >= app.keys.size()) return;
    if (down && !app.xr && !app.guard.visible() && !inCombat(&app)) return;
    if (!app.xr && !down && !app.controls.usingKeyboard()) return;
    activateKeyboard(app);
    if (app.keys[code] == down) return;
    app.keys[code] = down;
    const auto& k = app.keys;
    if (code == 'D' || code == 'A' || code == 'W' || code == 'S' || (code >= VK_LEFT && code <= VK_DOWN)) {
        const float x = float(k['D'] || k[VK_RIGHT]) - float(k['A'] || k[VK_LEFT]);
        const float y = float(k['S'] || k[VK_DOWN]) - float(k['W'] || k[VK_UP]);
        input(&app, "move", x, y);
    }
    if (!down) return;
    const bool flight = !app.xr && inCombat(&app);
    if (!app.xr && !flight && (code == VK_RETURN || code == VK_ESCAPE || code == 'P') &&
        !app.guard.menuPress())
        return;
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
    if (flight && !inCombat(&app)) app.guard.changed();
}

void pointer(App& app, HWND window, LPARAM position, bool press) {
    if (!app.xr && !app.guard.visible() && (press || !inCombat(&app))) return;
    RECT r;
    GetClientRect(window, &r);
    const auto view = pact::fitViewport(r.right, r.bottom, pact_game_width(app.game), pact_game_height(app.game));
    if (!view.w || !view.h) return;
    const float x = view.u(float(GET_X_LPARAM(position)));
    const float y = view.v(float(GET_Y_LPARAM(position)));
    if (x < 0 || x > 1 || y < 0 || y > 1) {
        if (app.xr || app.controls.usingKeyboard()) input(&app, "aim", -1, -1);
        return;
    }
    activateKeyboard(app);
    input(&app, "aim", x, y);
    if (press) {
        if (isButton(&app, x, y)) {
            const bool flight = inCombat(&app);
            input(&app, "click", x, y);
            if (!app.xr && (!flight || !inCombat(&app))) app.guard.changed();
        } else if (inCombat(&app)) input(&app, "fire", 1, 0);
    }
}

LRESULT CALLBACK procedure(HWND window, UINT message, WPARAM w, LPARAM l) {
    if (message == WM_NCCREATE) {
        SetWindowLongPtr(window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(
            reinterpret_cast<CREATESTRUCT*>(l)->lpCreateParams));
    }
    auto* app = reinterpret_cast<App*>(GetWindowLongPtr(window, GWLP_USERDATA));
    if (!app) return DefWindowProc(window, message, w, l);
    // The shutdown pump services synchronous WSI messages. Ignore new
    // game actions there while still handling releases and focus loss.
    if (app->closing && !app->xr &&
        (message == WM_KEYDOWN || message == WM_SYSKEYDOWN || message == WM_LBUTTONDOWN ||
         message == WM_RBUTTONDOWN || message == WM_MOUSEMOVE || message == WM_SETFOCUS))
        return 0;
    switch (message) {
    case WM_CLOSE: app->closing = true; return 0;
    case WM_ERASEBKGND: return 1;
    case WM_DEVICECHANGE: app->probeAt = {}; break;
    case WM_SYSCHAR: if (w == VK_RETURN) return 0; break;
    case WM_SYSKEYDOWN:
        if (w != VK_RETURN || !(l & (1L << 29))) break;
        if (!(l & (1L << 30))) toggleFullscreen(*app, window);
        return 0;
    case WM_KEYDOWN:
        if (l & (1L << 30)) return 0;
        if (w == VK_F11) toggleFullscreen(*app, window);
        else key(*app, unsigned(w), true);
        return 0;
    case WM_KEYUP: key(*app, unsigned(w), false); return 0;
    case WM_LBUTTONDOWN: SetCapture(window); pointer(*app, window, l, true); return 0;
    case WM_MOUSEMOVE: if (app->focused) pointer(*app, window, l, false); return 0;
    case WM_LBUTTONUP: ReleaseCapture(); return 0;
    case WM_CAPTURECHANGED:
        if (app->xr || app->controls.usingKeyboard()) input(app, "fire", 0, 0);
        return 0;
    case WM_RBUTTONDOWN:
        activateKeyboard(*app);
        input(app, "parry", 0, 0);
        return 0;
    case WM_SETFOCUS:
        app->focused = true;
        app->pads = {};
        app->probeAt = {};
        if (!app->xr) input(app, "foreground", 0, 0);
        return 0;
    case WM_KILLFOCUS:
        app->focused = false;
        app->keys.fill(false);
        if (!app->xr) {
            app->controls.suspend();
            app->guard.changed();
        }
        else {
            input(app, "move", 0, 0);
            input(app, "fire", 0, 0);
        }
        return 0;
    }
    return DefWindowProc(window, message, w, l);
}

bool runDesktop(App& app, HWND window, HINSTANCE instance, unsigned long frameLimit) {
    PactGame* game = app.game;
    pact::DesktopWorker worker(pact_game_width(game), pact_game_height(game), window, instance);
    pact::WindowShutdown<pact::DesktopWorker> shutdown{worker, &app.closing};
    auto previous = Clock::now();
    unsigned long frames = 0;
    bool minimized = false, combatFrame = false;
    while (!app.closing && !pact_game_wants_exit(game)) {
        // A wake and a click can arrive in the same batch. Acknowledge a
        // completed packet before handling keyboard or mouse input.
        if (!minimized && worker.state() == pact::DesktopWorker::State::Requested)
            app.guard.presented();
        if (!pact::pumpWindowEvents() || app.closing || pact_game_wants_exit(game)) break;
        const auto state = worker.state();
        if (state == pact::DesktopWorker::State::Failed)
            throw std::runtime_error(worker.error());
        const bool iconic = IsIconic(window) != FALSE;
        if (iconic != minimized) {
            minimized = iconic;
            worker.pause(minimized);
            app.guard.changed(); // pause can discard an unconsumed packet.
            previous = Clock::now();
        }
        if (minimized) {
            WaitMessage();
            continue;
        }

        // Keep input edges responsive even if a driver blocks in a call
        // other than a fence wait. No simulation runs without a ready image.
        const auto now = Clock::now();
        if (state == pact::DesktopWorker::State::Requested) app.guard.presented();
        app.controls.update();
        pollPads(app, now);
        if (state != pact::DesktopWorker::State::Requested) {
            MsgWaitForMultipleObjectsEx(0, nullptr, 8, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
            continue;
        }
        // A new request also confirms the previous submission was consumed.
        if (frameLimit && frames >= frameLimit) break;
        RECT client{};
        if (GetClientRect(window, &client))
            pact_game_set_display_size(game, client.right, client.bottom);
        const bool beforeUpdate = pact_game_in_combat(game);
        if (combatFrame && now - previous >= std::chrono::milliseconds(500) && beforeUpdate) {
            input(&app, "pause", 0, 0);
            app.controls.update();
        }
        pact_game_update(game, std::min(std::chrono::duration<float>(now - previous).count(), 0.1f));
        app.controls.update();
        previous = now;
        combatFrame = pact_game_in_combat(game);
        if (beforeUpdate != combatFrame) app.guard.changed(); // Results, automatic parley or stall pause.
        uint32_t count = 0;
        const auto* vertices = pact_game_vertices(game, &count);
        worker.submit(vertices, count, pact_game_width(game), pact_game_height(game), {});
        app.guard.submitted();
        ++frames;
    }
    return true;
}
} // namespace

int WINAPI wWinMain(HINSTANCE instance, HINSTANCE, PWSTR, int show) {
    App app;
    unsigned long frameLimit = 0;
    std::wstring profile;
    int argumentCount;
    auto** arguments = CommandLineToArgvW(GetCommandLineW(), &argumentCount);
    for (int i = 1; arguments && i < argumentCount; ++i) {
        if (!std::wcscmp(arguments[i], L"--xr")) app.xr = true;
        else if (!std::wcscmp(arguments[i], L"--profile")) {
            if (i + 1 >= argumentCount || !arguments[i + 1][0] ||
                std::wcsncmp(arguments[i + 1], L"--", 2) == 0) {
                LocalFree(arguments);
                return 2;
            }
            profile = arguments[++i];
        }
        else if (!std::wcscmp(arguments[i], L"--frames") && i + 1 < argumentCount) {
            frameLimit = std::wcstoul(arguments[++i], nullptr, 10);
        }
    }
    LocalFree(arguments);
    SetProcessDPIAware();
    PilotLock lock;
    std::unique_ptr<PactGame, decltype(&pact_game_destroy)> game(pact_game_create(), pact_game_destroy);
    if (!game) return 1;
    if (!configure(game.get(), profile, lock, frameLimit != 0)) return 2;
    app.game = game.get();
    if (!app.xr) {
        app.controls.setGame(app.game);
        app.controls.keyboard();
    }
    WNDCLASS wc{};
    wc.lpfnWndProc = procedure;
    wc.hInstance = instance;
    wc.lpszClassName = L"NemesisPactVulkan";
    wc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    wc.hIcon = LoadIconW(instance, MAKEINTRESOURCEW(101));
    if (!RegisterClass(&wc)) return 1;
    DWORD style = WS_OVERLAPPEDWINDOW;
    RECT area{0, 0, 1024, 640};
    AdjustWindowRect(&area, style, FALSE);
    HWND window = CreateWindow(wc.lpszClassName, app.xr ? L"NEMESIS PACT | OpenXR" : L"NEMESIS PACT | Vulkan",
                               style, CW_USEDEFAULT, CW_USEDEFAULT, area.right - area.left,
                               area.bottom - area.top, nullptr, nullptr, instance, &app);
    if (!window) return 1;
    ShowWindow(window, app.xr ? SW_SHOWMINNOACTIVE : show);
    if (!app.xr) {
        bool success = false;
        try {
            success = runDesktop(app, window, instance, frameLimit);
        } catch (const std::exception& error) {
            logMessage(&app, error.what());
            if (!frameLimit) {
                const auto why = std::string("Vulkan rendering failed.\n") + app.lastLog;
                MessageBoxA(window, why.c_str(), "NEMESIS PACT", MB_OK | MB_ICONERROR);
            }
        }
        DestroyWindow(window);
        return success ? 0 : 1;
    }

    // OpenXR owns its frame timing and input on the calling thread.
    PactConfig config{true, window, instance, nullptr, input, &app, logMessage, inCombat, isButton,
                      relativeHand, {}};
    auto* presenter = pact_create(&config);
    bool success = presenter != nullptr;
    if (success)
        pact_game_configure_xr(game.get(), pact_supports_passthrough(presenter),
                               pact_supports_opaque(presenter), pact_supports_gaze(presenter));
    else if (!frameLimit) {
        const auto why = std::string("OpenXR startup failed.\n") + app.lastLog;
        MessageBoxA(window, why.c_str(), "NEMESIS PACT", MB_OK | MB_ICONERROR);
    }
    auto previous = Clock::now();
    unsigned long frames = 0;
    while (success && !app.closing && !pact_game_wants_exit(game.get())) {
        if (!pact::pumpWindowEvents() || app.closing) break;
        const auto now = Clock::now();
        if (pact_game_take_gaze_request(game.get())) pact_game_gaze_permission(game.get(), true);
        pact_set_xr_preferences(presenter, pact_game_wants_room(game.get()), pact_game_wants_ui_gaze(game.get()));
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
