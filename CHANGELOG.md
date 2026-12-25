# Changelog

All notable changes to **farman** are documented in this file.

形式は [Keep a Changelog](https://keepachangelog.com/ja/1.1.0/)、
バージョンは [Semantic Versioning](https://semver.org/lang/ja/) に従う。

リリース毎のコミット / PR 単位の詳細は [GitHub Releases](https://github.com/mashsoft-jp/farman/releases)
を参照 (`release.yml` の `generate_release_notes` が前回タグからの差分を
自動でリリースノートにまとめる)。本ファイルは「ユーザーから見える主な
変更点」だけを要約する役割を担う。

## [Unreleased]

## [1.2.2] - 2026-12-25

### Security

- Markdown ビュアー・リリースノート・新機能の表示で、文書のフォルダの外 (絶対パス、
  `file:`、共有フォルダなど) を指す画像を読みに行くことがある問題を修正
  ([GHSA-qg37-jxgm-8xhm])

## [1.2.1] - 2026-12-22

セキュリティ修正が中心のリリース。

### Added

- Windows 版で HEIC / HEIF 画像を表示できるようにした (HEVC デコーダの libde265 を同梱)

### Changed

- アーカイブの展開先に同名のファイルがあるとき、コピーと同じく上書き / リネーム /
  スキップを確認する (これまでは確認なしで置き換えていた)
- 設定や外部コマンドのインポート時に、取り込むコマンドの一覧を確認表示する。
  外部プラグインの許可と読み込み先は取り込まず、今の設定を残す
- ファイル一覧から他のアプリへドラッグするとき、フルパスではなくアイコンとファイル名を
  表示する
- 配布物に同梱する libarchive を 3.8.11 に更新 (全 OS)

### Fixed

- アーカイブ作成で FIFO などの特殊ファイルを入れないようにし、失敗時に途中まで書いた
  アーカイブを残さないようにした

### Security

- 完全削除・コピー・移動が、シンボリックリンクやジャンクションの先の中身まで処理する
  問題を修正 ([GHSA-7fxv-2grc-qg79])
- アーカイブ展開で、展開先の外へのハードリンク作成と確認なしの上書きが起きる問題を修正。
  リンクを経由する書き込みや、Windows で使えない名前のエントリも拒否する
  ([GHSA-pgh3-hwwm-q553])
- Windows でターミナルを開くときに、フォルダ名がコマンドとして実行される問題を修正。
  .bat / .cmd の外部アプリには、cmd.exe が特別に扱う文字を含む引数を渡さない
  ([GHSA-5qmj-m4xr-f4v5])
- アプリのフォルダの外にあるプラグインを許可なしで読み込む問題を修正
  ([GHSA-7x88-5qjf-c2rm])
- 展開したファイルに、ダウンロード由来の印 (macOS の quarantine / Windows の
  Mark of the Web) を引き継ぐようにした ([GHSA-4vwg-q3r3-rpg3])
- 展開時に、アーカイブ内の権限 (setuid / setgid など)・ACL・ファイルフラグをそのまま
  復元しないようにした
- 自動アップデートで、チェックサムを確認できないときはインストールを中止する。
  macOS では Developer ID の署名と版も確認する
- プラグイン一覧に載せるプラグインを、公式リポジトリのものに限定
- リリースノート・新機能・TIPS・Markdown ビュアーのリンクは http / https / mailto だけを
  開き、Markdown ビュアーの画像は相対パスのものだけを読み込む
- アーカイブ内のサムネイルとプレビューで、大きすぎるファイルを読み込まないようにした

## [1.2.0] - 2026-12-11

### Added

- 画像ビュアー: Adobe Illustrator (.ai) の表示 (PDF 互換の .ai の第 1 アートボード)
- PDF ビュアー: しおり (アウトライン) サイドバー
- Markdown ビュアー: 目次サイドバーと、整形 / ソース / 両方の表示切替
- テキスト / Markdown / CSV / バイナリの各ビュアーの拡大縮小と、全ビュアー共通の
  「100% に戻す」ボタン。キーは `+` / `-` / `0` に統一
- ログペインの表示レベル (エラーのみ / 警告とエラー / すべて) と、WARN / ERROR の色分け
- 設定の「外観」だけを既定値に戻す「外観をリセット...」

### Changed

- 画像の情報 (メタデータ) を、別ウィンドウではなく画像の右側のパネルに表示する
- Markdown / PDF / CSV / バイナリの各ビュアーのツールバーのボタンをアイコンにした

### Fixed

- PDF ビュアーの前後ページのボタンが、実際と違うキーを表示していた問題を修正

## [1.1.1] - 2026-10-23

### Fixed

- Windows で、プラグインを更新して「farman を再起動」を押しても再起動しない問題を修正
- Markdown ビュアーで、見出しから始まる文書をソース表示に切り替えると、全体が見出しの
  書式になる問題を修正

## [1.1.0] - 2026-10-17

### Added

- **プラグインをアプリ内でインストール**: 設定に「プラグイン」ページを新設。公式
  プラグインの一覧からの導入・更新、ファイルのドラッグ＆ドロップでの導入、
  アンインストールに対応 (反映は次回起動時)
- 起動時の TIPS 表示 (1 日 1 回。オフにできる)
- コピー・移動のバックグラウンド実行 (同時に 1 つまで)
- 画像ビュアー: 画像のクリップボードへのコピーと、アニメーション画像のコマ送り・停止
- 1 行入力欄での ↑ / ↓ キーによるカーソル移動
- 複数選択したファイルの順次リネームと、一括リネームのテンプレート履歴
- 一覧以外のサイズ表記の設定
- ログペインの文字列のコピーと全選択

### Changed

- ソート・フィルタの設定が [デフォルト] / [一時的] / [カスタム] のどれかを、ダイアログと
  ペイン下部に表示する
- 「ドットファイルを先頭にソート」がオフのとき、先頭の「.」を除いた名前で並べる
- 進捗ダイアログを、実行中は Esc で閉じないようにした
- ビュアーの表示モードの設定を、「動作」から「ビュアー」ページへ移動

### Fixed

- ソートとフィルタのダイアログを開き直すと、一時的な設定がデフォルトに戻って見える問題を
  修正
- Windows / Linux で、右クリックメニューが日本語 UI でも英語で表示される問題を修正
- Windows で、設定画面の一覧の選択行が行全体で色が変わらない問題を修正
- 英語 UI でも、検索結果のサイズの単位が OS の言語で表示される問題を修正

## [1.0.1] - 2026-09-18

### Added

- 上書き確認ダイアログに「以降の重複にもこの選択を適用する」を追加

### Changed

- ステータスバーのディスク容量を 10 進の GB で表示する

### Fixed

- 上書き確認で「このファイルをスキップ」を選ぶと、操作全体が中止される問題を修正
- ディスク使用率の % が二重に表示される問題を修正
- 検索ボタンのショートカット表記が消える問題と、表示メニューの誤字を修正

## [1.0.0] - 2026-09-15

最初の正式リリース。

### Added

- 設定に「アーカイブ」タブを新設 (形式ごとの有効 / 無効、対象パターン、作成時の既定、
  一時展開先、パスワードの試行回数、ネスト上限)
- 対応アーカイブ形式の拡充 (読み取り): 7-Zip / RAR / ISO9660 / Cabinet / xar・pkg /
  cpio / ar・deb、TAR + Zstandard / LZ4 / LZMA / lzip / compress、および gzip などで
  圧縮した単一ファイル
- アーカイブの中のアーカイブを Enter で開けるようにした
- 検索対象にディレクトリを追加 (ファイルのみ / ディレクトリのみ / 両方)
- アーカイブ展開時に、アーカイブ名のディレクトリを作らない選択
- ファイル名だけのコピー、複数選択したパスのコピーと区切り文字の設定
- 操作の結果をステータスバーに数秒間表示
- バージョン情報に、ビルド番号・コミット ID・ビルド日時を表示

### Changed

- ビュアーとアーカイブの対象ファイルの指定を「ファイルパターン」(`*.tar.gz`、
  `Makefile` など) に統一
- 設定の「プラグイン」タブを廃止し、「ビュアー」「アーカイブ」「全般」に再編
- アーカイブ内のパスを " > " 区切りで表示
- ダイアログのショートカットキーを全体で統一し、対象のパスを表示
- リネーム時に、ファイルは最後のドットの手前まで、ディレクトリは名前全体を選択

### Fixed

- 英語版のアップデート内容ダイアログが途中で途切れる問題を修正
- ビュアーをすべて無効にしても、バイナリビュアーが開く問題を修正
- 日時を選ぶカレンダーの月と年が読めない問題を修正
- macOS で、ダイアログの Alt (⌥) ショートカットの一部が効かない問題を修正
- アーカイブ内のファイルを「ビュアーを選んで開く」で開けない問題を修正

## [0.9.9] - 2026-08-12

### Added

- 外部プラグイン farman-plugin-3d による 3D モデル (FBX) の表示
- ディレクトリの合計サイズのバックグラウンド算出 (既定オフ、`Ctrl+Shift+R` で再算出)
- バイナリビュアー: ギガバイト級ファイルの表示、16 進アドレスへのジャンプ、検索
- 同梱ビュアーのショートカットのカスタマイズ

### Changed

- ディレクトリの `<DIR>` を「種別」列に表示
- 同梱ビュアーの名称を UI 言語に合わせ、タイトルバーに表示

### Fixed

- インラインビュアーから戻ったとき、一番下のカーソルが隠れることがある問題を修正
- 大きなファイルの末尾付近で、最終行が描画されないことがある問題を修正

## [0.9.8] - 2026-07-23

### Added

- アーカイブ形式を追加する外部プラグインへの対応と、LZH (LHA) プラグインの公開
- ウィンドウのリサイズ中に「幅 × 高さ」を表示

### Changed

- 外部プラグインの読み込みを、既定でオフの許可制にした
- バイナリ / テキストビュアーの既定フォントを等幅にし、Windows の既定フォントを調整
- ファイル一覧の「名前」列を、ウィンドウ幅に合わせて伸縮させる

### Fixed

- 動画のフルスクリーンが正常に動作しない問題を修正し、操作パネルを追加
- macOS で、漢字ラベルのボタンだけ形状が違って見える問題を修正
- Windows で、zip / lzh 内の Shift-JIS のファイル名が文字化けする問題を修正

## [0.9.7] - 2026-07-08

### Added

- 確認と編集を 1 つにまとめたプロパティダイアログ
- 外部ウィンドウのビュアーのステータスバー
- 動画ビュアーのズームと、画像ビュアーのキーボードショートカット
- CSV / Markdown ビュアーのフォント設定と、Markdown ビュアーの色設定

### Changed

- 「ビュアーで開く...」のメニューを、登録済みのプラグインから生成
- 画像 / 動画の「ウィンドウに合わせる」を既定で有効にした
- ビュアーの設定を、各ビュアーのプラグイン設定に一本化
- ネットワーク / リムーバブルドライブ上では、ゴミ箱への移動を選べないようにした
- 初期ディレクトリが存在しないとき、ホームまたはルートを開く

### Fixed

- Markdown ビュアーで、生 HTML を含む文書が途中で切れる問題を修正
- 長いファイル名で、削除確認ダイアログのレイアウトが崩れる問題を修正
- 0 バイトのファイルがバイナリビュアーで開かない問題を修正
- UTF-8 フラグの無い Shift-JIS の zip で、ファイル名が文字化けする問題を修正
- PDF を外部ビュアーで閉じるときに、クラッシュすることがある問題を修正
- ダークモードで、ツールバーなどがテーマに追従しない問題を修正

## [0.9.6] - 2026-06-24

### Added

- 動画 / 音声ビュアー
- HEIC / HEIF 画像の表示
- **外部ビュアープラグイン**: 起動時にユーザー指定ディレクトリから
  `IViewerPlugin` (`.dylib` / `.so` / `.dll`) をロード
- 設定の「プラグイン」ページと、プラグインごとの設定
- アップデート後の初回起動時に、アップデート内容を表示

### Changed

- 同梱ビュアーを、動的にロードする公式プラグインへ移行

### Removed

- ディレクトリ比較の SHA-256 ハッシュ比較オプション

## [0.9.5] - 2026-06-04

0.9.5 までの版 (0.9.1〜0.9.5) は版ごとに分けて記録していなかったため、変更点をまとめて載せる。

### Added

- **UI / 操作**
  - 2 ペイン / シングルペインの UI 切替、ペイン間の同期ブラウズ
  - キーボード駆動の主要操作 (`c`/`m`/`k`/`d`/`r`/`n`/`a`/`f`/`p`/`u` 等)
  - 任意のキーバインドを完全カスタマイズ可能 + プリセット
- **ファイル操作**
  - コピー / 移動 / 削除 (ゴミ箱 or 完全削除) / リネーム / 一括リネーム
    (テンプレート + 連番 + 正規表現置換 + プレビュー)
  - 進捗ダイアログ / キャンセル対応 / 上書きモード (Ask / 自動上書き / 自動リネーム)
- **アーカイブ**
  - 作成・展開 (zip / tar / tar.gz / tar.bz2 / tar.xz)
  - **作成オプション**: 圧縮レベル (0〜9)、zip の **パスワード暗号化**
    (AES-256 固定、パスワード確認欄 + 一致検証付き)。暗号化非対応の
    libarchive ビルドでは平文を作らずエラーにする
  - 暗号化 zip の展開 (パスワード入力 + 検証付き)
  - **アーカイブ内ブラウジング**: 仮想 FS (`archive.zip!/inner/`) として閲覧、
    選択ファイルだけを反対ペインへ抽出コピー
- **検索 / ナビゲーション**
  - バックグラウンド再帰検索、結果からの直接ジャンプ
  - ブックマーク / ディレクトリ履歴 (永続化)
  - アドレスバー + パス補完
- **ディレクトリ比較**
  - 左右ペインの差分を行ごとに色分け表示
  - 同期ブラウズと併用可能、コピー後も比較モード維持
- **ビュアー (組み込み)**
  - テキスト (エンコード自動判定 / 行番号 / ワードラップ)
  - 画像 (ズーム / Fit to Window / 透明背景 Checker / GIF・WebP アニメーション)
  - バイナリ (16 進ダンプ + アドレス列・文字列列カラーリング)
  - **Markdown** (CommonMark + GitHub Flavored Markdown を `QTextDocument::setMarkdown`
    で整形表示。表 / タスクリスト / 取り消し線 / 自動リンク / 相対パス画像対応。
    ツールバー「Source」トグルで生 Markdown ソース表示に切替可)
  - **PDF** (Qt PDF / PDFium で組み込み表示。ページ送り / ページジャンプ /
    ズーム / 幅にフィット / ページ全体 / 連続表示トグル / 全文検索。
    Inline / External 両対応)
  - **CSV / TSV** (`QTableView` で表形式表示。RFC 4180 quoted-field パース、
    区切り自動判定 + 手動切替、エンコーディング自動判定、1 行目をヘッダ扱い
    トグル、セル内全文検索、巨大ファイル向けの遅延ロード (行オフセット index +
    LRU キャッシュで、12 MB / 20 万行クラスでも初回表示が即時)。
    Inline / External 両対応)
  - 任意ビュアーで開く (Ctrl+Enter) / OS 既定アプリで実行 (Shift+Enter)
  - **ビュアー読込のキャンセル + 結果ロギング**: Inline / External どちらの
    モードでも、ロード中に Esc 押下や別ファイル遷移でキャンセル可能
    (Cancel ボタン付きのモードレス進捗表示)。完了 / 失敗 / キャンセルは
    Logger に Info / Warn / Info 1 行で出力され、再現性のあるログが残る
- **画像ビュアーの強化**
  - ツールバーに **時計回り 90° 回転** ボタン (表示のみ、保存はしない)。
    角度ラベル表示、ファイル切替で 0° リセット、Fit-to-Window や External
    viewer のウィンドウフィットも回転後サイズに追従
  - **再生ボタンの自動有効化制御**: 1 フレームしかない GIF/WebP や静止画
    (PNG/JPEG/BMP) では disable、複数フレームのアニメだけ enable
  - **画像情報 ("i") ダイアログ** (モードレス、ファイル切替で内容自動更新):
    フォーマット / サイズ / 色深度 / DPI / 解像度
  - **JPEG / PNG (eXIf) / WebP (EXIF) / TIFF の Exif メタデータ**: 自前パーサで
    Camera Make/Model、撮影日時、絞り / ISO / 焦点距離 / フラッシュ /
    ホワイトバランス / 色空間、レンズ Make/Model、GPS 緯度経度高度 (海抜下
    対応)、QImageReader の埋込みテキストキー (PNG tEXt / iTXt / JPEG コメント) を
    表示。外部ライブラリ非依存
  - **ICC カラープロファイル名** ("sRGB IEC61966-2.1" / "Display P3" /
    "Adobe RGB (1998)" 等) を表示
  - **BMP** 対応 (24bit / 1bit / RLE)
  - **PSD (Adobe Photoshop) 対応**: 自前パーサで合成済プレビュー画像 (= Photoshop
    の "Maximize Compatibility" ON で保存される全レイヤマージ済 RGBA) を表示。
    Qt 同梱プラグインは PSD を扱えないため、`QImage::load()` 失敗時の fallback
    として動く。Image Info ダイアログも、`QImageReader` で取れないフォーマット
    は実 `QImage` から size / depth を取り出す経路を追加
- **ユーザー定義コマンドの並び替え** (External Apps タブ): 各コマンド行に ↑/↓
  ボタンを追加。Tools メニューの並び順 + タブの表示順がこの順序に従う
- **設定全体のエクスポート / インポート** (Settings → General → バックアップ /
  復元): ブックマーク / カスタムコマンド / カラースキーム / ビュアー設定 / パス
  まで含めた `settings.json` 全部を 1 ファイルで他マシンへ移行可能
- **プレビューペインのディレクトリ再帰サイズ集計**: ディレクトリにカーソルを
  当てると、件数の右に「12.3 MB (集計中…)」が出てバックグラウンド走査が進むに
  連れて更新、完了で「12.3 MB (M ファイル, K フォルダ)」に確定。カーソル移動で
  即キャンセル。Google Drive のような遅い FS でも安全に中断できる
  (走行中スレッドの破棄で qFatal するクラッシュを避けるため、cancel 後は
  `QThread::finished → deleteLater` の標準イディオムで自己破棄させる)
- **サムネイル表示**
  - ファイル一覧をリスト表示 / 小・中・大サムネイルの 4 段階で切り替え
    (Finder ライクに `Cmd/Ctrl+1〜4`、または View メニュー / ツールバー
    ポップアップから)
  - 画像 (svg / webp 含む) と PDF (1 ページ目) に対応
  - 非同期ワーカー + LRU キャッシュ (サイズ別の世代カウンタで取り違え防止)、
    アーカイブ内画像にも対応 (仮想 FS パスから直接サムネイル生成)
- **プレビューモード (Quick View)**
  - Single / Dual と並ぶ 3 つ目のレイアウト。左にファイル一覧、右に
    ビュアーを並べ、カーソル移動で右ペインの内容が逐次切り替わる
  - 切替: `Cmd/Ctrl+P` / View メニュー / ツールバーの Preview ボタン
  - ロード戦略: デバウンス 200ms + QtConcurrent ワーカー + 世代カウンタ +
    協調キャンセル (TextView / BinaryView)。読み込み中にカーソルが動いたら
    即座に次のファイルへ
  - 上限超え (既定 10 MB) のテキスト / バイナリは**先頭 N バイトだけ読み込んで
    truncate 注記付きで表示**。画像は部分デコードできないので "Too large"
    メッセージ表示
  - プレビューサイズ / デバウンス時間は Settings から変更可能
  - **アーカイブ内エントリも対応**: zip / tar 等を開いた状態でカーソル移動
    すると、エントリを一時展開して通常ビュアー経路でプレビュー
  - ディレクトリは Finder Quick Look 風 (フォルダアイコン + パス + "N items")
  - レイアウトは永続化、Splitter のサイズは Dual / Preview で独立記憶
  - **Tab でプレビューにフォーカス進入**: ファイルリストペインのローカル
    Tab 連鎖 (★ → アドレスバー → 📁 → リスト → モード切替) の末尾で
    `Tab` を押すとプレビュー側のツールバー / メインコンテンツへ進入。
    プレビュー側末尾で `Tab` を押すと自ペイン ★ に戻り、Tab 連鎖が
    閉ループになる。`Shift+Tab` は逆方向。`Esc` で即座にファイルリストへ復帰
- **Tab フォーカス連鎖をレイアウト跨ぎで一本化**: Dual モードでは
  対向 FileListPane の頭 / 末尾、Preview モードでは PreviewPane の
  先頭 / 末尾、Single モードでは同ペイン内ラップ。どこから Tab を
  押し始めても予測可能な順序で全 UI 要素を巡回できる
- **非アクティブ時のテーブル行ハイライトを薄く**: `QTableView` /
  `QListWidget` 等の派生ウィジェットは Qt 既定だとフォーカスを失っても
  選択行を `palette(highlight)` (青) で強調し続け、「今フォーカスが
  あるのか?」が分かりにくい。NSTableView 風に **非アクティブ時はグレーに
  落とす** 共通スタイルを Settings / Keybindings ダイアログ等のリスト系
  ウィジェットへ一括適用
- **自動アップデート**
  - 起動時に最大 1 日 1 回、GitHub Releases の最新タグをチェック
  - 新バージョンを検出したら通知ダイアログを表示 (リリースノートを
    Markdown でレンダリング)。`Update Now` / `Remind Me Later` /
    `Skip This Version` の 3 択
  - `Update Now` で OS 別アセット (macOS DMG / Windows setup.exe /
    Linux AppImage) をダウンロードし、同梱の SHA256 で検証してから
    インストーラを起動。`silent` モードでは確認なしで自動適用
  - Settings → 全般 タブから「起動時自動チェック」「サイレント更新」
    「今すぐチェック」を制御可能。最終チェック日時を表示
  - 開発ビルド (`0.0.0` / `0.0.0-dev`) では起動時の自動チェックを
    スキップ (手動チェックは可能)
- **外観 / カスタマイズ**
  - ライト / ダークテーマ、テーマプリセット
  - アドレスバー・カーソル・カテゴリ別ファイル色・行高 の細かい外観設定
- **その他**
  - ログペイン (日次ローテーション + 保持日数設定)
  - 国際化 (英語 / 日本語、Auto は OS 設定追従)
  - 外部変更の自動反映 (QFileSystemWatcher + デバウンス)
  - ステータスバーにアクティブペインのボリューム使用量表示
    (`N GB free / M GB (P% used)`、5 秒ポーリングで追従)。クラウド同期
    フォルダ (Google Drive / iCloud / OneDrive / Dropbox) を検出した場合は
    `<cloud sync folder>` 表示で容量抑止 (ホスト FS 容量が誤解を招くため)
- **CI / 配布**
  - 3 OS の自動ビルド (`build.yml`、macOS arm64 / Linux x86_64 / Windows x86_64)
  - タグ push → GitHub Releases 自動公開 (`release.yml`、draft 公開で安全運用)
  - Linux は **AppImage** に加えて **`.deb`** (Debian / Ubuntu / Mint 系)
    も同時配布。AppDir を `/opt/farman/` に詰める self-contained 方式で、
    OS 標準の Qt バージョン差に依存しない
  - `farman --version` / `--help` をコマンドラインで利用可能 (GUI を立ち上げず
    stdout 出力 + 即終了)
  - macOS DMG を典型 Mac インストーラレイアウトに整備 — 左に `/Applications`
    シンボリックリンク、右に `farman.app` を並べ、`create-dmg` でアイコン位置
    とウィンドウサイズを固定。ユーザーは Drag & Drop でインストール可能
  - Windows `.exe` インストーラ生成 (Inno Setup 6、`windows/farman.iss`)。
    スタートメニュー / デスクトップショートカット / アンインストーラを
    自動登録、Program Files / LocalAppData の両方の install 経路を
    サポート。ポータブル用 zip も併売
  - **macOS 版を Developer ID 署名 + 公証 (Notarization) 済みで配布**。
    初回起動時の「開発元が未確認」警告なしでそのまま開ける
  - プロジェクトを **Mashsoft の GitHub Organization (`mashsoft-jp/farman`)**
    へ移管。自動アップデートの参照先も新リポジトリに更新

### Security

- アーカイブ展開時の **Zip Slip 攻撃**を多層防御で拒否:
  - `..` セグメント / 絶対パス / Windows backslash 経由の脱出をエントリ
    名段階・展開先パス組立段階・libarchive write_disk 段階で検査
  - libarchive の `ARCHIVE_EXTRACT_SECURE_SYMLINKS` を有効化
  - 出力ディレクトリの上位 symlink (macOS `/tmp` → `/private/tmp` 等) を
    `QFileInfo::canonicalFilePath()` で実体に解決してから libarchive に渡す
- ディレクトリのコピー / 移動先がコピー元自身 / 配下のとき拒否 (canonical
  path 比較による再帰展開バグの防止)
- 壊れたアーカイブの部分読み込みを「正常」扱いせず、致命エラーを通知して
  停止する

[Unreleased]: https://github.com/mashsoft-jp/farman/compare/v1.2.2...main
[1.2.2]: https://github.com/mashsoft-jp/farman/releases/tag/v1.2.2
[1.2.1]: https://github.com/mashsoft-jp/farman/releases/tag/v1.2.1
[1.2.0]: https://github.com/mashsoft-jp/farman/releases/tag/v1.2.0
[1.1.1]: https://github.com/mashsoft-jp/farman/releases/tag/v1.1.1
[1.1.0]: https://github.com/mashsoft-jp/farman/releases/tag/v1.1.0
[1.0.1]: https://github.com/mashsoft-jp/farman/releases/tag/v1.0.1
[1.0.0]: https://github.com/mashsoft-jp/farman/releases/tag/v1.0.0
[0.9.9]: https://github.com/mashsoft-jp/farman/releases/tag/v0.9.9
[0.9.8]: https://github.com/mashsoft-jp/farman/releases/tag/v0.9.8
[0.9.7]: https://github.com/mashsoft-jp/farman/releases/tag/v0.9.7
[0.9.6]: https://github.com/mashsoft-jp/farman/releases/tag/v0.9.6
[0.9.5]: https://github.com/mashsoft-jp/farman/releases/tag/v0.9.5
[GHSA-7fxv-2grc-qg79]: https://github.com/mashsoft-jp/farman/security/advisories/GHSA-7fxv-2grc-qg79
[GHSA-pgh3-hwwm-q553]: https://github.com/mashsoft-jp/farman/security/advisories/GHSA-pgh3-hwwm-q553
[GHSA-5qmj-m4xr-f4v5]: https://github.com/mashsoft-jp/farman/security/advisories/GHSA-5qmj-m4xr-f4v5
[GHSA-7x88-5qjf-c2rm]: https://github.com/mashsoft-jp/farman/security/advisories/GHSA-7x88-5qjf-c2rm
[GHSA-4vwg-q3r3-rpg3]: https://github.com/mashsoft-jp/farman/security/advisories/GHSA-4vwg-q3r3-rpg3
[GHSA-qg37-jxgm-8xhm]: https://github.com/mashsoft-jp/farman/security/advisories/GHSA-qg37-jxgm-8xhm
