#include "LogPane.h"
#include "core/Logger.h"
#include "settings/Settings.h"

#include <QFontDatabase>
#include <QKeyEvent>
#include <QScrollBar>
#include <QTextCharFormat>
#include <QTextCursor>

namespace Farman {

LogPane::LogPane(QWidget* parent)
  : QPlainTextEdit(parent)
{
  setReadOnly(true);
  setLineWrapMode(QPlainTextEdit::NoWrap);
  setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
  setMaximumBlockCount(2000);

  // 高さは Settings の logPaneHeight を FileManagerPanel 側で setFixedHeight する。
  // 最低限 1 行ぶんは確保しておく。
  setMinimumHeight(fontMetrics().lineSpacing());

  // 既存の履歴を流し込む
  m_entries = Logger::instance().recent();
  rebuild();

  connect(&Logger::instance(), &Logger::entryAppended, this,
          [this](Logger::Level level, const QString& formatted) {
    const Logger::Entry entry{level, formatted};
    m_entries.append(entry);
    while (m_entries.size() > kMaxEntries) m_entries.removeFirst();
    if (shows(level)) {
      appendEntry(entry);
      if (auto* sb = verticalScrollBar()) sb->setValue(sb->maximum());
    }
  });

  // 表示レベル / 色の変更に追従する。他の設定変更でも呼ばれるが、行数は
  // 高々 kMaxEntries なので作り直しのコストは小さい。
  connect(&Settings::instance(), &Settings::settingsChanged, this, [this]() {
    const Settings& st = Settings::instance();
    if (st.logDisplayLevel() != m_displayLevel
        || st.logWarnColor() != m_warnColor
        || st.logErrorColor() != m_errorColor) {
      rebuild();
    }
  });
}

bool LogPane::shows(Logger::Level level) const {
  switch (m_displayLevel) {
    case 0:  return level == Logger::Error;
    case 1:  return level != Logger::Info;
    default: return true;
  }
}

void LogPane::appendEntry(const Logger::Entry& entry) {
  QTextCharFormat fmt;  // INFO は既定色 (テーマ追従)
  if (entry.level == Logger::Warn)  fmt.setForeground(m_warnColor);
  if (entry.level == Logger::Error) fmt.setForeground(m_errorColor);

  QTextCursor cur(document());
  cur.movePosition(QTextCursor::End);
  if (!document()->isEmpty()) cur.insertBlock();
  cur.insertText(entry.text, fmt);
}

void LogPane::rebuild() {
  const Settings& st = Settings::instance();
  m_displayLevel = st.logDisplayLevel();
  m_warnColor    = st.logWarnColor();
  m_errorColor   = st.logErrorColor();

  clear();
  for (const Logger::Entry& e : m_entries) {
    if (shows(e.level)) appendEntry(e);
  }
  if (auto* sb = verticalScrollBar()) sb->setValue(sb->maximum());
}

bool LogPane::event(QEvent* event) {
  // 読み取り専用の QPlainTextEdit は、コピー / すべて選択のキーでも
  // ShortcutOverride を受け取らない。そのままだとパネル側のショートカット
  // (Cmd+C = パスのコピー、Cmd+A = ファイルのすべて選択) が先に発火するので、
  // フォーカスがあるときはここで受け取って keyPressEvent に回す。
  if (event->type() == QEvent::ShortcutOverride) {
    auto* keyEvent = static_cast<QKeyEvent*>(event);
    if (keyEvent->matches(QKeySequence::Copy) ||
        keyEvent->matches(QKeySequence::SelectAll)) {
      event->accept();
      return true;
    }
  }
  return QPlainTextEdit::event(event);
}

void LogPane::keyPressEvent(QKeyEvent* event) {
  if (event->matches(QKeySequence::Copy)) {
    copy();  // 選択が無ければ何もしない
    event->accept();
    return;
  }
  if (event->matches(QKeySequence::SelectAll)) {
    selectAll();
    event->accept();
    return;
  }
  QPlainTextEdit::keyPressEvent(event);
}

} // namespace Farman
