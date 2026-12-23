# NEMESIS PACT 1.4.0 の Android 版

Google Play 向けの通常版は、横画面で遊ぶオフラインゲームです。日本での通常価格は500円を目標とし、購入時の表示額は Play Console で確認します。ゲーム内に課金処理はありません。

| 項目 | 通常版 `flat` | 動作確認用 `xr` |
| --- | --- | --- |
| パッケージ名 | `net.nemesispact.nativegame` | `net.nemesispact.nativegame.xr` |
| バージョン名 / コード | 1.4.0 / 10400 | 1.3.0-xr.3 / 3 |
| 最小 / 対象 API | 26 / 36 | 26 / 34 |
| 操作 | タッチ、ゲームパッド、キーボード | OpenXR |
| 権限 | なし | OpenXR と任意の視線入力 |

両版とも Vulkan 1.0 以上を使い、arm64-v8a と x86_64 を収録します。通常版では共有レンダラーの OpenXR ローダーを同梱しますが、XR ランタイムの照会や権限要求は行いません。セーブはアプリ専用のファイル領域に保存し、OS のバックアップと端末間転送の対象から外しています。アプリ削除時にセーブも消えます。

通常版は左右の親指で同時に操作できるように `sensorLandscape` を指定しています。縦長のウィンドウで余白が生じる可能性があるため、Android Lint が `DiscouragedApi` を報告します。大画面やマルチウィンドウでは、余白と操作位置を実機で確認してください。

## Windows でのビルド

プロジェクト直下から PowerShell で実行します。初回に依存関係を取得するときは `-Offline` を外してください。

```powershell
.\native\scripts\build-android.ps1 -Offline -Lint
```

- JDK 17、Python 3、Android SDK Platform 36、Build Tools 36.0.0、NDK 30.0.16248370、CMake 3.22.1、[bundletool](https://developer.android.com/tools/bundletool?hl=ja) が必要です。検証には bundletool 1.17.2 を使用しました。
- `JAVA_HOME` と `ANDROID_HOME` は各ツールのインストール先、`BUNDLETOOL_JAR` は `bundletool-all-*.jar` のパスです。JDK と JAR は Unity Hub の Android 開発環境からも検出します。JAR は `-BundletoolJar` でも指定できます。
- `-IncludeXR` は別アプリの XR 試験版を追加します。両版のビルド確認だけに使う場合は `-OutputDirectory .work/native-android/test-distribution` を併用してください。

### 出力

既定の保存先は `.artifacts/premium/Android/` です。署名の種類を切り替えた後は、対応する検証記録に載ったファイルとハッシュを確認してください。

| ファイル | 用途 |
| --- | --- |
| `NEMESIS-PACT-flat.apk` | AAB から生成した試験署名付きの端末確認用 APK。リリース版と同じゲーム本体を含みます。 |
| `NEMESIS-PACT-flat-release-unsigned.aab` | アップロード鍵で署名する前の Google Play 用バンドル。 |
| `NEMESIS-PACT-flat-release-unsigned.apk` | ビルドと内容の照合用。署名を付けるまでインストールできません。 |
| `android-unsigned-verification.json` | バージョン、署名状態、権限、ABI、16 KB 対応、SHA-256 の検証記録。 |

試験署名には初回に `.work/native-android/test-only.p12` を作成して使います。同じアプリでも証明書が違うと更新インストールはできません。過去のプレイ記録がある端末では、削除せずに別端末か新しいテスト環境で確認してください。

## ビルド時の検査

[検証スクリプト](scripts/verify-android.py) が bundletool で AAB の構造・マニフェストを確認します。ネイティブのシンボル表、ライセンス、両 ABI の全共有ライブラリ、APK の署名状態を検査し、通常版の AAB と APK 間でライブラリと `classes.dex` の SHA-256 を照合します。

ビルド中に Java と C++ の変更が前後すると、両方のコンパイルは成功しても起動時に呼び出せないメソッドが残ることがあります。配布物の DEX と両 ABI のネイティブライブラリに、[Android ホスト](android/main.cpp) が必要とする JNI メソッド名と型が含まれることも確認します。

[16 KB ページの確認方法](https://developer.android.com/guide/practices/page-sizes?hl=ja) に沿って、AAB の `PAGE_ALIGNMENT_16K`、各 APK の `zipalign -c -P 16 4`、ELF の LOAD セグメントと読み取り専用領域の境界を検査します。これで確認できるのは配布物の構造です。16 KB ページの実機で起動と連続プレイも確認してください。

## 提出用の署名

通常のビルドは提出用の鍵を使いません。製品版パッケージ名の登録状況と署名者を確かめ、[Play アプリ署名](https://developer.android.com/studio/publish/app-signing?hl=ja) に対応するアップロード鍵が使える環境で次を実行します。

```powershell
.\native\scripts\build-android.ps1 -SignRelease -Lint -OutputDirectory .artifacts/premium/Android-signed
```

シークレット管理環境から `PACT_UPLOAD_KEYSTORE`（リポジトリ外の鍵ファイルの絶対パス）、`PACT_UPLOAD_KEY_ALIAS`、`PACT_UPLOAD_STORE_PASSWORD`、`PACT_UPLOAD_KEY_PASSWORD` をプロセス環境に渡します。鍵やパスワードはソースやコマンドラインに書き込みません。

署名指定で必須情報が足りない場合はビルドを中止します。署名に成功した場合は `NEMESIS-PACT-flat-release-signed.aab`、同名の APK と `android-signed-verification.json` が出力されます。スクリプトはインストール、アップロード、審査申請、公開を行いません。

## 通常版の端末検証

[今回の検証記録](VALIDATION.md)と[実機用の記録票](store/PLAYTEST.md)を参照してください。通常版ではVulkanの描画を専用スレッドに分けています。描画の待機が長引いた場合も、ゲーム進行を管理する側でAndroidのライフサイクル通知や入力を受け付けます。ウィンドウの破棄は描画の終了を待ちます。画面の回転やロックを繰り返す試験も行ってください。

1. 検証専用の端末を指定します。通常の検証用APKで契約を選んで遠征を開始し、ホームから戻ると一時停止になり、プロセス終了後は戦闘開始時点から再開できることを確かめます。設定値の維持と端末の戻る操作も確認します。
2. 同じAABに対して、bundletool の `get-device-spec` と `build-apks --device-spec` を使い、検証用APKと同じテスト鍵を指定して分割APKを生成します。同じアプリIDに上書きし、`pm path` の全パスを端末側でハッシュ計算して、手元のファイルと一つずつ照合します。遠征データが残っていることを確認し、一時停止と復帰の試験を繰り返します。
3. 各テスト時刻、PID、`dumpsys activity exit-info` の終了理由を対応付けます。強制終了と更新は、応答なしやクラッシュと分けて記録します。音声経路と出力の有無も分けて確認します。
4. 実機での連続試験では、機内モードと通常の着信・通知がある状況の両方で、スピーカーとヘッドホンの切替、再交渉の音量変化、レーザーの予告音を確認します。
5. 戦闘中にイヤホンを外したときは一時停止が維持され、操作するまでスピーカー出力に変わらないことを確認します。消音に設定した場合は、別アプリの音楽が中断されないことも確認します。通話などで音声フォーカスを失った後、端末の音が戻っても戦闘再開には「再開」の操作が必要です。
6. 横画面で両手の同時操作を行うため、通常版は `sensorLandscape` を指定しています。Lintの `DiscouragedApi` 警告が出る箇所です。大画面端末、分割表示、折りたたみ端末で両端の操作範囲と余白を確認します。

### プレイ中の表示間隔を測る

USBデバッグを許可した検証端末で通常版を横画面にし、端末のシリアルを `ANDROID_SERIAL` 環境変数に設定しておきます。次のスクリプトはゲームをインストールしたり操作したりせず、前面で動いている本作の表示時刻を収集します。出力には新しいフォルダーを指定します。

```powershell
python -B native/tests/android_frame_history.py
python native/scripts/measure-android.py --serial $env:ANDROID_SERIAL --seconds 1200 --out .work/phone-01
```

- adbの場所を検出できない環境では `--adb` で実行ファイルの場所を追加指定します。通常版のアクティビティに対応するサーフェスを1つ特定できる場合に使えます。デバッグ機能が制限される端末は別の計測手段が必要です。
- 自動操縦を使う場合は「遠征と訓練」→「遠征デモ」を開始してから計測します。結果画面に到達したら「フルキャンペーン」から次のデモを開始できます。操作中やメニューの時間も集計に入るので、計測中に行った操作を記録してください。手動プレイ、実機とエミュレーターの記録は別々に残します。
- `polls.csv` は取得単位ごとの経過秒数、有効な区間数、履歴がつながらなかった累積回数、最長の表示間隔です。`summary.json` は取得できた区間の集計です。[AndroidのFrameTracker](https://android.googlesource.com/platform/frameworks/native/+/refs/heads/main/services/surfaceflinger/FrameTracker.cpp)の表示時刻を使い、未確定値や前回との重複を除外します。平均fpsは有効区間数をその合計秒数で割った値です。入力から画面に反映されるまでの遅延や、画面上でユーザーが感じる滑らかさは別途確認します。
- `missing_overlaps` が0以外なら途中の履歴を取りこぼしています。欠けた境目をつなげずに集計したうえで異常終了します。例として `--poll 0.5` を指定し、取得間隔を短くして再測定します。プロセスや画面の切り替え、表示時刻が10秒以上更新されなかった場合も検査を中断します。

## 発売前の確認

1. 画面の切り欠きがあるスマートフォンとタブレットで横向きを左右に切り替えます。両端のボタン、文字、タッチ位置が重なったりずれたりしないことを確認します。
2. 機内モードで起動し、契約、署名、戦闘、再交渉、敗北、再挑戦まで進めます。移動と防御を同時に押し、戻るジェスチャー、通知からの復帰、コントローラーの切断時に入力が残らないか確認します。
3. 遠征中に保存した区切りから再起動後に再開し、設定、進行、最高得点が期待どおりに残ることを確認します。日本語と英語で文字や読み上げの内容も確認します。
4. [アプリの価格設定](https://support.google.com/googleplay/android-developer/answer/6334373?hl=ja) で初回公開前に有料・日本配信・購入者向けの表示額を確認します。無料公開後に同じパッケージ名で有料へ切り替えることはできません。
5. 公開用プライバシーポリシーの URL とゲーム内案内を用意し、[データ セーフティ](https://support.google.com/googleplay/android-developer/answer/10787469?hl=ja) と[審査用の申告](https://support.google.com/googleplay/android-developer/answer/9859455?hl=ja) を実際の SDK、権限、動作に照らして確認します。
6. [リリース準備](https://support.google.com/googleplay/android-developer/answer/9859348?hl=ja) では、アカウントに適用されるテスト要件、最新の対象 API 要件、バージョンコードの重複、対応端末、掲載画像と実際の機能の一致を確認します。テスト配信では Play からインストールした版でも上記の動作を確かめてください。
