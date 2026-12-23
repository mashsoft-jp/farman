#include "SlideshowView.h"
#include "ViewerPanel.h"
#include "utils/EnterClickFilter.h"
#include <QAbstractSpinBox>
#include <QApplication>
#include <QCloseEvent>
#include <QComboBox>
#include <QFileInfo>
#include <QIcon>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QStatusBar>
#include <QToolBar>
#include <QToolButton>
#include <QVBoxLayout>

namespace Farman {

SlideshowView::SlideshowView(QWidget* parent)
  : QWidget(parent) {
  m_controller = new SlideshowController(
    [this](const QString& path) { return openFile(path); }, this);
  setupUi();

  connect(m_controller, &SlideshowController::currentChanged, this, [this]() {
    applyPausedToView();
    updateBar();
  });
  connect(m_controller, &SlideshowController::pausedChanged, this, [this]() {
    applyPausedToView();
    updateBar();
  });
  connect(m_controller, &SlideshowController::finished, this,
          &SlideshowView::finished);
}

void SlideshowView::setupUi() {
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  layout->setSpacing(0);

  m_panel = new ViewerPanel(this);
  m_panel->setSeamlessSwitching(true);
  layout->addWidget(m_panel, 1);
  setFocusProxy(m_panel);
  connect(m_panel, &ViewerPanel::viewerStatusChanged,
          this, &SlideshowView::statusChanged);
  connect(m_panel, &ViewerPanel::viewerMessage,
          this, &SlideshowView::viewerMessage);

  auto* bar = new QToolBar(this);
  bar->setMovable(false);
  bar->setFloatable(false);
  bar->setIconSize(QSize(20, 20));
  applyToolbarStyle(bar);

  // キーでも同じ操作ができるので、フォーカスはビュアーに置いたままにする。
  auto addButton = [this, bar](const QString& icon, const QString& toolTip) {
    auto* button = new QToolButton(bar);
    button->setIcon(QIcon(QStringLiteral(":/icons/toolbar/") + icon));
    button->setToolTip(toolTip);
    button->setFocusPolicy(Qt::NoFocus);
    bar->addWidget(button);
    return button;
  };
  m_prevButton  = addButton(QStringLiteral("chevron-left.svg"),  tr("Previous file (←)"));
  m_pauseButton = addButton(QStringLiteral("pause.svg"),         QString());
  m_nextButton  = addButton(QStringLiteral("chevron-right.svg"), tr("Next file (→)"));
  m_stopButton  = addButton(QStringLiteral("stop.svg"),          tr("Stop the slideshow (Esc)"));
  m_countLabel  = new QLabel(bar);
  m_countLabel->setContentsMargins(8, 0, 0, 0);
  bar->addWidget(m_countLabel);
  layout->addWidget(bar);

  connect(m_prevButton,  &QToolButton::clicked, m_controller, &SlideshowController::previous);
  connect(m_pauseButton, &QToolButton::clicked, m_controller, &SlideshowController::togglePaused);
  connect(m_nextButton,  &QToolButton::clicked, m_controller, &SlideshowController::next);
  connect(m_stopButton,  &QToolButton::clicked, this,         &SlideshowView::stop);
  updateBar();
}

void SlideshowView::start(const QStringList& files, int startIndex,
                          int intervalMs, bool loop) {
  qApp->installEventFilter(this);
  m_controller->start(files, startIndex, intervalMs, loop);
}

void SlideshowView::stop() {
  // stop() が読み込みの終わりを待つことになったとき、長く待たせないよう中断する。
  // 停止の要求を先に出さないと、中断が「開けなかったファイル」として扱われ、
  // 次のファイルを読み始めてしまう。
  const bool loading = m_controller->isLoading();
  m_controller->stop();
  if (loading) m_panel->cancelCurrentLoad();
}

QString SlideshowView::currentViewerName() const {
  return m_panel->currentViewerName();
}

SlideshowController::OpenResult SlideshowView::openFile(const QString& filePath) {
  SlideshowController::OpenResult result;
  // フォーカスが別の場所 (設定ダイアログなど) にあるときは奪わない。
  const QWidget* focus = QApplication::focusWidget();
  const bool hadFocus = !focus || focus == this || isAncestorOf(focus);

  result.ok = m_panel->openFile(filePath);
  if (!result.ok) return result;
  if (hadFocus) m_panel->setFocus();

  // 再生の終わりを知らせる約束は任意で、持たないビュアーは表示時間で送る。
  // プラグインは別ライブラリなので、型に依存せず名前で調べてつなぐ。
  // ビューの処理の途中で次のファイルへ切り替えないよう、キュー経由で受ける。
  QWidget* view = m_panel->currentView();
  const QMetaObject* mo = view->metaObject();
  const auto type = static_cast<Qt::ConnectionType>(Qt::QueuedConnection | Qt::UniqueConnection);
  if (mo->indexOfSignal("playbackFinished()") >= 0) {
    connect(view, SIGNAL(playbackFinished()), this, SLOT(onPlaybackFinished()), type);
  }
  if (mo->indexOfSignal("playbackLoopFinished()") >= 0) {
    connect(view, SIGNAL(playbackLoopFinished()), this, SLOT(onPlaybackLoopFinished()), type);
  }
  if (mo->indexOfSignal("playbackFailed()") >= 0) {
    connect(view, SIGNAL(playbackFailed()), this, SLOT(onPlaybackFailed()), type);
  }
  if (mo->indexOfMethod("setSlideshowMode(bool)") >= 0) {
    QMetaObject::invokeMethod(view, "setSlideshowMode", Qt::DirectConnection,
                              Q_RETURN_ARG(bool, result.selfTimed), Q_ARG(bool, true));
  }
  return result;
}

// 切り替えた後に、前のビューから遅れて届いた知らせは無視する。
void SlideshowView::onPlaybackFinished() {
  if (sender() == m_panel->currentView()) m_controller->onPlaybackFinished();
}

void SlideshowView::onPlaybackLoopFinished() {
  if (sender() == m_panel->currentView()) m_controller->onPlaybackLoopFinished();
}

void SlideshowView::onPlaybackFailed() {
  if (sender() == m_panel->currentView()) m_controller->onPlaybackFailed();
}

void SlideshowView::applyPausedToView() {
  QWidget* view = m_panel->currentView();
  if (view && view->metaObject()->indexOfMethod("setSlideshowPaused(bool)") >= 0) {
    QMetaObject::invokeMethod(view, "setSlideshowPaused", Qt::DirectConnection,
                              Q_ARG(bool, m_controller->isPaused()));
  }
}

void SlideshowView::updateBar() {
  const bool paused = m_controller->isPaused();
  m_pauseButton->setIcon(QIcon(paused ? QStringLiteral(":/icons/toolbar/play.svg")
                                      : QStringLiteral(":/icons/toolbar/pause.svg")));
  m_pauseButton->setToolTip(paused ? tr("Resume (Space)") : tr("Pause (Space)"));
  const int index = m_controller->currentIndex();
  QString text;
  if (index >= 0) {
    text = QStringLiteral("%1 / %2").arg(index + 1).arg(m_controller->count());
    if (paused) text += QStringLiteral("  ") + tr("Paused");
  }
  m_countLabel->setText(text);
}

bool SlideshowView::handleSlideshowKey(int key) {
  switch (key) {
    case Qt::Key_Space: m_controller->togglePaused(); return true;
    case Qt::Key_Left:  m_controller->previous();     return true;
    case Qt::Key_Right: m_controller->next();         return true;
    default:            return false;
  }
}

bool SlideshowView::eventFilter(QObject* watched, QEvent* event) {
  const bool isKey = event->type() == QEvent::KeyPress;
  if (!isKey && event->type() != QEvent::ShortcutOverride) {
    return QWidget::eventFilter(watched, event);
  }
  auto* widget = qobject_cast<QWidget*>(watched);
  if (!m_controller->isActive() || !widget
      || (widget != this && !isAncestorOf(widget))) {
    return QWidget::eventFilter(watched, event);
  }
  // 入力欄 (ページ番号や検索など) を使っている間は、そちらのキーを優先する。
  if (qobject_cast<QLineEdit*>(widget) || qobject_cast<QAbstractSpinBox*>(widget)
      || qobject_cast<QComboBox*>(widget)) {
    return QWidget::eventFilter(watched, event);
  }
  auto* key = static_cast<QKeyEvent*>(event);
  if ((key->modifiers() & ~Qt::KeypadModifier) != Qt::NoModifier) {
    return QWidget::eventFilter(watched, event);
  }
  if (!isKey) {
    // メニューのショートカットに取られる前に、KeyPress として届けさせる。
    if (key->key() == Qt::Key_Space || key->key() == Qt::Key_Left
        || key->key() == Qt::Key_Right) {
      event->accept();
      return true;
    }
    return QWidget::eventFilter(watched, event);
  }
  if (key->isAutoRepeat() && key->key() == Qt::Key_Space) return true;
  return handleSlideshowKey(key->key()) || QWidget::eventFilter(watched, event);
}

void SlideshowView::keyPressEvent(QKeyEvent* event) {
  // 通常のビュアーと同じく Esc / Enter でファイル一覧へ戻る。
  if (event->key() == Qt::Key_Escape || event->key() == Qt::Key_Return
      || event->key() == Qt::Key_Enter) {
    stop();
    return;
  }
  QWidget::keyPressEvent(event);
}

SlideshowWindow::SlideshowWindow(SlideshowView* view, QWidget* parent)
  : QMainWindow(parent)
  , m_view(view) {
  setWindowFlag(Qt::Window, true);
  setCentralWidget(view);
  setWindowTitle(tr("Slideshow"));
  auto* statusLabel = new QLabel(this);
  statusBar()->addPermanentWidget(statusLabel);
  connect(view, &SlideshowView::statusChanged, this,
          [this, statusLabel](const QString& path, const QString& summary) {
    setWindowTitle(tr("Slideshow - %1").arg(QFileInfo(path).fileName()));
    statusLabel->setText(summary);
  });
  connect(view, &SlideshowView::viewerMessage, this, [this](const QString& message) {
    statusBar()->showMessage(message, 3000);
  });
  resize(880, 640);
}

void SlideshowWindow::closeEvent(QCloseEvent* event) {
  // 拒否するとアプリ全体の終了まで取り消される (macOS の Cmd+Q)。閉じても隠れるだけで、
  // 破棄はされない。
  event->accept();
  m_view->stop();
}

} // namespace Farman
