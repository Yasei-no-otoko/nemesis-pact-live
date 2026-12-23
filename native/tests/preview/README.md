# ネイティブ版の画面検証

`pact_premium_preview` は実際のゲームの描画と入力処理をウィンドウなしで実行します。ゲームのセーブ先は指定せず、音声出力も開きません。以下はテストを有効にして構成済みの Windows 環境での例です。

```powershell
$build = '.work/native-regression'
cmake --build $build --config Release --target pact_premium_preview
ctest --test-dir $build -C Release -R '^premium_' --output-on-failure
$preview = "$build/tests/Release/pact_premium_preview.exe"
& $preview .work/preview ja title '@title' cards '@cards' button:2 button:3 expect:combat ticks:120 '@fight'
& $preview .work/preview en touch large mirror boss:6 '@boss' renegotiate:2:1 right '@sanctuary'
& $preview .work/preview ja ssaa:2 seed:NEMESIS journey:run- expect:won
& $preview .work/preview ja touch size:1920x1080 battle '@desktop' size:2400x1080 '@phone' mirror '@left'
& $preview .work/preview ja touch level:0 trials:2 '@choir' trial-cards:2 '@terms' trial-win:2 '@seal'
& $preview - strict walkthrough audit wide-audit
```

## 確認できる内容

- `walkthrough` はボタン中央へのタップとゲームパッド・キーボード入力で、署名、変更のキャンセル、選択位置、再交渉、中断、再開を検証します。再開にはメモリ上のコピーを使います。
- `gallery:接頭辞` は現在の言語と操作方法で各画面をまとめて出力します。接頭辞や `@名前` には半角英数字、ハイフン、アンダースコアが使用できます。
- `audit` は日英、キーボード・パッド・タッチ、通常設定と大きな文字・左右反転・演出軽減の組み合わせを確認します。保存先の障害や破損ファイルの置き換え警告も対象です。文字の欠落や画面外表示、文字領域の重なり、ボタンの範囲と読み上げ用の名前を検査します。文字の境界が重なる場合は画像でも確認してください。
- `wide-audit` は 1920 × 1080 と 2400 × 1080 で各 768 画面を検査します。さらに両サイズ、操作ボタンが移動する境界の前後、縦横比の上限と下限の計 6 サイズで、通常と左右反転の両方を実際の出力ピクセルから操作します。計 1,548 画面の検査で警告があれば失敗します。画像が不要な場合は出力先を `-` にしてください。
- `trial-audit` は `walkthrough` の一部です。アシスト難易度のヴァンガードで 6 体 × 3 契約をすべてクリアし、18 個の印、再挑戦時の選択、遠征の途中保存・最高スコアとの分離を検査します。敗北・契約破棄時には印が付かないことも確認します。
- `trials:N` は試練のボス選択、`trial-cards:N` は契約選択、`trial-battle:N` は開戦後、`trial-win:N` と `trial-loss:N` は勝敗画面です。ゲーム本体の固定シードと現在の難易度・機体を使います。`trial-win:2:0` のように契約番号を指定できます。デモ操作で勝てなかった場合はエラーになります。
- `journey:接頭辞` はデモ用の操作と購入判断で遠征を最初から進め、遭遇したボス戦とリザルトを保存します。`boss:区画:契約` と `renegotiate:区画:契約` は確認用に途中の戦闘へ移動する近道です。再交渉の近道ではボスの耐久力も調整します。区画番号は 1〜6、契約番号は 0〜2 です。

## 出力と指定方法

第1引数が `-` の場合はファイルを作りません。`strict` は警告があれば終了コード 1 を返します。想定外の画面や不正な引数の検出時は 2 を返します。`layout` は画像を省き TSV に文字領域とボタンを保存します。TSV の `size` 列は文字の場合は描画サイズ、ボタンの場合は `button:N` に使う番号です。`mintext:18` は描画サイズが 18 を下回る場合に警告します。

`size:幅x高さ` は安全領域の寸法をゲームに渡し、その大きさの画像を出力します。論理画面は高さ 800、幅 1280〜2368 です。中央の戦闘領域は 1280 × 800 のまま、左右の余白に計器やタッチボタンを描画します。`size:2400x1080` では論理幅が 1776 になり、両側に 248 ずつ追加されます。`mirror` で左右を入れ替え、`mirror:0` で元に戻します。

TSV と `click`、`aim` は左右のパネルを含む論理座標です。`tap` は出力画像上の座標を使い、黒帯のタップを無視します。たとえば `size:2400x1080` の中央は `click:888:400` または `tap:1200:540` です。`ticks:120` と `seconds:1` はともに 1 秒間進めます。`expect:combat` や `selected:2` は画面や選択を検証します。`--help` で主な指定方法を表示できます。

通常の画像は共有の三角形データを平面表示用の投影・深度・色合成で CPU 描画したものです。Windows では PNG、その他では PPM になります。`srgb` は sRGB の描画先を模擬します。`width:1920` は現在の論理画面の縦横比を保ち、指定幅で直接描画します。`ssaa:2` または `ssaa:3` は資料向けに縦横 2 倍または 3 倍で描画して平均します。端末固有の設定項目はビルド対象に従います。実機の表示領域、OS の入力、GPU 描画は別途実機で確認してください。
