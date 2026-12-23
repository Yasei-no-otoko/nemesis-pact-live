// These fixtures start at the title and use the game's own trial seed,
// airframe, equipment and signature flow. Never patch enemy or player health.
void Runner::trial(const std::string &cmd, int boss, int offer) {
    handle("title");
    tap(Action::Trials);
    handle("expect:trials");
    tap(Action::TrialBoss, boss);
    require(game.trialBoss == boss, "Wrong boss selected");
    if (cmd == "trials") {
        tick(20);
        return;
    }
    tap(Action::TrialLaunch);
    handle("expect:pact");
    auto &sim = *game.run;
    require(sim.isTrial() && sim.stage == boss && sim.choices.size() == 3 && !game.manualExpedition(),
            "Trial did not open the selected boss's three contracts");
    if (cmd == "trial-cards")
        return;
    if (offer < 0)
        offer = demoChoice(sim);
    tap(Action::Select, offer);
    tap(Action::Sign);
    handle("expect:combat");
    const int slot = boss * 3 + offer;
    require(sim.trialSlot() == slot, "Wrong signed trial slot");
    const bool battle = cmd == "trial-battle", defeat = cmd == "trial-loss";
    Input idle;
    idle.shoot = false;
    const int limit = battle ? 540 : 24000;
    for (int i = 0; i < limit && sim.phase == Phase::Combat; ++i)
        sim.step(1.f / 120, defeat ? idle : demoInput(sim));
    game.clock = sim.time;
    if (battle) {
        handle("expect:combat");
        return;
    }
    game.phaseChange();
    require(sim.phase == (defeat ? Phase::Dead : Phase::Won), "Pilot did not reach " + cmd + " for boss " +
                                                                  std::to_string(boss + 1) + ", offer " +
                                                                  std::to_string(offer));
}

void Runner::trialChecks() {
    handle("fresh");
    handle("route");
    handle("bookmark");
    const auto *saved = game.savedRun.get();
    const auto records = game.records;
    const int best = game.best, level = game.level, ship = game.ship;
    const bool japanese = game.draw.japanese, big = game.largeText;
    const Device device = game.device;
    // Check every signature under the same fixed rules, independent of the
    // preview user's current difficulty and equipment.
    game.level = int(Difficulty::Assist);
    game.ship = int(Airframe::Vanguard);
    handle("pad");
    trial("trials", 0, -1);
    handle("down");
    handle("accept");
    handle("expect:trials");
    handle("accept");
    handle("expect:pact");
    require(game.run->stage == 1 && game.run->isTrial(), "Gamepad launched the wrong trial");
    handle("back");
    handle("expect:trials");
    game.device = device;
    trial("trial-loss", 0, 1);
    require(!game.earnedSeal && game.sealCount() == 0, "Lost trial earned a seal");
    capture("trial-loss");
    trial("trial-battle", 0, 1);
    handle("pact");
    tap(Action::ConfirmBreak);
    tick(1);
    require(game.run->broken, "Confirmed breach did not break the pact");
    auto &broken = *game.run;
    for (int i = 0; i < 24000 && broken.phase == Phase::Combat; ++i)
        broken.step(1.f / 120, demoInput(broken));
    game.phaseChange();
    handle("expect:won");
    require(!game.earnedSeal && game.sealCount() == 0, "Broken pact earned a seal");
    capture("trial-broken");
    for (int boss = 0; boss < 6; ++boss) {
        const auto n = std::to_string(boss + 1);
        for (auto locale : {"ja", "en"}) {
            handle(locale);
            game.largeText = !game.draw.japanese;
            trial("trials", boss, -1);
            capture(std::string(locale) + "-trials-" + n);
            tap(Action::TrialLaunch);
            handle("expect:pact");
            capture(std::string(locale) + "-trial-cards-" + n);
            handle("back");
            handle("expect:trials");
        }
        for (int offer = 0; offer < 3; ++offer) {
            trial("trial-win", boss, offer);
            const int slot = boss * 3 + offer;
            require(game.earnedSeal && game.seals[slot] == 1 && game.sealCount() == slot + 1,
                    "Trial did not earn exactly one new assist seal");
            if (offer == 1)
                capture("trial-win-" + n);
            tap(Action::Retry);
            handle("expect:pact");
            handle("selected:" + std::to_string(offer));
            if (offer == 2)
                capture("trial-retry-" + n);
        }
    }
    const auto seals = game.seals;
    handle("ja");
    trial("trial-win", 1, 1);
    require(!game.earnedSeal && game.seals == seals, "Repeating the same trial changed existing seals");
    capture("trial-repeat");
    handle("back");
    handle("expect:trials");
    capture("trials-complete");
    require(game.savedRun.get() == saved && game.records == records && game.best == best,
            "Trial changed the campaign or high score");
    game.level = level;
    game.ship = ship;
    game.draw.japanese = japanese;
    game.largeText = big;
    game.dirty = true;
    std::cout << "Six bosses, 18 trial seals, retry selection and campaign isolation passed.\n";
}
