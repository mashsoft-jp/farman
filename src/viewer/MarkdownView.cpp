#include "MarkdownView.h"
#include "utils/SafeLinks.h"

#include "settings/Settings.h"
#include "viewer/ViewerShortcutMap.h"
#include "viewer/ViewerHints.h"
#include "viewer/ViewerZoom.h"
#include "keybinding/ViewerCommands.h"
#include "utils/EnterClickFilter.h"
#include "utils/MarkdownSanitize.h"

#include <QApplication>
#include <QColor>
#include <QFile>
#include <QFileInfo>
#include <QIcon>
#include <QKeyEvent>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QLocale>
#include <QPalette>
#include <QPlainTextEdit>
#include <QAbstractTextDocumentLayout>
#include <QScrollBar>
#include <QSizePolicy>
#include <QStringDecoder>
#include <QStringList>
#include <QSplitter>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextCharFormat>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextEdit>
#include <QToolBar>
#include <QToolButton>
#include <QWheelEvent>
#include <QTreeWidget>
#include <QVBoxLayout>

// uchardet のインストール先によって <uchardet.h> 直下にあるか
// <uchardet/uchardet.h> にあるかが分かれる。CMake 側で両方の include パスを
// 通しているので、ここではよりポータブルな <uchardet.h> を使う。
#include <uchardet.h>

namespace Farman {

namespace {
QString decodeBytes(const QByteArray& data, const QString& encoding) {
  QStringDecoder decoder(encoding.toUtf8().constData());
  if (decoder.isValid()) {
    return decoder.decode(data);
  }
  return QString::fromUtf8(data);  // フォールバック
}

QString detectEncoding(const QByteArray& data) {
  uchardet_t det = uchardet_new();
  QString detected;
  if (det) {
    if (uchardet_handle_data(det, data.constData(),
                             static_cast<size_t>(data.size())) == 0) {
      uchardet_data_end(det);
      detected = QString::fromLatin1(uchardet_get_charset(det));
    }
    uchardet_delete(det);
  }
  return detected.isEmpty() ? QStringLiteral("UTF-8") : detected;
}
} // namespace

MarkdownView::MarkdownView(QWidget* parent) : QWidget(parent) {
  setupUi();
}

void MarkdownView::setupUi() {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  m_toolbar = new QToolBar(this);
  m_toolbar->setMovable(false);
  m_toolbar->setFloatable(false);
  m_toolbar->setIconSize(QSize(20, 20));
  applyToolbarStyle(m_toolbar);

  m_tocButton = new QToolButton(m_toolbar);
  m_tocButton->setIcon(QIcon(QStringLiteral(":/icons/toolbar/list.svg")));
  m_tocButton->setCheckable(true);
  m_tocButton->setEnabled(false);  // 見出しのある文書を整形表示しているときだけ有効
  ViewerHints::tag(m_tocButton, QStringLiteral("viewer.markdown.toggle_toc"),
                   tr("Show the table of contents sidebar (%1)"));
  m_tocButton->setFocusPolicy(Qt::StrongFocus);
  connect(m_tocButton, &QToolButton::toggled, this, &MarkdownView::onTocToggled);
  m_toolbar->addWidget(m_tocButton);

  // 表示モード: 整形 / ソース / 両方 (コンボ)。
  // 既定の表示モード (Settings → Plugins → Markdown Viewer) は整形 or ソース。
  // connect 前に設定するので slot は走らない。実描画は loadFile → renderCurrent が行う。
  m_viewMode = Settings::instance().markdownViewerShowSource() ? ViewMode::Source
                                                               : ViewMode::Rendered;
  m_viewModeCombo = new QComboBox(m_toolbar);
  m_viewModeCombo->addItem(tr("Rendered"), int(ViewMode::Rendered));
  m_viewModeCombo->addItem(tr("Source"), int(ViewMode::Source));
  m_viewModeCombo->addItem(tr("Source + Rendered"), int(ViewMode::Both));
  m_viewModeCombo->setCurrentIndex(int(m_viewMode));
  ViewerHints::tag(m_viewModeCombo, QStringLiteral("viewer.markdown.toggle_source"),
                   tr("View mode (cycle: %1)"));
  m_viewModeCombo->setFocusPolicy(Qt::StrongFocus);
  connect(m_viewModeCombo, QOverload<int>::of(&QComboBox::activated), this, [this](int i) {
    setViewMode(ViewMode(m_viewModeCombo->itemData(i).toInt()));
  });
  m_toolbar->addWidget(m_viewModeCombo);

  // 拡大縮小 (倍率コンボ + 虫眼鏡 +/-)。PDF / 画像ビュアーと同じアイコン。
  m_zoomCombo = ViewerZoom::makeCombo(m_toolbar);
  m_zoomCombo->setToolTip(tr("Zoom level"));
  // 直接入力は確定 (Enter / プリセット選択) 時に反映する (途中の値で飛ばないように)。
  auto applyZoomText = [this]() {
    const int pct = ViewerZoom::parsePercent(m_zoomCombo->currentText());
    setZoomPercent(pct > 0 ? pct : m_zoomPercent);
  };
  connect(m_zoomCombo, QOverload<int>::of(&QComboBox::activated), this, applyZoomText);
  connect(m_zoomCombo->lineEdit(), &QLineEdit::editingFinished, this, applyZoomText);
  m_toolbar->addWidget(m_zoomCombo);
  m_zoomOutButton = ViewerZoom::makeButton(m_toolbar, /*zoomIn=*/false);
  ViewerHints::tag(m_zoomOutButton, QStringLiteral("viewer.markdown.zoom_out"), tr("Zoom out (%1)"));
  connect(m_zoomOutButton, &QToolButton::clicked, this, [this]() { zoomBy(-1); });
  m_toolbar->addWidget(m_zoomOutButton);
  m_zoomInButton = ViewerZoom::makeButton(m_toolbar, /*zoomIn=*/true);
  ViewerHints::tag(m_zoomInButton, QStringLiteral("viewer.markdown.zoom_in"), tr("Zoom in (%1)"));
  connect(m_zoomInButton, &QToolButton::clicked, this, [this]() { zoomBy(1); });
  m_toolbar->addWidget(m_zoomInButton);
  m_zoomResetButton = ViewerZoom::makeResetButton(m_toolbar);
  ViewerHints::tag(m_zoomResetButton, QStringLiteral("viewer.markdown.zoom_reset"), tr("Reset zoom to 100% (%1)"));
  connect(m_zoomResetButton, &QToolButton::clicked, this,
          [this]() { setZoomPercent(ViewerZoom::kDefaultPercent); });
  m_toolbar->addWidget(m_zoomResetButton);

  m_toolbar->addSeparator();

  // ───── 検索 (TextView と同じレイアウト) ─────
  auto* findLabel = new QLabel(tr("Find:"), m_toolbar);
  ViewerHints::tag(findLabel, QStringLiteral("viewer.markdown.find_focus"),
                   tr("Search text in this Markdown (%1)"));
  m_toolbar->addWidget(findLabel);

  m_findEdit = new QLineEdit(m_toolbar);
  ViewerHints::tag(m_findEdit, QStringLiteral("viewer.markdown.find_focus"),
                   tr("Search text  (%1)"), /*placeholder=*/true);
  ViewerHints::tag(m_findEdit, QStringLiteral("viewer.markdown.find_focus"),
                   tr("Search text in this Markdown (%1)"));
  m_findEdit->setClearButtonEnabled(true);
  m_findEdit->setFocusPolicy(Qt::StrongFocus);
  m_findEdit->setMinimumWidth(160);
  m_findEdit->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  m_findEdit->installEventFilter(this);
  m_toolbar->addWidget(m_findEdit);

  m_findPrevBtn = new QToolButton(m_toolbar);
  m_findPrevBtn->setIcon(QIcon(QStringLiteral(":/icons/toolbar/chevron-up.svg")));
  m_findPrevBtn->setToolTip(tr("Previous match (Shift+Enter)"));
  m_findPrevBtn->setFocusPolicy(Qt::StrongFocus);
  connect(m_findPrevBtn, &QToolButton::clicked,
          this,           &MarkdownView::findPrevious);
  m_toolbar->addWidget(m_findPrevBtn);

  m_findNextBtn = new QToolButton(m_toolbar);
  m_findNextBtn->setIcon(QIcon(QStringLiteral(":/icons/toolbar/chevron-down.svg")));
  m_findNextBtn->setToolTip(tr("Next match (Enter)"));
  m_findNextBtn->setFocusPolicy(Qt::StrongFocus);
  connect(m_findNextBtn, &QToolButton::clicked,
          this,           &MarkdownView::findNext);
  m_toolbar->addWidget(m_findNextBtn);

  // 大文字小文字区別トグル
  m_findCsButton = new QToolButton(m_toolbar);
  m_findCsButton->setCheckable(true);
  m_findCsButton->setIcon(QIcon(QStringLiteral(":/icons/toolbar/case-sensitive.svg")));
  ViewerHints::tag(m_findCsButton, QStringLiteral("viewer.markdown.toggle_case"),
                   tr("Toggle case-sensitive search (%1)"));
  m_findCsButton->setFocusPolicy(Qt::StrongFocus);
  m_toolbar->addWidget(m_findCsButton);

  m_findStatus = new QLabel(m_toolbar);
  m_findStatus->setMinimumWidth(80);
  m_toolbar->addWidget(m_findStatus);

  connect(m_findEdit, &QLineEdit::textChanged, this, [this](const QString&) {
    if (m_browser) m_browser->setExtraSelections({});
    if (m_findStatus) m_findStatus->clear();
  });
  connect(m_findCsButton, &QToolButton::toggled, this, [this](bool) {
    if (!m_findEdit || m_findEdit->text().isEmpty()) return;
    refreshMatchHighlights();
  });

  // Cmd/Ctrl+F のグローバルキャプチャ
  qApp->installEventFilter(this);

  // Enter キーでクリック扱いにするフィルタ (他ビュアーと同じ作法)。
  // m_findEdit には別途 eventFilter を install するのでこちらは届かない
  // (= 検索の Enter 動作は壊さない)。
  auto* clickFilter = new EnterClickFilter(this);
  clickFilter->installOnButtonsIn(m_toolbar);

  root->addWidget(m_toolbar);

  // 左: 目次サイドバー (既定は非表示) / 右: 本文。
  m_splitter = new QSplitter(Qt::Horizontal, this);
  m_splitter->setChildrenCollapsible(false);

  m_tocTree = new QTreeWidget(m_splitter);
  m_tocTree->setHeaderHidden(true);
  m_tocTree->setEditTriggers(QAbstractItemView::NoEditTriggers);
  m_tocTree->setMinimumWidth(160);
  m_tocTree->hide();
  m_tocTree->installEventFilter(this);
  connect(m_tocTree, &QTreeWidget::itemActivated, this, &MarkdownView::onTocActivated);
  connect(m_tocTree, &QTreeWidget::itemClicked,   this, &MarkdownView::onTocActivated);

  m_sourcePane = new QPlainTextEdit(m_splitter);
  m_sourcePane->setReadOnly(true);
  m_sourcePane->setLineWrapMode(QPlainTextEdit::WidgetWidth);
  m_sourcePane->setMinimumWidth(160);
  m_sourcePane->hide();
  m_sourcePane->installEventFilter(this);

  m_browser = new SafeLinks::SafeTextBrowser(m_splitter, /*allowLocalImages=*/true);
  // リンクはクリックで OS 既定ブラウザ。開くのは http / https / mailto だけ
  // (ファイルの中身は信頼できないので、任意の URL スキームを OS に渡さない)。
  SafeLinks::install(m_browser);
  m_browser->setReadOnly(true);

  m_splitter->setStretchFactor(0, 0);
  m_splitter->setStretchFactor(1, 1);
  m_splitter->setStretchFactor(2, 1);

  // 「両方」表示では、スクロール位置 (全体に対する割合) を左右で同期する。
  // 互いの setValue で往復しないよう、同期中フラグで抑える。
  auto syncScroll = [this](QScrollBar* from, QScrollBar* to) {
    connect(from, &QScrollBar::valueChanged, this, [this, from, to](int v) {
      if (m_syncingScroll || m_viewMode != ViewMode::Both) return;
      const int fromMax = from->maximum();
      m_syncingScroll = true;
      to->setValue(fromMax > 0 ? qRound(double(v) / fromMax * to->maximum()) : 0);
      m_syncingScroll = false;
    });
  };
  syncScroll(m_sourcePane->verticalScrollBar(), m_browser->verticalScrollBar());
  syncScroll(m_browser->verticalScrollBar(),    m_sourcePane->verticalScrollBar());
  root->addWidget(m_splitter, /*stretch*/ 1);

  setFocusProxy(m_browser);

  // 表示フォント + 本文 文字色 / 背景色 (テーマ依存: Settings → Plugins →
  // Markdown Viewer)。QTextDocument の既定フォントが本文の基準フォントになり、
  // 見出し等は相対サイズで描かれる。文字色 / 背景色はビューアのパレット
  // (Text / Base) に反映する。無効色のときはテーマ既定パレットに追従する。
  applyViewerAppearance();
  connect(&Settings::instance(), &Settings::settingsChanged, this, [this]() {
    applyViewerAppearance();
    renderCurrent();
  });
}

void MarkdownView::zoomBy(int direction) {
  setZoomPercent(ViewerZoom::stepPercent(m_zoomPercent, direction > 0));
}

void MarkdownView::setZoomPercent(int percent) {
  m_zoomPercent = ViewerZoom::clampPercent(percent);
  ViewerZoom::setComboPercent(m_zoomCombo, m_zoomPercent);
  // 見出し等は既定フォントからの相対サイズなので、再描画 (= 先頭へ戻る) せずに
  // 既定フォントの差し替えだけで追従する。
  applyViewerAppearance();
}

void MarkdownView::applyViewerAppearance() {
  Settings& s = Settings::instance();
  m_browser->document()->setDefaultFont(
    ViewerZoom::zoomedFont(s.markdownViewerFont(), m_zoomPercent));

  // テーマ既定パレットを起点に、明示指定された色だけ上書きする。
  QPalette pal = qApp->palette(m_browser);
  const QColor fg = s.markdownViewerForeground();
  const QColor bg = s.markdownViewerBackground();
  if (bg.isValid()) {
    pal.setColor(QPalette::Base,   bg);
    pal.setColor(QPalette::Window, bg);
  }
  if (fg.isValid()) {
    pal.setColor(QPalette::Text,       fg);
    pal.setColor(QPalette::WindowText, fg);
  }
  const QColor link = s.markdownViewerLinkColor();
  if (link.isValid()) {
    pal.setColor(QPalette::Link, link);
  }
  m_browser->setPalette(pal);
  if (m_sourcePane) {
    m_sourcePane->setFont(ViewerZoom::zoomedFont(s.markdownViewerFont(), m_zoomPercent));
    m_sourcePane->setPalette(pal);
  }
}

bool MarkdownView::loadFile(const QString& filePath) {
  PreparedLoad p = prepareLoad(filePath, m_encoding);
  if (!p.ok) return false;
  applyPreparedLoad(p);
  return true;
}

MarkdownView::PreparedLoad MarkdownView::prepareLoad(
    const QString& filePath,
    const QString& userEncoding,
    const std::atomic<bool>* cancelToken,
    qint64 maxBytes) {
  PreparedLoad r;
  r.filePath = filePath;

  auto cancelled = [&]() {
    return cancelToken && cancelToken->load(std::memory_order_acquire);
  };

  if (cancelled()) return r;

  QFile file(filePath);
  if (!file.open(QIODevice::ReadOnly)) {
    return r;
  }
  r.totalSize = file.size();
  if (maxBytes > 0 && r.totalSize > maxBytes) {
    r.data       = file.read(maxBytes);
    r.loadedSize = r.data.size();
  } else {
    r.data       = file.readAll();
    r.loadedSize = r.data.size();
  }
  file.close();

  if (cancelled()) return r;

  if (userEncoding.compare(QStringLiteral("Auto"), Qt::CaseInsensitive) == 0) {
    r.actualEncoding = detectEncoding(r.data);
  } else {
    r.actualEncoding = userEncoding;
  }

  if (cancelled()) return r;

  r.text = decodeBytes(r.data, r.actualEncoding);

  if (cancelled()) return r;

  // truncate された場合は末尾に注記 (生ソース末尾、整形表示には現れる)
  if (r.totalSize > r.loadedSize) {
    r.text.append(QStringLiteral("\n\n---\n_[truncated: showing first %1 of %2 bytes]_\n")
                    .arg(r.loadedSize).arg(r.totalSize));
  }

  r.ok = true;
  return r;
}

void MarkdownView::applyPreparedLoad(const PreparedLoad& r) {
  m_filePath       = r.filePath;
  m_data           = r.data;
  m_actualEncoding = r.actualEncoding;
  m_text           = r.text;
  m_totalSize      = r.totalSize;
  m_loadedSize     = r.loadedSize;

  // 相対パス画像 (`![alt](path)`) を Markdown ファイルのあるディレクトリ
  // 基準で解決できるよう、QTextBrowser に searchPaths を設定。
  if (!m_filePath.isEmpty()) {
    const QString dir = QFileInfo(m_filePath).absolutePath();
    m_browser->setSearchPaths({ dir });
  }

  renderCurrent();
}

void MarkdownView::renderCurrent() {
  if (!m_browser) return;
  if (m_sourcePane) {
    m_sourcePane->setPlainText(m_viewMode == ViewMode::Both ? m_text : QString());
    m_sourcePane->setVisible(m_viewMode == ViewMode::Both);
  }
  if (rawInBrowser()) {
    m_browser->setPlainText(m_text);
    // 整形表示 (setMarkdown) の直後だと、先頭ブロックの見出し書式 (太字 / 大きい
    // 文字 / headingLevel) が setPlainText の文字にも引き継がれてしまう。生ソース表示
    // は素のテキストなので、全体の文字書式とブロック書式を既定に戻す。
    QTextCursor reset(m_browser->document());
    reset.select(QTextCursor::Document);
    reset.setCharFormat(QTextCharFormat());
    reset.setBlockCharFormat(QTextCharFormat());
    reset.setBlockFormat(QTextBlockFormat());
  } else {
    // CommonMark + GFM 拡張 (テーブル / タスクリスト / 取り消し線 / autolink)
    m_browser->document()->setMarkdown(
      MarkdownSanitize::neutralizeRawHtml(m_text),
      QTextDocument::MarkdownDialectGitHub);
  }
  // 先頭にスクロールを戻す
  m_browser->moveCursor(QTextCursor::Start);
  m_browser->verticalScrollBar()->setValue(0);
  // 再描画後にハイライトを掛け直す (検索文字列が入っていれば)
  refreshMatchHighlights();
  rebuildToc();
}

void MarkdownView::rebuildToc() {
  if (!m_tocTree || !m_browser) return;
  m_tocTree->clear();

  // 整形表示 (単独) のときだけ見出しを拾う。ソース表示は見出し情報が無く、
  // 両方表示は目次ジャンプとソース側がずれるので対象外にする。
  if (m_viewMode == ViewMode::Rendered) {
    // 階層は見出しレベルの上がり下がりで組む。h1 を飛ばして h2 から始まる文書や
    // h2 → h4 のような飛びがあっても、直近の「より浅い見出し」の子にする。
    QList<QTreeWidgetItem*> stack;
    QList<int>              levels;
    for (QTextBlock b = m_browser->document()->begin(); b.isValid(); b = b.next()) {
      const int level = b.blockFormat().headingLevel();
      const QString title = b.text().trimmed();
      if (level < 1 || title.isEmpty()) continue;

      while (!levels.isEmpty() && levels.last() >= level) {
        levels.removeLast();
        stack.removeLast();
      }
      auto* item = stack.isEmpty() ? new QTreeWidgetItem(m_tocTree)
                                   : new QTreeWidgetItem(stack.last());
      item->setText(0, title);
      item->setData(0, Qt::UserRole, b.blockNumber());
      stack.append(item);
      levels.append(level);
    }
    m_tocTree->expandAll();
  }

  const bool has = m_tocTree->topLevelItemCount() > 0;
  if (m_tocButton) {
    // 使えなくなるとき (見出し無し / 整形単独以外) は、開いているパネルも畳む。
    if (!has && m_tocButton->isChecked()) m_tocButton->setChecked(false);
    m_tocButton->setEnabled(has);
  }
}

void MarkdownView::onTocToggled(bool visible) {
  if (!m_tocTree || !m_splitter) return;
  m_tocTree->setVisible(visible);
  if (visible && !m_tocSized) {
    m_tocSized = true;
    const int total  = m_splitter->width();
    const int panelW = qMin(240, total / 3);
    m_splitter->setSizes({panelW, total - panelW});
  }
  // 開いたらツリーにフォーカス (矢印 + Enter で移動できる)。閉じたら本文へ戻す。
  if (visible) {
    m_tocTree->setFocus();
    if (!m_tocTree->currentItem() && m_tocTree->topLevelItemCount() > 0) {
      m_tocTree->setCurrentItem(m_tocTree->topLevelItem(0));
    }
  } else if (m_browser) {
    m_browser->setFocus();
  }
}

void MarkdownView::onTocActivated(QTreeWidgetItem* item) {
  if (!item || !m_browser) return;
  const QTextBlock block =
    m_browser->document()->findBlockByNumber(item->data(0, Qt::UserRole).toInt());
  if (!block.isValid()) return;
  // 見出しが本文ビューの先頭に来るようにスクロールする。
  const QRectF rect =
    m_browser->document()->documentLayout()->blockBoundingRect(block);
  m_browser->verticalScrollBar()->setValue(qRound(rect.top()));
  QTextCursor c(block);
  m_browser->setTextCursor(c);
}

void MarkdownView::setViewMode(ViewMode mode) {
  if (m_viewModeCombo) m_viewModeCombo->setCurrentIndex(int(mode));
  if (m_viewMode == mode) return;
  m_viewMode = mode;
  renderCurrent();
  if (mode == ViewMode::Both && m_splitter && m_sourcePane) {
    // 目次が開いていればそれを除いた幅を、ソースと整形で半々にする。
    const int toc   = m_tocTree && m_tocTree->isVisible() ? m_tocTree->width() : 0;
    const int rest  = qMax(0, m_splitter->width() - toc);
    m_splitter->setSizes({toc, rest / 2, rest - rest / 2});
  }
}

void MarkdownView::cycleViewMode() {
  switch (m_viewMode) {
    case ViewMode::Rendered: setViewMode(ViewMode::Source);   break;
    case ViewMode::Source:   setViewMode(ViewMode::Both);     break;
    case ViewMode::Both:     setViewMode(ViewMode::Rendered); break;
  }
}

void MarkdownView::clearContent() {
  m_filePath.clear();
  m_data.clear();
  m_text.clear();
  m_totalSize = 0;
  m_loadedSize = 0;
  if (m_browser) {
    m_browser->setExtraSelections({});
    m_browser->clear();
  }
  if (m_sourcePane) m_sourcePane->clear();
  rebuildToc();
  if (m_findEdit)   m_findEdit->clear();
  if (m_findStatus) m_findStatus->clear();
}

// ---------- 検索 ----------

void MarkdownView::focusFindInput() {
  if (!m_findEdit) return;
  if (m_browser) {
    // ブラウザ側で選択中のテキストがあれば検索ボックスに流し込む。
    const QString sel = m_browser->textCursor().selectedText();
    if (!sel.isEmpty() && !sel.contains(QChar(0x2029))) {
      m_findEdit->setText(sel);
    }
  }
  m_findEdit->setFocus(Qt::ShortcutFocusReason);
  m_findEdit->selectAll();
}

void MarkdownView::findNext()     { findInDirection(false); }
void MarkdownView::findPrevious() { findInDirection(true); }

void MarkdownView::findInDirection(bool backward) {
  if (!m_browser || !m_findEdit) return;
  const QString needle = m_findEdit->text();
  if (needle.isEmpty()) {
    m_browser->setExtraSelections({});
    if (m_findStatus) m_findStatus->clear();
    return;
  }
  refreshMatchHighlights();

  QTextDocument::FindFlags flags;
  if (backward) flags |= QTextDocument::FindBackward;
  if (m_findCsButton && m_findCsButton->isChecked()) {
    flags |= QTextDocument::FindCaseSensitively;
  }

  // QTextBrowser::find は現在カーソル位置から検索して見つけたら true。
  // 末端まで来たら反対端から検索しなおして wrap-around。
  if (!m_browser->find(needle, flags)) {
    QTextCursor cur = m_browser->textCursor();
    cur.movePosition(backward ? QTextCursor::End : QTextCursor::Start);
    m_browser->setTextCursor(cur);
    m_browser->find(needle, flags);
  }
}

void MarkdownView::refreshMatchHighlights() {
  if (!m_browser || !m_findEdit) return;
  const QString needle = m_findEdit->text();
  QList<QTextEdit::ExtraSelection> selections;
  if (needle.isEmpty()) {
    m_browser->setExtraSelections(selections);
    if (m_findStatus) m_findStatus->clear();
    return;
  }

  QTextDocument::FindFlags flags;
  if (m_findCsButton && m_findCsButton->isChecked()) {
    flags |= QTextDocument::FindCaseSensitively;
  }

  QTextCharFormat fmt;
  fmt.setBackground(QColor(255, 235, 100));   // 黄色系のハイライト
  fmt.setForeground(QColor(0, 0, 0));

  QTextDocument* doc = m_browser->document();
  QTextCursor cur(doc);
  while (true) {
    cur = doc->find(needle, cur, flags);
    if (cur.isNull()) break;
    QTextEdit::ExtraSelection sel;
    sel.cursor = cur;
    sel.format = fmt;
    selections.append(sel);
  }
  m_browser->setExtraSelections(selections);
  if (m_findStatus) {
    if (selections.isEmpty()) m_findStatus->setText(tr("Not found"));
    else                      m_findStatus->setText(tr("%1 matches").arg(selections.size()));
  }
}

bool MarkdownView::eventFilter(QObject* watched, QEvent* event) {
  // Ctrl/Cmd + ホイール: QTextBrowser 標準のズームはウィジェットのフォントを
  // 書き換えて設定フォントを失うので、zoomBy に統一する。
  if (m_browser && watched == m_browser->viewport() && event->type() == QEvent::Wheel) {
    auto* we = static_cast<QWheelEvent*>(event);
    if (we->modifiers() & Qt::ControlModifier) {
      const int dy = we->angleDelta().y();
      if (dy != 0) {
        zoomBy(dy > 0 ? 1 : -1);
      }
      return true;
    }
  }
  if (watched == m_findEdit && event->type() == QEvent::KeyPress) {
    auto* ke = static_cast<QKeyEvent*>(event);
    if (ke->key() == Qt::Key_Escape) {
      if (m_browser) m_browser->setFocus(Qt::OtherFocusReason);
      return true;
    }
    if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
      if (ke->modifiers() & Qt::ShiftModifier) findPrevious();
      else                                     findNext();
      return true;
    }
  }
  // 目次ツリーの Enter: 項目へジャンプして吸収する (QTreeWidget は Enter を
  // activated で通知したあと event を ignore するため、親に伝わってビュアーが閉じる)。
  if (watched == m_tocTree && event->type() == QEvent::KeyPress) {
    auto* ke = static_cast<QKeyEvent*>(event);
    if (ke->key() == Qt::Key_Return || ke->key() == Qt::Key_Enter) {
      onTocActivated(m_tocTree->currentItem());
      return true;
    }
  }
  if (event->type() == QEvent::ShortcutOverride
      || event->type() == QEvent::KeyPress) {
    auto* ke = static_cast<QKeyEvent*>(event);
    const QKeySequence seq = ViewerShortcutMap::sequenceForEvent(ke);
    const QString cmd =
      ViewerShortcutMap::isTypingIntoTextField(ke) ? QString() : m_shortcuts.commandForSeq(seq);
    if (!cmd.isEmpty() && isVisible() && window() && window()->isActiveWindow()) {
      if (event->type() == QEvent::KeyPress) {
        dispatchViewerCommand(cmd);
      }
      event->accept();
      return true;
    }
  }
  return QWidget::eventFilter(watched, event);
}

void MarkdownView::applyShortcutBindings(const QVariantMap& bindings) {
  m_shortcuts.applyBindings(bindings);
  ViewerHints::refresh(this, m_shortcuts);
}

void MarkdownView::dispatchViewerCommand(const QString& cmd) {
  if (cmd == QLatin1String("viewer.markdown.find_focus")) {
    focusFindInput();
  } else if (cmd == QLatin1String("viewer.markdown.toggle_source")) {
    cycleViewMode();
  } else if (cmd == QLatin1String("viewer.markdown.toggle_toc")) {
    if (m_tocButton && m_tocButton->isEnabled()) m_tocButton->toggle();
  } else if (cmd == QLatin1String("viewer.markdown.zoom_in")) {
    zoomBy(1);
  } else if (cmd == QLatin1String("viewer.markdown.zoom_out")) {
    zoomBy(-1);
  } else if (cmd == QLatin1String("viewer.markdown.zoom_reset")) {
    setZoomPercent(ViewerZoom::kDefaultPercent);
  } else if (cmd == QLatin1String("viewer.markdown.toggle_case")) {
    if (m_findCsButton) m_findCsButton->toggle();
  }
}

QString MarkdownView::statusInfo() const {
  if (m_filePath.isEmpty()) return QString();
  const qint64 lines = m_text.count(QLatin1Char('\n')) + 1;
  const QFileInfo fi(m_filePath);
  QString s = tr("%1 lines · %2 · %3")
                .arg(QLocale().toString(lines))
                .arg(m_actualEncoding.isEmpty()
                       ? QStringLiteral("?")
                       : m_actualEncoding)
                .arg(QLocale(QLocale::English).formattedDataSize(fi.size()));
  if (m_totalSize > m_loadedSize) {
    s += QStringLiteral(" · [truncated]");
  }
  return s;
}

} // namespace Farman
