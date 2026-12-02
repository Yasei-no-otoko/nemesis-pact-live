# NEMESIS PACT ネイティブ版

WindowsとAndroidで遊べる、C++17とVulkanで実装したNEMESIS PACTです。OpenXRモードでは戦場が幅1.05 m、奥行き約66 cmの水平なテーブルになります。自機やボス、弾は盤面の上を飛びます。頭を近づけたり、斜めから覗き込んだりすると、両眼の視差と見え方が変わります。

## 起動

| 環境 | 起動方法 |
| --- | --- |
| Windows x64 | `Windows/NEMESIS-PACT.exe` を起動。Vulkan対応GPUとドライバーを使用します。 |
| Windows OpenXR | ヘッドセットのOpenXRランタイムを有効にし、同じフォルダーの `Play-OpenXR.cmd` を起動。コマンドラインでは `NEMESIS-PACT.exe --xr`。 |
| Android | `Android/NEMESIS-PACT-flat.apk` をインストールし、**NEMESIS PACT** を横画面で起動。 |
| Android XR | `Android/NEMESIS-PACT-xr.apk` をインストールし、**NEMESIS PACT XR** を起動。OpenXRの非管理フルスペースで開始します。 |

APKは開発用署名付きです。arm64-v8aとx86_64を同梱し、通常版とXR版は同じ端末に共存できます。USBデバッグでインストールする場合は、接続した端末のシリアル番号を指定してください。

```powershell
adb devices -l
adb -s SERIAL install -r .artifacts/native/Android/NEMESIS-PACT-xr.apk
adb -s SERIAL shell am start -n net.nemesispact.nativegame.xr/net.nemesispact.nativegame.PactActivity
```

## 遊び方

最初はタイトルの **敵と交渉する / Make first contact** を選びます。契約の恩恵と代償を読み、署名すると公証人との戦闘が始まります。結界は敵弾を消し、マゼンタのレーザーはダッシュで回避できます。戦闘開始8秒後から一度だけ再交渉できます。18秒まで使わずにいると自動的に交渉が開きます。

| 操作 | Windows | Android・XR |
| --- | --- | --- |
| 移動 | WASD・矢印 | タッチは画面左側をドラッグ。XRは開いた左手の前後左右の位置、または左スティックで移動。 |
| 選択・署名 | クリック、または方向キーで項目を選んでEnter | タップ、または盤面上の項目を指して選択。 |
| 照準・射撃 | 自動照準。キャンペーンで補助を切るとマウスで照準、左ボタンで射撃。 | First Contactは自動。手動時は画面右側またはXRの射撃ポインターで照準・射撃。 |
| パリィ・ダッシュ・ノヴァ | Eまたは右クリック・Space・F | 盤面下の各ボタン。対応するXRコントローラーでは物理ボタンも使用可能。 |
| 契約破棄・再交渉・一時停止 | Q・R・Esc | 盤面上の各ボタン。 |

**フルキャンペーン**には6セクターの遠征、6ボスのガントレット、3セクターのクラシック、訓練があります。遠征ではルートと装備を選び、戦利品で遺物の購入や修理ができます。デモ操縦も実際の移動・戦闘・購入操作で進行します。タイトルで日本語と英語を切り替えられます。設定と手動プレイの最高得点は端末に保存します。

## Android XR の盤面と操作

XR版 1.3.0-xr.3 は、部屋の中に幅1.05 mのゲーム盤を表示します。起動時の顔の向きを基準に、正面から少し下に盤面を置きます。縁の外には実際の部屋が見え、盤面やボタンには読み取りやすい下地が付きます。対応端末では **操縦方法 → 部屋を表示** で背景を切り替えられます。配置は各セッションのローカル空間を基準にします。

| 場面 | AURA での手の操作 |
| --- | --- |
| タイトル・契約・ショップ・設定 | どちらかの手で項目を指し、親指と人差し指をつまんで選択。契約はカードを選び、署名ボタンをもう一度つまんで確定します。 |
| 移動 | 戦闘開始時に左手を楽な位置に置きます。開いたまま左右・前後に動かすと、その位置に機体が追従します。手を止めると機体も停止します。機体が追いつくまで青いひし形が移動先を示します。 |
| 射撃 | 右手で狙った位置をつまんだままにすると射撃します。自動照準が有効なら、指を開くと自動射撃に戻ります。 |
| 防御・回避・ノヴァ | 手前の盾・矢印・光輪のキーを右手でつまみます。キーに再使用までの秒数や必要エネルギーが表示されます。左手での移動を同時に続けられます。 |
| 再交渉・契約破棄・一時停止 | 盤面奥のボタンを使います。中断中の再開や終了まで手で選択できます。 |

飛行中に左手を一度つまむと、現在位置を新しい操作の中心にできます。追跡が戻ったときも、その場の手と機体を新しい基準にします。従来の操作は **操縦方法 → 移動 → ピンチドラッグ** から選べます。

Galaxy XRなど視線入力に対応する端末では **操縦方法 → 視線選択** をオンにし、Androidの権限ダイアログで許可してください。メニューはボタンを見ながらどちらかの手でピンチ、戦闘HUDは右手でピンチして決定します。射撃方向は右手で指した位置です。視線入力を切るか追跡が途切れると、手での選択を継続できます。視線選択は起動時にオフで、視線座標を記録しません。[Android XR の権限](https://developer.android.com/develop/xr/permissions)

## 移植範囲

戦闘は120 Hz固定ステップで更新します。契約を確認・編集・署名するUI、キャンペーン、手続き生成音声、当たり判定、敵行動と描画は端末上で動作します。戦艦・機体・セクターの形状と作曲データはWeb版の原本から書き出した静的データを使用します。ネイティブ版のビルドと実行にNode.js・WebView・ブラウザーは不要です。

ネイティブ版の交渉はオフラインの **LOCAL RULES** です。Web版のオンライン音声交渉、生成AIによる提案・難易度調整・デブリーフ、ブラウザー録画はWeb版で利用できます。盤面は全端末で横長に統一し、手続きモデルはVulkanの三角形、深度テスト、頂点カラーで描画します。

## ソースからビルド

プロジェクト直下から次を実行します。WindowsにはVisual Studio 2022のC++デスクトップツールとCMake、AndroidにはJDK 17以降、Android SDK 36、NDK 30.0.16248370、SDK版CMake 3.22.1を使用します。初回はロックされた外部依存関係を取得するためネットワークが必要です。

```powershell
.\native\scripts\build-windows.ps1
.\native\scripts\build-android.ps1
```

出力先は `.artifacts/native/Windows` と `.artifacts/native/Android` です。ゲーム本体は [game](game)、Vulkanパイプラインと座標変換は [geometry](geometry)、スワップチェーン・OpenXRセッション・入力は [render](render) にあります。XRでは初回に取得した頭部の高さと向きから盤面を固定し、各フレームで左右の予測姿勢と非対称視錐台を使い、別々のカラー・深度ターゲットに描画します。

Windowsの回帰テストを実行するには次を使用します。

```powershell
cmake -S native -B .work/native-tests -G "Visual Studio 17 2022" -A x64 -DPACT_BUILD_TESTS=ON
cmake --build .work/native-tests --config Release
ctest --test-dir .work/native-tests -C Release --output-on-failure
```

[動作検証記録](VALIDATION.md) · [Android XRのOpenXR起動設定](https://developer.android.com/develop/xr/openxr/get-started) · [Khronos OpenXR SDK](https://github.com/KhronosGroup/OpenXR-SDK)
