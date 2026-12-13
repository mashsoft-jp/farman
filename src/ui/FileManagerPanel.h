#pragma once

#include <QPointer>
#include <QWidget>
#include "types.h"
#include "core/DirectoryHistory.h"
#include "core/DirectoryCompare.h"
#include "core/PathLock.h"

class QSplitter;
class QKeyEvent;

namespace Farman {

class FileItem;
class FileListPane;
class FileListModel;
class LogPane;
class PreviewPane;
class PreviewController;
class ProgressDialog;
class WorkerBase;

class FileManagerPanel : public QWidget {
  Q_OBJECT

public:
  explicit FileManagerPanel(QWidget* parent = nullptr);
  ~FileManagerPanel() override;

  // 初期化
  void loadInitialPath();
  void applySettings();  // 設定を両ペインに適用

  // アクセサ
  FileListPane* activePane() const;
  FileListPane* leftPane() const { return m_leftPane; }
  FileListPane* rightPane() const { return m_rightPane; }
  QString currentPath() const;
  QString leftPath() const;
  QString rightPath() const;

  // アーカイブ内エントリをセッション一時ディレクトリへ展開し、その実パスを
  // 返す (失敗 / 対象外なら空)。アーカイブ内のファイルはディスク上に無いので、
  // ビュアーに渡す前に必ずこれを通す。Enter で開く経路 (handleEnterKey) と、
  // 明示的にビュアーを選ぶ経路 (MainWindow の view.choose) の両方から使う。
  QString extractArchiveEntryToTemp(const FileItem* item);

  // ペイン操作
  void setActivePane(PaneType pane);

  // レイアウトモード (Dual / Single / Preview)。setSinglePaneMode は
  // 互換 API: 既存呼び出しを壊さないため Single ⇔ Dual の二値トグルとして
  // 残してあるが、内部は setLayoutMode に流す。
  void setLayoutMode(LayoutMode mode);
  LayoutMode layoutMode() const { return m_layoutMode; }
  bool isSinglePaneMode() const { return m_layoutMode == LayoutMode::Single; }
  bool isPreviewMode()    const { return m_layoutMode == LayoutMode::Preview; }
  bool isDualPaneMode()   const { return m_layoutMode == LayoutMode::Dual; }
  void setSinglePaneMode(bool single);
  void togglePaneMode();

  // 同期ブラウズ (Sync Browse): 片方のペインで cd すると、もう一方も
  // 起点からの相対パスで追従する。シングルペイン時は自動的に OFF にし、
  // トグル操作も無効になる。永続化はしない (起動時は常に OFF)。
  bool isSyncBrowseEnabled() const { return m_syncBrowseEnabled; }
  void setSyncBrowseEnabled(bool enabled);
  void toggleSyncBrowse();

  // キーイベント処理
  bool handleKeyEvent(QKeyEvent* event);

protected:
  // 非アクティブペイン側のビューをマウスクリックされたら、そのペインを
  // アクティブにする。
  bool eventFilter(QObject* watched, QEvent* event) override;

public:

  // ファイル操作
  void copySelectedFiles();
  void moveSelectedFiles();
  void deleteSelectedFiles();
  void createDirectory();
  void createFile();
  // 2 件以上選択中なら選択ファイルを 1 件ずつ順にリネーム (キュー。キャンセルで
  // 残りも中止)。それ以外はカーソル行 1 件。一括リネームは bulkRenameItems()。
  void renameItem();
  // 選択した複数 (or カーソル行) を BulkRenameDialog で一括リネーム
  void bulkRenameItems();
  void changeAttributes();
  void createArchive();
  void extractArchive();

  // ── バックグラウンド実行 ───────────────────
  // コピー / 移動の進捗ダイアログで「バックグラウンドで実行」を押すと、処理を
  // 続けたままダイアログを隠して操作に戻れる。同時に回せるのは 1 つだけで、
  // 実行中はコピー元・コピー先のディレクトリ (配下と上位を含む) へのファイル
  // 操作を拒否する (PathLock)。
  bool hasBackgroundTask() const;
  bool isBackgroundTaskMove() const { return m_bgIsMove; }
  // ステータスバーから呼ぶ: 隠した進捗ダイアログを再表示する。
  void showBackgroundProgress();
  // 終了時に呼ぶ: バックグラウンドの処理を中止し、終わるまで待つ。
  void abortBackgroundTask();

  // ── ディレクトリ比較 ─────────────────────
  // 左右ペインのカレントディレクトリを突き合わせて、結果を両ペインに着色表示する。
  // モード ON 中は m_compareMode == true。ペイン遷移で自動 OFF。
  void startDirectoryCompare();
  void stopDirectoryCompare();
  bool isDirectoryCompareActive() const { return m_compareMode; }

  // 比較モード中、アクティブペインで条件に合う行をまとめて選択する補助:
  //   Differ:    両側にあるが内容が違う行
  //   OnlyHere:  このペインにしか無い行
  //   Newer:     Differ で、自ペインの mtime が反対ペインの同名ファイルより新しい
  // 既存の選択は維持 (累積) する。.. は対象外。比較モード OFF / 該当 0 件のときは
  // no-op だがログに記録。選択後は既存の c / d / m などで普通に操作可能。
  void selectCompareDiffer();
  void selectCompareOnlyHere();
  void selectCompareNewer();

  // 比較モード中だった場合、現在のオプションで再比較ワーカーを走らせて
  // overlay を最新化する。コピー / 移動 / 削除完了後に呼ぶことで、
  // 操作によって解消した差分行が即 Same 化する。比較モード OFF なら no-op。
  void recompareIfActive();

  // アクティブペインのソート・フィルタ編集ダイアログを開く
  void openSortFilterDialog();

  // 任意のパスへアクティブペインを遷移させる（失敗時は false）
  // path へアクティブペインを移動する。
  //   - ファイル       : 親ディレクトリへ移動し、そのファイルにカーソルを合わせる
  //   - ディレクトリ   : そのディレクトリの中へ入る
  // revealInParent=true のときは、ディレクトリでも中に入らず、親ディレクトリで
  // カーソルを合わせるだけにする。検索結果からの移動がこれ (探した本人は場所を
  // 確認したいので、いきなり中に入ってしまうと元の位置が分からなくなる)。
  bool navigateActivePaneTo(const QString& path, bool revealInParent = false);

  // 反対側のペインをアクティブと同じディレクトリへ移動
  void syncOtherToActive();
  // 反対側のペインのディレクトリをアクティブへ取り込む（アクティブを反対側と同じに）
  void syncActiveToOther();

  // 外部 / 反対側ペインからのドロップを受け、Copy / Move / Cancel を尋ねて
  // 該当 worker を起動する。destPane が drop を受け取ったペイン。
  void handleExternalDrop(FileListPane* destPane, const QList<QUrl>& urls);

  // ── ディレクトリ履歴 ─────────────────────
  DirectoryHistory&       history(PaneType pane);
  const DirectoryHistory& history(PaneType pane) const;

  // ── 選択操作（コマンドから直接呼ばれる） ─────────
  // カーソル行を選択トグル（カーソル据え置き）
  void toggleSelection();

  // ── ログペイン ──────────────────────────
  void setLogPaneVisible(bool visible);
  bool isLogPaneVisible() const;
  void setLogPaneHeight(int px);

signals:
  void pathChanged(const QString& leftPath, const QString& rightPath);
  // ファイルを開く要求。
  //   filePath:    実際にディスクから読むパス
  //   displayPath: ステータス・タイトルに出す表示用パス。空のときは filePath
  //                をそのまま使う。アーカイブ内エントリの一時展開ケースで
  //                "/path/x.zip!/inner" を見せたい場合のみ別物になる。
  void fileActivated(const QString& filePath,
                     const QString& displayPath = QString());
  // ステータスバー連携用: アクティブペインのフォーカス中ファイルの絶対パス。
  // 何も選択されていない場合は空文字列。
  void activeFocusedPathChanged(const QString& path);
  // ステータスバー連携用: アクティブペインの要約 (件数 / 選択数 / サイズ)。
  void activeSummaryChanged(const QString& summary);
  // ステータスバー連携用: コピー / 移動 / 削除 / リネーム等が完了したときに、
  // 実行した内容を短く知らせる文言。MainWindow がパス表示の位置へ一時的に出す。
  void actionCompleted(const QString& message);
  // 同期ブラウズの ON/OFF が切り替わったとき (UI 更新トリガ)。
  void syncBrowseChanged(bool enabled);
  // ディレクトリ比較モードの ON/OFF が切り替わったとき (メニュー・ステータス
  // バーの UI 更新トリガ)。
  void directoryCompareChanged(bool active);
  // 1 / 2 ペインモードが切り替わったとき (ツールバーのトグル状態同期に使う)。
  // 互換のため bool 版も残すが、新規受信側は layoutModeChanged を使うべき。
  void singlePaneModeChanged(bool single);
  // 3 値のレイアウトモード遷移通知 (Dual / Single / Preview)。
  void layoutModeChanged(LayoutMode mode);
  // ログペインの表示が切り替わったとき (同上)。
  void logPaneVisibleChanged(bool visible);
  // バックグラウンド実行の進捗表示 (ステータスバー用)。空文字列なら実行なし。
  void backgroundStatusChanged(const QString& text);
  // バックグラウンド実行の開始 / 終了。進捗ダイアログの「バックグラウンドで
  // 実行」ボタンの有効 / 無効を切り替えるのに使う。
  void backgroundTaskChanged(bool running);

private slots:
  void onLeftPaneCurrentChanged(const QModelIndex& current, const QModelIndex& previous);
  void onRightPaneCurrentChanged(const QModelIndex& current, const QModelIndex& previous);
  void onLeftFolderButtonClicked();
  void onRightFolderButtonClicked();
  // Tab 連鎖の端 (ファイルリストペインの mode ボタンで Tab / ★ で Shift+Tab) に
  // 達したときに呼ばれるルータ。レイアウトに応じて遷移先を振り分ける:
  //   - Dual    : 対向 FileListPane の ★ (forward) / mode (back)
  //   - Preview : PreviewPane の先頭 (forward) / 末尾 (back)
  //   - Single  : 同ペイン内でラップ (★ / mode)
  void onPaneFocusExit(PaneType from, bool forward);
  // PreviewPane の Tab 連鎖の端から呼ばれるルータ。プレビューを抜けたら
  // アクティブな FileListPane の頭 (forward) / 末尾 (back) に戻す。
  void onPreviewFocusExit(bool forward);

private:
  void setupUi();
  void handleEnterKey();
  // アクティブペインの状態をステータスバー向けに再計算してシグナル送出する
  void emitActivePaneStatus();
  void handleBackspaceKey();
  void handleSpaceKey();
  void handleAsteriskKey();
  void handleSelectAllKey();
  void handleTabKey();
  void updatePathSignal();

  // ペインのパスに対応する保存済み override があればそれを、なければ既定を適用する
  void applyPathSortFilter(PaneType paneType);
  // ペインのパス遷移を一元化するヘルパ（applyPathSortFilter 適用まで面倒を見る）
  bool navigatePane(PaneType paneType, const QString& path);

  // Sync Browse: navigatePane 成功時に呼ばれ、もう一方のペインに同じ
  // 「相対変化」を適用する。oldPath → newPath の差分を取り、もう一方の
  // 現在地から同じ動きをさせる。ターゲットが存在しなければ何もしない。
  // 再帰呼び出しを防ぐため m_syncBrowseInProgress フラグでガード。
  void maybeSyncFollow(PaneType navigatedPane,
                       const QString& oldPath,
                       const QString& newPath);

  // コピー / 移動の進捗ダイアログに「バックグラウンドで実行」を組み込む。
  // lockDirs は実行中にロックするディレクトリ (コピー元の親とコピー先)。
  void attachBackgroundOption(ProgressDialog* dialog, WorkerBase* worker,
                              bool isMove, const QStringList& lockDirs);
  // バックグラウンドに回した処理が終わったときの後始末。
  void finishBackgroundTask(ProgressDialog* dialog, bool success);
  // items / destDirs がバックグラウンド実行中のディレクトリに触れるなら、
  // エラーダイアログを出して false を返す (判定規則は PathLock を参照)。
  // ワーカーの overwriteRequired を OverwriteDialog につなぐ (UI スレッドで
  // 開いて結果を返す。BlockingQueuedConnection)。
  void connectOverwritePrompt(WorkerBase* worker);
  bool ensureNotLockedByBackground(const QStringList& items,
                                   const QStringList& destDirs = QStringList());

  QSplitter* m_splitter;
  FileListPane* m_leftPane;
  FileListPane* m_rightPane;
  LogPane*      m_logPane = nullptr;

  PaneType m_activePane;
  LayoutMode m_layoutMode = LayoutMode::Dual;

  // Preview レイアウト用 (右ペイン位置に常駐し、Dual/Single 時は hide される)。
  PreviewPane*       m_previewPane       = nullptr;
  PreviewController* m_previewController = nullptr;

  // スプリッタの分割比を「左ペインの占有率」で 1 つ保持する。Dual / Preview
  // で共有するので、Preview ↔ Dual を行き来しても左右 (左 / プレビュー) の比率
  // が維持される。既定 0.5 = 50/50。
  // 絶対 px ではなく比率で持つことで、ウィンドウリサイズや「起動時は小さい幅
  // → 後で最終サイズ」のような状況でも、常に同じ比率を再現できる
  // (px だと小さい幅でペイン最小幅にクランプされ比率が崩れる)。
  double m_leftPaneFraction = 0.5;
  bool   m_applyFractionScheduled = false;

  // 現在のスプリッタサイズから m_leftPaneFraction を更新 (ユーザーのドラッグ時)。
  void updateFractionFromSizes();
  // m_leftPaneFraction を現在のスプリッタ幅に適用する。
  void applyFraction();
  // 次のイベントループで applyFraction() を実行 (Resize 後に確実に効かせる)。
  void scheduleApplyFraction();

  // ── Sync Browse ─────────────────────
  // ON/OFF はメニュー (View → Sync Browse) または `y` キーで切替。
  // アンカー (起点) は持たず、片方のペインがディレクトリを移動した瞬間に
  // 「同じ相対変化」をもう一方のペインの現在地から再生する方式。
  // 浮遊トグルボタンは将来ツールバー実装のタイミングで再検討する。
  bool    m_syncBrowseEnabled    = false;
  bool    m_syncBrowseInProgress = false;

  DirectoryHistory m_leftHistory;
  DirectoryHistory m_rightHistory;

  // ── ディレクトリ比較 ─────────────────────
  // モード ON のとき左右両ペインに DiffStatus 着色が乗る。
  // ペイン遷移 (navigatePane) で自動 OFF。
  bool             m_compareMode = false;
  CompareOptions   m_compareOptions;

  // ── バックグラウンド実行 ───────────────────
  QPointer<WorkerBase>     m_bgWorker;
  QPointer<ProgressDialog> m_bgDialog;
  PathLock                 m_bgLock;
  bool                     m_bgIsMove = false;
};

} // namespace Farman
