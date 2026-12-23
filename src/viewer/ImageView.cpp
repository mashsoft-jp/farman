#include "ImageView.h"
#include "PsdReader.h"
#include "AiReader.h"
#include "settings/Settings.h"
#include "viewer/ViewerShortcutMap.h"
#include "viewer/ViewerHints.h"
#include "viewer/ViewerZoom.h"
#include "keybinding/ViewerCommands.h"
#include "utils/ExifReader.h"

#include <QClipboard>
#include <QComboBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QFontDatabase>
#include <QGuiApplication>
#include <QPlainTextEdit>
#include <QSplitter>
#include <QToolButton>
#include "utils/EnterClickFilter.h"
#include <QEvent>
#include <QFileInfo>
#include <QKeyEvent>
#include <QHBoxLayout>
#include <QAction>
#include <QToolBar>
#include <QColorSpace>
#include <QImage>
#include <QImageReader>
#include <QLabel>
#include <QLocale>
#include <QMovie>
#include <QTimer>
#include <QPainter>
#include <QPaintEvent>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QVBoxLayout>

namespace Farman {

namespace {

// コマ番号の入力欄。前 / 次のコマのキー (設定で再割り当て可能) を入力欄の中でも
// 効かせ、Enter は値を確定するだけにして親へ流さない (流すと本体内ビュアーが
// 「Enter でファイル一覧へ戻る」と解釈して閉じてしまう)。
class FrameSpinBox : public QSpinBox {
public:
  using QSpinBox::QSpinBox;

  // ImageView が保持するショートカットマップを指す (push で更新されると
  // ここからも最新が見える)。
  void setShortcutMap(const ViewerShortcutMap* map) { m_shortcutMap = map; }

protected:
  void keyPressEvent(QKeyEvent* event) override {
    const QKeySequence seq = ViewerShortcutMap::sequenceForEvent(event);
    const QString cmd =
      m_shortcutMap ? m_shortcutMap->commandForSeq(seq) : QString();
    if (cmd == QLatin1String("viewer.image.prev_frame")) {
      stepBy(-1);
      event->accept();
      return;
    }
    if (cmd == QLatin1String("viewer.image.next_frame")) {
      stepBy(+1);
      event->accept();
      return;
    }
    QSpinBox::keyPressEvent(event);
    if (event->key() == Qt::Key_Return || event->key() == Qt::Key_Enter) {
      event->accept();
    }
  }

private:
  const ViewerShortcutMap* m_shortcutMap = nullptr;
};

} // namespace

// 画像描画ウィジェット。背景 (チェック柄 / 単色) と画像を自前描画する。
class ImageDisplay : public QWidget {
public:
  // host: ImageView 本体への参照 (ローカルの透明モードを取得するため)
  explicit ImageDisplay(QWidget* parent, ImageView* host)
    : QWidget(parent), m_host(host) {
    setAutoFillBackground(false);
  }

  // 静止画モード: pixmap セット (movie はクリア)
  void setStaticPixmap(const QPixmap& p) {
    m_movie = nullptr;
    m_pixmap = p;
    updateGeometryAndPaint();
  }

  // アニメモード: 外部所有の QMovie を表示。frameChanged で再描画。
  void setMovie(QMovie* movie) {
    m_movie = movie;
    if (m_movie) {
      m_pixmap = m_movie->currentPixmap();
      // QMovie はサイズが分かっていないこともあるので、初期サイズは pixmap から
      QObject::connect(m_movie, &QMovie::frameChanged, this, [this](int) {
        if (m_movie) {
          m_pixmap = m_movie->currentPixmap();
        }
        update();
      });
    }
    updateGeometryAndPaint();
  }

  void clearImage() {
    m_movie = nullptr;
    m_pixmap = QPixmap();
    updateGeometryAndPaint();
  }

  void setZoomPercent(int percent) {
    m_zoomPercent = qBound(1, percent, 1000);
    m_fit = false;
    updateGeometryAndPaint();
  }
  void setFitToWindow(bool fit) {
    m_fit = fit;
    updateGeometryAndPaint();
  }
  // 0 / 90 / 180 / 270 度のいずれか (時計回り)。それ以外は 360 で正規化。
  void setRotation(int deg) {
    m_rotation = ((deg % 360) + 360) % 360;
    updateGeometryAndPaint();
  }
  int rotation() const { return m_rotation; }

  // viewport (= QScrollArea のビューポート) を渡す。Fit 計算で使う。
  void setViewportWidget(QWidget* viewport) { m_viewport = viewport; }

  // Fit 時に算出される実効ズーム % (UI 表示用)。
  int effectiveZoomPercent() const {
    const QSize ds = displaySize();
    if (m_pixmap.isNull() || ds.isEmpty()) return m_zoomPercent;
    // 回転を考慮した自然サイズで割り戻す (= ユーザが「実画像の X%」と
    // 認識するスケール。回転して幅高さが入れ替わったあとでも同じ実画像基準)
    QSize natural = m_pixmap.size();
    if (m_rotation == 90 || m_rotation == 270) natural.transpose();
    const double rx = static_cast<double>(ds.width())  / natural.width();
    const double ry = static_cast<double>(ds.height()) / natural.height();
    return qMax(1, static_cast<int>(qRound(qMin(rx, ry) * 100)));
  }

  // 親ウィジェットのリサイズを反映するため呼ばれる (Fit 時のスケール再計算と、
  // 非 Fit 時の背景フィル用に常に呼び出す)。
  void onViewportResized() {
    updateGeometryAndPaint();
  }

protected:
  void paintEvent(QPaintEvent* event) override {
    QPainter p(this);
    paintBackground(p, event->rect());
    if (!m_pixmap.isNull()) {
      const QSize ds = displaySize();
      // ターゲット矩形は浮動小数点 (QRectF) で計算する。
      // QRect::center() を使うと整数座標になり、偶数幅/高さの 90/270 度回転で
      // 1px 端が欠ける問題が出るため、QPointF 中心 + QRectF 描画にする。
      const QRectF target((width()  - ds.width())  / 2.0,
                          (height() - ds.height()) / 2.0,
                          ds.width(), ds.height());
      if (m_rotation == 0) {
        p.drawPixmap(target, m_pixmap, QRectF(m_pixmap.rect()));
      } else {
        // 回転描画: ターゲット矩形の中心を回転中心にして QPainter::rotate。
        // 描画矩形は「回転前のサイズ」= ds を 90 度ごとに転置したもの。
        const QPointF center(target.left() + target.width()  / 2.0,
                             target.top()  + target.height() / 2.0);
        p.save();
        p.translate(center);
        p.rotate(m_rotation);
        QSize unrotatedSize = ds;
        if (m_rotation == 90 || m_rotation == 270) unrotatedSize.transpose();
        const QRectF drawRect(-unrotatedSize.width()  / 2.0,
                              -unrotatedSize.height() / 2.0,
                               unrotatedSize.width(),
                               unrotatedSize.height());
        p.drawPixmap(drawRect, m_pixmap, QRectF(m_pixmap.rect()));
        p.restore();
      }
    }
  }

private:
  QSize displaySize() const {
    if (m_pixmap.isNull()) return QSize();
    // 回転後の自然サイズ (= 外接矩形)。90 / 270 度では幅と高さが入れ替わる。
    QSize natural = m_pixmap.size();
    if (m_rotation == 90 || m_rotation == 270) natural.transpose();
    if (m_fit && m_viewport) {
      const QSize avail = m_viewport->size();
      return natural.scaled(avail, Qt::KeepAspectRatio);
    }
    return natural * (m_zoomPercent / 100.0);
  }

  void updateGeometryAndPaint() {
    QSize image = displaySize();
    QSize s = image;
    // 透明部分の背景でビューポート全体を埋めるため、Fit でなくても画像が
    // ビューポートより小さい場合はウィジェットをビューポートサイズまで広げる
    if (m_viewport) {
      const QSize vp = m_viewport->size();
      s.setWidth(qMax(s.width(),  vp.width()));
      s.setHeight(qMax(s.height(), vp.height()));
    }
    if (s.isEmpty()) s = QSize(1, 1);
    resize(s);
    update();
  }

  void paintBackground(QPainter& p, const QRect& rect) {
    const Settings& s = Settings::instance();
    // モードはローカル上書きを優先 (ImageView 経由で取得)、色は Settings 由来
    const ImageTransparencyMode mode =
      m_host ? m_host->transparencyMode() : s.imageViewerTransparencyMode();
    if (mode == ImageTransparencyMode::SolidColor) {
      p.fillRect(rect, s.imageViewerSolidColor());
      return;
    }
    // チェック柄 (16px) — 2 つの色は Settings から取得
    const int cell = 16;
    const QColor c1 = s.imageViewerCheckerColor1();
    const QColor c2 = s.imageViewerCheckerColor2();
    const int x0 = (rect.left() / cell) * cell;
    const int y0 = (rect.top()  / cell) * cell;
    for (int y = y0; y <= rect.bottom(); y += cell) {
      for (int x = x0; x <= rect.right(); x += cell) {
        const bool odd = ((x / cell) + (y / cell)) & 1;
        p.fillRect(QRect(x, y, cell, cell), odd ? c2 : c1);
      }
    }
  }

  QPixmap         m_pixmap;
  QMovie*         m_movie    = nullptr;
  int             m_zoomPercent = 100;
  bool            m_fit         = false;
  // 表示時の回転角度 (0/90/180/270、時計回り)。ファイルそのものは変更しない、
  // 画面表示だけの一時状態。ファイル切替で 0 にリセット。
  int             m_rotation    = 0;
  QPointer<QWidget> m_viewport;
  ImageView*      m_host = nullptr;
};

// ---------- ImageView ----------

ImageView::ImageView(QWidget* parent)
  : QWidget(parent)
{
  setupUi();
  syncFromSettings();
  applyDisplayState();

  connect(&Settings::instance(), &Settings::settingsChanged, this, [this] {
    // スライドショー中は、設定の変更で再生や表示サイズを元に戻さない。
    const bool fit       = m_fitToWindow;
    const bool animation = m_animation;
    syncFromSettings();
    if (m_slideshow) {
      setFitToWindow(fit);
      if (m_animButton->isEnabled()) m_animButton->setChecked(animation);
    }
    applyDisplayState();
    if (m_display) m_display->update();
  });
}

void ImageView::setupUi() {
  QVBoxLayout* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  // ツールバー (メインウィンドウのツールバーと同じ QToolBar を使う)。
  // QToolButton はメイン側と同じ視覚スタイル (autoRaise / hover 等) になる。
  m_toolbar = new QToolBar(this);
  m_toolbar->setMovable(false);
  m_toolbar->setFloatable(false);
  m_toolbar->setIconSize(QSize(20, 20));
  // フォーカス枠 + checkable の押下状態 + ホバー。共通スタイル。
  applyToolbarStyle(m_toolbar);

  // ショートカットは設定で再割り当て可能。ツールチップには現在の割当を載せる。
  const QString zoomInScut = viewerCommandDefaultKeyText(QStringLiteral("viewer.image.zoom_in"));
  const QString zoomOutScut = viewerCommandDefaultKeyText(QStringLiteral("viewer.image.zoom_out"));
  const QString zoomHint =
    QStringLiteral("%1 / %2").arg(zoomOutScut, zoomInScut);

  // ズーム倍率ラベル。ショートカットはラベルには併記せずツールチップで案内する。
  QLabel* zoomLabel = new QLabel(tr("Zoom:"), m_toolbar);
  zoomLabel->setToolTip(tr("Zoom level (%1)").arg(zoomHint));
  m_toolbar->addWidget(zoomLabel);
  m_zoomCombo = new QComboBox(m_toolbar);
  m_zoomCombo->setEditable(true);
  m_zoomCombo->setToolTip(tr("Zoom level (%1)").arg(zoomHint));
  for (int p : { 25, 50, 75, 100, 200 }) {
    m_zoomCombo->addItem(QString::number(p) + QLatin1Char('%'), p);
  }
  m_zoomCombo->setFocusPolicy(Qt::StrongFocus);
  m_toolbar->addWidget(m_zoomCombo);

  // 虫眼鏡 +/- ボタン (PDF ビュアーと同じアイコン)。キーボードの zoom_in / zoom_out と
  // 同じ stepZoom (25% 刻み、Fit 中は解除して手動ズームへ) を呼ぶ。
  m_zoomOutButton = ViewerZoom::makeButton(m_toolbar, /*zoomIn=*/false);
  ViewerHints::tag(m_zoomOutButton, QStringLiteral("viewer.image.zoom_out"), tr("Zoom out (%1)"));
  connect(m_zoomOutButton, &QToolButton::clicked, this, [this]() { stepZoom(false); });
  m_toolbar->addWidget(m_zoomOutButton);
  m_zoomInButton = ViewerZoom::makeButton(m_toolbar, /*zoomIn=*/true);
  ViewerHints::tag(m_zoomInButton, QStringLiteral("viewer.image.zoom_in"), tr("Zoom in (%1)"));
  connect(m_zoomInButton, &QToolButton::clicked, this, [this]() { stepZoom(true); });
  m_toolbar->addWidget(m_zoomInButton);
  m_zoomResetButton = ViewerZoom::makeResetButton(m_toolbar);
  ViewerHints::tag(m_zoomResetButton, QStringLiteral("viewer.image.zoom_reset"), tr("Reset zoom to 100% (%1)"));
  connect(m_zoomResetButton, &QToolButton::clicked, this, [this]() { resetZoom(); });
  m_toolbar->addWidget(m_zoomResetButton);

  // 「ウィンドウに合わせる」(checkable + アイコン)。チェック ON で fitToWindow。
  m_fitButton = new QToolButton(m_toolbar);
  m_fitButton->setCheckable(true);
  m_fitButton->setIcon(QIcon(QStringLiteral(":/icons/toolbar/fit-to-window.svg")));
  ViewerHints::tag(m_fitButton, QStringLiteral("viewer.image.toggle_fit"), tr("Fit to Window (%1)"));
  m_fitButton->setFocusPolicy(Qt::StrongFocus);
  m_fitButtonAction = m_toolbar->addWidget(m_fitButton);

  // 再生 / 停止 (アニメ画像のみ)。OFF なら ▶、ON なら ⏸ アイコン。
  m_animButton = new QToolButton(m_toolbar);
  m_animButton->setCheckable(true);
  m_animButton->setIcon(QIcon(QStringLiteral(":/icons/toolbar/play.svg")));
  ViewerHints::tag(m_animButton, QStringLiteral("viewer.image.toggle_animation"),
    tr("Play / Pause animation (GIF / WebP) (%1)"));
  m_animButton->setFocusPolicy(Qt::StrongFocus);
  m_toolbar->addWidget(m_animButton);

  // 完全停止 (アニメ画像のみ)。一時停止と違い、先頭のコマへ戻す。
  m_animStopButton = new QToolButton(m_toolbar);
  m_animStopButton->setIcon(QIcon(QStringLiteral(":/icons/toolbar/stop.svg")));
  ViewerHints::tag(m_animStopButton, QStringLiteral("viewer.image.stop_animation"),
    tr("Stop animation and return to the first frame (%1)"));
  m_animStopButton->setFocusPolicy(Qt::StrongFocus);
  m_animStopButton->setEnabled(false);
  connect(m_animStopButton, &QToolButton::clicked,
          this,             &ImageView::stopAnimation);
  m_toolbar->addWidget(m_animStopButton);

  // コマ番号の入力欄 + 「/ 全体のコマ数」。数値を打って Enter、または ▲▼ /
  // ↑↓ で増減するとそのコマを表示する (再生中なら一時停止する)。入力途中の
  // 値で飛ばないよう、確定 (Enter / フォーカス移動 / ▲▼) したときだけ反映する。
  auto* frameSpin = new FrameSpinBox(m_toolbar);
  frameSpin->setShortcutMap(&m_shortcuts);
  m_frameSpin = frameSpin;
  m_frameSpin->setRange(1, 1);
  m_frameSpin->setKeyboardTracking(false);
  m_frameSpin->setAlignment(Qt::AlignRight);
  m_frameSpin->setFixedWidth(70);
  m_frameSpin->setFocusPolicy(Qt::StrongFocus);
  m_frameSpin->setToolTip(
    tr("Frame number: type a number or use the arrows to step through frames"));
  connect(m_frameSpin, qOverload<int>(&QSpinBox::valueChanged), this,
          [this](int value) { seekToFrame(value - 1); });
  m_frameSpinAction = m_toolbar->addWidget(m_frameSpin);

  m_frameTotalLabel = new QLabel(m_toolbar);
  m_frameTotalLabel->setContentsMargins(2, 0, 6, 0);
  m_frameTotalLabel->setToolTip(tr("Total frames"));
  m_frameTotalAction = m_toolbar->addWidget(m_frameTotalLabel);
  m_frameSpinAction->setVisible(false);
  m_frameTotalAction->setVisible(false);

  // 透明部分のモード (checkable トグル)。OFF = Checker、ON = SolidColor。
  m_transparencyButton = new QToolButton(m_toolbar);
  m_transparencyButton->setCheckable(true);
  m_transparencyButton->setIcon(QIcon(QStringLiteral(":/icons/toolbar/transparency.svg")));
  ViewerHints::tag(m_transparencyButton, QStringLiteral("viewer.image.toggle_transparency"),
    tr("Transparency background: off = checker, on = solid color (%1)"));
  m_transparencyButton->setFocusPolicy(Qt::StrongFocus);
  m_toolbar->addWidget(m_transparencyButton);

  // 回転ボタン (時計回り 90° ずつ画面表示だけ回す。ファイル本体は変更しない)。
  // 連打すると 0 → 90 → 180 → 270 → 0 と進む。ファイル切替で 0 にリセット。
  m_rotateCwButton = new QToolButton(m_toolbar);
  m_rotateCwButton->setIcon(QIcon(QStringLiteral(":/icons/toolbar/rotate-cw.svg")));
  ViewerHints::tag(m_rotateCwButton, QStringLiteral("viewer.image.rotate"),
    tr("Rotate 90° clockwise (display only) (%1)"));
  m_rotateCwButton->setFocusPolicy(Qt::StrongFocus);
  connect(m_rotateCwButton, &QToolButton::clicked,
          this,             &ImageView::rotateCw90);
  m_toolbar->addWidget(m_rotateCwButton);

  // 現在の回転角度。ボタンの右隣に置く。
  m_rotationLabel = new QLabel(QStringLiteral("0°"), m_toolbar);
  m_rotationLabel->setContentsMargins(2, 0, 6, 0);
  m_rotationLabel->setToolTip(tr("Current display rotation angle"));
  m_toolbar->addWidget(m_rotationLabel);

  // クリップボードへコピー (Ctrl/Cmd+C と同じ)。アニメ画像は表示中のコマ。
  m_copyButton = new QToolButton(m_toolbar);
  m_copyButton->setIcon(QIcon(QStringLiteral(":/icons/toolbar/copy.svg")));
  ViewerHints::tag(m_copyButton, QStringLiteral("viewer.image.copy"),
    tr("Copy image to clipboard (%1)"));
  m_copyButton->setFocusPolicy(Qt::StrongFocus);
  m_copyButton->setEnabled(false);
  connect(m_copyButton, &QToolButton::clicked,
          this,         &ImageView::copyImageToClipboard);
  m_toolbar->addWidget(m_copyButton);

  // 画像メタデータパネル (右側) を開閉するボタン (フォーマット情報・コメント
  // 等のテキストメタデータをまとめて表示する)。
  m_infoButton = new QToolButton(m_toolbar);
  m_infoButton->setIcon(QIcon(QStringLiteral(":/icons/toolbar/info.svg")));
  ViewerHints::tag(m_infoButton, QStringLiteral("viewer.image.info"),
    tr("Show image information / metadata (%1)"));
  m_infoButton->setFocusPolicy(Qt::StrongFocus);
  connect(m_infoButton, &QToolButton::clicked,
          this,         &ImageView::toggleImageInfoPanel);
  m_toolbar->addWidget(m_infoButton);

  root->addWidget(m_toolbar);

  // 画像表示部 (スクロール可) + 右側の情報パネルを横スプリッタに載せる。
  // 情報パネルは既定で非表示 ("i" ボタン / `i` キーで開閉)。
  auto* splitter = new QSplitter(Qt::Horizontal, this);
  splitter->setChildrenCollapsible(false);
  m_splitter = splitter;

  m_scrollArea = new QScrollArea(splitter);
  m_scrollArea->setWidgetResizable(false);
  m_scrollArea->setAlignment(Qt::AlignCenter);
  m_display = new ImageDisplay(m_scrollArea, this);
  m_display->setViewportWidget(m_scrollArea->viewport());
  m_scrollArea->setWidget(m_display);
  // ビューポートのリサイズで ImageDisplay のサイズを再計算する
  m_scrollArea->viewport()->installEventFilter(this);

  m_infoPanel = new QPlainTextEdit(splitter);
  m_infoPanel->setReadOnly(true);
  m_infoPanel->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
  m_infoPanel->setLineWrapMode(QPlainTextEdit::WidgetWidth);
  m_infoPanel->setMinimumWidth(180);
  m_infoPanel->hide();

  splitter->setStretchFactor(0, 1);
  splitter->setStretchFactor(1, 0);
  root->addWidget(splitter, /*stretch*/ 1);

  setFocusProxy(m_scrollArea);

  // ── Tab 順を明示的に設定 ─────────────────────────
  // デフォルト (= ウィジェット作成順) では、Tab がツールバーのいくつかの
  // コントロールを飛ばしたり、scrollArea の子で停まったりすることがあるので、
  // setTabOrder() で明示的にチェーンを組む。
  // 順序: zoomCombo → fitCheck → animButton → transparencyCombo → scrollArea。
  // addToolbarWidget で追加された widget は m_lastToolbarWidget の後に
  // 順次差し込まれる。
  setTabOrder(m_zoomCombo,          m_zoomOutButton);
  setTabOrder(m_zoomOutButton,      m_zoomInButton);
  setTabOrder(m_zoomInButton,       m_zoomResetButton);
  setTabOrder(m_zoomResetButton,    m_fitButton);
  setTabOrder(m_fitButton,          m_animButton);
  setTabOrder(m_animButton,         m_animStopButton);
  setTabOrder(m_animStopButton,     m_frameSpin);
  setTabOrder(m_frameSpin,          m_transparencyButton);
  setTabOrder(m_transparencyButton, m_rotateCwButton);
  setTabOrder(m_rotateCwButton,     m_copyButton);
  setTabOrder(m_copyButton,         m_infoButton);
  setTabOrder(m_infoButton,         m_scrollArea);
  m_lastToolbarWidget = m_infoButton;

  // ツールバー内のボタンで Tab フォーカス中に Enter を押したらそのボタンを
  // クリック扱いにする (= 親ウィジェットの "Enter で戻る" 等が誤発火しない)。
  // toolbar 配下の QAbstractButton 子孫すべてに一括 install。
  // 後から addToolbarWidget で追加された widget にも install するため、
  // メンバ m_clickFilter で保持しておく。
  m_clickFilter = new EnterClickFilter(this);
  m_clickFilter->installOnButtonsIn(m_toolbar);

  // ローカル変更
  connect(m_zoomCombo, &QComboBox::currentTextChanged, this, [this](const QString& text) {
    const QString trimmed = text.trimmed();
    if (trimmed.isEmpty()) return;
    QString num = trimmed;
    if (num.endsWith(QLatin1Char('%'))) num.chop(1);
    bool ok = false;
    int v = num.toInt(&ok);
    if (!ok) return;
    m_zoomPercent = qBound(1, v, 1000);
    if (!m_fitToWindow) {
      m_display->setZoomPercent(m_zoomPercent);
    }
  });
  connect(m_fitButton, &QToolButton::toggled, this, [this](bool on) {
    if (on) {
      m_fitToWindow = true;
      updateZoomEnabled();
      m_display->setFitToWindow(true);
      // Fit 時はコンボの表示値をその時点の実効ズームに合わせる。
      updateZoomComboText();
    } else {
      // Fit OFF: 直前の実効ズームを引き継ぐ (フィット結果のまま固定)
      const int held = m_display->effectiveZoomPercent();
      m_fitToWindow = false;
      updateZoomEnabled();
      m_display->setFitToWindow(false);
      m_zoomPercent = qBound(1, held, 1000);
      m_display->setZoomPercent(m_zoomPercent);
      QSignalBlocker b(m_zoomCombo);
      m_zoomCombo->setCurrentText(QString::number(m_zoomPercent) + QLatin1Char('%'));
    }
  });
  connect(m_animButton, &QToolButton::toggled, this, [this](bool on) {
    m_animation = on;
    // 再生中は ⏸、停止中は ▶ に差し替える。
    m_animButton->setIcon(QIcon(on
      ? QStringLiteral(":/icons/toolbar/pause.svg")
      : QStringLiteral(":/icons/toolbar/play.svg")));
    applyDisplayState();
  });
  connect(m_transparencyButton, &QToolButton::toggled, this, [this](bool on) {
    // OFF = Checker、ON = SolidColor。
    m_transparencyMode = on
      ? ImageTransparencyMode::SolidColor
      : ImageTransparencyMode::Checker;
    if (m_display) m_display->update();
  });
}

void ImageView::syncFromSettings() {
  const Settings& s = Settings::instance();
  m_zoomPercent      = s.imageViewerZoomPercent();
  m_fitToWindow      = s.imageViewerFitToWindow();
  m_animation        = s.imageViewerAnimation();
  m_transparencyMode = s.imageViewerTransparencyMode();

  {
    QSignalBlocker b(m_fitButton);
    m_fitButton->setChecked(m_fitToWindow);
  }
  // Fit なら実効倍率、手動なら m_zoomPercent をコンボへ表示する。
  updateZoomComboText();
  {
    QSignalBlocker b(m_animButton);
    m_animButton->setChecked(m_animation);
    m_animButton->setIcon(QIcon(m_animation
      ? QStringLiteral(":/icons/toolbar/pause.svg")
      : QStringLiteral(":/icons/toolbar/play.svg")));
  }
  {
    QSignalBlocker b(m_transparencyButton);
    m_transparencyButton->setChecked(
      m_transparencyMode == ImageTransparencyMode::SolidColor);
  }
  updateZoomEnabled();
}

void ImageView::updateZoomEnabled() {
  // Fit 時は手動ズーム指定を無効化 (SPEC: ON 時は設定不可)
  m_zoomCombo->setEnabled(!m_fitToWindow);
}

void ImageView::updateZoomComboText() {
  if (!m_zoomCombo) return;
  // Fit 中はその時点の実効倍率を表示する (無効状態でも値は実態に追従させる)。
  const int pct = m_fitToWindow ? effectiveZoomPercent() : m_zoomPercent;
  QSignalBlocker b(m_zoomCombo);
  m_zoomCombo->setCurrentText(QString::number(pct) + QLatin1Char('%'));
}

void ImageView::applyDisplayState() {
  if (!m_display) return;
  m_display->setFitToWindow(m_fitToWindow);
  if (!m_fitToWindow) {
    m_display->setZoomPercent(m_zoomPercent);
  }

  // アニメ再生 / 停止の切替
  if (m_movie) {
    // 停止は「その場のコマで一時停止」。巻き戻さないので、止めたコマをそのまま
    // 見られ (クリップボードへのコピーもそのコマになる)、再開すると続きから動く。
    if (m_fileIsAnimated && m_animation) {
      if (m_movie->state() == QMovie::Paused) {
        m_movie->setPaused(false);
      } else if (m_movie->state() == QMovie::NotRunning) {
        m_movie->start();
      }
    } else if (m_movie->state() == QMovie::Running) {
      m_movie->setPaused(true);
    }
  }

  // ロード直後など、Fit 中はその時点の実効倍率をコンボへ反映する。
  if (m_fitToWindow) updateZoomComboText();
}

bool ImageView::loadFile(const QString& filePath) {
  // 同期ロード経路: prepareLoad + applyPreparedLoad を続けて呼ぶだけ。
  // 非同期化したい呼び出し元 (ViewerPanel) は両者を別スレッドに振り分ける。
  PreparedLoad p = prepareLoad(filePath);
  if (!p.ok) return false;
  applyPreparedLoad(p);
  return true;
}

ImageView::PreparedLoad ImageView::prepareLoad(const QString& filePath) {
  PreparedLoad r;
  r.filePath   = filePath;
  r.isAnimated = detectAnimated(filePath);

  if (!r.isAnimated) {
    // 静止画は QImage で読み込む (QPixmap はメインスレッド限定なので bg では避ける)。
    // フォーマットは「拡張子」ではなく「内容 (マジックバイト)」から決める。
    // 拡張子でハンドラを選ぶと、内容が壊れたファイル (例: 全 0x01 の .png) を
    // そのフォーマットとしてデコードしようとし、一部プラグインがハングする
    // ことがある (CI ビルドで「読み込み中」のまま固まる事象)。内容が既知の
    // 画像フォーマットに一致しなければデコーダを起動せず即 read error にする。
    // .ai (PDF 互換) は Qt PDF の imageformats プラグインでも読めてしまうが、
    // そちらは 72 dpi 相当の低解像度になる。AiReader (2 倍解像度) を優先し、
    // 失敗したら通常の QImageReader にフォールバックする。
    const QString ext = QFileInfo(filePath).suffix().toLower();
    QImage img;
    if (ext == QLatin1String("ai")) {
      img = AiReader::decodeComposite(filePath);
    }
    if (img.isNull()) {
      QImageReader reader(filePath);
      reader.setDecideFormatFromContent(true);
      img = reader.read();
    }
    if (img.isNull()) {
      // Qt 6 同梱の imageformats プラグインには PSD ハンドラが無い。
      // 拡張子 / signature が PSD 系なら自前リーダで合成済プレビューを取得する。
      if (ext == QLatin1String("psd") || ext == QLatin1String("psb")) {
        img = PsdReader::decodeComposite(filePath);
      }
      if (img.isNull()) {
        r.ok = false;
        return r;
      }
    }
    r.image = img;
  }
  // アニメ画像の場合、QMovie 構築は applyPreparedLoad (main thread) で行う。
  r.ok = true;
  return r;
}

void ImageView::applyPreparedLoad(const PreparedLoad& r) {
  // 既存の Movie を破棄
  if (m_movie) {
    m_movie->deleteLater();
    m_movie = nullptr;
  }
  m_fileIsAnimated = r.isAnimated;
  m_filePath       = r.filePath;
  // ファイル切替で回転状態を 0 にリセット (画面表示だけのものなので
  // 別ファイルへ持ち越さない)。
  if (m_display) m_display->setRotation(0);
  if (m_rotationLabel) m_rotationLabel->setText(QStringLiteral("0°"));

  // QMovie invalid → 静止画フォールバックを実行した分岐かどうかのフラグ。
  // ここで処理した場合は下の「r.image を使う静止画ブランチ」をスキップする
  // (prepareLoad が animated 判定時には r.image を空のままにしているため)。
  bool staticFallbackHandled = false;

  if (m_fileIsAnimated) {
    auto* movie = new QMovie(r.filePath, QByteArray(), this);
    if (!movie->isValid()) {
      movie->deleteLater();
      m_fileIsAnimated = false;
      // detectAnimated() が imageCount() == 0 (= 不明) を「animated 候補」として
      // 通すようになった結果、ここに到達するファイルが増えた。prepareLoad は
      // r.image を空のままワーカーから返してくるので、そのまま下の静止画
      // ブランチに落ちると古い表示が残ってしまう。
      // → ここで明示的に QImage で読み直して静止画として表示する。
      //    それも失敗する場合はビューをクリアして失敗を観測可能にする。
      QImage fallback;
      if (fallback.load(r.filePath)) {
        const QPixmap pm = QPixmap::fromImage(fallback);
        if (!pm.isNull()) {
          m_display->setStaticPixmap(pm);
          m_naturalImageSize = pm.size();
        } else {
          m_display->clearImage();
          m_naturalImageSize = QSize();
        }
      } else {
        m_display->clearImage();
        m_naturalImageSize = QSize();
      }
      staticFallbackHandled = true;
    } else {
      m_movie = movie;
      m_display->setMovie(movie);
      connect(movie, &QMovie::frameChanged, this, &ImageView::updateFrameControls);
      m_lastFrame = 0;
      connect(movie, &QMovie::frameChanged, this, &ImageView::onMovieFrameChanged);
      connect(movie, &QMovie::finished, this, &ImageView::onMovieFinished);
      // 初期 1 フレーム描画
      movie->jumpToFrame(0);
      // QMovie 経由のアニメ画像でも自然サイズが取れる場合がある。
      // ダメなら frame 0 の pixmap から拾う。
      m_naturalImageSize = movie->frameRect().size();
      if (!m_naturalImageSize.isValid() || m_naturalImageSize.isEmpty()) {
        const QPixmap fp = movie->currentPixmap();
        if (!fp.isNull()) m_naturalImageSize = fp.size();
      }
    }
  }

  if (!m_fileIsAnimated && !staticFallbackHandled) {
    // bg で QImage に読み込んだものを main で QPixmap に変換して反映。
    const QPixmap pm = QPixmap::fromImage(r.image);
    if (!pm.isNull()) {
      m_display->setStaticPixmap(pm);
      m_naturalImageSize = pm.size();
      // QImage 本体を取っておく (情報パネルのメタデータ用)。
      m_loadedImage = r.image;
    } else {
      // pixmap 化に失敗 → 古い画像が残らないようビューをクリア。
      m_display->clearImage();
      m_naturalImageSize = QSize();
      m_loadedImage = QImage();
    }
  } else {
    // アニメ画像 / フォールバック経路では m_loadedImage は使わない。
    m_loadedImage = QImage();
  }

  // 再生ボタンの有効化: 真にアニメで複数フレームある場合のみ。
  // - 静止画 (PNG/JPEG/BMP 等) → disable
  // - 1 フレームしかない GIF/WebP → disable (= "アニメじゃない GIF")
  // - QMovie::frameCount() が 0 (= 不明) のときは保守的に enable のまま
  //   (デコーダが事前判定できないだけで、実際は複数フレームの可能性がある)
  bool playEnabled = false;
  if (m_fileIsAnimated && m_movie) {
    const int fc = m_movie->frameCount();
    playEnabled = (fc != 1);  // 0 (不明) も再生試行を許可
  }
  if (m_animButton) {
    m_animButton->setEnabled(playEnabled);
    if (!playEnabled) {
      m_animButton->setChecked(false);
    }
  }
  if (m_animStopButton) m_animStopButton->setEnabled(playEnabled);
  if (m_copyButton) m_copyButton->setEnabled(!m_filePath.isEmpty());
  updateFrameControls();

  // 情報パネルが開いていれば内容を新ファイルに差し替え。
  refreshImageInfoPanel();

  applyDisplayState();
}

void ImageView::setFitToWindow(bool on) {
  m_fitToWindow = on;
  {
    QSignalBlocker b(m_fitButton);
    m_fitButton->setChecked(on);
  }
  updateZoomEnabled();
}

bool ImageView::setSlideshowMode(bool on) {
  if (on && !m_slideshow) {
    setFitToWindow(true);
    applyDisplayState();
  }
  m_slideshow = on;
  const bool playable = m_movie && m_animButton && m_animButton->isEnabled();
  if (!on || !playable) return false;
  m_animButton->setChecked(true);
  applyDisplayState();
  return true;
}

void ImageView::setSlideshowPaused(bool paused) {
  if (m_movie && m_animButton && m_animButton->isEnabled()) {
    m_animButton->setChecked(!paused);
  }
}

void ImageView::onMovieFrameChanged(int frame) {
  if (sender() != m_movie) return;
  // コマ番号が戻ったら 1 周した。全体のコマ数は形式によって分からないので使わない。
  // コマ送りの操作 (停止中) で戻ったときは数えない。
  const bool wrapped = frame < m_lastFrame;
  m_lastFrame = frame;
  if (m_slideshow && wrapped && m_movie->state() == QMovie::Running) {
    emit playbackLoopFinished();
  }
}

void ImageView::onMovieFinished() {
  if (sender() != m_movie || !m_slideshow) return;
  // 繰り返さないアニメ。表示間隔が過ぎるまでは、こちらで繰り返す。
  emit playbackLoopFinished();
  // 1 コマしか無かったときに空回りしないよう、少し待ってから再開する。
  const int delayMs = (m_lastFrame > 0) ? 0 : 200;
  m_lastFrame = 0;
  QMovie* movie = m_movie;
  QTimer::singleShot(delayMs, movie, [this, movie]() {
    if (m_slideshow && m_animation && movie == m_movie
        && movie->state() == QMovie::NotRunning) {
      movie->start();
    }
  });
}

int ImageView::effectiveZoomPercent() const {
  // Fit-to-Window モードのときは ImageDisplay が viewport サイズから算出した
  // 自動倍率を返してくれる。マニュアルズーム時は素直に m_zoomPercent。
  return m_display ? m_display->effectiveZoomPercent() : m_zoomPercent;
}

QSize ImageView::displayNaturalImageSize() const {
  QSize s = m_naturalImageSize;
  // 回転中 (90/270°) は幅と高さが入れ替わる。Fit や「ウィンドウサイズを画像
  // にあわせる」など、画面上の見た目に合わせたサイズが欲しい呼び出し用。
  if (m_display && (m_display->rotation() == 90 || m_display->rotation() == 270)) {
    s.transpose();
  }
  return s;
}

QSize ImageView::imageAreaSize() const {
  if (m_scrollArea && m_scrollArea->viewport()) {
    return m_scrollArea->viewport()->size();
  }
  return QSize();
}

void ImageView::addToolbarWidget(QWidget* widget) {
  if (!m_toolbar || !widget) return;
  // 「ウィンドウを画像に合わせる」ボタンは Fit (ウィンドウに合わせる) ボタンの
  // 直後 (= Fit 系と同じグループ) に挿入する。Fit の action が取れなければ末尾。
  QAction* before = nullptr;
  if (m_fitButtonAction) {
    const QList<QAction*> acts = m_toolbar->actions();
    const int idx = acts.indexOf(m_fitButtonAction);
    if (idx >= 0 && idx + 1 < acts.size()) before = acts[idx + 1];
  }
  if (before) m_toolbar->insertWidget(before, widget);
  else        m_toolbar->addWidget(widget);

  // Tab 順: Fit → 新 widget → (以降の既存ボタン)。
  if (m_fitButton) {
    setTabOrder(m_fitButton, widget);
    if (m_animButton) setTabOrder(widget, m_animButton);
  } else if (m_lastToolbarWidget && m_scrollArea) {
    setTabOrder(m_lastToolbarWidget, widget);
    setTabOrder(widget,              m_scrollArea);
    m_lastToolbarWidget = widget;
  }

  // Enter→クリック化のフィルタを新 widget (とその子孫ボタン) に拡張する。
  if (m_clickFilter) {
    m_clickFilter->installOnButtonsIn(widget);
  }
}

void ImageView::clearContent() {
  if (m_movie) {
    m_movie->deleteLater();
    m_movie = nullptr;
  }
  m_filePath.clear();
  m_fileIsAnimated = false;
  m_naturalImageSize = QSize();
  m_loadedImage = QImage();
  m_display->clearImage();
  if (m_animStopButton) m_animStopButton->setEnabled(false);
  if (m_copyButton) m_copyButton->setEnabled(false);
  updateFrameControls();
}

bool ImageView::eventFilter(QObject* watched, QEvent* event) {
  if (m_scrollArea && watched == m_scrollArea->viewport()) {
    if (event->type() == QEvent::Resize) {
      if (m_display) m_display->onViewportResized();
      // Fit 中はリサイズで実効倍率が変わるので、コンボ表示を追従させる。
      if (m_fitToWindow) updateZoomComboText();
    } else if (event->type() == QEvent::KeyPress) {
      // フォーカスは focusProxy 経由で scrollArea/viewport にあるので、
      // ここでビュアーのキー操作を拾う (スクロール系キーは scrollArea に任せる)。
      if (handleViewerKey(static_cast<QKeyEvent*>(event))) return true;
    } else if (event->type() == QEvent::ShortcutOverride) {
      // プレビューレイアウトではこのビューがファイル操作パネルの中に入るため、
      // パネル側の同じキー (既定の Ctrl/Cmd+C = パスをコピー) のショートカットが
      // 先に発火してしまう。画像にフォーカスがある間は画像のコピーを優先する。
      auto* ke = static_cast<QKeyEvent*>(event);
      const QString cmd =
        m_shortcuts.commandForSeq(ViewerShortcutMap::sequenceForEvent(ke));
      if (cmd == QLatin1String("viewer.image.copy")) {
        event->accept();
        return true;
      }
    }
  }
  return QWidget::eventFilter(watched, event);
}

void ImageView::keyPressEvent(QKeyEvent* event) {
  if (handleViewerKey(event)) return;
  QWidget::keyPressEvent(event);
}

void ImageView::applyShortcutBindings(const QVariantMap& bindings) {
  m_shortcuts.applyBindings(bindings);
  ViewerHints::refresh(this, m_shortcuts);
}

bool ImageView::handleViewerKey(QKeyEvent* event) {
  // キーは設定で再割り当て可能。押されたキーに対応するコマンドを引いて実行する。
  const QKeySequence seq = ViewerShortcutMap::sequenceForEvent(event);
  const QString cmd =
    m_shortcuts.commandForSeq(seq);
  if (cmd.isEmpty()) {
    return false;
  }
  if (cmd == QLatin1String("viewer.image.info")) {
    toggleImageInfoPanel();
    return true;
  }
  if (cmd == QLatin1String("viewer.image.rotate")) {
    rotateCw90();
    return true;
  }
  if (cmd == QLatin1String("viewer.image.toggle_fit")) {
    if (m_fitButton) { m_fitButton->toggle(); return true; }
    return false;
  }
  if (cmd == QLatin1String("viewer.image.toggle_transparency")) {
    if (m_transparencyButton) { m_transparencyButton->toggle(); return true; }
    return false;
  }
  if (cmd == QLatin1String("viewer.image.toggle_animation")) {
    // アニメ画像のときだけ再生/停止をトグル (それ以外は既定動作に任せる)。
    if (m_animButton && m_animButton->isEnabled()) {
      m_animButton->toggle();
      return true;
    }
    return false;
  }
  if (cmd == QLatin1String("viewer.image.stop_animation")) {
    // アニメ画像のときだけ (それ以外は既定動作に任せる)。
    if (m_animStopButton && m_animStopButton->isEnabled()) {
      stopAnimation();
      return true;
    }
    return false;
  }
  if (cmd == QLatin1String("viewer.image.prev_frame")
      || cmd == QLatin1String("viewer.image.next_frame")) {
    // アニメ画像のときだけ (それ以外は既定動作に任せる)。
    if (m_animStopButton && m_animStopButton->isEnabled()) {
      stepFrame(cmd == QLatin1String("viewer.image.next_frame") ? +1 : -1);
      return true;
    }
    return false;
  }
  if (cmd == QLatin1String("viewer.image.copy")) {
    copyImageToClipboard();
    return true;
  }
  if (cmd == QLatin1String("viewer.image.zoom_in")) {
    stepZoom(true);
    return true;
  }
  if (cmd == QLatin1String("viewer.image.zoom_out")) {
    stepZoom(false);
    return true;
  }
  if (cmd == QLatin1String("viewer.image.zoom_reset")) {
    resetZoom();
    return true;
  }
  return false;
}

void ImageView::resetZoom() {
  if (!m_zoomCombo) return;
  // Fit 中は解除して手動ズーム (100%) に切り替える (stepZoom と同じ流れ)。
  if (m_fitToWindow && m_fitButton) {
    QSignalBlocker b(m_fitButton);
    m_fitButton->setChecked(false);
    m_fitToWindow = false;
    updateZoomEnabled();
    if (m_display) m_display->setFitToWindow(false);
  }
  // コンボへ反映 → currentTextChanged 経由で m_display->setZoomPercent が走る。
  m_zoomCombo->setCurrentText(QString::number(ViewerZoom::kDefaultPercent) + QLatin1Char('%'));
}

void ImageView::stepZoom(bool zoomIn) {
  if (!m_zoomCombo) return;
  // 基準は現在の実効倍率 (Fit 中はフィット比、手動時は m_zoomPercent)。
  const int base = m_fitToWindow ? effectiveZoomPercent() : m_zoomPercent;
  // Fit 中は解除して手動ズームに切り替える (Fit トグル OFF と同じ流れ)。
  if (m_fitToWindow && m_fitButton) {
    QSignalBlocker b(m_fitButton);
    m_fitButton->setChecked(false);
    m_fitToWindow = false;
    updateZoomEnabled();
    if (m_display) m_display->setFitToWindow(false);
  }
  // 25% 刻みのグリッドにスナップして増減する (100→125→150…、または
  // 100→75→50…)。開始値が中途半端 (Fit の実効倍率等) でも 25 の倍数に揃う。
  const int step = 25;
  const int next = zoomIn
      ? qBound(step, (base / step + 1) * step, 1000)   // base より上の最小の 25 の倍数
      : qBound(step, (base - 1) / step * step, 1000);  // base より下の最大の 25 の倍数
  // コンボへ反映 → currentTextChanged 経由で m_display->setZoomPercent が走る。
  m_zoomCombo->setCurrentText(QString::number(next) + QLatin1Char('%'));
}

bool ImageView::detectAnimated(const QString& filePath) {
  QImageReader reader(filePath);
  // 内容からフォーマットを判定する (拡張子ベースだと壊れたファイルで
  // 一部プラグインがハングし得るため。prepareLoad と揃える)。内容が既知の
  // 画像でなければ supportsAnimation() は false になり、静止画経路で
  // read error として扱われる。
  reader.setDecideFormatFromContent(true);
  if (!reader.supportsAnimation()) return false;
  // Qt のプラグインによっては事前にフレーム数を確定できず imageCount() == 0
  // を返す。その場合は安全側に倒して QMovie に渡し、最終判定は
  // applyPreparedLoad() で frameCount() を見て行う (静止画フォールバック
  // ロジックは applyPreparedLoad に既にある)。
  // 1 フレームしかない GIF/WebP だけ明示的に静止画扱い。
  const int count = reader.imageCount();
  return count != 1;  // 0 (不明) は再生候補に残す
}

namespace {

// ステータスバー / 情報ダイアログに出すフォーマット名。QImageReader が認識できる
// 形式ならその短縮名 (PNG / JPEG / ...)、認識できない形式 (PSD など) は拡張子を
// 大文字化する。.ai は Qt PDF プラグインが "PDF" と答えるが、ユーザーには AI と見せる。
QString displayFormatName(const QString& filePath, const QByteArray& readerFormat) {
  const QString ext = QFileInfo(filePath).suffix();
  if (ext.compare(QLatin1String("ai"), Qt::CaseInsensitive) == 0) {
    return QStringLiteral("AI");
  }
  QString fmt = QString::fromLatin1(readerFormat).toUpper();
  if (fmt.isEmpty()) fmt = ext.toUpper();
  return fmt;
}

}  // namespace

QString ImageView::statusInfo() const {
  if (m_filePath.isEmpty()) return QString();
  QImageReader reader(m_filePath);
  // フォーマット / サイズが QImageReader で取れない場合は拡張子 +
  // 実 QImage / m_naturalImageSize を使う (PSD などのフォールバック)。
  const QString fmt = displayFormatName(m_filePath, reader.format());
  QSize sz = reader.size();
  if (!sz.isValid() || sz.width() <= 0 || sz.height() <= 0) {
    if (!m_loadedImage.isNull())            sz = m_loadedImage.size();
    else if (m_naturalImageSize.isValid())  sz = m_naturalImageSize;
  }
  const qint64 bytes = QFileInfo(m_filePath).size();
  QString s = QStringLiteral("%1  ·  %2x%3")
                .arg(fmt.isEmpty() ? QStringLiteral("?") : fmt)
                .arg(sz.width()).arg(sz.height());
  // 色深度 (取得できるフォーマットのみ)。
  // ImageFormat は OS / プラグイン依存で取れる場合と取れない場合あり。
  int depthBits = 0;
  if (const QImage::Format imgFmt = reader.imageFormat();
      imgFmt != QImage::Format_Invalid) {
    depthBits = QImage(1, 1, imgFmt).depth();
  } else if (!m_loadedImage.isNull()) {
    depthBits = m_loadedImage.depth();
  }
  if (depthBits > 0) s += QStringLiteral("  ·  %1 bpp").arg(depthBits);
  if (m_fileIsAnimated && m_movie) {
    const int fc = m_movie->frameCount();
    if (fc > 0) {
      s += QStringLiteral("  ·  %1 frames").arg(fc);
    }
  }
  s += QStringLiteral("  ·  %1").arg(QLocale(QLocale::English).formattedDataSize(bytes));
  return s;
}

QString ImageView::buildImageInfoText() const {
  if (m_filePath.isEmpty()) return QString();

  QImageReader reader(m_filePath);
  // Format: QImageReader が認識できる形式ならその短縮名 (PNG / JPEG / ...)。
  // 認識できないフォーマット (= PSD のような Qt 同梱プラグイン非対応形式) の
  // 場合は拡張子を大文字化して表示する (例: "PSD")。"(unknown)" のままだと
  // ユーザーから見て「何の画像か」が分からない。
  const QString fmt = displayFormatName(m_filePath, reader.format());
  // Size: QImageReader が認識できれば読めるが、PSD 等は -1×-1 を返してくる。
  // フォールバックとして実際にロードした QImage / 表示中の自然サイズを使う。
  QSize sz = reader.size();
  if (!sz.isValid() || sz.width() <= 0 || sz.height() <= 0) {
    if (!m_loadedImage.isNull())            sz = m_loadedImage.size();
    else if (m_naturalImageSize.isValid())  sz = m_naturalImageSize;
  }
  const QFileInfo fi(m_filePath);

  QString body;
  body += tr("File: %1").arg(m_filePath) + QLatin1Char('\n');
  body += tr("Format: %1").arg(fmt.isEmpty() ? QStringLiteral("(unknown)") : fmt)
        + QLatin1Char('\n');
  body += tr("Size: %1 x %2 px").arg(sz.width()).arg(sz.height())
        + QLatin1Char('\n');
  body += tr("File size: %1").arg(
            QLocale(QLocale::English).formattedDataSize(fi.size()))
        + QLatin1Char('\n');

  // 色深度: QImageReader が知っている形式ならそこから、そうでなければ
  // 実 QImage の depth() を採用する。
  int depthBits = 0;
  if (const QImage::Format imgFmt = reader.imageFormat();
      imgFmt != QImage::Format_Invalid) {
    depthBits = QImage(1, 1, imgFmt).depth();
  } else if (!m_loadedImage.isNull()) {
    depthBits = m_loadedImage.depth();
  }
  if (depthBits > 0) {
    body += tr("Color depth: %1 bpp").arg(depthBits) + QLatin1Char('\n');
  }

  // アニメ
  if (m_fileIsAnimated && m_movie) {
    const int fc = m_movie->frameCount();
    if (fc > 0) {
      body += tr("Frames: %1").arg(fc) + QLatin1Char('\n');
    }
  }

  // DPI (QImage::dotsPerMeterX/Y は実画像を読み込んで取得)。
  // 同じ probe 画像から ICC カラープロファイル名 (Color space) も取り出す。
  // PSD 等 QImageReader が読めないフォーマットは m_loadedImage で代用する
  // (ただし PsdReader は現状 DPI / ICC をセットしないので 0 / invalid)。
  QImage probe = reader.read();
  if (probe.isNull() && !m_loadedImage.isNull()) {
    probe = m_loadedImage;
  }
  if (!probe.isNull()) {
    const int dpmx = probe.dotsPerMeterX();
    const int dpmy = probe.dotsPerMeterY();
    if (dpmx > 0 && dpmy > 0) {
      const double dpix = dpmx * 0.0254;
      const double dpiy = dpmy * 0.0254;
      body += tr("Resolution: %1 x %2 DPI")
                .arg(qRound(dpix)).arg(qRound(dpiy))
            + QLatin1Char('\n');
    }
    // ICC カラープロファイル: 埋込み ICC があれば description() に名前が入る
    // (例: "sRGB IEC61966-2.1", "Display P3", "Adobe RGB (1998)")。
    // 埋込み無しの場合 QColorSpace は invalid。
    const QColorSpace cs = probe.colorSpace();
    if (cs.isValid()) {
      const QString desc = cs.description();
      if (!desc.isEmpty()) {
        body += tr("Color profile: %1").arg(desc) + QLatin1Char('\n');
      }
    }
  }

  // QImageReader::text() で取れるテキストメタデータ
  // (PNG の tEXt / iTXt キー、JPEG コメント等)
  const QStringList keys = reader.textKeys();
  if (!keys.isEmpty()) {
    body += QLatin1Char('\n') + tr("--- Embedded text ---") + QLatin1Char('\n');
    for (const QString& k : keys) {
      const QString v = reader.text(k);
      if (v.isEmpty()) continue;
      body += k + QStringLiteral(": ") + v + QLatin1Char('\n');
    }
  }

  // フォーマットに応じて Exif (TIFF/Exif ストリーム) を抽出。
  //   - JPEG: APP1 セグメントの "Exif\0\0" マーカー
  //   - PNG : eXIf チャンク (PNG 仕様 v2.0、2017)
  //   - WebP: 拡張形式の EXIF チャンク
  //   - TIFF: ファイル先頭が直接 TIFF ストリーム
  // ExifReader::readForFormat() がフォーマット名から自動振り分けする。
  const auto exif = ExifReader::readForFormat(m_filePath, fmt);
  if (!exif.isEmpty()) {
    body += QLatin1Char('\n') + tr("--- Exif ---") + QLatin1Char('\n');
    for (const auto& p : exif) {
      body += p.first + QStringLiteral(": ") + p.second + QLatin1Char('\n');
    }
  }

  return body;
}

void ImageView::toggleImageInfoPanel() {
  if (m_filePath.isEmpty() || !m_infoPanel) return;
  // 表示中なら閉じる (= トグル動作)。
  if (m_infoPanel->isVisible()) {
    m_infoPanel->hide();
    if (m_scrollArea) m_scrollArea->setFocus();
    return;
  }
  m_infoPanel->setPlainText(buildImageInfoText());
  m_infoPanel->show();
  // 初回は右側に 320 px。以降は利用者がスプリッタで動かした幅を保つ。
  if (m_splitter && !m_infoPanelSized) {
    m_infoPanelSized = true;
    const int total = m_splitter->width();
    const int panelW = qMin(320, total / 2);
    m_splitter->setSizes({total - panelW, panelW});
  }
  if (m_scrollArea) m_scrollArea->setFocus();
}

void ImageView::rotateCw90() {
  if (!m_display) return;
  const int next = (m_display->rotation() + 90) % 360;
  m_display->setRotation(next);
  if (m_rotationLabel) {
    m_rotationLabel->setText(QStringLiteral("%1°").arg(next));
  }
}

void ImageView::stopAnimation() {
  if (!m_fileIsAnimated || !m_movie) return;
  // 再生ボタンを停止側に揃えてから (ここで一時停止になる)、完全に止めて先頭の
  // コマへ戻す。次に再生すると先頭から始まる。
  if (m_animButton && m_animButton->isChecked()) {
    m_animButton->setChecked(false);
  }
  m_movie->stop();
  m_movie->jumpToFrame(0);
  updateFrameControls();
}

void ImageView::updateFrameControls() {
  if (!m_frameSpin || !m_frameTotalLabel) return;
  // コマ送りできるのは、再生ボタンが有効なアニメ画像 (複数コマ) のときだけ。
  const bool animated = m_fileIsAnimated && m_movie
                     && m_animStopButton && m_animStopButton->isEnabled();
  if (m_frameSpinAction)  m_frameSpinAction->setVisible(animated);
  if (m_frameTotalAction) m_frameTotalAction->setVisible(animated);
  if (!animated) return;

  // コマ番号は 1 始まりで見せる。全体のコマ数が事前に分からない形式
  // (frameCount() == 0) では上限を決められないので、総数は出さず回り込みもしない。
  const int current = qMax(0, m_movie->currentFrameNumber()) + 1;
  const int total   = m_movie->frameCount();
  const QSignalBlocker blocker(m_frameSpin);
  m_frameSpin->setRange(1, total > 0 ? total : 999999);
  m_frameSpin->setWrapping(total > 0);
  // 再生中に入力欄へ番号を打っている間は、流れていくコマ番号で上書きしない。
  if (!(m_frameSpin->hasFocus() && m_movie->state() == QMovie::Running)) {
    m_frameSpin->setValue(current);
  }
  m_frameTotalLabel->setText(total > 0 ? QStringLiteral("/ %1").arg(total)
                                       : QString());
}

void ImageView::seekToFrame(int index) {
  if (!m_fileIsAnimated || !m_movie) return;
  if (!m_animStopButton || !m_animStopButton->isEnabled()) return;

  // 再生中なら、まず一時停止する (コマ送りは止めた状態で行う)。
  if (m_animButton && m_animButton->isChecked()) {
    m_animButton->setChecked(false);
  }

  const int total = m_movie->frameCount();
  int target = index;
  if (total > 0) {
    target = ((index % total) + total) % total;  // 端を越えたら反対側へ回り込む
  } else if (target < 0) {
    target = 0;
  }

  // QMovie (キャッシュなし) は「次のコマ」と「先頭」にしか確実に移動できない。
  // 離れたコマや前のコマへは、必要なら先頭へ戻ってから目的の 1 つ手前まで
  // 順に進め、最後の 1 コマだけ通常どおり進めて表示を更新する。途中のコマは
  // 画面に出さないよう、その間だけ QMovie のシグナルを止める。
  const int current = m_movie->currentFrameNumber();
  if (target != current) {
    if (target == 0) {
      m_movie->jumpToFrame(0);
    } else {
      const bool wasBlocked = m_movie->blockSignals(true);
      bool ok = true;
      if (target < current) {
        m_movie->jumpToFrame(0);
        ok = (m_movie->currentFrameNumber() == 0);
      }
      while (ok && m_movie->currentFrameNumber() < target - 1) {
        const int before = m_movie->currentFrameNumber();
        m_movie->jumpToFrame(before + 1);
        ok = (m_movie->currentFrameNumber() == before + 1);
      }
      m_movie->blockSignals(wasBlocked);
      // 総数が分からない形式で末尾を越えた場合などは ok == false。そのときは
      // 進められたところ (シグナルを止めていたので画面は未更新) を表示し直す。
      if (ok) {
        m_movie->jumpToFrame(target);
      } else {
        emit m_movie->frameChanged(m_movie->currentFrameNumber());
      }
    }
  }
  updateFrameControls();
}

void ImageView::stepFrame(int delta) {
  if (!m_movie) return;
  seekToFrame(m_movie->currentFrameNumber() + delta);
}

void ImageView::copyImageToClipboard() {
  if (m_filePath.isEmpty()) return;

  QImage image;
  if (m_fileIsAnimated) {
    // アニメ画像は、いま表示しているコマをコピーする。再生中なら先に一時停止
    // して、コピーしたコマが画面に残るようにする (ボタンの表示も停止に揃う)。
    if (m_animButton && m_animButton->isChecked()) {
      m_animButton->setChecked(false);
    }
    if (m_movie) image = m_movie->currentImage();
    // まだ 1 コマも描かれていないなど、取れなかったときは先頭のコマで代用する。
    if (image.isNull()) image = QImageReader(m_filePath).read();
  } else {
    image = m_loadedImage;
    // QMovie で開けず静止画として読み直した経路では m_loadedImage が空。
    if (image.isNull()) image.load(m_filePath);
  }
  if (image.isNull()) return;

  const int rotation = m_display ? m_display->rotation() : 0;
  if (rotation != 0) {
    image = image.transformed(QTransform().rotate(rotation));
  }
  QGuiApplication::clipboard()->setImage(image);
  emit transientMessage(tr("Copied image to clipboard"));
}

void ImageView::refreshImageInfoPanel() {
  if (!m_infoPanel || !m_infoPanel->isVisible()) return;
  m_infoPanel->setPlainText(buildImageInfoText());
}

} // namespace Farman
