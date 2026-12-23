// A Win32 Vulkan driver may call SendMessage inside initialization, draw,
// and teardown. Exercise those boundaries with a message-only test window.
#include "../windows/desktop_renderer.h"
#include "../windows/desktop_input.h"
#include <iostream>
#include <string_view>

// Use the real FlatInput edge tracking with a silent, deterministic event sink.
// No physical controls or Vulkan device are opened by this test.
struct PactGame {
    bool combat{}, suspended{}, firing{}, moving{};
    int accepts{}, backs{}, pauses{}, parries{}, dashes{}, novas{}, foregrounds{}, navigation{};
};
extern "C" bool pact_game_in_combat(const PactGame *game) { return game->combat; }
extern "C" void pact_game_event(PactGame *game, const char *name, float x, float y) {
    const std::string_view action(name);
    if (action == "suspend") {
        game->suspended = true;
        game->combat = false;
    } else if (action == "foreground") {
        game->suspended = false;
        ++game->foregrounds;
    } else if (action == "accept") ++game->accepts;
    else if (action == "right") ++game->navigation;
    else if (action == "back") ++game->backs;
    else if (action == "pause") ++game->pauses;
    else if (action == "parry") ++game->parries;
    else if (action == "dash") ++game->dashes;
    else if (action == "nova") ++game->novas;
    else if (action == "move") game->moving = x != 0 || y != 0;
    else if (action == "fire") game->firing = x > 0;
}

namespace {
bool checkInput() {
    pact::DesktopInputGuard guard;
    if (guard.menuPress()) return false; // Before the first visible frame.
    guard.submitted();
    if (guard.menuPress()) return false;
    guard.presented();
    guard.submitted(); // Another image of the current screen is still in flight.
    if (!guard.menuPress() || guard.menuPress()) return false;
    guard.presented(); // This acknowledgement belongs to the old screen.
    if (guard.visible()) return false;
    guard.submitted();
    guard.changed(); // Minimize, focus loss or a new automatic transition.
    guard.presented();
    if (guard.visible()) return false;

    PactGame game;
    pact::FlatInput controls;
    controls.setGame(&game);
    controls.keyboard();
    pact::PadState last{}, held{};
    auto report = [&](const pact::PadState &state) {
        guard.pad(&game, controls, last, state);
        last = state;
    };
    held.a = true;
    guard.submitted();
    guard.presented();
    report(held);
    report({});
    if (game.accepts != 1 || guard.visible()) return false;
    // Try to sign again without ever seeing the confirmation screen.
    for (int i = 0; i < 500; ++i) {
        report(held);
        report({});
    }
    pact::PadState right;
    right.right = true;
    report(right);
    report({});
    guard.submitted();
    held.b = held.start = true;
    report(held);
    guard.presented();
    report(held);
    if (game.accepts != 1 || game.backs || game.pauses || game.navigation) return false;
    report({});
    report(right);
    report({});
    if (game.navigation != 1) return false;
    held.b = held.start = false;
    report(held);
    report({});
    if (game.accepts != 2) return false;

    // The menu guard must not cancel combat inputs or swallow their release.
    game.combat = true;
    controls.update();
    held.b = held.y = true;
    held.lx = held.ry = .8f;
    report(held);
    if (!game.moving || !game.firing || game.parries != 1 || game.dashes != 1 || game.novas != 1)
        return false;
    report({});
    if (game.moving || game.firing) return false;
    guard.disconnected(&game, controls, true);
    if (game.combat || game.suspended || game.foregrounds != 1 || guard.visible()) return false;
    game.combat = true;
    controls.update();
    report(held);
    guard.disconnected(&game, controls, false);
    return !game.combat && !game.moving && !game.firing && game.suspended && game.foregrounds == 1;
}

constexpr UINT probe = WM_APP + 47;
struct Test {
    int received[3]{};
    bool timedOut{}, closing{};
    HWND window{};
};

LRESULT CALLBACK receive(HWND h, UINT msg, WPARAM index, LPARAM param) {
    if (msg == probe && index < 3) {
        auto* test = reinterpret_cast<Test *>(GetWindowLongPtrW(h, GWLP_USERDATA));
        if (!test) return 0;
        if (index == 2 && !test->closing) return 0;
        ++test->received[index];
        return 42;
    }
    return DefWindowProcW(h, msg, index, param);
}

struct Output {
    Test &test;
    explicit Output(Test &test) : test(test) {}
    void call(WPARAM stage) const {
        DWORD_PTR reply = 0;
        if (!SendMessageTimeoutW(test.window, probe, stage, 0,
                                 SMTO_BLOCK, 5000, &reply) || reply != 42)
            test.timedOut = true;
    }
    bool prepare(uint32_t, uint32_t) {
        call(0);
        return true;
    }
    void wake() { PostMessageW(test.window, WM_NULL, 0, 0); }
    void draw(const pact::RenderPacket &) { call(1); }
    void close() { call(2); }
};

using Worker = pact::RenderWorker<Output>;
bool run(Test &test) {
    Worker worker(1280, 800, test);
    pact::WindowShutdown<Worker> shutdown{worker, &test.closing};
    auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    int submitted = 0;
    while (std::chrono::steady_clock::now() < deadline) {
        if (!pact::pumpWindowEvents()) return false;
        auto state = worker.state();
        if (state == Worker::State::Failed) return false;
        if (state == Worker::State::Requested) {
            if (submitted == 8) return true;
            worker.submit(nullptr, 0, 1280, 800, {});
            ++submitted;
        }
        MsgWaitForMultipleObjectsEx(0, nullptr, 8, QS_ALLINPUT, MWMO_INPUTAVAILABLE);
    }
    return false;
}
} // namespace

int main() {
    if (!checkInput()) {
        std::cerr << "Unshown screen, held pad, combat release or disconnect check failed.\n";
        return 1;
    }
    WNDCLASSW wc{};
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpfnWndProc = receive;
    wc.lpszClassName = L"PactFramePumpTest";
    if (!RegisterClassW(&wc)) return 1;
    Test test;
    test.window = CreateWindowW(wc.lpszClassName, L"", 0, 0, 0, 0, 0, HWND_MESSAGE,
                                nullptr, wc.hInstance, nullptr);
    if (!test.window) return 1;
    SetWindowLongPtrW(test.window, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(&test));
    const bool success = run(test);
    DestroyWindow(test.window);
    if (!success || test.timedOut || test.received[0] != 9 || test.received[1] != 8 ||
        test.received[2] != 1)
        return 1;
    std::cout << "Win32 frame acknowledgement, pad disconnect and message servicing passed.\n";
    return 0;
}
