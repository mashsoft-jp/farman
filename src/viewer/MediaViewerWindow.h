#pragma once

#include <QMainWindow>

namespace Farman {

class MediaView;

class MediaViewerWindow : public QMainWindow {
  Q_OBJECT

public:
  // filePath は実際にディスクから読むパス。displayPath はタイトルに使うパス。
  // 空のときは filePath をそのまま使う (アーカイブ内エントリ展開時のみ別物)。
  explicit MediaViewerWindow(const QString& filePath,
                             const QString& displayPath = {},
                             QWidget* parent = nullptr);
  ~MediaViewerWindow() override = default;

  // ステータスバー用の 1 行要約 (フォーマット / コーデック / 解像度 / 長さ)。
  // Inline 埋め込み時は本体ステータスバーがこれを使う。ViewerPanel が型に依存
  // せずメタオブジェクト経由 (invokeMethod) で呼ぶため Q_INVOKABLE が必須。
  Q_INVOKABLE QString statusInfo() const;

  // 本体のスライドショーが名前で呼び出す (ImageView の同名関数を参照)。
  Q_INVOKABLE bool setSlideshowMode(bool on);
  Q_INVOKABLE void setSlideshowPaused(bool paused);

signals:
  // 要約が更新されたとき (メタデータ / 長さの確定時)。MediaView から転送する。
  void statusInfoChanged(const QString& info);
  // スライドショー用。MediaView から転送する。
  void playbackFinished();
  void playbackFailed();

protected:
  // Esc / Enter でウィンドウを閉じる (トップレベル時のみ)。
  void keyPressEvent(QKeyEvent* event) override;
  // Inline (非トップレベル) では自前 statusBar を隠し、本体ステータスバーに任せる。
  void showEvent(QShowEvent* event) override;
  // 閉じる前にフルスクリーンを解除する (破棄時の createWinId 無限再帰回避)。
  void closeEvent(QCloseEvent* event) override;

private:
  void setupUi();
  // 動画の自然サイズに合わせてウィンドウを resize する (External のみ)。
  // ImageViewerWindow::fitWindowToImage の動画版。
  void fitWindowToVideo();

  QString    m_filePath;
  QString    m_displayPath;
  MediaView* m_mediaView = nullptr;
  // 「ウィンドウサイズを動画にあわせる」ボタンの QAction (External のみ表示)。
  QAction*   m_fitWindowAction = nullptr;
};

} // namespace Farman
