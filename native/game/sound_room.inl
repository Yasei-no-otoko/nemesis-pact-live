// The sound room uses the game's actual instruments and event bits.
// All preview state belongs to this screen and never enters Simulation.
namespace {
struct Audition {
    Effect event;
    const char *en;
    const char *ja;
};
constexpr Audition auditions[] = {{Effect::Warning, "Laser warning", "レーザー予告"},
                                  {Effect::Laser, "Laser fire", "レーザー発射"},
                                  {Effect::Parry, "Parry window", "パリィ開始"},
                                  {Effect::Reflect, "Reflection", "弾の反射"},
                                  {Effect::Perfect, "Perfect parry", "ジャスト反射"},
                                  {Effect::Signed, "Signature", "契約の署名"},
                                  {Effect::Amend, "Amendment", "契約の改定"},
                                  {Effect::Breach, "Broken pact", "契約破棄"},
                                  {Effect::Dash, "Dash", "ダッシュ"},
                                  {Effect::Nova, "Nova", "ノヴァ"},
                                  {Effect::Shoot, "Cannon", "射撃"},
                                  {Effect::Hurt, "Hull hit", "被弾"},
                                  {Effect::Kill, "Enemy down", "撃破"},
                                  {Effect::Heal, "Repair", "回復"},
                                  {Effect::Upgrade, "Refit", "装備強化"},
                                  {Effect::Victory, "Victory", "勝利"},
                                  {Effect::Death, "Signal lost", "敗北"}};
static_assert(sizeof(auditions) / sizeof(auditions[0]) == 17);
} // namespace

void PactGame::soundRoom() {
    heading(tr("SOUND ARCHIVE", "音の記録庫"), tr("Sound room", "サウンドルーム"),
            tr("Listen to all 17 tracks. Turn the music off to hear a single effect.",
               "全17曲を試聴できます。BGMを切ると効果音だけを聴けます。"));
    const auto &sound = auditions[effectIndex];
    const auto label = tr(sound.en, sound.ja);
    const bool boss = isBossCue();
    const int sector = cue >= 3 && cue <= 14 ? (cue - 3) / 2 : -1;
    const int bpm = Audio::trackBpm(cue);
    const float clockPos = draw.lowEffects || !previewMusic || mutedAudio ? 0.f : musicTime;
    const float pulse = .5f + .5f * std::cos(clockPos * circle * bpm / 60);
    const std::string song = Audio::trackName(cue);
    const std::string scene = sector < 0 ? (cue == 0    ? tr("Title", "タイトル")
                                            : cue == 1  ? tr("Hangar", "格納庫")
                                            : cue == 2  ? tr("Interlude", "幕間")
                                            : cue == 15 ? tr("Victory", "勝利")
                                                        : tr("Defeat", "敗北"))
                                         : (boss ? sectors[sector].boss : sectors[sector].name);
    console::plate(draw, 56, 230, 732, 289, 16, deep);
    console::plate(draw, 804, 230, 419, 289, 16, deep);
    if (sector >= 0)
        art::bossPortrait(draw, sector, 181, 376, 103, clockPos);
    else {
        draw.ring(181, 376, 100, 1.5f, lineColor, PACT_UI_Z, 72);
        draw.ring(181, 376, 91 + 4 * pulse, 2, jade, PACT_UI_Z, 72);
        seal(draw, 181, 376, 77 + 3 * pulse, gold, clockPos * .23f);
    }
    fit(312, 283, largeText ? 28 : 24, 194, "BGM   " + two(cue + 1) + " / 17", gold);
    diamond(draw, 529, 274, 4, brass);
    fit(556, 283, largeText ? 28 : 24, 192, num(bpm) + " BPM", gold);
    fit(310, 364, 55, 456, song, ivory, true);
    fit(312, 416, largeText ? 31 : 27, 450, scene, mint);
    for (int i = 0; i < 17; ++i) {
        const bool playing = i == cue;
        const float h = playing ? 15 + 8 * pulse : 6;
        draw.rect(312 + 26 * i, 476 - h, 19, h, playing ? mint : lineColor);
    }
    fit(834, 283, largeText ? 28 : 24, 365,
        std::string(tr("SFX    ", "効果音    ")) + two(effectIndex + 1) + " / 17", gold);
    const bool warning = sound.event == Effect::Warning;
    const bool firing = sound.event == Effect::Laser;
    const float p = previewRemaining > 0 && !draw.lowEffects ? 1 - previewRemaining / previewLength : 0.f;
    const Color hot = warning || firing ? rgb(251, 127, 187) : mint;
    for (int i = -11; i <= 11; i++) {
        const float h = 6 + std::max(0.f, 38.f - std::abs(float(i)) * 3) *
                                (.45f + .55f * std::abs(std::cos(i * 1.2f - p * 10)));
        const bool sounding = previewRemaining > 0 && i <= int(p * 22) - 11;
        draw.rect(1009 + i * 14, 366 - h, 8, 2 * h, sounding ? ivory : hot);
    }
    fit(828, 483, largeText ? 37 : 32, 370, label, ivory, false, true);
    button(56, 537, 210, 70, tr("Previous track", "前の曲"), Action::CueStep, -1);
    button(280, 537, 263, 70, previewMusic ? tr("BGM / On", "BGM  /  オン") : tr("BGM / Off", "BGM  /  オフ"),
           Action::Solo);
    button(557, 537, 231, 70, tr("Next track", "次の曲"), Action::CueStep, 1, true);
    buttons.back().name += "   /   " + song + "   /   " + scene;
    button(804, 537, 91, 70, "<", Action::EffectStep, -1);
    buttons.back().name = tr("Previous effect", "前の効果音");
    button(907, 537, 212, 70, tr("Play sound", "試聴する"), Action::Audition, 0, true);
    buttons.back().name += "   /   " + std::string(label);
    button(1131, 537, 92, 70, ">", Action::EffectStep, 1);
    buttons.back().name = tr("Next effect", "次の効果音");
    button(56, 627, 210, 70, "Back", Action::Back);
    if (boss) {
        const std::string version = num(variation + 1) + " / 4    " +
                                    (variation == 3  ? std::string(tr("Parley", "再交渉"))
                                     : draw.japanese ? "戦闘  第" + num(variation + 1) + "段階"
                                                     : "Boss phase " + num(variation + 1));
        button(280, 627, 508, 70, version, Action::Variation);
    } else
        fit(280, 672, largeText ? 26 : 23, 508,
            tr("Boss themes have four variations.", "ボス曲は4種類の編曲を切り替えられます。"), muted, false,
            true);
    button(804, 627, 419, 70, mutedAudio ? "Sound / Off" : "Sound / On", Action::Sound);
    nav(mutedAudio ? tr("Turn Sound on to listen.", "サウンドをオンにすると再生できます。")
        : (!volume[0] || !volume[2] || (!volume[1] && previewMusic))
            ? tr("A volume level is zero. Adjust it in Settings.",
                 "音量が0の項目があります。設定で調整できます。")
        : warning
            ? tr("The rising tone warns of a laser. Prepare to dash.", "音が高くなったらレーザーに備えよう。")
        : firing
            ? tr("Dash across the beam as you hear the impact.", "発射の衝撃音に合わせて光線を横切ろう。")
        : sound.event == Effect::Perfect
            ? tr("A high chime marks a last-second return.", "直前に反射すると高い音が響きます。")
            : tr("Volume follows your settings.", "設定した音量で再生します。"));
}
void PactGame::audition() {
    previewLength = effectIndex == 0 ? 1.4f : .76f;
    previewRemaining = previewLength;
    previewEvent = unsigned(auditions[effectIndex].event);
}
