// The same measured labels, layout and hit boxes drive mouse, pad, touch and accessibility.
namespace {
constexpr Color night = rgb(7, 17, 26), deep = rgb(14, 31, 41), frost = rgb(135, 204, 237);
constexpr Color gold = rgb(231, 199, 142), jade = rgb(113, 218, 190);
constexpr float circle = 6.28318530718f;
void shade(Draw &d, float x, float y, float w, float h, Color a, Color b, bool across = false) {
    PactVertex tl{x, y, PACT_UI_Z, a}, tr{x + w, y, PACT_UI_Z, across ? b : a},
        br{x + w, y + h, PACT_UI_Z, b}, bl{x, y + h, PACT_UI_Z, across ? a : b};
    d.tri(tl, tr, br);
    d.tri(tl, br, bl);
}
void diamond(Draw &d, float x, float y, float r, Color c) {
    d.disc(x, y, r, c, PACT_UI_Z, 4);
}
// Faceted seal with the six nibs of the Notary. All marks are in logical UI coordinates.
void seal(Draw &d, float x, float y, float r, Color c, float angle = 0) {
    d.ring(x, y, r * .72f, std::max(1.f, r * .036f), c, PACT_UI_Z, 48);
    d.ring(x, y, r * .49f, std::max(1.5f, r * .07f), c, PACT_UI_Z, 6);
    for (int i = 0; i < 6; i++) {
        float a = angle + circle * i / 6;
        auto p = [&](float s, float off, Color color) {
            return PactVertex{x + r * (s * std::sin(a) + off * std::cos(a)),
                              y + r * (-s * std::cos(a) + off * std::sin(a)), PACT_UI_Z, color};
        };
        d.tri(p(.57f, -.1f, c), p(1, 0, c), p(.57f, .1f, c));
        d.tri(p(.41f, 0, c), p(.14f, .22f, jade), p(0, 0, mint));
    }
}
std::string decimalCd(float seconds) {
    int cd = int(std::ceil(seconds * 10.f));
    return num(cd / 10) + "." + num(cd % 10) + " s";
}
} // namespace

void PactGame::fit(float x, float y, float size, float width, std::string_view text, Color color, bool serif,
                   bool center) {
    float unit = draw.measure(1, text, serif);
    if (unit <= 0 || width <= 0)
        return;
    size = std::min(size, width / unit);
    draw.text(x + (center ? (width - size * unit) * .5f : 0.f), y, size, text, color, serif);
}

void PactGame::flatButton(const Button &b, bool primary, bool hot) {
    const auto [x, y, w, h, a, i, name, enabled] = b;
    const bool pressed =
        clock - pressTime < .14f && pressX >= x && pressY >= y && pressX < x + w && pressY < y + h;
    const bool active = primary && enabled;
    const bool arrow = w > 282 && (active || a == Action::Campaign || a == Action::Overwrite ||
                                   a == Action::NewRun || a == Action::Continue || a == Action::Launch);
    const bool shortKey = w < 95;
    const Color border = hot ? (active ? ivory : mint) : active ? jade : rgb(60, 86, 93);
    const Color bg = active ? (pressed ? jade : mint) : (hot ? rgb(30, 61, 67) : rgb(18, 38, 49));
    console::plate(draw, x, y, w, h, 8, border);
    const float edge = hot ? 2.5f : 1.25f;
    console::plate(draw, x + edge, y + edge, w - 2 * edge, h - 2 * edge, 7, bg);
    if (hot && !shortKey && !touch()) {
        draw.rect(x + 6, y + 10, 3, h - 20, active ? ink : mint);
        diamond(draw, x + 8, y + h * .5f, 4, active ? ink : mint);
    }
    const float margin = shortKey ? 6 : w < 165 ? 13 : 20;
    const float space = w - 2 * margin - (arrow ? 22 : 0);
    const Color text = active ? night : ivory;
    const float size =
        std::min({largeText ? 31.f : 27.f, h * .51f, space / std::max(.1f, draw.measure(1, name))});
    const float tx = shortKey ? x + (w - draw.measure(size, name)) * .5f : x + margin;
    draw.text(tx, y + h * .5f + size * .345f, size, name, text);
    if (arrow) {
        float l = x + w - 28, m = y + h * .5f;
        draw.line(l - 5, m - 8, l + 3, m, 2.8f, text);
        draw.line(l + 3, m, l - 5, m + 8, 2.8f, text);
    }
}
void PactGame::backdrop() {
    shade(draw, 0, 0, 1280, 800, rgb(14, 34, 45), night);
    const float a = draw.lowEffects ? 0.f : clock * .025f;
    const float centerY = screen == Screen::Hangar ? 119.f : 72.f;
    for (int j = 0; j < 3; ++j)
        draw.ring(1085, centerY, 166 + j * 28, 1, rgb(35, 56, 62), PACT_UI_Z, 96);
    for (int i = 0; i < 72; ++i) {
        float t = a + circle * i / 72;
        float r = i % 6 ? 204.f : 194.f;
        draw.line(1085 + std::sin(t) * r, centerY + std::cos(t) * r, 1085 + std::sin(t) * 213,
                  centerY + std::cos(t) * 213, i % 6 ? 1.f : 2.f, rgb(49, 70, 73));
    }
    for (int j = 0; j < 3; ++j)
        draw.ring(1085, centerY, 90 + j * 15, 1, rgb(35, 55, 61), PACT_UI_Z, 6);
    if (screen != Screen::Hangar)
        seal(draw, 1085, centerY, 65, rgb(47, 73, 75), a);
    shade(draw, 0, 0, 1280, 800, rgb(6, 14, 22, 210), rgb(6, 14, 22, 10), true);
}
void PactGame::heading(std::string_view kicker, std::string_view title, std::string_view desc) {
    backdrop();
    diamond(draw, 61, 49, 7, gold);
    draw.rect(79, 48, 46, 2, gold);
    draw.text(142, 56, 20, kicker, gold, false, 1.8f);
    fit(52, 149, draw.japanese ? 63 : 82, screen == Screen::Hangar ? 597 : 1140, title, ivory, true);
    fit(57, 199, largeText ? 30 : 26, screen == Screen::Hangar ? 599 : 1162, desc, muted);
}
void PactGame::nav(std::string_view text) {
    draw.rect(55, 711, 1168, 1, lineColor);
    if (!text.empty())
        fit(55, 755, largeText ? 26 : 22, 730, text, brass);
    auto hint = xr        ? tr("Point and pinch to confirm.", "盤面を指し、指先をつまんで決定。")
                : touch() ? tr("Tap to select", "タップで選択")
                : pad()   ? tr("D-pad    /    A  Select    B  Back", "方向キー    /    A  決定    B  戻る")
                          : tr("Arrows    /    Enter  Select    Esc  Back",
                               "方向キー    /    Enter  決定    Esc  戻る");
    float size = std::min(largeText ? 24.f : 21.f, 422.f / std::max(.1f, draw.measure(1, hint)));
    draw.text(1222 - draw.measure(size, hint), 755, size, hint, muted);
}
void PactGame::flatTitle() {
    shade(draw, 0, 0, 586, 800, rgb(7, 17, 25, 254), rgb(10, 25, 33, 247), true);
    shade(draw, 586, 0, 126, 800, rgb(10, 25, 33, 247), rgb(10, 25, 33, 0), true);
    draw.rect(32, 38, 1, 719, rgb(46, 71, 76));
    for (float y : {38.f, 757.f})
        diamond(draw, 32, y, 5, brass);
    seal(draw, 88, 69, 25, gold);
    draw.text(133, 76, 20, "LIVING COVENANT", gold, false, 3.2f);
    draw.rect(62, 110, 480, 1, lineColor);
    draw.text(58, 238, 134, "NEMESIS", ivory, true, 1.6f);
    draw.text(58, 351, 134, "PACT", gold, true, 2);
    if (xr) {
        if (savedRun)
            button(57, 386, 487, 70, "Continue expedition", Action::Continue, 0, true);
        else
            fit(57, 416, 29, 500, "Point at the table. Pinch to confirm.", ivory);
        button(57, 474, 487, 70, "Make first contact", Action::First, 0, !savedRun);
        button(57, 560, 248, 67, "Full campaign", Action::Campaign);
        button(321, 560, 223, 67, tr("Pact trials", "契約試練"), Action::Trials);
        button(57, 648, 235, 55, "Flight controls", Action::Help);
        button(309, 648, 235, 55, draw.japanese ? "English" : "日本語", Action::Language);
        // Original XR settings hit rectangle stays unchanged. Its backing
        // is drawn above the title kicker without changing the target.
        button(363, 35, 181, 55, tr("Settings", "設定"), Action::Settings);
    } else {
        if (savedRun) {
            const auto label = std::string("Continue expedition") + "   /   " + two(savedRun->stage + 1);
            button(62, 382, 486, 68, label, Action::Continue, 0, true);
        } else {
            fit(64, 418, 30, 500, "Negotiate the rules. Fight your deal.", ivory, true);
        }
        button(62, 471, 486, 72, tr("First contact", "初めての交渉"), Action::First, 0, !savedRun);
        button(62, 558, 486, 68, tr("Campaign & training", "遠征と訓練"), Action::Campaign);
        button(62, 642, 241, 61, tr("Controls", "操作ガイド"), Action::Help);
        button(316, 642, 232, 61, draw.japanese ? "English" : "日本語", Action::Language);
        button(62, 718, 241, 59, tr("Settings", "設定"), Action::Settings);
        button(316, 718, 232, 59, tr("Pact trials", "契約試練"), Action::Trials);
    }
    if (best)
        fit(xr ? 59.f:374.f, xr ? 754.f:76.f, 21, xr ? 475.f:169.f, "Best score  " + num(best), brass, false, !xr);
    shade(draw, 675, 686, 605, 114, rgb(6, 15, 24, 0), rgb(6, 15, 24, 238));
    float cap = draw.measure(21, "THE NOTARY  /  VERDIGRIS BASTION", false, 1.6f);
    draw.text(943 - cap * .5f, 751, 21, "THE NOTARY  /  VERDIGRIS BASTION", gold, false, 1.6f);
    diamond(draw, 923 - cap * .5f, 743, 4, mint);
    diamond(draw, 963 + cap * .5f, 743, 4, mint);
}

void PactGame::trials() {
    heading(tr("BOSS ARCHIVE", "ボス記録庫"), tr("Pact trials", "契約試練"),
            tr("Choose one boss. Win without breaking your pact to earn its seal.",
               "契約を破棄せずボスに勝つと印を獲得。戦闘中に1回だけ再交渉できます。"));
    const auto end = std::string(tr("Seals  ", "獲得した印  ")) + two(sealCount()) + " / 18";
    console::plate(draw, 888, 17, 335, 61, 12, night);
    fit(902, 57, 26, 307, end, mint, false, true);
    constexpr Color ranks[] = {rgb(67, 96, 100), frost, mint, gold};
    const char *tips[] = {tr("Watch the two edges of the fan. Step into a gap and parry the next wave.",
                             "扇の両端を見て、隙間へ移動。次の弾を引きつけて反射しよう。"),
                          tr("Slip between the spirals. Save a dash for the twin lasers.",
                             "回転する弾列の隙間へ。2本の光線に備えてダッシュを残そう。"),
                          tr("Three beams close the gaps. Cross the nearest beam as it fires.",
                             "3本の光線が退路を塞ぐ。発射の瞬間に近い光線を抜けよう。"),
                          tr("Stay ahead of the drifting fan. Change direction after the volley.",
                             "広がる扇の先へ回り込み、一斉射撃のあとで切り返そう。"),
                          tr("Let the fast shots pass, then reflect the slower volley.",
                             "速い弾を先にかわし、遅れて来る弾をまとめて反射しよう。"),
                          tr("Bait aimed shots to one side. Keep Nova ready for a dense ring.",
                             "狙撃を片側へ誘導。輪状の弾幕に備えてノヴァを残そう。")};
    for (int i = 0; i < 6; ++i) {
        const bool selectedBoss = trialBoss == i;
        const float y = 231 + i * 79;
        const bool hot = xr ? hoverX >= 56 && hoverX < 540 && hoverY >= y && hoverY < y + 68
                            : focus == i && !touch();
        int count = 0;
        for (int j = 0; j < 3; ++j)
            count += seals[3 * i + j] > 0;
        std::string name = two(i + 1) + " / " + sectors[i].boss;
        buttons.push_back({56, y, 484, 68, Action::TrialBoss, i,
                           name + tr("  /  Seals  ", "  /  印  ") + num(count) + " / 3"});
        console::plate(draw, 56, y, 484, 68, 9, hot ? ivory : selectedBoss ? mint : lineColor);
        const float e = hot ? 3.f : 1.5f;
        console::plate(draw, 56 + e, y + e, 484 - e * 2, 68 - e * 2, 8,
                       selectedBoss ? rgb(22, 63, 64) : deep);
        fit(78, y + 43, largeText ? 31 : 27, 297, name, selectedBoss ? mint : ivory);
        for (int j = 0; j < 3; ++j) {
            const int rank = seals[3 * i + j];
            const float cx = 408 + j * 46, cy = y + 34;
            draw.ring(cx, cy, 13, rank ? 2.5f : 1.5f, ranks[rank], PACT_UI_Z, 6);
            if (rank) {
                for (int pip = 0; pip < rank; ++pip)
                    diamond(draw, cx + (pip - (rank - 1) * .5f) * 6, cy, rank == 1 ? 4.f : 2.6f, ranks[rank]);
                buttons.back().name += "  /  " + two(j + 1) + " " + levels[rank - 1];
            }
        }
    }
    console::plate(draw, 565, 231, 658, 288, 16, deep);
    art::bossPortrait(draw, trialBoss, 716, 375, 131, clock);
    fit(867, 280, largeText ? 29 : 25, 337, sectors[trialBoss].name, gold);
    draw.wrap(867, 334, 333, largeText ? 25 : 23, tips[trialBoss], ivory);
    button(565, 538, 326, 68, std::string("Airframe / ") + kits[ship], Action::Kit);
    button(906, 538, 317, 68, std::string("Difficulty / ") + levels[level], Action::Difficulty);
    button(565, 626, 382, 68, tr("Choose a pact", "契約を選ぶ"), Action::TrialLaunch, 0, true);
    button(961, 626, 262, 68, "Back", Action::Back);
    nav(tr("Each of the three starting pacts has a seal.",
           "最初に選んだ契約ごとに印を記録。遠征はそのままです。"));
}

void PactGame::flatHangar() {
    heading("FULL CAMPAIGN   /   HANGAR", tr("Prepare for flight", "出撃準備"),
            "Choose an airframe, a campaign and a difficulty.");
    const auto kit = static_cast<Airframe>(ship);
    const auto hp = startingHull(static_cast<Difficulty>(level), kit);
    const auto cd = int(std::lround(airframeDashCooldown(kit) * 100));
    const auto duration = num(cd / 100) + "." + two(cd % 100) + tr(" s", " 秒");
    const Color accent = ship == 1 ? frost : ship == 2 ? gold : mint;
    art::shipPortrait(draw, kit, 1085, 119, 109, clock);
    fit(687, 74, largeText ? 27 : 23, 166, tr("Base hull", "初期耐久"), ivory);
    fit(864, 75, 32, 58, num(hp), accent, true, true);
    for (int i = 0; i < 12; ++i)
        draw.rect(687 + i * 19.5f, 91, 15.5f, 11, i < hp ? accent : lineColor);
    fit(687, 145, largeText ? 27 : 23, 231, tr("Dash recovery", "ダッシュ再使用"), ivory);
    draw.text(687, 193, 36, duration, accent, true);
    button(56, 253, 525, 78, std::string("Mode / ") + modes[mode], Action::Mode);
    button(56, 346, 525, 78, std::string("Airframe / ") + kits[ship], Action::Kit);
    buttons.back().name += tr(" / Base hull ", " / 初期耐久 ") + num(hp) +
                           tr(" / Dash recovery ", " / ダッシュ再使用 ") + duration;
    button(56, 439, 525, 78, std::string("Difficulty / ") + levels[level], Action::Difficulty);
    button(56, 532, 525, 78, automatic ? "Aim & fire assist / On" : "Aim & fire assist / Off", Action::Aim);
    const char *routes[]{"Six sectors. Choose your routes, buy relics, and sign a pact before each sector.",
                         "Challenge six bosses with a reinforced starting build.",
                         "Fly the original three-sector campaign.",
                         tr("Reflect 3 shots and dash across a laser. No hull damage.",
                            "弾を3回反射し、光線を1回ダッシュで回避。被弾しても安全です。")};
    static constexpr const char *info[]{"Balanced hull. Starts with Phase Rail.",
                                        "Two less hull. Faster dash recovery. Starts with Mirror Engine.",
                                        "Two extra hull. Slower dash recovery. Starts with an Orbital."};
    console::plate(draw, 622, 253, 601, 357, 17, rgb(17, 35, 45));
    const int count = mode == 3 ? 1 : mode == 2 ? 3 : 6;
    const float spacing = 83;
    for (int i = 0; i < count; i++) {
        float x = 670 + i * spacing;
        if (i < count - 1)
            draw.line(x, 301, x + spacing, 301, 2, lineColor);
        if (i == 0)
            seal(draw, x, 301, 22, mint);
        else {
            draw.ring(x, 301, 14, 2, i == count - 1 ? brass : muted, PACT_UI_Z, 6);
            diamond(draw, x, 301, 5, i == count - 1 ? brass : muted);
        }
    }
    draw.text(655, 370, 32, modes[mode], gold, true);
    draw.wrap(655, 407, 527, largeText ? 26 : 23, routes[mode], ivory);
    draw.rect(654, 468, 530, 1, lineColor);
    draw.text(655, 514, 29, kits[ship], mint, true);
    draw.wrap(655, 551, 534, largeText ? 26 : 23, info[ship], ivory);
    button(56, 632, 271, 65, "Launch", Action::Launch, 0, true);
    button(343, 632, 238, 65, "Back", Action::Back);
    button(622, 632, 278, 65, "Training", Action::Training);
    button(916, 632, 307, 65, "Demo expedition", Action::Demo);
    nav(level == 0   ? tr("More hull, slower bullets.", "耐久力が増え、敵弾が遅くなります。")
        : level == 2 ? tr("Tougher enemies, faster bullets.", "敵の耐久力と弾速が上昇します。")
                     : tr("Standard hull and bullet speed.", "標準の耐久力と弾速で戦います。"));
}

void PactGame::flatControls() {
    heading("PILOT HANDBOOK", tr("Flight controls", "操縦ガイド"),
            tr("Return red and gold rounds. Dash through lasers.",
               "赤と金の弾はパリィで反射。レーザーはダッシュで回避。"));
    const char *names[] = {"Movement", "Parry", "Dash", "Nova", "Parley", "Break pact", "Pause"};
    const char *mouse[] = {"W A S D", tr("E  /  Right click", "E  /  右クリック"), "Space", "F", "R", "Q",
                           "Esc"};
    const char *gamepad[] = {tr("Left stick", "左スティック"), "A", "B", "Y", "X", "LB", "Start"};
    const char *finger[] = {leftHanded ? tr("Drag right", "右側をドラッグ")
                                       : tr("Drag left", "左側をドラッグ"),
                            "Parry",
                            "Dash",
                            "Nova",
                            "Parley",
                            "Break pact",
                            "Pause"};
    const bool contact = run && run->mode == Mode::FirstContact;
    const char *desc[] = {
        pad() && (contact || automatic)
            ? tr("Auto-aim and fire. Right stick to aim manually.", "自動照準・射撃。右スティックで手動照準。")
        : contact ? tr("First contact aims and fires automatically.", "初戦では自動で照準と射撃を行います。")
        : automatic ? tr("Aim and fire automatically.", "敵を狙って自動で射撃します。")
        : pad()   ? tr("Aim and shoot with the right stick.", "右スティックで狙って撃ちます。")
        : touch() ? tr("Drag on the opposite side to shoot.", "反対側をドラッグして狙い撃ち。")
                  : tr("Aim with the mouse. Hold left click to fire.", "マウスで狙って左ボタンで射撃。"),
        tr("Reflect just before impact for extra damage.", "直前に反射すると威力が上がります。"),
        tr("Cross a laser as it fires.", "発射に合わせて光線を抜けます。"),
        tr("Spend energy to clear nearby threats.", "エネルギーを消費して敵弾を消します。"),
        tr("Change the deal once per eligible boss.", "ボスとの契約を戦闘中に1回だけ改定。"),
        tr("Recover one hull. Enemy attacks speed up.", "耐久力を1回復。敵の攻撃が速くなります。"),
        tr("Stop the fight or adjust settings.", "戦闘を止めて設定を変更できます。")};
    for (int i = 0; i < 7; i++) {
        float y = 273 + i * 53;
        fit(58, y, largeText ? 29 : 25, (i == 1 || i == 2) ? 168 : 259, names[i], ivory);
        if (i == 1) {
            draw.disc(248, y - 8, 9, red);
            draw.disc(248, y - 8, 4, ivory);
            diamond(draw, 289, y - 8, 11, amber);
            diamond(draw, 289, y - 8, 5, ivory);
        } else if (i == 2) {
            const auto magenta = rgb(250, 96, 177);
            for (int j = 0; j < 3; ++j)
                draw.line(232 + 11 * j, y - 8, 238 + 11 * j, y - 8, 3, magenta);
            draw.line(269, y - 8, 308, y - 8, 9, magenta);
            draw.line(269, y - 8, 308, y - 8, 3, ivory);
        }
        fit(344, y, largeText ? 28 : 24, 260, touch() ? finger[i] : pad() ? gamepad[i] : mouse[i], mint);
        fit(631, y, largeText ? 27 : 24, 590, desc[i], muted);
        draw.rect(57, y + 16, 1165, 1, lineColor);
    }
    button(56, 631, 252, 66, "Back", Action::Back, 0, true);
    button(329, 631, 271, 66, tr("Settings", "設定"), Action::Settings);
    if (helpReturn == Screen::Title)
        button(620, 631, 280, 66, "Training", Action::Training);
#if defined(_WIN32)
    if (helpReturn == Screen::Title)
        button(919, 631, 304, 66, "Exit game", Action::Exit);
#endif
    nav(touch() ? tr("Use two fingers to move and defend.", "移動しながら反対の指で防御できます。")
        : pad() ? tr("Gamepad", "ゲームパッド")
                : tr("Keyboard and mouse  /  F11  Fullscreen", "キーボードとマウス  /  F11  全画面"));
}

void PactGame::exitPrompt() {
    heading("NEMESIS PACT", tr("Exit the game?", "ゲームを終了しますか？"),
            tr("Saved progress will stay on this device.", "保存した記録は端末に残ります。"));
    seal(draw, 640, 369, 110, jade, draw.lowEffects ? 0 : clock * .1f);
    button(56, 558, 509, 84, "Back", Action::Back, 0, true);
    button(587, 558, 636, 84, "Exit game", Action::Exit);
    nav();
}
void PactGame::settings() {
    heading(tr("OPTIONS", "環境設定"), tr("Settings", "設定"),
            tr("Audio, visibility and controls. Changes are saved here.",
               "音量、見やすさ、操作を調整します。変更は自動で保存されます。"));
    const char *labels[] = {tr("Master", "全体音量"), "BGM", tr("Sound effects", "効果音")};
    for (int i = 0; i < 3; i++) {
        float y = 247 + i * 91;
        fit(58, y + 28, largeText ? 29 : 25, 262, labels[i], ivory);
        draw.text(324, y + 28, 24, num(volume[i] * 10) + "%", mutedAudio ? muted : mint);
        console::meter(draw, 58, y + 47, 336, 10, 10, volume[i] * .1f, mutedAudio ? muted : mint);
        const auto current = std::string(labels[i]) + "  " + num(volume[i] * 10) + "%  /  ";
        button(413, y, 73, 66, "-", Action::Volume, 2 * i);
        buttons.back().name = current + tr("Decrease", "下げる");
        button(498, y, 73, 66, "+", Action::Volume, 2 * i + 1);
        buttons.back().name = current + tr("Increase", "上げる");
    }
    button(56, 520, 515, 69, mutedAudio ? "Sound / Off" : "Sound / On", Action::Sound);
    button(626, 247, 597, 69,
           largeText ? tr("Text size / Large", "文字サイズ  /  大")
                     : tr("Text size / Standard", "文字サイズ  /  標準"),
           Action::TextSize);
    button(626, 338, 597, 69,
           draw.lowEffects ? tr("Effects / Reduced", "演出  /  光と残像を軽減")
                           : tr("Effects / Full", "演出  /  標準"),
           Action::Effects);
    if (xr) {
        // XR uses the left hand for movement and has a dedicated combat HUD.
        button(626, 429, 597, 69, relativeHand ? "Steering / Hand position" : "Steering / Pinch and drag",
               Action::Steering);
    } else {
        button(626, 429, 597, 69,
               hints ? tr("Combat tips / On", "戦闘ヒント  /  オン")
                     : tr("Combat tips / Off", "戦闘ヒント  /  オフ"),
               Action::Tips);
    }
#if defined(_WIN32)
    constexpr bool thumbControls = false;
#else
    const bool thumbControls = !xr;
#endif
    if (thumbControls)
        button(626, 520, 597, 69,
               leftHanded ? tr("Move with right hand", "移動操作  /  右手")
                          : tr("Move with left hand", "移動操作  /  左手"),
               Action::Hand);
    else
        button(626, 520, 597, 69, automatic ? "Aim & fire assist / On" : "Aim & fire assist / Off", Action::Aim);
    button(56, 628, 248, 69, "Back", Action::Back, 0, true);
    button(322, 628, 249, 69, draw.japanese ? "English" : "日本語", Action::Language);
    if (thumbControls)
        button(626, 628, 597, 69, automatic ? "Aim & fire assist / On" : "Aim & fire assist / Off", Action::Aim);
    button(473, 19, 354, 62, tr("Sound room", "サウンドルーム"), Action::SoundRoom);
    button(845, 19, 378, 62, tr("Privacy & credits", "プライバシーと制作情報"), Action::Privacy);
    nav(tr("First contact always uses auto-fire.", "初戦では自動で照準と射撃を行います。"));
}
void PactGame::about() {
    const bool credits = screen == Screen::Credits;
    heading("NEMESIS PACT   /   1.4.0", credits ? tr("Credits", "制作情報") : tr("Privacy", "プライバシー"),
            credits ? tr("A single player game with real-time music and graphics.",
                         "描画と音楽をリアルタイムで生成する、ひとり用ゲームです。")
                    : tr("Play offline. No in-game accounts, ads, tracking or purchases.",
                         "本編はオフラインで遊べます。アカウント登録、広告、追跡、追加課金はありません。"));
    auto row = [&](int i, const char *label, const char *body) {
        float y = 249.f + i * 124.f;
        draw.rect(56, y - 14, 1167, 1, lineColor);
        fit(56, y + 33, largeText ? 29 : 26, 268, label, gold);
        draw.wrap(355, y + 33, 860, largeText ? 26 : 24, body, ivory);
    };
    if (credits) {
        row(0, tr("Art & sound", "美術・音楽"),
            tr("NEMESIS PACT   /   Original models, battle themes and sound effects. No streaming services "
               "are used.",
               "NEMESIS PACT  /  "
               "専用の立体モデル、戦闘曲、効果音を使用。音声の配信サービスは利用していません。"));
        row(1, tr("Typefaces", "書体"),
            tr("Instrument Serif, Barlow and BIZ UDPGothic by their respective project authors. SIL Open "
               "Font License 1.1.",
               "Instrument Serif、Barlow、BIZ UDPゴシックの各プロジェクトによる書体を使用。SIL Open Font "
               "License 1.1。"));
#if defined(__APPLE__)
        row(2, tr("Platform", "動作環境"), "Metal   /   MetalKit   /   Core Audio");
#elif defined(__ANDROID__)
        row(2, tr("Libraries", "ライブラリ"), "Vulkan   /   OpenXR   /   JsonCpp");
#else
        row(2, tr("Libraries", "ライブラリ"), "Vulkan   /   volk   /   OpenXR   /   JsonCpp");
#endif
    } else {
        row(0, tr("Local data", "端末に残る情報"),
            tr("Settings, scores, seals and expedition progress stay on this device. The game sends no "
               "personal or play data to the developer.",
               "設定、スコア、試練の印、遠征の途中経過を端末に保存します。開発者へプレイ履歴や個人情報を送信"
               "しません。"));
        row(1, tr("Removal", "保存と削除"),
#if defined(_WIN32)
            tr("Data stays until you delete your local save files. Uninstalling the game can leave these "
               "files on your PC.",
               "保存ファイルを削除するまで残ります。ゲームをアンインストールしてもパソコンに残ることがありま"
               "す。"));
#else
            tr("Saves remain until you delete the app and its data from this device. A backup managed by the "
               "OS may still exist.",
               "端末からアプリとデータを削除するまで残ります。OSが管理するバックアップは別に残る場合がありま"
               "す。"));
#endif
        row(2, tr("Store and OS", "ストアとOS"),
            tr("Purchases and OS diagnostics follow the store and device privacy settings. For support, use "
               "the contact on the store page.",
               "購入やOSの診断情報は各ストアと端末の設定に従います。お問い合わせはストア掲載の窓口へ。"));
    }
    button(56, 631, 269, 68, "Back", Action::Back, 0, true);
    if (!credits) {
        button(347, 631, 277, 68, tr("Credits", "制作情報"), Action::Credits);
        if (privacyLinkEnabled)
            button(646, 631, 577, 68, tr("Open privacy policy in browser", "ブラウザでポリシーを開く"),
                   Action::PrivacyLink);
    }
    nav("NEMESIS PACT");
}

void PactGame::sigil(std::string_view key, float x, float y, float size, Color color) {
    auto line = [&](float a, float b, float c, float d) {
        draw.line(x + a * size, y + b * size, x + c * size, y + d * size, 2.6f, color);
    };
    if (key == "mirror" || key == "balanced" || key == "parry") {
        console::icon(draw, console::Icon::Shield, x, y, size, color);
    } else if (key == "velocity" || key == "steady" || key == "rapid") {
        console::icon(draw, console::Icon::Dash, x, y, size, color);
    } else if (key == "glass" || key == "reprieve") {
        for (int i : {-1, 1}) {
            line(0, -1, i * .78f, -.28f);
            line(i * .78f, -.28f, 0, 1);
            line(i * .78f, -.28f, 0, -.12f);
        }
        line(0, -.12f, 0, 1);
    } else if (key == "silence" || key == "truce" || key == "mercy" || key == "barrage") {
        draw.ring(x, y, size * .93f, 2.4f, color);
        line(0, 0, 0, -.67f);
        line(0, 0, .53f, .25f);
        diamond(draw, x, y, 3, color);
    } else if (key == "duel" || key == "witness" || key == "elite") {
        for (int i : {-1, 1}) {
            line(-.76f * i, .83f, .7f * i, -.84f);
            line(-.74f * i, .26f, -.24f * i, .75f);
            line(.7f * i, -.84f, .56f * i, -.4f);
        }
    } else if (key == "refuge" || key == "repair" || key == "hull") {
        draw.ring(x, y, size, 2, color, PACT_UI_Z, 6);
        line(-.55f, 0, .55f, 0);
        line(0, -.55f, 0, .55f);
    } else if (key == "left" || key == "right" || key == "sanctuary") {
        for (int i : {-1, 0, 1}) {
            const bool on =
                (i == 0 && key == "sanctuary") || (i == -1 && key == "left") || (i == 1 && key == "right");
            draw.ring(x + i * size * .92f, y, on ? size * .46f : size * .18f, 2, on ? color : muted,
                      PACT_UI_Z, 24);
            if (on)
                diamond(draw, x + i * size * .92f, y, 4, color);
        }
    } else if (key == "salvage") {
        draw.ring(x, y, size * .85f, 2, color, PACT_UI_Z, 6);
        draw.ring(x, y, size * .5f, 2, color, PACT_UI_Z, 6);
    } else
        seal(draw, x, y, size, color);
}

void PactGame::paintCard(int index, float x, float w) {
    const auto &c = run->choices[index];
    const bool parley = run->phase == Phase::Parley, route = run->phase == Phase::Route;
    const bool equip = run->phase == Phase::Upgrade;
    const bool chosen = selected == index;
    const bool active = (xr && hoverX >= 0) ? (hoverX >= x && hoverX < x + w && hoverY >= 240 && hoverY < 555)
                                            : !touch() && focus == index;
    buttons.push_back({x, 240, w, 315, Action::Select, index, c.title + " / " + c.benefit + " " + c.price});
    const Color accent = chosen ? mint : active ? ivory : brass;
    const Color face = chosen ? rgb(21, 51, 55) : active ? rgb(24, 46, 56) : rgb(16, 33, 44);
    {
        console::plate(draw, x, 240, w, 315, 13, chosen ? jade : active ? ivory : lineColor);
        const float edge = active ? 3 : chosen ? 2 : 1;
        console::plate(draw, x + edge, 240 + edge, w - edge * 2, 315 - edge * 2, 12, face);
        draw.rect(x + 14, 240, w - 28, chosen ? 4 : 1, chosen ? mint : lineColor);
    }
    const float l = x + 24, inner = w - 48;
    const bool current = parley && index == 0;
    const char *tag = current  ? tr("SIGNED", "契約中")
                      : chosen ? "SELECTED"
                      : route  ? "ROUTE"
                      : equip  ? "UPGRADE"
                      : parley ? tr("REVISION", "変更案")
                               : "OFFER";
    const int rank = run->isTrial() && !parley ? seals[run->stage * 3 + index] : 0;
    std::string caption = two(index + 1) + "   /   " + (rank ? levels[rank - 1] : tag);
    if (rank) {
        diamond(draw, l + 9, 281, 8, rank == 3 ? gold : rank == 2 ? mint : frost);
        buttons.back().name += " / " + std::string(levels[rank - 1]) + tr(" seal", "の印");
    }
    draw.text(l + (rank ? 26 : 0), 289, 21, caption, rank ? gold : accent, false, .6f);
    std::string icon = c.id;
    if (run->mode == Mode::FirstContact) {
        const auto offer = run->previewCovenant(index);
        switch (offer.shield) {
        case Covenant::Shield::Left:
            icon = "left";
            break;
        case Covenant::Shield::Center:
            icon = "sanctuary";
            break;
        case Covenant::Shield::Right:
            icon = "right";
            break;
        default:
            icon = offer.charged ? "mirror" : "mercy";
            break;
        }
    }
    sigil(icon, x + w - 53, 282, 21, accent);
    fit(l, 358, draw.japanese ? 38 : 49, inner, c.title, ivory, true);
    draw.rect(l, 381, inner, 1, chosen ? rgb(64, 105, 99) : lineColor);
    float size = largeText ? 26.f : 23.f;
    if (draw.measure(size, c.benefit) > 1.8f * (inner - 23))
        size = 21;
    draw.line(l, 409, l + 13, 409, 2.5f, mint);
    draw.line(l + 6.5f, 402, l + 6.5f, 416, 2.5f, mint);
    draw.wrap(l + 23, 417, inner - 23, size, c.benefit, ivory);
    if (!c.price.empty()) {
        const bool bonus = equip && c.id != "scatter";
        draw.line(l, 480, l + 13, 480, 2.5f, bonus ? mint : amber);
        if (bonus)
            draw.line(l + 6.5f, 473, l + 6.5f, 487, 2.5f, mint);
        draw.wrap(l + 23, 488, inner - 23, largeText ? 24 : 22, c.price, bonus ? mint : gold);
    }
}
void PactGame::cards() {
    auto &w = *run;
    bool amend = w.phase == Phase::Parley, contact = w.mode == Mode::FirstContact;
    bool route = w.phase == Phase::Route, equip = w.phase == Phase::Upgrade;
    const auto kicker = w.isTrial()
                            ? std::string(tr("PACT TRIAL   /   ", "契約試練  /  ")) + sectors[w.stage].boss
                        : contact ? std::string("FIRST CONTACT   /   LIVING COVENANT")
                                  : "SECTOR " + two(w.stage + 1) + "   /   " + sectors[w.stage].name;
    heading(kicker,
            route   ? "Choose your passage."
            : equip ? "Refit your airframe."
            : amend ? "Amend the covenant."
                    : tr("Name your terms", "契約を選択"),
            route   ? "Choose a route into the next encounter."
            : equip ? "Select one upgrade for the rest of this run."
            : amend ? tr("One change. Keep your terms to save it for later.",
                         "変更は1回。今の条件を維持すれば、あとで変更できます。")
                    : tr("Choose a benefit and its price. Sign to start the fight.",
                         "恩恵と代償を見比べ、署名すると戦闘が始まります。"));
    const int n = int(w.choices.size());
    if (n < 1)
        return;
    selected = std::clamp(selected, 0, n - 1);
    const float cardWidth = (1168 - 18 * (n - 1)) / float(n);
    for (int i = 0; i < n; i++)
        paintCard(i, 56 + i * (cardWidth + 18), cardWidth);
    const bool allowed = w.canChoose(selected);
    if (amend) {
        button(56, 588, 311, 79, "Keep current terms", Action::Parley, 0, !allowed);
        button(386, 588, 269, 79, tr("Sign change", "変更に署名"), Action::Sign, 0, allowed);
        if (!allowed) {
            buttons.back().enabled = false;
            console::plate(draw, 386, 588, 269, 79, 8, rgb(8, 19, 27, 135));
        }
        if (contact)
            button(674, 588, 269, 79, "Edit clauses", Action::Edit);
        else if (w.pactId == "glass" && selected == 1 && !allowed)
            fit(689, 636, 24, 500,
                tr("Energy needed ", "不足エネルギー ") + num(int(std::ceil(50 - w.p.energy))), red);
        else if (w.pactId == "sanctuary") {
            // Match the boss arena at a smaller scale. The original position is shown as an outline.
            console::plate(draw, 695, 573, 196, 123, 8, night);
            draw.ring(793, 634, 12, 1, muted);
            seal(draw, 793, 599, 15, brass);
            const float cx = selected == 0 ? 793.f : selected == 1 ? 744.f : 842.f;
            draw.disc(cx, 634, 12, rgb(78, 147, 135, 110));
            draw.ring(cx, 634, 12, 2, mint);
            diamond(draw, 799, 671, 5, ivory);
            draw.wrap(919, 613, 302, 22,
                      tr("Lasers pass through. Dash to evade.", "レーザーは聖域を貫通。ダッシュで回避。"),
                      muted);
        }
    } else {
        button(56, 588, 311, 79,
               route   ? "Enter this route"
               : equip ? "Install upgrade"
                       : "Sign & enter combat",
               Action::Sign, 0, allowed);
        buttons.back().enabled = allowed;
        if (contact)
            button(386, 588, 269, 79, "Edit clauses", Action::Edit);
        else if (w.isTrial())
            button(386, 588, 302, 79, tr("Choose a boss", "ボス選択へ"), Action::Trials);
        else if (w.mode == Mode::Expedition || w.mode == Mode::Gauntlet) {
            button(386, 588, 282, 79, "Relics & repair", Action::Shop);
            if (route && w.mode == Mode::Expedition)
                button(687, 588, 316, 79, std::string("Formation / ") + directors[director],
                       Action::Director);
        }
    }
    if (demo)
        button(1009, 589, 217, 75, "Take control", Action::TakeControl);
    else
        button(1044, 20, 179, 61, "Pause", Action::Pause);
    if (amend)
        nav(allowed ? tr("Signing spends your last change.", "署名すると変更権を1回使います。")
                    : tr("Current terms remain in force.", "今の契約は有効です。"));
    else if (w.isTrial())
        nav(tr("Keep the pact to earn its seal. Parley is allowed.",
               "契約を守り抜いて印を獲得。再交渉しても有効です。"));
    else if (contact)
        nav(tr("First flight    /    Auto-fire on", "初戦  /  自動射撃オン"));
    else {
        auto summary = "Hull " + num(int(w.p.hp)) + "/" + num(int(w.p.maxHp));
        if (w.mode != Mode::Classic)
            summary += "      /      Salvage " + num(w.credits) + " cr";
        nav(summary);
    }
}

void PactGame::editor() {
    heading("FIRST CONTACT   /   LOCAL RULES", "Write the clauses.",
            "Choose a sanctuary, bullet speed, reflection strength and the price you will pay.");
    button(56, 247, 552, 75, std::string("Sanctuary / ") + shields[int(draft.shield)], Action::Shield);
    button(56, 337, 552, 75, draft.slow ? "Bullets / 28% slower" : "Bullets / Normal", Action::Slow);
    button(56, 427, 552, 75, draft.charged ? "Reflection / x1.8" : "Reflection / Normal", Action::Charged);
    button(56, 517, 552, 75, std::string("Price / ") + prices[int(draft.price)], Action::Price);
    console::plate(draw, 644, 247, 578, 345, 14, rgb(17, 36, 45));
    const int cost = (draft.shield == Covenant::Shield::None ? 0 : 2) + int(draft.slow) + int(draft.charged);
    const int budget =
        (draft.price == Covenant::Price::Fragile || draft.price == Covenant::Price::Reinforcements) ? 3 : 2;
    const bool valid = run->canSignCovenant(draft);
    fit(674, 298, 29, 306, tr("Clause cost", "恩恵の合計"), ivory);
    draw.text(1091, 298, 28, num(cost) + " / " + num(budget), cost > budget ? red : mint);
    console::meter(draw, 674, 321, 514, 8, 4, cost * .25f, cost > budget ? red : jade);
    draw.rect(674 + 514 * budget * .25f - 3, 315, 3, 16, ivory);
    draw.wrap(674, 378, 514, largeText ? 25 : 23,
              tr("Sanctuary costs 2. Slow fire and reflection each cost 1.",
                 "聖域は2、敵弾の減速と反射強化は各1。選んだ代償が上限になります。"),
              muted);
    const char *msg =
        !cost           ? tr("Choose at least one benefit.", "恩恵を1つ以上選んでください。")
        : cost > budget ? "Pair stronger benefits with reinforcements or double incoming damage."
        : !valid        ? tr("These terms are unchanged. Keep your right to amend.",
                             "変更はありません。変更権を温存できます。")
                 : "A sanctuary erases enemy bullets that cross its boundary. Dash through laser fire.";
    draw.wrap(674, 484, 514, largeText ? 25 : 23, msg, valid ? mint : gold);
    button(56, 637, 295, 72, "Sign & enter combat", Action::CustomSign, 0, valid);
    buttons.back().enabled = valid;
    button(370, 637, 238, 72, "Back", Action::Back);
    if (run->phase == Phase::Parley)
        button(646, 637, 355, 72, "Keep current terms", Action::Parley);
}
void PactGame::workshop() {
    heading("EXPEDITION   /   WORKSHOP", "Relics & field repair.",
            "Salvage available: " + num(run->credits) + " credits.");
    for (int i = 0; i < int(run->shop.size()); i++) {
        auto &c = run->shop[i];
        const float y = 247 + 95 * i;
        button(56, y, 377, 76, c.title, Action::Buy, i);
        buttons.back().name += " / " + c.price + " / " + c.benefit;
        fit(462, y + 26, 23, 738, c.price, gold);
        fit(462, y + 62, largeText ? 28 : 25, 738, c.benefit, ivory);
    }
    if (run->shop.empty())
        draw.text(56, 304, 28, tr("No relics left here.", "この区画の遺物は売り切れです。"), muted);
    button(56, 542, 377, 73, "Repair 2 hull / 35 cr", Action::Repair);
    draw.text(462, 583, 27, "Hull " + num(int(run->p.hp)) + " / " + num(int(run->p.maxHp)), mint);
    button(56, 631, 240, 68, "Back", Action::Back, 0, true);
    fit(461, 677, 26, 732, feedback, brass);
    nav(tr("Relics last for this run.", "遺物は今回の出撃中ずっと有効です。"));
}
void PactGame::confirmation() {
    if (screen == Screen::Pause) {
        const auto &w = *run;
        auto summary = std::string(sectors[std::clamp(w.stage, 0, 5)].name) + "   /   " +
                       (w.mode == Mode::Training ? "Training"
                        : w.broken               ? "Pact broken"
                        : w.pactName.empty()     ? "Expedition"
                                                 : w.pactName);
        heading("FLIGHT CONTROL", "Flight paused.", summary);
        button(56, 248, 478, 74, "Resume", Action::Resume, 0, true);
        button(56, 337, 478, 74, "Flight controls", Action::Help);
        button(56, 426, 478, 74, tr("Settings", "設定"), Action::Settings);
        const bool canSave = manualExpedition() && savedRun && !checkpointError;
        if (canSave)
            button(56, 515, 478, 74, tr("Return to title with save", "保存してタイトルへ"),
                   Action::SaveAndExit);
        button(56, canSave ? 604 : 515, 478, 74, "End run", Action::End);
        console::plate(draw, 598, 248, 624, 350, 18, rgb(20, 39, 50));
        fit(632, 309, 33, 534, "Hull   " + num(int(w.p.hp)) + " / " + num(int(w.p.maxHp)), ivory);
        console::meter(draw, 633, 330, 539, 11, int(w.p.maxHp), w.p.hp / w.p.maxHp, mint);
        draw.text(632, 396, 25, "Score  " + num(w.score), brass);
        draw.text(897, 396, 25, "Parries  " + num(w.parries), brass);
        draw.wrap(632, 462, 535, largeText ? 26 : 24,
                  canSave       ? (w.phase == Phase::Combat || w.phase == Phase::Parley
                                       ? tr("If you leave, continue from the start of this fight.",
                                            "タイトルに戻ると、今の戦闘の開始時点から再開できます。")
                                       : tr("Your choices have been saved.", "ここまでの選択は保存されています。"))
                  : w.isTrial() ? tr("Win without breaking the pact. You may change its terms once.",
                                     "契約を破棄せず勝利すると印を獲得。再交渉は1回まで。")
                  : readOnlyRun ? tr("Practice does not change your save or record.",
                                     "練習中は途中保存も記録の更新も行いません。")
                                : tr("Only manual expeditions have checkpoints.",
                                     "途中保存は手動の遠征のみ利用できます。"),
                  muted);
        nav();
        return;
    }
    const bool breach = screen == Screen::Breach, replace = screen == Screen::Replace;
    heading("FLIGHT CONTROL",
            breach    ? "Break your word?"
            : replace ? tr("Replace your expedition?", "遠征を上書きしますか？")
                      : "End this run?",
            breach    ? tr("This ends all rights under your current pact.",
                           "この契約の恩恵と再交渉の権利を失います。")
            : replace ? tr("Your existing expedition will be replaced.",
                           "現在の遠征データを新しい遠征で上書きします。")
                      : "Current flight progress will be lost.");
    console::plate(draw, 56, 267, 1166, 208, 14, deep);
    seal(draw, 160, 370, 56, breach ? red : gold);
    draw.wrap(
        272, 339, 892, largeText ? 31 : 28,
        breach ? "Clear hostile fire, restore one hull and lose the signed effects. Enemy attack rate rises."
        : replace && unreadableCheckpoint
            ? tr("Cannot read this save. Choose Back to keep it. Starting a new expedition overwrites it.",
                 "遠征を読み込めません。「戻る」で保存データを残せます。新しい遠征を始めると上書きします。")
        : replace ? tr("Choose Back to keep the current save. You can continue from the title screen.",
                       "「戻る」を選べば、今の遠征をタイトルから再開できます。")
        : manualExpedition()
            ? tr("The checkpoint for this expedition will be deleted.", "この遠征の途中保存も消えます。")
            : tr("Your saved expedition will not be affected.", "ほかの遠征の途中保存には影響しません。"),
        ivory);
    // The confirmation must never overlap End run, even on a saved flight.
    button(56, 558, 478, 84, "Back", Action::Back, 0, true);
    button(598, 558, 624, 84,
           breach    ? "Break pact"
           : replace ? tr("Start a new expedition", "新しい遠征を始める")
                     : "End run",
           breach    ? Action::ConfirmBreak
           : replace ? Action::Overwrite
                     : Action::ConfirmEnd);
    nav(feedback);
}
void PactGame::stats() {
    const auto &w = *run;
    const bool won = w.phase == Phase::Won;
    const bool intro = w.mode == Mode::FirstContact;
    const int index = intro ? 0 : std::clamp(w.stage, 0, w.mode == Mode::Classic ? 2 : 5);
    std::string detail = sectors[index].name;
    if (!won && !w.lastDamage.empty())
        detail += std::string(tr("   /   Last hit  ", "   /   最後の被弾  ")) + w.lastDamage;
    heading("FLIGHT RECORDER",
            !won         ? "Signal lost."
            : w.breaches ? tr("Victory.", "勝利")
                         : "Covenant fulfilled.",
            detail);
    console::plate(draw, 56, 249, 485, 315, 13, deep);
    seal(draw, 111, 308, 30, won ? mint : gold);
    if (w.isTrial()) {
        const char *title = !won         ? tr("TRIAL SCORE", "試練スコア")
                            : w.broken   ? tr("NO SEAL", "印なし")
                            : earnedSeal ? tr("NEW SEAL", "印を獲得")
                                         : tr("SEAL KEPT", "試練達成");
        fit(166, 317, 25, 342, std::string(title) + "   " + two(sealCount()) + " / 18", gold);
    } else
        draw.text(166, 317, 24,
                  (!readOnlyRun && w.score > lastRecord) ? tr("NEW RECORD", "新記録") : "FINAL SCORE", gold);
    fit(85, 440, 111, 421, num(w.score), ivory, true);
    fit(87, 523, 25, 422, w.broken ? "Pact broken" : w.pactName, w.broken ? red : mint);
    auto stat = [&](float y, std::string_view k, int value) {
        fit(598, y, largeText ? 28 : 25, 415, k, muted);
        const auto label = num(value);
        draw.text(1218 - draw.measure(29, label), y, 29, label, ivory);
        draw.rect(598, y + 16, 621, 1, lineColor);
    };
    stat(277, "Kills", w.kills);
    stat(342, "Parries", w.parries);
    stat(407, tr("Perfect parries", "ジャスト反射"), w.perfectParries);
    stat(472, "Sanctuary interceptions", w.shielded);
    stat(537, "Reflected damage", int(w.reflectedDamage));
    if (intro) {
        button(56, 610, 322, 77, tr("Go to campaign", "遠征に進む"), Action::Campaign, 0, true);
        button(395, 610, 292, 77, "Try again", Action::Retry);
        button(704, 610, 234, 77, "Training", Action::Training);
    } else if (w.isTrial()) {
        button(56, 610, 418, 77, tr("Retry trial", "同じ試練に再挑戦"), Action::Retry, 0, true);
        button(495, 610, 376, 77, tr("Choose a boss", "ボス選択へ"), Action::Trials);
    } else if (readOnlyRun) {
        button(56, 610, 418, 77, "Full campaign", Action::Campaign, 0, true);
    } else {
        button(56, 610, 418, 77, tr("Retry same flight", "同じ条件で再挑戦"), Action::Retry, 0, true);
        button(495, 610, 376, 77,
               w.mode == Mode::Expedition ? tr("New expedition", "新しい遠征") : "Full campaign",
               w.mode == Mode::Expedition ? Action::NewRun : Action::Campaign);
    }
    button(954, 610, 269, 77, "Main menu", Action::Home);
    nav(won && w.isTrial()
            ? (w.broken ? tr("Win without breaking your pact to earn a seal.",
                             "契約を破棄せずに勝つと印を獲得できます。")
                        : tr("Your seal belongs to the opening pact.", "最初に選んだ契約に印が付きます。"))
        : intro && w.parries == 0 && w.lastDamage != "Laser"
            ? tr("Try Training to practice reflecting red and gold shots.",
                 "「訓練」で赤と金の弾を反射してみよう。")
        : won                     ? tr("Victory secured.", "勝利を収めました。")
        : w.lastDamage == "Laser" ? tr("Dash as the warning line fills.", "予告線が光る瞬間にダッシュ。")
        : w.lastDamage == "Collision"
            ? tr("Keep some distance from enemy ships.", "敵機との距離を保とう。")
            : tr("Wait until the last moment to parry.", "敵弾を引きつけてからパリィ。"));
}

// Keep the arena and every collision in its original coordinate system.
// Final normalization is shared by the Vulkan, Metal and offscreen cameras.
void PactGame::projectDisplay() {
    const float factor = 1280.f / canvasWidth();
    for (auto &v : draw.vertices)
        v.x = 640.f + (v.x - 640.f) * factor;
}

void PactGame::sidePanels() {
    if (!side)
        return;
    const bool instruments = inCombat() && thumbRails();
    const float r = std::min(92.f, side * .39f);
    const auto edge = rgb(45, 76, 82), tick = rgb(56, 85, 89);
    for (int j = 0; j < 2; ++j) {
        const bool left = j == 0;
        const float l = left ? -float(side) : 1280.f;
        const float cx = l + side * .5f;
        const float wall = left ? -2.f : 1280.f;
        shade(draw, l, 0, side, 800, rgb(8, 22, 31), rgb(5, 14, 23));
        draw.rect(wall, 0, 2, 800, edge);
        if (side < 20)
            continue;
        draw.rect(wall + (left ? -6 : 7), 36, 1, 728, rgb(27, 48, 56));
        if (side < 48)
            continue;
        const bool stick = left != leftHanded;
        const bool active = instruments && stick && !demo;
        const float cy = instruments ? (active ? 493.f : 105.f) : 400.f;
        const float radius = instruments && !active ? std::min(45.f, r) : r;
        const float angle = draw.lowEffects ? 0.f : (left ? 1 : -1) * clock * .038f;
        for (int k = 0; k < 2; ++k) {
            const float y = k ? 755.f : 45.f;
            if (instruments && !stick)
                continue;
            draw.rect(cx, std::min(y, cy + (k ? radius + 30 : -radius - 30)), 1,
                      std::max(0.f, std::abs(cy - y) - radius - 30), rgb(35, 58, 65));
            diamond(draw, cx, y, 3.5f, brass);
            diamond(draw, cx, y + (k ? -15 : 15), 2.5f, edge);
        }
        draw.ring(cx, cy, radius, 1.3f, edge, PACT_UI_Z, 64);
        draw.ring(cx, cy, radius * .79f, 1.f, edge, PACT_UI_Z, 64);
        for (int k = 0; k < 48; ++k) {
            const float a = k * circle / 48 + (active ? 0.f : angle);
            const float sx = std::sin(a), sy = std::cos(a);
            const float r0 = radius * (k % 6 ? .87f : .8f);
            draw.line(cx + sx * r0, cy + sy * r0, cx + sx * radius, cy + sy * radius, k % 6 ? 1.f : 2.f,
                      k % 6 ? tick : brass);
        }
        if (active) {
            const float x = cx + input.mx * radius * .59f, y = cy + input.my * radius * .59f;
            const bool moving = std::abs(input.mx) + std::abs(input.my) > .01f;
            draw.disc(x, y, .32f * radius, rgb(25, 63, 73));
            draw.ring(x, y, .32f * radius, 2.f, moving ? mint : tick);
            diamond(draw, x, y, .12f * radius, moving ? ivory : brass);
            console::plate(draw, cx - radius, cy - radius - 92, radius * 2, 67, 8, night);
            fit(cx - radius, cy - radius - 50, largeText ? 28 : 24, 2 * radius, tr("Move", "移動"), mint,
                false, true);
        } else {
            seal(draw, cx, cy, radius * .62f, edge, angle);
            if (!instruments && side > 150) {
                for (int k = 0; k < 6; ++k) {
                    const float t = k * circle / 6;
                    diamond(draw, cx + radius * 1.15f * std::sin(t), cy + radius * 1.15f * std::cos(t), 4,
                            inCombat() && run->stage == k ? gold : tick);
                }
            }
        }
    }
}

void PactGame::hud() {
    auto &w = *run;
    const auto &p = w.p;
    const auto boss = std::find_if(w.enemies.begin(), w.enemies.end(),
                                   [](const Enemy &e) { return e.type == Type::Boss && e.hp > 0; });
    const bool hasBoss = boss != w.enemies.end(), mirrored = touch() && leftHanded;
    const int stage = std::clamp(w.stage, 0, 5);
    constexpr Color panel = rgb(8, 21, 30, 235);
    const float label = largeText ? 25.f : 21.f;
    const bool first = w.mode == Mode::FirstContact, training = w.mode == Mode::Training;
    const bool low = p.hp <= 2;
    console::plate(draw, 12, 12, 342, 81, 9, panel);
    fit(25, 45, label, 147, "Hull " + num(int(std::ceil(p.hp))) + "/" + num(int(p.maxHp)), low ? red : ivory);
    console::meter(draw, 25, 62, 145, 12, int(p.maxHp), p.hp / p.maxHp, low ? red : mint);
    fit(190, 45, label, 149, "Nova " + num(int(p.energy)) + "/" + num(int(w.novaCost())),
        p.energy >= w.novaCost() ? amber : ivory);
    console::meter(draw, 190, 62, 151, 12, 10, p.energy / w.novaCost(), amber);
    console::plate(draw, 366, 12, 506, 81, 9, panel);
    const auto &sector = sectors[stage];
    if (hasBoss) {
        const float hp = std::clamp(boss->hp / boss->maxHp, 0.f, 1.f);
        fit(386, 46, label + 3, 341, sector.boss, ivory);
        draw.text(780, 45, label, num(int(std::ceil(hp * 100))) + "%", gold);
        draw.rect(386, 64, 463, 9, lineColor);
        draw.rect(386, 64, 463 * hp, 9, gold);
        for (float threshold : {first ? .7f : .66f, first ? .35f : .32f}) {
            const float x = 386 + 463 * threshold;
            draw.rect(x - 1, 64, 3, 9, night);
            diamond(draw, x, 58, 4, ivory);
        }
    } else {
        fit(386, 45, label + 2, 450,
            training ? (w.drillComplete() ? tr("Drill complete", "訓練達成") : "Training")
                     : "SECTOR " + two(stage + 1) + " / " + sector.name,
            w.drillComplete() ? mint : ivory);
        const std::string drill = std::string(tr("Reflect ", "反射 ")) + num(std::min(w.parries, 3)) +
                                  tr(" / 3    Dash through beam ", " / 3    光線回避 ") +
                                  num(std::min(w.trainingDodges, 1)) + " / 1";
        fit(386, 77, label, 455,
            training ? drill : "Wave " + num(w.wave + 1) + "   /   Score " + num(w.score), brass);
    }
    if (!training && !w.broken) {
        std::string key = touch() ? "" : pad() ? "LB   " : "Q   ";
        button(885, 12, 210, 81, key + "Break pact", Action::Break);
    }
    button(1106, 12, 162, 81, touch() ? "Pause" : pad() ? "Start" : "Esc  /  Pause", Action::Pause);
    // Keep the bottom controls clear of the pilot's hit point even at the south limit.
    const float rowX = mirrored ? 12 : 666, infoX = mirrored ? 836 : 12;
    const float parleyX = mirrored ? 637 : 445;
    const bool negotiate = w.canParley();
    std::string msg;
    bool danger = false;
    if (countdown <= 0 && !demo) {
        if (hints && training && w.time - w.lastDodgeTime < 1.45f) {
            msg = tr("Clean dash!", "レーザー回避成功！");
        } else if (hints && ((hasBoss && boss->tell == Tell::Laser) ||
                             std::any_of(w.lasers.begin(), w.lasers.end(),
                                         [](const Laser &l) { return !l.active; }))) {
            msg = tr("Laser   /   Dash!", "レーザー  /  ダッシュで回避");
            danger = true;
        } else if (w.parleyNotice > 0 && negotiate) {
            msg = tr("Amend your pact once", "再交渉できます  /  あと1回");
        } else if (hints && (first || training)) {
            if (w.time < 3.5f)
                msg = touch() ? (leftHanded ? tr("Drag right to move", "右側をドラッグして移動")
                                            : tr("Drag left to move", "左側をドラッグして移動"))
                      : pad() ? tr("Move with the left stick", "左スティックで移動")
                              : tr("Move with WASD or arrows", "WASD・方向キーで移動");
            else if (w.time < 7.5f)
                msg = touch() ? tr("Tap Parry to return bullets", "パリィで敵弾を反射")
                      : pad() ? tr("A   /   Reflect incoming bullets", "A  /  敵弾を反射")
                              : tr("E   /   Reflect incoming bullets", "E  /  敵弾を反射");
            else if (negotiate && w.time < 11)
                msg = tr("One change available", "再交渉できます  /  あと1回");
            else if (training)
                msg = w.drillComplete()
                          ? tr("Keep practicing or pause to exit.", "続けて練習。終了は一時停止から。")
                      : w.parries < 3 ? tr("Parry red and gold rounds.", "赤と金の弾をパリィで反射")
                                      : tr("Dash across a beam as it fires.", "発射に合わせ光線を横切ろう");
        }
    }
    // Only one caption belongs in this space. Warnings take priority, with the
    // countdown, number of perfect parries and amendment controls kept separate.
    console::plate(draw, infoX, 709, 421, 81, 9, msg.empty() ? panel : night);
    if (!msg.empty()) {
        fit(infoX + 13, 742, label, 395, danger ? tr("LASER", "レーザー予告") : tr("PILOT TIP", "戦闘ヒント"),
            danger ? red : brass);
        fit(infoX + 13, 776, label + 2, 395, msg, ivory);
    } else {
        fit(infoX + 15, 741, label + 1, 391,
            w.broken             ? "PACT BROKEN"
            : w.pactName.empty() ? "Training"
                                 : w.pactName,
            w.broken ? red : mint);
        std::string statsLine = "Score " + num(w.score) + "    /    " +
                                (training ? "Parries " + num(w.parries)
                                 : first  ? "Parries " + num(w.parries)
                                          : "SECTOR " + two(stage + 1) + "  /  06");
        if (w.mode == Mode::Classic)
            statsLine = "Score " + num(w.score) + "   /   SECTOR " + two(stage + 1) + "  /  03";
        fit(infoX + 15, 776, label, 389, statsLine, muted);
    }
    if (negotiate)
        button(parleyX, 709, 188, 81,
               std::string(touch() ? ""
                           : pad() ? "X   "
                                   : "R   ") +
                   "Parley",
               Action::Parley, 0, true);
    else if (first && !w.broken && w.amendments && w.time < 8) {
        console::plate(draw, parleyX, 709, 188, 81, 8, panel);
        fit(parleyX, 742, 22, 188, "Parley", brass, false, true);
        fit(parleyX, 774, 23, 188, decimalCd(8 - w.time), muted, false, true);
    } else if (w.perfectParries > 0) {
        console::plate(draw, parleyX, 709, 188, 81, 8, panel);
        fit(parleyX + 4, 742, 22, 180, tr("PERFECT", "ジャスト反射"), w.perfectFlash > 0 ? gold : muted,
            false, true);
        fit(parleyX + 4, 775, 26, 180, num(w.perfectParries), mint, false, true);
    }
    auto combat = [&](int i, console::Icon icon, Action action, Color c, const char *name, const char *key,
                      bool ready, float cd) {
        const bool rails = thumbRails();
        const float width = rails ? std::min(247.f, float(side - 20)) : 195.f;
        const float x = rails ? (mirrored ? -side * .5f : 1280.f + side * .5f) - width * .5f
                              : rowX + (mirrored ? 2 - i : i) * 203;
        const float y = rails ? 595.f - i * 186.f : 706.f, height = rails ? 169.f : 84.f;
        const bool pressed = clock - pressTime < .15f && pressX >= x && pressX < x + width && pressY >= y &&
                             pressY < y + height;
        const auto control = std::string(touch() ? "" : key) + name;
        std::string status = ready ? "Ready"
                             : action == Action::Nova
                                 ? tr("Need ", "あと ") + num(int(std::ceil(w.novaCost() - p.energy)))
                                 : decimalCd(cd);
        buttons.push_back({x, y, width, height, action, 0, std::string(name) + " / " + status});
        console::plate(draw, x, y, width, height, 11, ready ? c : lineColor);
        console::plate(draw, x + 2, y + 2, width - 4, height - 4, 10,
                       pressed ? rgb(44, 85, 89)
                       : ready ? rgb(16, 37, 47)
                               : rgb(14, 26, 35));
        if (rails) {
            console::icon(draw, icon, x + width * .5f, y + 42, 25, ready ? c : muted);
            fit(x + 8, y + 102, label + 7, width - 16, control, ivory, false, true);
            fit(x + 8, y + 143, label, width - 16, status, ready ? c : muted, false, true);
            return;
        }
        console::icon(draw, icon, x + 33, y + 42, 19, ready ? c : muted);
        fit(x + 62, y + 35, label + 3, width - 72, control, ivory);
        fit(x + 62, y + 67, label - 1, width - 72, status, ready ? c : muted);
    };
    combat(0, console::Icon::Shield, Action::Parry, mint, "Parry", pad() ? "A  " : "E  ", p.parryCd <= 0,
           p.parryCd);
    combat(1, console::Icon::Dash, Action::Dash, frost, "Dash", pad() ? "B  " : "Space  ", p.dashCd <= 0,
           p.dashCd);
    combat(2, console::Icon::Nova, Action::Nova, amber, "Nova", pad() ? "Y  " : "F  ",
           p.energy >= w.novaCost(), 0);
    if (countdown > 0) {
        draw.rect(-side, 0, canvasWidth(), 800, rgb(2, 13, 22, 113));
        console::plate(draw, 430, 322, 420, 144, 19, night);
        fit(452, 379, 27, 376, tr("Resuming", "戦闘再開"), brass, false, true);
        fit(463, 436, 49, 354, num(int(std::ceil(countdown * 2))), ivory, false, true);
    } else if (demo) {
        button(948, 108, 320, 62, "Demo / Take control", Action::TakeControl);
    }
}
