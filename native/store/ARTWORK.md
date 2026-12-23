# NEMESIS PACT　ストア掲載用アート

緑青の砦で、ヴァンガードが扇状の弾を抜けて公証人に迫る場面を描いたキービジュアルです。価格、宣伝文、受賞表示、操作説明は入れていません。日英とも同じ英字ロゴを使用します。ゲーム画面の掲載欄には、各提出版のプレイ中に撮影したスクリーンショットを別途用意してください。

## 出力先と用途

リポジトリ直下の `.artifacts/premium/StoreArt/` に次の画像を生成します。2026年12月23日に各社の公式資料で寸法と掲載条件を確認しました。

| 提出欄 | ファイル | 幅 × 高さ（px） | 形式 |
| --- | --- | ---: | --- |
| Steam Header Capsule | `steam-header.png` | 920 × 430 | RGB |
| Steam Small Capsule | `steam-small.png` | 462 × 174 | RGB |
| Steam Main Capsule | `steam-main.png` | 1232 × 706 | RGB |
| Steam Vertical Capsule | `steam-vertical.png` | 748 × 896 | RGB |
| Steam Library Capsule | `steam-library-capsule.png` | 600 × 900 | RGB |
| Steam Library Hero | `steam-library-hero.png` | 3840 × 1240 | RGB |
| Steam Library Logo | `steam-library-logo.png` | 1280 × 640 | RGBA |
| Steam App Icon | `steam-app.jpg` | 184 × 184 | JPEG |
| Steam Shortcut Icon | `steam-shortcut.png` | 512 × 512 | RGBA |
| Google Play アイコン | `google-play-icon.png` | 512 × 512 | RGBA |
| iOS アプリのアイコン原稿 | `apple-app-icon.png` | 1024 × 1024 | RGB |
| Google Play Feature graphic | `google-play-feature.png` | 1024 × 500 | RGB |

- [Steam ストア画像の規格](https://partner.steamgames.com/doc/store/assets/standard)に合わせて、小カプセルでは題字の占有率を大きくしました。最小の掲載サイズは 120 × 45 です。
- [Steam ライブラリ画像の規格](https://partner.steamgames.com/doc/store/assets/libraryassets)に合わせて、Hero は文字なし、Logo は背景透過の別画像です。Hero 中央の 860 × 380 の範囲に公証人の宝石を収めています。Steamworks のプレビューではロゴの左下配置を推奨します。任意の Library Header は `steam-header.png` を兼用できます。
- [Google Play のプレビュー素材の規格](https://support.google.com/googleplay/android-developer/answer/9866151?hl=ja)に合わせて、フィーチャーグラフィックはアルファチャンネルのない 24 ビット PNG です。題名と宝石を外周から離し、中央に余白を設けました。
- [Steam の一覧とショートカット](https://partner.steamgames.com/doc/store/assets/community)用に、一覧では中央の紋章を11％拡大し、ショートカットでは全体を収めました。Windows のEXEに埋め込んだアイコンは別途 `native/packaging/AppIcon.ico` です。
- [Google Play アイコンの規格](https://developer.android.com/distribute/google-play/resources/icon-design-specifications)に沿い、隅まで塗ったsRGBの32ビットPNGで、角丸と外周の影は付けていません。端末に表示されるランチャー用の前景・背景・単色レイヤーはAndroid版に同梱しています。
- Apple向けの原稿はXcodeの `AppIcon.appiconset` と同じ画像です。提出時には、ビルドに含まれるアイコンを確認してください。

## 画像だけを取り出す

確認ページの「ストア掲載用の画像」で12点の構図・寸法を比較し、個別に開けます。`Packages/NEMESIS-PACT-1.4.0-StoreArt.zip` は上の12点に、Windows版とAndroid版の画面を日英各8枚ずつ加えた計44枚です。画像だけを収録し、後半のボスは第5区画までに留めました。

`Screenshots/Windows` の先頭4枚は聖歌隊の予告、公証人のレーザー予告、リヴァイアサンの光線、プリズム果樹園での編隊戦です。続いて聖域の移動、君主、機体強化、織り手の順です。`Screenshots/Android` は下記のGoogle Play向けと同じ順です。掲載前に提出するビルドとの一致を確認してください。

## ゲーム画面の候補

ローカル確認用の一式では、掲載用のキービジュアルとゲームの画面を別のフォルダーに収録しています。日本語は `ja`、英語は `en` です。いずれもスクリーンショットは横 1,920 × 縦 1,080 ピクセルです。

- **Windows**　`Gallery` は[ゲーム画面の出力ツール](../tests/preview/README.md)で、ゲームのデータと描画処理から収録した各言語42枚です。初戦、聖域の移動、ボス戦、結果、格納庫を含みます。自動操縦や指定状態からの撮影を含むので、公開候補は配布ビルドでも同じ画面になることを確認してください。
- **Android**　`GooglePlay` は通常版のAABから作った検証署名の分割APKをAPI 36のエミュレーターで起動し、画面全体をPNGで保存した各言語8枚です。タッチ用のボタンと余白を含めて撮影しました。先頭の4枚は公証人の扇状弾 `notary.png`、聖歌隊と聖域 `combat.png`、リヴァイアサンの光線 `leviathan.png`、織り手の螺旋弾 `weaver.png`。続いて契約選択、ボス選択、出撃準備、サウンドルームの4枚を用意しました。実機での切り欠きと配置の最終確認は別に行います。
- **iOS**　Xcodeで同じ版をビルドし、提出先の表示サイズに合うiPhone・iPadで撮影します。この一式にはiOSのキャプチャーを含めていません。

`Media` の[映像2種](../tests/reel/README.md)のうち、`Preview` は結末を伏せた約33秒の紹介映像です。`Gameplay` は約49秒で、最終ボスとクリア画面を含みます。いずれも自動操縦によるWindows版の映像です。

## Windows での再生成

リポジトリ直下から実行します。既に `PACT_BUILD_TESTS=ON` で構成済みの場合は、最初の行を省略できます。

```powershell
cmake -S native -B .work/native-regression -DPACT_BUILD_TESTS=ON
cmake --build .work/native-regression --config Release --target pact_store_art --parallel 3
.\.work\native-regression\tests\Release\pact_store_art.exe --out .artifacts\premium\StoreArt
.\.work\native-regression\tests\Release\pact_store_art.exe --proofs .work\store-art
```

`--out` は同名の8枚を更新します。`--proofs` は小カプセルの読みやすさを確認するため、同じ構図を 120 × 45 と 184 × 69 に直接描画します。Steam が実際に縮小した結果は、提出時に Steamworks で確認してください。どちらのコマンドもローカルに保存するだけです。

### アイコンの書き出し

Node.js 22.2以降とPlaywrightを用意し、任意のインストール済みChromiumを使う場合は実行ファイルのフルパスを `PACT_CHROMIUM` に設定します。Playwrightが既定で選ぶブラウザーを使う場合は指定不要です。

```powershell
node native/scripts/export-store-icons.cjs
```

[書き出し用スクリプト](../scripts/export-store-icons.cjs)はオフラインで[背景と公証人のSVG](../ios/Artwork)を描き、Google Play用1枚とSteam用2枚を生成します。最後に [確認用一式の生成](../README.md)で `--complete` を実行すると、iOSのアイコンを追加し、12枚の大きさと形式を検査して画像用ZIPも作成します。

## 制作素材

[描画ツール](../tests/store_art.cpp)がゲームの[タイトルシーンと立体モデル](../game/art.cpp)、[塔と光源](../game/arena_scenery.h)、[敵弾](../game/arena_effects.h)を読み込み、掲載枠ごとに構図を組み直します。ロゴにはゲーム同梱の [Instrument Serif](../game/fonts/InstrumentSerif-OFL.txt) の輪郭を利用しています。[CPU 描画](../tests/store_art_raster.h)と Windows Imaging Component を使うため、書体の追加インストールや GPU は不要です。
