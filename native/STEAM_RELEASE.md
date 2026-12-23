# NEMESIS PACT　Steam 通常版の配布準備

日本向けに **500円の買い切り** を想定した Windows x64 版です。ゲーム本体、日英の操作案内、依存ライブラリと書体のライセンスをローカルにまとめます。Steamworks の価格設定、Steam クライアントからの起動、SteamPipe の実行、審査、公開は未実施です。

## ローカルで準備する

Windows PowerShell 5.1 または PowerShell 7 でリポジトリ直下から実行します。ビルド済みの Windows フォルダーがある場合は2行目だけで進められます。

```powershell
.\native\scripts\build-windows.ps1 -OutputDirectory .artifacts/premium/Windows
.\native\scripts\stage-steam.ps1
```

[ビルド](scripts/build-windows.ps1)では、初回の CMake 構成時に固定バージョンの依存関係を取得します。[配布準備](scripts/stage-steam.ps1)はローカルファイルだけを読み書きします。Steam クライアント、Steamworks SDK、ログイン情報は不要です。

| `.artifacts/premium/Steam/` の中身 | 用途 |
| --- | --- |
| `content/NEMESIS-PACT.exe` | Windows x64 通常版。標準の起動引数は空欄。 |
| `content/QUICKSTART-ja.md` と `content/QUICKSTART-en.md` | ゲーム内操作と初戦の手引き。 |
| `content/licenses/` | OpenXR ローダー、JsonCpp、volk、Vulkan ヘッダー、3書体のライセンス一式。 |
| `scripts/steam-preview.vdf.in` | App ID と Depot ID が未設定の SteamPipe テンプレート。 |
| `preview/` | SteamPipe でプレビューを実行する際のログとマニフェストの出力先。作成時は空です。 |
| `manifest.sha256` | コンテンツ27ファイルと VDF 1ファイルの SHA-256。各相対パスはこのフォルダーが基準です。 |

実行ファイルの製品名、版番号、PE 形式、x64 を検査し、指定した全ファイルのコピー前後のハッシュを照合します。収録ファイル名と VDF のマッピングは個別に指定しています。XR 起動用のコマンド、保存データ、テスト実行ファイル、デバッグ情報、秘密鍵、ストアの下書きは収録しません。依存関係を更新したときは収録するライセンス名と内容も見直してください。

再生成時には、新しい出力先または空のフォルダーを指定します。途中で失敗した回のファイルが残っていても、自動削除や上書きは行いません。

```powershell
.\native\scripts\stage-steam.ps1 -WindowsDirectory .artifacts/premium/Windows -OutputDirectory .artifacts/premium/Steam-check
```

## ID 確定後のプレビュー

所有している製品と Windows デポの番号を確認したら、`-AppId` と `-DepotId` を両方指定できます。次の例では番号を対話入力します。

```powershell
$app = Read-Host 'Steam App ID'
$depot = Read-Host 'Windows Depot ID'
.\native\scripts\stage-steam.ps1 -AppId $app -DepotId $depot -OutputDirectory .artifacts/premium/Steam-preview
```

指定時は `scripts/steam-preview.vdf` を生成します。どちらの形式でも `Preview` は `1` に固定し、公開先ブランチの指定は含めません。[SteamPipe の公式仕様](https://partner.steamgames.com/doc/sdk/uploading?l=japanese)に従い、`ContentRoot` と `BuildOutput` は VDF からの相対パスです。テンプレートの生成だけでは SteamPipe 側の検査は行われません。製品側のプレビューを実施した段階で、作成されたマニフェストと `content/` の相対パスを照合します。

## 発売前の確認

1. **起動設定**　配布対象を Windows とし、実行ファイルを `NEMESIS-PACT.exe`、引数を空欄にします。通常起動には Vulkan 対応 GPU とドライバーが必要です。`--xr`、テスト用の `--profile`、`--frames` は指定しません。
2. **デポ**　ゲーム内で日本語と英語を切り替えられるため、言語によるマウント制限は付けません。対象 OS を Windows として販売パッケージにデポを含め、[Steamworks の案内](https://partner.steamgames.com/doc/store/application/depots?l=japanese)に沿って単一デポのアーキテクチャ設定を確認します。ゲーム本体は x64 です。
3. **価格**　[販売パッケージの価格設定](https://partner.steamgames.com/doc/store/pricing?l=japanese)で日本円の通常価格を500円に設定し、承認後に購入画面の金額を確認します。その他の販売地域も各通貨の設定を確認します。
4. **インストール試験**　テスト配信を行える環境で、開発用ツールのない PC に Steam からインストールします。起動、言語、F11、パッドの抜き差し、再交渉、遠征再開、試練の印、終了後の再起動を試します。保存先は通常 `%LOCALAPPDATA%\NEMESIS-PACT` です。Steam Cloud、実績、コントローラー対応区分は実際の設定と試験結果に従って掲載します。
5. **掲載と審査**　[日英原稿と公開判定表](store/README.md)、[画像一覧](store/ARTWORK.md)、提出版の実画面、サポート窓口を照合します。Steam 経由の起動結果と、[ストアページ・ビルド各々のレビュー](https://partner.steamgames.com/doc/store/review_process?l=japanese)の結果を区別して記録します。
