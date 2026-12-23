#include "SlideshowController.h"
#include <utility>

namespace Farman {

SlideshowController::SlideshowController(Opener opener, QObject* parent)
  : QObject(parent)
  , m_open(std::move(opener)) {
  m_timer.setSingleShot(true);
  connect(&m_timer, &QTimer::timeout, this, &SlideshowController::onTimeout);
}

void SlideshowController::start(const QStringList& files, int startIndex,
                                int intervalMs, bool loop) {
  if (m_active) return;
  m_files         = files;
  m_intervalMs    = qMax(1, intervalMs);
  m_loop          = loop;
  m_index         = -1;
  m_pendingStep   = 0;
  m_failures      = 0;
  m_paused        = false;
  m_stopRequested = false;
  m_active        = true;
  if (m_files.isEmpty()) {
    finish(FinishReason::NothingShown);
    return;
  }
  go(qBound(0, startIndex, count() - 1), +1, Trigger::Auto);
}

void SlideshowController::go(int index, int step, Trigger trigger) {
  m_timer.stop();
  const bool wasElapsed = m_intervalElapsed;
  m_finishedWhileLoading = false;
  m_loading = true;
  emit loadingChanged(true);

  // 開けないファイル (消えた / 壊れている) は飛ばす。最大でも 1 巡で諦める。
  OpenResult result;
  bool shown = false;
  for (int tried = 0; tried < count() && !m_stopRequested; ++tried, index += step) {
    if (index < 0 || index >= count()) {
      if (!m_loop) break;
      index = (index < 0) ? count() - 1 : 0;
    }
    result = m_open(m_files.at(index));
    if (result.ok) {
      shown = true;
      break;
    }
  }

  m_loading = false;
  emit loadingChanged(false);

  if (m_stopRequested) {
    finish(FinishReason::Stopped);
    return;
  }

  if (!shown) {
    if (m_index < 0) {
      finish(FinishReason::NothingShown);
    } else if (trigger == Trigger::Auto) {
      finish(FinishReason::Completed);
    } else {
      // 前 / 次の先に開けるものが無い。今の表示のまま続ける。
      m_pendingStep     = 0;
      m_intervalElapsed = wasElapsed;
      if (!m_paused && !wasElapsed) armTimer(m_remainingMs);
      if (m_finishedWhileLoading) {
        QMetaObject::invokeMethod(this, &SlideshowController::advance,
                                  Qt::QueuedConnection);
      }
    }
    return;
  }

  m_index           = index;
  m_selfTimed       = result.selfTimed;
  m_intervalElapsed = false;
  m_advanceOnResume = false;
  if (!m_selfTimed) m_failures = 0;
  m_remainingMs = m_intervalMs;
  if (!m_paused) armTimer(m_intervalMs);
  emit currentChanged(m_index, count());

  if (m_pendingStep != 0) {
    const int delta = std::exchange(m_pendingStep, 0);
    // 呼び出し元のスタックを積み上げないよう、いったん戻ってから進める。
    QMetaObject::invokeMethod(this, [this, delta]() { this->step(delta); },
                              Qt::QueuedConnection);
  }
}

void SlideshowController::armTimer(int ms) {
  m_remainingMs = ms;
  m_timer.start(qMax(0, ms));
}

void SlideshowController::next()     { step(+1); }
void SlideshowController::previous() { step(-1); }

void SlideshowController::step(int delta) {
  if (!m_active || delta == 0) return;
  if (m_loading) {
    m_pendingStep += delta;
    return;
  }
  int target = m_index + delta;
  if (m_loop) {
    target = ((target % count()) + count()) % count();
  } else {
    target = qBound(0, target, count() - 1);
    // 端での前 / 次は何もしない。最後のファイルも、表示時間いっぱい見せる。
    if (target == m_index) return;
  }
  if (m_timer.isActive()) m_remainingMs = m_timer.remainingTime();
  go(target, delta > 0 ? +1 : -1, Trigger::Manual);
}

void SlideshowController::advance() {
  if (!m_active || m_loading) return;
  if (m_paused) {
    m_advanceOnResume = true;
    return;
  }
  // 静止画 1 枚だけのループは、開き直しても同じ表示なので時間だけ数え直す。
  if (m_loop && count() == 1 && !m_selfTimed) {
    m_intervalElapsed = false;
    armTimer(m_intervalMs);
    return;
  }
  go(m_index + 1, +1, Trigger::Auto);
}

void SlideshowController::onTimeout() {
  m_intervalElapsed = true;
  m_remainingMs     = 0;
  if (!m_selfTimed) advance();
}

void SlideshowController::onPlaybackFinished() {
  if (!m_active || !m_selfTimed) return;
  if (m_loading) {
    m_finishedWhileLoading = true;
    return;
  }
  m_failures = 0;
  advance();
}

void SlideshowController::onPlaybackLoopFinished() {
  if (!m_active || m_loading || !m_selfTimed) return;
  m_failures = 0;
  if (m_intervalElapsed) advance();
}

void SlideshowController::onPlaybackFailed() {
  if (!m_active || !m_selfTimed) return;
  if (m_loading) {
    m_finishedWhileLoading = true;
    return;
  }
  // 再生できないファイルばかりのとき、ループで延々と回り続けないようにする。
  if (++m_failures >= count()) {
    finish(FinishReason::NothingShown);
    return;
  }
  advance();
}

void SlideshowController::setPaused(bool paused) {
  if (!m_active || m_paused == paused) return;
  m_paused = paused;
  if (m_paused) {
    if (m_timer.isActive()) {
      m_remainingMs = m_timer.remainingTime();
      m_timer.stop();
    }
  } else if (!m_loading) {
    if (!m_intervalElapsed) armTimer(m_remainingMs);
  }
  emit pausedChanged(m_paused);
  if (!m_paused && m_advanceOnResume) {
    m_advanceOnResume = false;
    advance();
  }
}

void SlideshowController::stop() {
  if (!m_active) return;
  m_stopRequested = true;
  if (!m_loading) finish(FinishReason::Stopped);
}

void SlideshowController::finish(FinishReason reason) {
  if (!m_active) return;
  m_active = false;
  m_timer.stop();
  emit finished(reason);
}

} // namespace Farman
