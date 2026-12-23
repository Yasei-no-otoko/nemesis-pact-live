# NEMESIS PACT gameplay reel

Windows 版の描画とゲーム内の音源を使い、スタンダードの遠征 1 回を時系列で編集します。日本語版と英語版は同じ操作を使います。**約 49 秒の Gameplay 版には最終ボスとクリア画面が含まれます。** 結末を伏せる場合は 33.45 秒の Preview 版を使ってください。

## 紹介用の短縮版

Preview 版では公証人との戦闘から第 3 セクターまでを等速で見せます。「聖域」に署名すると中央に防護円が出現し、再交渉で「聖域を左へ」に署名すると円が左に移ります。第 3 セクターのパリィ直後に曲の小節に合わせてタイトルへ戻ります。タイトルには通常メニューの最高スコアが表示されます。第 4 セクター以降の戦闘、結末、戦績画面は含みません。

`.artifacts/premium/Media/` にある同じ言語の `NEMESIS-PACT-Gameplay-ja.mp4` または `NEMESIS-PACT-Gameplay-en.mp4` から作成します。原版はそのまま残り、同じフォルダーの `NEMESIS-PACT-Preview-ja.mp4` と `NEMESIS-PACT-Preview-en.mp4` を更新します。

### Reproduce the 33.45-second preview

Run in PowerShell 7.2 or later from the repository root with the full reels already present. The preview uses FFmpeg on the CPU, one language at a time. It does not launch the game or use Vulkan. FFmpeg 7.1 was tested.

```powershell
./native/scripts/render-preview.ps1 -Language both
```

Use `-Language ja` or `-Language en` for a single file. Pass `-FFmpeg` with the executable path if needed. Use `-MediaDirectory` to set a different folder containing the full reels.

The edit keeps source frames 0–1817 and 2770–2958 inclusive. The 30.30 s gameplay excerpt cuts directly to the 3.15 s title menu. The video is copied at the original keyframes. Stereo audio is cut at 800 samples per frame, faded out for 120 ms and back in for 40 ms at the join, then encoded once as AAC. The original closing fades are retained.

Before replacing a preview, the script decodes both files, checks continuous video and stereo sample timestamps, and compares all 2,007 decoded frames to their source checksums. If the full reel edit changes, review `.work/gameplay-reel/cuts.tsv` and update the boundaries in `render-preview.ps1` before making new previews.

## 撮影内容

自動操縦で 18 戦を進み、6 体のボス戦、契約の選択、機体強化、再交渉を収録します。第 2 セクターでは「聖域」を選択し、ボス戦の途中で円を中央から左に移動します。スコアと効果音イベントが事前走行と一致するか、書き出し中に毎フレーム検査します。

| 再生位置 | 見どころ |
| --- | --- |
| 0:00 | 公証人の扇状弾をパリィで反射 |
| 0:03.63 | 「聖域」を選択、署名すると中央に防護円が出現 |
| 0:12.20 | 強化を選び、聖歌隊のレーザーを回避 |
| 0:19.98 | 戦闘中の再交渉で「聖域を左へ」を選択 |
| 0:23.27 | 改定に署名。ボスの残り耐久値と飛行中の弾を維持して再開 |
| 0:26.55 | 第 3〜5 セクターのボス戦 |
| 0:37.33 | 最終ボスの攻撃から撃破まで連続収録 |
| 0:43.82 | 戦績とタイトル |

描画は実ゲームの 3D モデルと HUD を Vulkan で画面外にレンダリングします。映像の 1 フレームには 120 Hz の戦闘処理が通常 2 ステップ、音声が 800 ステレオサンプル対応します。映像を曲の小節に合わせて編集し、各場面の BGM と効果音をゲームのミキサーで再合成します。最後に画面と音声をフェードアウトします。

Windows の自動プレイによる紹介用映像です。人間のプレイ記録、実機のフレームレート測定、モバイル端末の画面収録には使えません。公開やストアへの送信は行いません。

## Reproduce on Windows

Use PowerShell 7.2 or newer, the native project's CMake and Visual Studio 2022 dependencies, a hardware Vulkan device supporting 4× MSAA, and FFmpeg with libx264 and AAC. Run from the repository root. Pass `-FFmpeg` with the executable path if it is outside PATH.

```powershell
./native/scripts/render-reel.ps1 -PlanOnly
./native/scripts/render-reel.ps1 -Language both -SkipBuild
```

The first command builds the optional target, simulates the expedition, records the edit list and renders the stereo mix without opening a graphics or playback device. The second command reuses this build. Omit `-SkipBuild` after source changes. Set `-Language ja` or `-Language en` for one version. A successful run replaces that edition of the local video.

The MP4 files are written to `.artifacts/premium/Media/` at 1920 × 1080, 60 fps, H.264 High, BT.709 SDR, with 48 kHz stereo AAC. Frame data is piped to the encoder. Both streams are decoded and the frame count and duration checked before delivery. No intermediate raw video file is kept.

The edit log in `.work/gameplay-reel/cuts.tsv` uses zero-based frames. `frame` is the first output frame, `length` is the clip length and `source` is a local index within the simulated scene. Event columns contain offsets from the start of the clip. `flight.s16le` holds the pre-fade stereo mix at game defaults. The music starts on each cue's opening bar and follows the live boss, laser and negotiation states. Sound events keep their simulation timing inside each excerpt.

The route uses the fixed seed `NEMESIS`, the standard Vanguard loadout and the game's demo pilot. It never touches a player's profile. This is an edited Windows gameplay preview with automated inputs. It contains spoilers for the final battle and result.
