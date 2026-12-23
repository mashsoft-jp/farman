#pragma once

#include <QObject>
#include <QStringList>
#include <QTimer>
#include <functional>

namespace Farman {

// スライドショーの順番と送りのタイミングだけを受け持つ。表示そのものは
// Opener に任せるので、ウィジェットには依存しない。
//
// 次へ進む条件は表示中の内容で変わる:
//   - 終わりを持たないもの (静止画 / テキスト等): 表示間隔が過ぎたら進む
//   - 終わりを持つもの (動画 / 音声): onPlaybackFinished() で進む
//   - 自分で繰り返すもの (アニメ画像): 表示間隔が過ぎた後の、最初の
//     onPlaybackLoopFinished() で進む。間隔より短いアニメは繰り返し、
//     長いアニメは 1 周で進むことになる
class SlideshowController : public QObject {
  Q_OBJECT

public:
  struct OpenResult {
    bool ok       = false;
    // true = 内容の側が終わり (または 1 周) を知らせてくる。
    bool selfTimed = false;
  };
  // ファイルを表示する。読み込みが終わるまで戻らないが、待つ間にイベント
  // ループを回してよい (その間の操作は控えておき、戻ってから処理する)。
  using Opener = std::function<OpenResult(const QString& filePath)>;

  enum class FinishReason {
    Completed,     // 最後のファイルまで表示した
    Stopped,       // stop() で止めた
    NothingShown   // どのファイルも表示できなかった
  };

  explicit SlideshowController(Opener opener, QObject* parent = nullptr);

  void start(const QStringList& files, int startIndex, int intervalMs, bool loop);

  bool isActive()  const { return m_active; }
  bool isPaused()  const { return m_paused; }
  // 読み込みを待っている間 (Opener の呼び出し中) は true。
  bool isLoading() const { return m_loading; }
  int  currentIndex() const { return m_index; }
  int  count()        const { return int(m_files.size()); }

public slots:
  void next();
  void previous();
  void setPaused(bool paused);
  void togglePaused() { setPaused(!m_paused); }
  // 読み込み中なら、それが終わってから finished を出す。
  void stop();

  void onPlaybackFinished();
  void onPlaybackLoopFinished();
  void onPlaybackFailed();

signals:
  // 表示するファイルが変わった。index は 0 始まり。
  void currentChanged(int index, int count);
  void pausedChanged(bool paused);
  void loadingChanged(bool loading);
  // start() 1 回につき 1 回だけ出す。
  void finished(Farman::SlideshowController::FinishReason reason);

private:
  // 自動の送りと、ユーザーの前 / 次。端に来たときの動きが違う。
  enum class Trigger { Auto, Manual };

  void go(int index, int step, Trigger trigger);
  void step(int delta);
  void advance();
  void armTimer(int ms);
  void onTimeout();
  void finish(FinishReason reason);

  Opener      m_open;
  QStringList m_files;
  QTimer      m_timer;
  int         m_index       = -1;
  int         m_intervalMs  = 10000;
  int         m_remainingMs = 0;      // 一時停止したときの残り時間
  int         m_pendingStep = 0;      // 読み込み中に押された前 / 次
  int         m_failures    = 0;      // 続けて再生に失敗した数
  bool        m_loop        = false;
  bool        m_active      = false;
  bool        m_paused      = false;
  bool        m_loading     = false;
  bool        m_stopRequested   = false;
  bool        m_selfTimed       = false;
  bool        m_intervalElapsed = false;
  bool        m_advanceOnResume = false;
  bool        m_finishedWhileLoading = false;  // 開き直せなかったときに進める
};

} // namespace Farman
