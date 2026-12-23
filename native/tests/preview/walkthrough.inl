// Run real events through a headless game. Resolve actions by their registered
// buttons so a moved target stays testable in every localization.
void Runner::walkthrough() {
    auto events = [&](std::initializer_list<const char *> steps) {
        for (auto step : steps)
            handle(step);
    };

    events({"fresh", "ja", "touch", "expect:title"});
    tap(Action::Settings);
    handle("expect:settings");
    tap(Action::SoundRoom);
    handle("expect:sound");
    require(game.cue == 0 && game.previewMusic, "sound room initial cue");
    for (int i = 0; i < 17; ++i) {
        require(game.cue == i && *Audio::trackName(i) && Audio::trackBpm(i) > 0,
                "missing cue name or tempo");
        const std::string title = Audio::trackName(i);
        require(localJapanese(title) == title &&
                    localJapanese("次の曲 / " + title + " / 格納庫").find(title) != std::string::npos,
                "Japanese UI translated part of a song title");
        if (game.isBossCue()) {
            for (int phase = 1; phase <= 4; ++phase) {
                tap(Action::Variation);
                require(game.variation == phase % 4, "boss phase / parley cycle");
            }
        }
        tap(Action::CueStep, 1);
    }
    tap(Action::CueStep, -1);
    require(game.cue == 16, "previous track wrap");
    tap(Action::Solo);
    require(!game.previewMusic, "SFX-only audition");
    unsigned heard = 0;
    for (int i = 0; i < 17; ++i) {
        tap(Action::Audition);
        require(game.previewEvent && !(game.previewEvent & heard), "unreachable or repeated effect");
        heard |= game.previewEvent;
        tap(Action::EffectStep, 1);
        require(!game.previewEvent && !game.previewRemaining, "stale warning after changing effects");
    }
    require(heard == (1u << 17) - 1u && game.effectIndex == 0, "missing effect in sound room");
    tap(Action::Audition);
    game.event("audio-lost", 0, 0);
    const auto playhead = game.musicTime;
    tap(Action::Audition);
    handle("ticks:20");
    require(game.hostAudioBlocked && game.musicTime == playhead && !game.previewRemaining && !game.previewEvent,
            "sound room kept playing or queued a warning during route loss");
    game.event("audio-ready", 0, 0);
    tap(Action::Audition);
    tap(Action::Sound);
    tap(Action::Audition);
    tap(Action::Sound);
    require(!game.hostAudioBlocked && !game.previewRemaining && !game.previewEvent,
            "a muted preview came back on unmute");
    tap(Action::Audition);
    handle("suspend");
    require(!game.previewRemaining && !game.previewEvent, "backgrounding carried over a preview");
    handle("foreground");
    events({"back", "expect:settings"});
    tap(Action::Privacy);
    handle("expect:privacy");
    tap(Action::Credits);
    events({"expect:credits", "back", "expect:privacy"});
    // The host is absent. Only inspect the one-shot request flag.
    require(!pact_game_take_privacy_link_request(&game), "Privacy screen requested a link on entry");
    pact_game_set_privacy_link_enabled(&game, true);
    tap(Action::PrivacyLink);
    require(pact_game_take_privacy_link_request(&game) && !pact_game_take_privacy_link_request(&game),
            "Privacy link request should be consumed once");
    pact_game_set_privacy_link_enabled(&game, false);
    events({"back", "expect:settings"});
    const int master = game.volume[0];
    tap(Action::Volume, master ? 0 : 1);
    require(game.volume[0] == (master ? master - 1 : 1), "Volume control did not change master level");
    tap(Action::Volume, master ? 1 : 0);
    tap(Action::Language);
    require(!game.draw.japanese, "Language did not switch");
    tap(Action::Back);
    tap(Action::First);
    handle("expect:pact");
    tap(Action::Select, 2);
    events({"selected:2", "expect:pact"});
    tap(Action::Edit);
    handle("expect:terms");
    tap(Action::Slow);
    tap(Action::CustomSign, 0, false);
    events({"expect:terms", "@over-budget", "back", "expect:pact", "selected:2"});
    tap(Action::Pause);
    tap(Action::Resume);
    events({"expect:pact", "selected:2"});
    tap(Action::Sign);
    events({"expect:combat", "move:1:0", "ticks:30", "suspend", "expect:pause"});
    const float paused = game.run->time;
    require(paused > 0 && game.input.mx == 0, "Suspend did not clear movement");
    events({"ticks:90", "foreground", "expect:pause"});
    tap(Action::Resume);
    events({"expect:combat", "ticks:100"});
    require(game.run->time == paused, "Combat advanced during pause or countdown");
    handle("ticks:120");
    require(game.run->time > paused, "Resume did not restart the simulation");
    tap(Action::Break);
    events({"expect:breach", "back", "expect:combat"});
    require(!game.run->broken, "Cancelling breach lost the pact");

    events({"fresh", "pad", "accept", "expect:pact", "right", "selected:1", "accept", "expect:pact", "accept",
            "expect:combat", "pause", "expect:pause", "accept", "expect:combat"});
    // Enter at the unlock time using the same signed contract as the first offer.
    events({"parley-ui", "expect:parley"});
    tap(Action::Edit);
    tap(Action::Parley);
    events({"expect:combat", "parley", "expect:parley", "right", "selected:1", "accept", "expect:parley",
            "accept"});
    events({"expect:combat", "parley", "expect:combat"});
    require(game.run->revision == 2 && game.run->amendments == 0, "Renegotiation was not consumed once");

    events({"fresh", "keyboard", "ja", "down", "accept", "expect:hangar"});
    tap(Action::Launch);
    events({"expect:route", "left", "selected:2"});
    tap(Action::Shop);
    events({"expect:shop", "back", "expect:route", "selected:2", "left", "selected:1", "down", "accept",
            "expect:pact"});
    tap(Action::Select, 1);
    tap(Action::Sign);
    // No profile is configured. A snapshot here stands in for the disk save
    // exercised independently by the checkpoint tests.
    events({"expect:combat", "bookmark", "ticks:30", "pause", "expect:pause"});
    tap(Action::SaveAndExit);
    handle("expect:title");
    tap(Action::Campaign);
    tap(Action::Launch);
    events({"expect:replace", "back", "expect:hangar", "back", "expect:title"});
    tap(Action::Continue);
    handle("expect:combat");
    require(game.run->waveTime == 0 && game.profile.empty(),
            "Continue did not restore the start of the fight");
    events({"fresh", "touch", "hangar"});
    tap(Action::Launch);
    game.run->credits = 500;
    tap(Action::Shop);
    require(game.run->shop.size() >= 2, "need two shop rows");
    const auto inventory = game.run->shop.size();
    tap(Action::Buy);
    const int spent = game.run->credits;
    require(spent < 500 && game.run->shop.size() == inventory - 1, "first purchase failed");
    const float x = (margin() + 180.f) / canvas();
    game.event("click", x, 280.f / 800);
    game.event("accept", 0, 0);
    require(game.run->credits == spent && game.run->shop.size() == inventory - 1,
            "a second tap bought the next relic as the shop shifted");
    tap(Action::Buy);
    require(game.run->credits < spent && game.run->shop.size() == inventory - 2,
            "a deliberate second purchase was blocked");
    trialChecks();
    events({"fresh", "expect:title"});
    std::cout << "Touch, gamepad and keyboard walkthrough passed.\n";
}

void Runner::wideAudit() {
    const int before = shots;
    const bool oldQuiet = quiet;
    quiet = true;
    strict = true;
    // Two full sweeps, then probe both sides of the control-layout breakpoint
    // and the width clamps. Keep the expected values independent of PactGame.
    struct Display {
        int w, h, logical;
        bool rails, sweep;
    };
    constexpr Display cases[]{{1920, 1080, 1422, false, true}, {2400, 1080, 1776, true, true},
                              {1574, 800, 1574, false, false}, {1576, 800, 1576, true, false},
                              {3840, 1080, 2368, true, false}, {2048, 1536, 1280, false, false}};
    for (auto d : cases) {
        const auto prefix = std::to_string(d.w) + "x" + std::to_string(d.h) + "-";
        setSize(d.w, d.h);
        require(canvas() == d.logical, prefix + "incorrect logical width");
        if (d.sweep)
            audit(prefix);
        const auto view = pact::fitViewport(d.w, d.h, d.logical, 800);
        for (const bool mirrored : {false, true}) {
            const auto name = prefix + (mirrored ? "mirror" : "normal");
            handle("fresh");
            handle("touch");
            game.leftHanded = mirrored;
            // Round through physical pixels, as real touch devices do. This
            // checks accessible coordinates against hit tests and actual actions.
            auto tap = [&](Action a, int index = 0) {
                for (uint32_t i = 0; i < pact_game_button_count(&game); ++i) {
                    auto b = game.buttons[i];
                    if (b.action != a || b.index != index)
                        continue;
                    char label[1024]{};
                    float x, y, w, h;
                    require(pact_game_button(&game, i, &x, &y, &w, &h, label, sizeof(label)),
                            name + ": missing accessible target");
                    if (a == Action::Parry || a == Action::Dash || a == Action::Nova) {
                        const bool inLeft = x + w <= margin();
                        const bool inRight = x >= d.logical - margin();
                        require(inLeft == (d.rails && mirrored) && inRight == (d.rails && !mirrored),
                                name + ": action in wrong control zone");
                    }
                    const int px = view.x + int((x + w * .5f) * view.w / d.logical);
                    const int py = view.y + int((y + h * .5f) * view.h / 800);
                    handle("tap:" + std::to_string(px) + ":" + std::to_string(py));
                    return;
                }
                throw std::runtime_error(name + ": missing button " + std::to_string(int(a)));
            };
            tap(Action::First);
            handle("expect:pact");
            tap(Action::Select, 1);
            handle("selected:1");
            tap(Action::Sign);
            handle("expect:combat");
            handle("move:0.55:-0.4");
            tick(12);
            capture(name);
            if (d.rails) {
                const float stick = mirrored ? d.logical - margin() * .5f : margin() * .5f;
                require(!pact_game_is_button(&game, stick / d.logical, 493.f / 800),
                        name + ": movement area intercepted");
            }
            tap(Action::Parry);
            tap(Action::Dash);
            tap(Action::Nova);
            require(game.input.parry && game.input.dash && game.input.nova, name + ": lost combat input");
            tap(Action::Pause);
            handle("expect:pause");
        }
    }
    quiet = oldQuiet;
    setSize(1280, 800);
    handle("fresh");
    std::cout << "Wide audit inspected " << shots - before << " layouts. Total warnings: " << warnings
              << '\n';
}
