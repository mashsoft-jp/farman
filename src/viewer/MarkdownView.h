#pragma once

#include "viewer/ViewerShortcutMap.h"
#include <QByteArray>
#include <QString>
#include <QVariantMap>
#include <QWidget>

#include <atomic>

class QLabel;
class QComboBox;
class QLineEdit;
class QPlainTextEdit;
class QActionGroup;
class QSplitter;
class QToolBar;
class QToolButton;
class QTreeWidget;
class QTreeWidgetItem;

namespace Farman {

namespace SafeLinks {
class SafeTextBrowser;
}

// Markdown ファイル表示用ウィジェット (Phase 0: CommonMark + GFM)。
//
//   - 内部は QTextBrowser + QTextDocument::setMarkdown() で整形描画
//   - Qt 6 標準で CommonMark + GitHub Flavored Markdown のサブセットに対応
//     (見出し / リスト / 表 / タスクリスト / 取り消し線 / 自動リンク /
//      画像 / コードブロック (色なし monospace))
//   - 数式 (KaTeX) / Mermaid / シンタックスハイライトは非対応 (将来課題)
//   - 相対パス画像 (`![alt](path)`) は Markdown ファイルのディレクトリを
//     setSearchPaths でベースに設定して解決する
//   - 目次サイドバー (見出し一覧。ツールバーのボタンで開閉、クリックでジャンプ)
//   - ツールバーの 3 ボタンで、整形 / ソース / 両方 (左右分割) を切り替え可能
class MarkdownView : public QWidget {
  Q_OBJECT
public:
  // 非同期ロード用の中間表現 (TextView と同じ作法)。
  // ワーカースレッドで生成して main へ渡せるよう、QWidget には触らない。
  struct PreparedLoad {
    bool       ok = false;
    QString    filePath;
    QByteArray data;
    QString    actualEncoding;
    QString    text;       // デコード済み Markdown ソース
    qint64     totalSize  = 0;
    qint64     loadedSize = 0;
  };

  explicit MarkdownView(QWidget* parent = nullptr);

  bool loadFile(const QString& filePath);

  // ワーカースレッド対応のロード関数。TextView と同じく cancelToken /
  // maxBytes を持つ (プレビューモードのデバウンス + truncate に追従)。
  static PreparedLoad prepareLoad(const QString& filePath,
                                  const QString& userEncoding,
                                  const std::atomic<bool>* cancelToken = nullptr,
                                  qint64 maxBytes = -1);
  void applyPreparedLoad(const PreparedLoad& result);

  QString currentUserEncoding() const { return m_encoding; }

  // 表示中ファイルをクリア
  void clearContent();

  // ステータスバー表示用の要約 ("1234 lines · UTF-8 · 56 KB" 等)
  QString statusInfo() const;

protected:
  // Cmd/Ctrl+F のグローバルキャプチャ用 (TextView / PdfView と同じ作法)
  bool eventFilter(QObject* watched, QEvent* event) override;

private slots:
  void findNext();
  void findPrevious();
  void focusFindInput();
  void onTocToggled(bool visible);
  void onTocActivated(QTreeWidgetItem* item);

private:
  void setupUi();
  void dispatchViewerCommand(const QString& commandId);
  enum class ViewMode { Rendered, Source, Both };
  void setViewMode(ViewMode mode);
  void cycleViewMode();
  void zoomBy(int direction);
  void setZoomPercent(int percent);
  // 本体 (キーバインド設定) から push されるショートカット割り当てを保持する
  // (ローカル保持・ストレージは読まない)。QMetaObject::invokeMethod で本体から
  // 一様に呼べるよう Q_INVOKABLE。
  Q_INVOKABLE void applyShortcutBindings(const QVariantMap& bindings);
  ViewerShortcutMap m_shortcuts;
  // フォント / 本文文字色 / 背景色 (テーマ依存設定) をビューアに適用する。
  void applyViewerAppearance();
  void renderCurrent();  // m_text を表示モードに応じて整形 or 生表示する
  void findInDirection(bool backward);
  void refreshMatchHighlights();
  // 整形表示のドキュメントから見出しを拾って目次ツリーを作り直す。
  void rebuildToc();

  QToolBar*     m_toolbar      = nullptr;
  QComboBox*    m_viewModeCombo   = nullptr;
  QToolButton*  m_tocButton       = nullptr;
  QComboBox*    m_zoomCombo      = nullptr;
  QToolButton*  m_zoomOutButton   = nullptr;
  QToolButton*  m_zoomInButton    = nullptr;
  QToolButton*  m_zoomResetButton = nullptr;
  int           m_zoomPercent     = 100;  // 設定フォントに対する倍率 (%)

  // 目次サイドバー。本文の左に並べる横スプリッタの子。見出しの無い文書と
  // 生ソース表示ではボタンを無効にし、パネルも閉じる。
  QSplitter*    m_splitter   = nullptr;
  QTreeWidget*  m_tocTree    = nullptr;
  bool          m_tocSized   = false;  // 初回表示で幅を決めたか
  QPlainTextEdit* m_sourcePane  = nullptr;  // 「両方」表示のときだけ出す生ソース (左)
  SafeLinks::SafeTextBrowser* m_browser      = nullptr;
  QLineEdit*    m_findEdit     = nullptr;
  QToolButton*  m_findPrevBtn  = nullptr;
  QToolButton*  m_findNextBtn  = nullptr;
  QToolButton*  m_findCsButton = nullptr;
  QLabel*       m_findStatus   = nullptr;

  QString    m_filePath;
  QByteArray m_data;
  QString    m_actualEncoding;
  QString    m_text;          // 元の Markdown ソース (= decode 後の生文字列)
  qint64     m_totalSize  = 0;
  qint64     m_loadedSize = 0;

  // ユーザーが選択中のエンコード (UI 上書き、Settings 由来)。
  QString    m_encoding = QStringLiteral("Auto");

  // Rendered = setMarkdown で整形表示 (デフォルト)
  // Source   = m_browser に生 Markdown を表示
  // Both     = 左に生ソース (m_sourcePane)、右に整形表示 (m_browser)
  ViewMode   m_viewMode = ViewMode::Rendered;
  bool       m_syncingScroll = false;
  bool       rawInBrowser() const { return m_viewMode == ViewMode::Source; }
};

} // namespace Farman
