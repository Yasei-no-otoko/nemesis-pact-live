# NEMESIS PACT 1.4.0　ストア原稿と公開判定

**公開保留 / Release pending**　日本向けに各ストアで通常価格500円の買い切りを想定しています。価格は未設定で、製品署名、ストア審査、公開も未実施です。対象は Windows 通常版、iOS 版、Android の `flat` 版です。Web 版や XR 版の機能は掲載対象に含めません。

These are drafts for a one-time purchase targeting ¥500 in Japan. Store prices, production signing, review and release are pending. This package covers the standard Windows, iOS and Android game.

| 用途 | 日本語 | English |
| --- | --- | --- |
| ストア別掲載文 | [Steam・App Store・Google Play](ja/STORE.md) | [Store copy](en/STORE.md) |
| プレイヤー向け | [最初の一戦と操作表](ja/QUICKSTART.md) | [Quick start](en/QUICKSTART.md) |
| 審査担当者向け | [操作と進行の手順](ja/REVIEW.md) | [Review notes](en/REVIEW.md) |
| 公開前に要補完 | [プライバシーポリシー案](ja/PRIVACY.md) | [Draft privacy policy](en/PRIVACY.md) |

[ストア掲載用アート](ARTWORK.md)・[Steam 通常版の配信準備](../STEAM_RELEASE.md)・[初見5人と実機20分の検証票](PLAYTEST.md)

## 掲載欄の確認 / Copy checks

2026年12月23日作成。各欄の本文を改行 LF、UTF-8 で計測しています。最終原稿は各管理画面で再確認します。

| 欄 | 日本語 | English | 公式資料 |
| --- | --- | --- | --- |
| Steam 短い説明・このゲームについて | 96字・729字 | 188 / 1,883 chars | [短い説明は改行や装飾を含めず、ゲームの特徴を簡潔に](https://partner.steamgames.com/doc/store/page/description) |
| App Store 名前・サブタイトル | 12字・20字 | 12 / 29 chars | [各30字以内](https://developer.apple.com/help/app-store-connect/reference/app-information/app-information/) |
| プロモーション・概要・キーワード | 85字・651字・88バイト | 159 chars / 1,601 chars / 74 bytes | [170字・4,000字・100バイト以内](https://developer.apple.com/help/app-store-connect/reference/app-information/platform-version-information/) |
| App Store 審査メモ | 3,877バイト | 3,464 bytes | [4,000バイト以内](https://developer.apple.com/help/app-store-connect/reference/app-information/platform-version-information/) |
| Google Play 名前・簡単な説明・詳しい説明 | 12字・53字・674字 | 12 / 74 / 1,571 chars | [30字・80字・4,000字以内](https://support.google.com/googleplay/android-developer/answer/9859152?hl=en) |

編集後はリポジトリ直下で `python native/store/check_copy.py` を実行すると、日英の文字数を再計測できます。`--final-copy` を付けると、プライバシー原稿に未記入欄が残る場合も検出します。公開可否の判定と外部送信は行いません。

Run `python native/store/check_copy.py` to recheck field limits offline. Use `--final-copy` to flag unfinished privacy drafts as errors.

## 公開判定表 / Release checklist

空欄は製品ビルドでの確認待ちです。テスト記録にはビルド番号、端末とOS、日付、確認者、結果、証跡の場所を残します。提出直前に公式手順と各アカウントの管理画面を再確認します。

| 確認 | 日本語 | English |
| --- | --- | --- |
| □ | **Steam**　[販売パッケージに日本円の価格](https://partner.steamgames.com/doc/store/pricing)を設定し、購入画面の通常価格が500円になることを確認。 | Confirm the paid Steam package shows ¥500 in Japan. |
| □ | **App Store**　[有料契約と価格設定](https://developer.apple.com/help/app-store-connect/manage-app-pricing/set-a-price/)を確認。日本で500円と表示される価格点と配信地域を確認。 | Verify the Paid Apps Agreement, availability and the Japanese ¥500 price point. |
| □ | **Google Play**　製品パッケージの公開歴を確認し、最初から有料で日本の販売価格を500円に設定。無料公開後は[同じパッケージ名で有料に変更できません](https://support.google.com/googleplay/android-developer/answer/6334373?hl=en)。 | Check the package history. Start paid and verify ¥500 in Japan before release. |
| □ | **プライバシー**　運営者・窓口・適用日・サイトと問い合わせの取扱いを確定。角括弧や下書き注記を除いて、ログイン不要の公開ページを用意。[Apple のポリシーリンク](https://developer.apple.com/app-store/review/guidelines/#privacy)と [Google Play の URL とゲーム内表示](https://support.google.com/googleplay/android-developer/answer/10144311?hl=en)を確認。 | Finalize identity, contact, date and actual website and support practices. Remove draft text. Test public access and the in-game privacy page and links. |
| □ | **申告**　最終版の権限・SDK・通信・バックアップ・削除を点検し、[App Privacy](https://developer.apple.com/app-store/app-privacy-details/) と [データ セーフティ](https://support.google.com/googleplay/android-developer/answer/10787469?hl=en)を照合。年齢区分とコンテンツの質問に実態どおり回答。 | Audit final permissions, SDKs, network traffic, backups and deletion. Match disclosures and ratings to the shipped build. |
| □ | **権利と素材**　書体・音楽・効果音・画像・ライブラリの利用条件と同梱表示を点検。[Steam のコンテンツ調査](https://partner.steamgames.com/doc/gettingstarted/contentsurvey)で、制作時と実行時の生成 AI 利用の有無を区別して申告。 | Verify rights and credits for shipped assets and dependencies. Review AI use in player-facing content and at runtime. |
| □ | **実機**　Windows でキーボード・マウス、対象のパッド、全画面、Steam からの起動を確認。iOS・Android で左右の横向き、画面切り欠き、画面下と側面の両レイアウト、左右の移動設定、同時タッチ、中断・復帰、音声出力先の変更を確認。 | Test Windows launch and controls through Steam. On mobile, check both landscape orientations, cutouts, bottom and side buttons, both steering hands, multitouch, interruptions and audio routing. |
| □ | **人による通しプレイ**　[検証票](PLAYTEST.md)に初見で理解できた契約条件、パリィとダッシュの使い分け、再交渉の選択を記録。日英で確認し、遠征の完走と各実機での連続20分の計測も実施。 | Record first-time players’ pact choices, parries, laser dodges and renegotiations in both languages. Complete an Expedition and measure 20 minutes of continuous play per device. |
| □ | **サウンドルーム**　「設定」から入り、全17曲と17種類の効果音を確認。公証人の05「Final Clause」で第1〜3段階と再交渉を聴き比べ、BGMを切って予告音と発射音を確認。 | Open Settings → Sound room. Check all 17 tracks and 17 effects. Compare the three boss phases and Parley on 05 Final Clause. Turn BGM off and compare Laser warning with Laser fire. |
| □ | **契約試練**　全6体を最初から選択可能。各3契約で破棄せず勝つと、再交渉後でも最初の契約に印が付く。最高クリア難易度が再起動後も残り、低い難易度での勝利や契約破棄で下がらない。遠征の記録と途中保存は変わらない。 | Check all 18 combinations of boss and opening pact. Verify a renegotiated win counts, a broken pact earns nothing and the highest cleared difficulty persists. Expedition records and checkpoints must stay intact. |
| □ | **再開と削除**　経路報酬・遺物購入・修理の直後とボス戦中に再起動。二重報酬がなく、戦闘は開始時点から再開。勝敗・「出撃を終了」・上書き時の保存と、[iOS](https://support.apple.com/en-us/108429)・[Android](https://support.google.com/android/answer/7431795?hl=en)・Windows の削除案内を確認。 | Restart after rewards, purchases, repairs and during boss fights. Check for duplicate rewards. Verify save handling after victory, defeat, abandonment, replacement and local data removal. |
| □ | **掲載画像**　各提出版で初戦の反射、契約3択、ボスの再交渉、機体強化、別区画の戦闘を日英で撮影。[Apple](https://developer.apple.com/app-store/review/guidelines/#accurate-metadata) と [Google Play](https://support.google.com/googleplay/android-developer/answer/9866151?hl=en) の対象端末・画像要件を照合。 | Capture gameplay in each language on the target builds. Show the parry, pact choices, boss parley, refit and another sector. |
| □ | **配信物と審査**　[Steam の掲載ページとビルド](https://partner.steamgames.com/doc/store/review_process)、[Apple の提出ビルド](https://developer.apple.com/help/app-store-connect/manage-submissions-to-app-review/submit-an-app/)、[Google Play の製品署名](https://support.google.com/googleplay/android-developer/answer/9842756?hl=en)を個別に確認。対象のテスト要件、審査結果と公開可否を記録。 | Verify the Steam page and build, signed iOS archive and Android release bundle. Record testing eligibility, review outcomes and the release decision per store. |

## 実装と照合する場所 / Source checks

- [契約と進行](../game/simulation.cpp)・[戦闘](../game/simulation_combat.cpp)・[入力](../flat_input.h)・[画面表示](../game/flight_ui.inl)
- [区画ごとの風景](../game/arena_scenery.h)・[戦闘曲の切り替え](../audio/audio.cpp)・[編曲と効果音](../audio/mixer.cpp)・[サウンドルーム](../game/sound_room.inl)
- [画面遷移](../game/pact_game.cpp)・[設定、スコア、試練の印](../game/pilot_profile.cpp)・[遠征の保存](../game/checkpoint.cpp)・[Android 版の提出準備](../ANDROID_RELEASE.md)・[iOS 版の提出準備](../ios/README.md)・[iOS のポリシーURL設定](../ios/NemesisPact/Info.plist)

iOS の `PACT_PRIVACY_POLICY_URL` には確認済みの HTTPS アドレスを指定します。プレビュー画像、シミュレーション、自動テストは検証資料です。実機でのプレイ、ストアからの購入・インストール、各社の審査結果はそれぞれ別に記録します。
