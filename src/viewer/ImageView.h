#pragma once

#include "types.h"
#include <QImage>
#include <QPixmap>
#include <QPointer>
#include "viewer/ViewerShortcutMap.h"
#include <QSize>
#include <QString>
#include <QVariantMap>
#include <QWidget>

class QAction;
class QComboBox;
class QLabel;
class QSpinBox;
class QMovie;
class QPlainTextEdit;
class QScrollArea;
class QSplitter;
class QToolBar;
class QToolButton;

namespace Farman {

class ImageDisplay;
class EnterClickFilter;

// 画像ファイル表示用ウィジェット。
//   - 上部のツールバーで Zoom (%) / Fit / Animation をその場で上書き可能
//     (上書き内容は Settings に保存されない)
//   - 透明部分の表示方法 (単色 / チェック柄) と背景色は Settings から取得
//   - GIF / WebP (アニメあり) は QMovie で再生 (APNG は Qt PNG プラグインの
//     ビルド依存のため現状非対応)
//   - Settings::settingsChanged でローカルの上書きはリセットされる
class ImageView : public QWidget {
  Q_OBJECT

public:
  // 非同期ロード用の中間表現。アニメ画像はメインスレッドで QMovie を作る
  // 必要があるため bg では QImage を使わず「アニメかどうか」だけ確定させる。
  struct PreparedLoad {
    bool    ok          = false;
    QString filePath;
    bool    isAnimated  = false;
    QImage  image;       // 静止画のときのみ有効
  };

  explicit ImageView(QWidget* parent = nullptr);

  // 失敗時 (open エラー or 画像でない) は false。
  bool loadFile(const QString& filePath);

  // ワーカースレッドで実行可能なロード処理 (UI 非依存)。
  static PreparedLoad prepareLoad(const QString& filePath);
  // ワーカーの結果を UI に反映する。必ずメインスレッドから呼ぶこと。
  void applyPreparedLoad(const PreparedLoad& result);

  // 表示中ファイルをクリア。
  void clearContent();

  // ステータスバー表示用の要約 ("PNG · 800x600 · 24 KB" 等、アニメ時はフレーム数も)
  QString statusInfo() const;

  // 読み込み済みの画像の自然サイズ (px)。アニメ画像でも 1 フレーム目の画像
  // サイズを返す。未ロード or ロード失敗時は QSize() (= invalid)。
  // **ファイルそのもの**のサイズ (= 回転を反映しない) を返す。
  QSize naturalImageSize() const { return m_naturalImageSize; }

  // 現在の表示状態 (回転を含む) における自然サイズ。90°/270° のときは
  // naturalImageSize() の幅と高さを入れ替えたものを返す。
  // 「ウィンドウサイズを画像にあわせる」ボタンが画面上の見た目に合わせて
  // ウィンドウを調整するために使う。
  QSize displayNaturalImageSize() const;

  // 現在の **実効ズーム率** (%)。マニュアルズーム時は m_zoomPercent、
  // Fit-to-Window モード時はビューポートに収めるための自動倍率を返す。
  // 「ウィンドウサイズを画像にあわせる」処理で「画像 × 実効ズーム」 を
  // 計算するために使う。
  int effectiveZoomPercent() const;

  // 「ウィンドウを画像に合わせる」で使う基準倍率 (%)。Fit 中は 100 (実寸)、
  // 手動ズーム時は m_zoomPercent。effectiveZoomPercent は Fit 中フィット比を
  // 返すのでウィンドウフィットには使わない。
  int windowFitZoomPercent() const { return m_fitToWindow ? 100 : m_zoomPercent; }

  // 画像が描画されるエリア (= スクロールエリアのビューポート) の現在サイズ。
  // これと window 全体サイズの差が「ツールバー + ウィンドウ枠」分の chrome。
  QSize imageAreaSize() const;

  // ImageDisplay から参照される実効透明モード (ローカル上書き)。
  ImageTransparencyMode transparencyMode() const { return m_transparencyMode; }

  // 既存のツールバー (Zoom / Fit / Anim / Transparency が並んでいる行) の
  // 末尾の `addStretch()` の手前に追加 widget を挿入する。
  // ImageViewerWindow が「ウィンドウサイズを画像にあわせる」ボタンなど、
  // External モード固有の要素を同じ列に並べるために使う。
  void addToolbarWidget(QWidget* widget);

protected:
  bool eventFilter(QObject* watched, QEvent* event) override;
  // ビュアーにフォーカスがあるときのキー操作 (I=情報, R=回転, F=Fit, Space=アニメ
  // 再生/停止, +/-=ズーム)。MediaView と同じ作法で focus 内でのみ処理する。
  void keyPressEvent(QKeyEvent* event) override;

  // ── スライドショー ──────────────────────────
  // 本体のスライドショーが使う任意の約束 (PLUGIN_DEVELOPMENT.md「スライドショー
  // への対応」)。どのビュアーも同じ名前で持ち、本体は名前で呼び出す。
  // ファイルを開くたびに呼ばれ、内容の側が終わりを知らせるなら true を返す。
  // アニメ画像は、設定に関わらず再生して 1 周ごとに playbackLoopFinished を出す。
  // 画像は「ウィンドウに合わせる」で始める (設定そのものは変えない)。
  Q_INVOKABLE bool setSlideshowMode(bool on);
  Q_INVOKABLE void setSlideshowPaused(bool paused);

signals:
  // スライドショー中のアニメ画像が 1 周した (この後も繰り返す)。
  void playbackLoopFinished();
  // ホスト (本体 / 別ウィンドウ / プレビュー) のステータスバーに一時的に出して
  // ほしい短い知らせ。いまは「画像をコピーした」の通知に使う。
  void transientMessage(const QString& message);

private slots:
  // ツールバーの "i" ボタンと `i` キーから呼ばれる。
  // 右側の情報パネルが開いていれば閉じる、無ければ最新のメタデータで開く
  // (= トグル動作)。
  void toggleImageInfoPanel();
  // applyPreparedLoad から呼ばれる。パネルが開いている状態で別のファイルを
  // 選んだ場合に、内容を最新に差し替える。
  void refreshImageInfoPanel();
  // 内部ヘルパ: 現在の m_filePath からメタデータテキストを組み立てる。
  QString buildImageInfoText() const;
  // ツールバーの回転ボタンから呼ばれる。表示の回転を 90 度ずつ進める。
  void rotateCw90();
  // アニメを完全に止めて先頭のコマへ戻す (再生 / 一時停止とは別の操作)。
  void stopAnimation();
  // コマ番号の入力欄と「/ 全体のコマ数」を今の状態に合わせる (アニメ画像以外
  // では隠す)。
  void updateFrameControls();
  // コマ送り: 再生中なら一時停止してから、指定のコマ (0 始まり) を表示する。
  // 全体のコマ数が分かる形式では、端を越えたら反対側の端へ回り込む。
  void seekToFrame(int index);
  // 今のコマから delta 個進める / 戻す (前のコマ = -1、次のコマ = +1)。
  void stepFrame(int delta);
  // 表示中の画像をクリップボードへコピーする (Ctrl/Cmd+C)。ズームは反映せず
  // 元の大きさのまま、回転は表示どおりに反映する。アニメ画像は表示中のコマ
  // (再生中なら一時停止してから)。
  void copyImageToClipboard();

private:
  void setupUi();
  void syncFromSettings();
  void applyDisplayState();
  void setFitToWindow(bool on);
  // スライドショー用に、アニメ画像の 1 周を QMovie から検出する。
  void onMovieFrameChanged(int frame);
  void onMovieFinished();
  void updateZoomEnabled();
  // キー操作の実処理。処理したら true。keyPressEvent と eventFilter から呼ぶ。
  bool handleViewerKey(QKeyEvent* event);
  // 本体 (キーバインド設定) から push されるショートカット割り当てを保持する
  // (ローカル保持・ストレージは読まない)。QMetaObject::invokeMethod で本体から
  // 一様に呼べるよう Q_INVOKABLE。
  Q_INVOKABLE void applyShortcutBindings(const QVariantMap& bindings);
  ViewerShortcutMap m_shortcuts;
  // +/- キーによる拡大 / 縮小。Fit 中は解除して現在の実効倍率から段階変更する。
  void stepZoom(bool zoomIn);
  void resetZoom();
  // ズームコンボの表示値を更新する。Fit 中はその時の実効倍率
  // (effectiveZoomPercent) を、手動時は m_zoomPercent を表示する。
  void updateZoomComboText();
  static bool detectAnimated(const QString& filePath);

  // ツールバー
  // メインウィンドウのツールバーと同じ QToolBar を使い、ネイティブの
  // ツールバー風デザインに揃える。addToolbarWidget で末尾に widget を追加。
  QToolBar*    m_toolbar           = nullptr;
  QComboBox*   m_zoomCombo         = nullptr;
  QToolButton* m_zoomOutButton     = nullptr;
  QToolButton* m_zoomInButton      = nullptr;
  QToolButton* m_zoomResetButton   = nullptr;
  // 「ウィンドウに合わせる」のチェック付きトグルボタン (アイコンのみ)。
  QToolButton* m_fitButton         = nullptr;
  // Fit ボタンの QAction。addToolbarWidget が「ウィンドウを画像に合わせる」を
  // Fit ボタンの直後に挿入する (= Fit 系と同じグループに並べる) のに使う。
  QAction*     m_fitButtonAction   = nullptr;
  // アニメ再生 / 停止のトグル。OFF (停止中) は ▶、ON (再生中) は ⏸ アイコンを
  // 都度切替える。GIF / WebP 等のアニメ画像でのみ有効化される。
  QToolButton* m_animButton        = nullptr;
  // 完全停止 (先頭のコマへ戻す) ボタンと、コマ番号の入力欄 + 「/ 全体のコマ数」。
  // 入力欄は数値を打つか ▲▼ で増減してコマ送りする。どれもアニメ画像のとき
  // だけ意味を持つので、入力欄と総数はアニメ画像以外では隠す。
  QToolButton* m_animStopButton    = nullptr;
  QSpinBox*    m_frameSpin         = nullptr;
  QLabel*      m_frameTotalLabel   = nullptr;
  QAction*     m_frameSpinAction   = nullptr;
  QAction*     m_frameTotalAction  = nullptr;
  // 透明部分の表示モード (Checker / SolidColor) のトグル。OFF = Checker、
  // ON = SolidColor。
  QToolButton* m_transparencyButton = nullptr;
  // 画像メタデータ (フォーマット情報・QImageReader::text / 将来は Exif も) を
  // モーダルダイアログで表示するボタン。
  QToolButton* m_infoButton          = nullptr;
  // 表示中の画像をクリップボードへコピーするボタン (Ctrl/Cmd+C と同じ)。
  QToolButton* m_copyButton          = nullptr;
  // 時計回り 90° ずつ画面表示だけを回転させるボタン。ファイル切替で 0 にリセット。
  // ファイル本体は変更しない (= 保存しない)。
  QToolButton* m_rotateCwButton      = nullptr;
  // 回転角度の表示用ラベル (例: "0°" / "90°" / "180°" / "270°")。
  // 回転ボタンの右隣に置く。
  QLabel*      m_rotationLabel       = nullptr;

  // 表示部
  QScrollArea*  m_scrollArea = nullptr;
  ImageDisplay* m_display    = nullptr;

  // 既存ツールバー末尾のウィジェット (= 直前の addToolbarWidget で追加された
  // もの、初期は m_transparencyCombo)。新たに addToolbarWidget で追加する
  // ときに setTabOrder のアンカーとして使う。
  QPointer<QWidget> m_lastToolbarWidget;

  // ツールバー内ボタンの Enter→クリック化に使うフィルタ。setupUi で生成 +
  // 既存ボタンに install。後から addToolbarWidget で追加された widget にも
  // インストールするためにメンバとして保持。
  EnterClickFilter* m_clickFilter = nullptr;

  QString             m_filePath;
  QPointer<QMovie>    m_movie;        // アニメ再生用 (m_display の親で破棄)
  bool                m_fileIsAnimated = false;
  bool                m_slideshow      = false;
  int                 m_lastFrame      = 0;      // 直前に表示したコマ (0 始まり)

  // メタデータ表示用の右側パネル (i キー / "i" ボタンでトグル)。
  // ファイル切替時に内容を更新する。m_scrollArea と並べる横スプリッタの子。
  QSplitter*            m_splitter       = nullptr;
  QPlainTextEdit*       m_infoPanel      = nullptr;
  bool                  m_infoPanelSized = false;  // 初回表示で幅を決めたか

  // 表示に使う実効設定 (ローカル上書き)。Settings 変更で再同期される。
  int                   m_zoomPercent     = 100;
  bool                  m_fitToWindow     = false;
  bool                  m_animation       = false;
  ImageTransparencyMode m_transparencyMode = ImageTransparencyMode::Checker;

  // 読み込み済みの画像の自然サイズ。loadFile / applyPreparedLoad で更新する。
  QSize                 m_naturalImageSize;

  // 静止画として読み込んだ QImage 本体。表示用 m_pixmap (ImageDisplay 側) は
  // QPixmap なので format / depth / colorSpace / dotsPerMeter といった
  // メタデータが落ちる。Image Info ダイアログで QImageReader が情報を
  // 取れないフォーマット (例: PSD) のフォールバックに使う。
  // アニメ画像のときは空 (QMovie 経由なので)。
  QImage                m_loadedImage;
};

} // namespace Farman
