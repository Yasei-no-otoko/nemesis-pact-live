# NEMESIS PACT　iPhone・iPad 版

バージョン 1.4.0、初期ビルド番号 1。対象は iOS / iPadOS 16 以降、Metal 対応端末です。日本語と英語に対応します。日本での買い切り価格 500 円は App Store Connect で設定します。アプリに価格表示やゲーム内課金はありません。

## 動作確認の範囲

Windows で Swift と共通 C++ をリンクし、9 種類の画面条件、横長画面の左右の操作、二本指とコントローラーの模擬入力、一時停止、設定、保存と再開を確認しました。設定ファイルが途中で切れた場合の予備コピーからの復旧と、次の変更時の再保存も確認しました。

契約試練は全 6 ボス × 各 3 枚の契約で選択・署名・戦闘開始を確認しました。試練と訓練の前後で、進行中の遠征の保存ファイルと予備コピーはどちらも同じ内容でした。

サウンドルームでは全 17 曲、ボス 6 曲それぞれの 4 種類の編曲、効果音 17 種を切り替え、アプリ中断後にも設定から一時停止画面へ戻れることを確認しました。Windows の検査ではゲームを消音にして操作と画面状態を検証しています。

端末による音声や描画の違いは、このテストでは再現できません。Xcode によるコンパイル、Simulator の UI テスト、実機での表示・音声・操作、配布署名とストア審査が残っています。

## Mac でビルドする

`native/ios` を含むソース一式を使用します。ゲーム進行、描画用の三角形、音楽と効果音は隣の `../game` と `../audio` を直接コンパイルします。共通ヘッダーの `../flat_input.h`、`../flat_viewport.h`、`../pact_vertex.h`、`../render/pact_present.h` も必要です。Xcode のプロジェクトと共有スキームはともに `NemesisPact` です。ビルドに外部パッケージは不要です。

配布作業には Xcode 27 と iOS 27 SDK を推奨します。[Apple の提出案内](https://developer.apple.com/app-store/submitting/)で提出時点の要件を確認してください。検査には Python 3 と Xcode 付属のツールを使います。Simulator テストには iOS 16 以降のランタイムが必要です。

```bash
cd native/ios
bash scripts/ios.sh check
bash scripts/ios.sh simulator
bash scripts/ios.sh test
bash scripts/ios.sh device
```

| コマンド | 何を確認するか |
| --- | --- |
| `check` | 共有スキーム、ビルド対象、C++ の参照ファイル、アイコン、設定、権限、プライバシー宣言、描画のソース上の整合性 |
| `simulator` | Simulator 向けの Debug ビルド |
| `test` | 利用できる iPhone と iPad 各 1 台で言語切替、左右回転、設定保存、契約試練と訓練、戦闘中断と遠征再開。結果と画面画像は `.build/*.xcresult` に保存 |
| `device` | 実機向け Release の署名なしビルド。arm64、Metal ライブラリー、アイコン、フォントの利用許諾、プライバシー宣言の同梱を確認 |

テスト端末の指定には `SIMULATOR_UDID` を使えます。UI テストは Debug の Simulator でのみ、テストごとに一時ディレクトリを割り当てます。Xcode から直接試す場合は `NemesisPact.xcodeproj` を開き、実行先を選択してください。

テスト結果を Xcode で開くと、日英それぞれのタイトル、試練一覧、契約カード、ボス戦、訓練を添付画像で確認できます。添付名は `ja-01-title` から `ja-05-training` と `en-01-title` から `en-05-training` です。これらはテストを実行した Simulator の画面です。ストアに使う場合は、画面サイズ、端末の向き、表示内容を改めて確認してください。

## 署名とローカル書き出し

`net.nemesispact.nativegame` は開発用の仮 ID です。配布には所有者が登録した Bundle ID、Apple の Team ID、Mac 側で使用できる署名証明書とプロビジョニングプロファイルを使います。プロジェクトにチームや秘密鍵を埋め込んでいません。

次の環境変数を設定してからビルドします。

| 変数 | 用途 |
| --- | --- |
| `DEVELOPMENT_TEAM` | 登録済みの署名チーム |
| `PRODUCT_BUNDLE_IDENTIFIER` | 登録済みの Bundle ID |
| `CURRENT_PROJECT_VERSION` | 必要に応じて変更するビルド番号。初期値は 1 |
| `PACT_PRIVACY_POLICY_URL` | 公開済みのプライバシーポリシーの HTTPS URL。ローカルの動作確認では空欄も可。空欄ではアプリ内の説明のみ表示 |

[Apple の審査ガイドライン 5.1.1(i)](https://developer.apple.com/app-store/review/guidelines/#data-collection-and-storage) に沿って、提出用のビルドには公開 URL を設定し、App Store Connect にも登録します。下の `--require-policy` は、リンク設定の欠落や例示用ドメインを検出します。審査前に、実機の「設定」から「プライバシーと制作情報」を開き、公開ページを実際に読めることも確認してください。

```bash
python3 scripts/check_app.py settings --require-policy
bash scripts/ios.sh archive
# 表示された .xcarchive のパスを次の引数に使う
bash scripts/ios.sh export "$ARCHIVE_PATH"
# 表示された .ipa のパスを指定して、完成したアプリ内の設定を検査する
python3 scripts/check_app.py ipa "$IPA_PATH" --require-policy
```

`archive` は署名付きアーカイブを `.build` に作成し、署名、チーム、ID、バージョン、デバッグシンボルを確認します。`export` は指定のアーカイブから App Store 向け IPA をローカルに書き出し、配布証明書、デバッグ権限の除去、同梱物を検査します。プロファイルが含まれる場合には期限と対象も検査します。Apple へのアップロードや公開処理は行いません。配布前に [Xcode の配布手順](https://developer.apple.com/documentation/xcode/distributing-your-app-for-beta-testing-and-releases)に沿って Organizer での検証と TestFlight 実機確認を行います。

## 実機での確認項目

1. **最初の出撃**　機内モードで起動し、初めての交渉から契約を選択。移動しながら反対の親指でパリィ、ダッシュ、ノヴァを使用。左右の手を入れ替えて再確認します。
2. **画面**　iPhone は左右の横向き、iPad は縦横とウィンドウ変更を確認。カメラ部やホームインジケーターの内側で全操作が届き、リサイズ中に戦闘が止まることを確認します。広い端末ではゲームパッドの使用後、画面下のボタンを直接タップし、最初のタップで技が出てから画面端のタッチ用配置に戻ることを確認します。
3. **中断**　戦闘中にホームへ戻る、通話を受ける、イヤホンを外す、操作中のコントローラーを切断する。復帰後にポーズが維持され、押しっぱなしの入力や古い効果音が残らないことを確認します。
   - 通話の終了通知が届かない場合にも、前面のポーズ画面を操作できることを確認します。一度ホームに戻ってからアプリを開き、再開ボタンで音声を再試行します。
   - サウンドルームで再生中にイヤホンを外します。ボタンのタップ、VoiceOver の決定、コントローラーの A またはメニューの新しい押下まで、スピーカーから自動で再生されないことを確認します。音声をオフにして同じ手順を試し、設定が変わらないことも確認します。
4. **音声**　BGM と効果音を個別に変更し、消音スイッチ、Bluetooth、別アプリの再生中も試します。サウンドルームではボス曲の各段階と再交渉を切り替え、BGM を切ってレーザー予告と発射音を聞き分けます。セッションは再生用の `.ambient`、出力は RemoteIO です。マイクは使いません。
5. **アクセシビリティ**　日英のメニューと戦闘操作を VoiceOver で移動・決定し、選択中のボスや契約が読み上げられることを確認。二本指のスクラブで「戻る」を実行。大きい文字と演出軽減も確認します。敵位置や弾道の音声案内は未対応です。
6. **保存**　遠征で署名し、ポーズから保存してタイトルに戻ります。終了後に再起動し、保存済みの区切りから再開。契約試練で印を獲得し、次回起動後も印が残り、訓練やデモを含めて遠征の途中保存が変わらないことを確認します。
7. **負荷**　敵弾と演出が重なる場面を実機で継続し、処理落ち、温度、音切れ、消費メモリーを Instruments で確認します。描画目標は毎秒 60 フレームです。OS が高温を通知したときは描画解像度を落として毎秒 30 フレームに抑えます。

## 実装とデータ

- `Application.swift` がシーンと音声の中断・復帰を管理します。`GameSurface.swift` がタッチ、ゲームパッドと VoiceOver を処理します。初回の言語はアプリの優先言語、その後はゲーム内の選択を優先します。
- 音声セッションの有効化に失敗しても、描画と操作を続けます。再試行は直前の失敗から 0.5 秒、1.5 秒、4 秒後の 3 回までです。その後はプレイヤーのボタン操作を待ちます。割り込みや出力機器の切断、画面の非アクティブ化で古い再試行を無効にします。音声の復旧で戦闘は自動再開しません。
- `GameSession.swift` は安全領域から幅 1280〜2368・高さ 800 の論理画面を作ります。入力と読み上げの座標はこの幅に従います。共通描画側は頂点を 1280 × 800 に変換済みなので、Metal の投影は固定です。深度、色変換、画面上の高さによる位置補正を共通描画と揃えています。
- `Library/Application Support/NemesisPact` に設定と遠征の途中保存を記録します。ゲーム内にアカウント、広告、計測 SDK、独自の同期サービスはありません。OS のバックアップ設定は別に適用されます。
- 設定の「プライバシーと制作情報」はオフラインで読めます。URL 設定時のみ、本人の操作に応じてリンクを OS に渡します。`PrivacyInfo.xcprivacy` はアプリ内のファイル情報と経過時間計測に関する宣言です。提出時には [Apple の API 使用理由](https://developer.apple.com/documentation/bundleresources/app-privacy-configuration/nsprivacyaccessedapitypes/nsprivacyaccessedapitypereasons)と Xcode の Privacy Report を確認し、ストア側のプライバシー情報と公開 URL を登録してください。
- `Artwork` の SVG 2 枚がアイコン原画です。配布用は 1024 × 1024 の不透明 RGB PNG です。原画変更時のみ Playwright と Chromium を用意して `node Artwork/render-icon.cjs` で再生成します。

## Windows で再現できる検査

PowerShell 7、Python 3、Swift for Windows 6.2 系、clang-cl、Visual Studio の C++ ビルドツールを使用します。リポジトリのルートで次を実行します。

```powershell
.\native\ios\scripts\check-host.ps1
```

スクリプトがプロジェクト構成と Swift 構文を検査し、実際の `GameSession.swift`、`PactBridge.cpp`、共通 C++ コードで `Tests/BridgeSmoke.swift` を実行します。一時保存先と無音設定を使い、実際のセーブには触れません。この検査に UIKit、Metal、RemoteIO と配布署名は含まれません。
