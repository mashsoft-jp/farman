#pragma once

#include "core/SlideshowController.h"
#include <QMainWindow>
#include <QWidget>

class QLabel;
class QToolButton;

namespace Farman {

class ViewerPanel;

// スライドショーの表示部品。通常のビュアーと同じ表示 (ViewerPanel) の下に、
// 細い操作バーを付けただけのもの。
// インラインではメインウィンドウの中に、外部ウィンドウでは SlideshowWindow に載せる。
class SlideshowView : public QWidget {
  Q_OBJECT

public:
  explicit SlideshowView(QWidget* parent = nullptr);

  // 表示してから呼ぶこと (最初のファイルを読み込む)。
  void start(const QStringList& files, int startIndex, int intervalMs, bool loop);
  // 止める。読み込み中なら、それが終わってから finished が出る。
  // finished が出るまでこのオブジェクトを破棄してはいけない。
  void stop();

  QString currentViewerName() const;

signals:
  void finished(Farman::SlideshowController::FinishReason reason);
  // 表示中のファイルのパスと、ビュアー固有の要約。
  void statusChanged(const QString& path, const QString& summary);
  void viewerMessage(const QString& message);

protected:
  // スライドショーのキー (Space / ← / →) を、ビュアーより先に受け取る。
  bool eventFilter(QObject* watched, QEvent* event) override;
  // ビュアーが使わなかった Esc / Enter が伝播してくる。
  void keyPressEvent(QKeyEvent* event) override;

private slots:
  // ビュアー (プラグインを含む) から名前でつなぐシグナルの受け口。
  void onPlaybackFinished();
  void onPlaybackLoopFinished();
  void onPlaybackFailed();

private:
  void setupUi();
  SlideshowController::OpenResult openFile(const QString& filePath);
  void updateBar();
  void applyPausedToView();
  bool handleSlideshowKey(int key);

  ViewerPanel*         m_panel       = nullptr;
  SlideshowController* m_controller  = nullptr;
  QToolButton*         m_prevButton  = nullptr;
  QToolButton*         m_pauseButton = nullptr;
  QToolButton*         m_nextButton  = nullptr;
  QToolButton*         m_stopButton  = nullptr;
  QLabel*              m_countLabel  = nullptr;
};

// 外部ウィンドウモードでスライドショーを載せるウィンドウ。閉じる操作は停止として
// 扱い、ウィンドウの破棄は finished を受けた側 (MainWindow) が行う。
class SlideshowWindow : public QMainWindow {
  Q_OBJECT

public:
  explicit SlideshowWindow(SlideshowView* view, QWidget* parent = nullptr);

protected:
  void closeEvent(QCloseEvent* event) override;

private:
  SlideshowView* m_view = nullptr;
};

} // namespace Farman
