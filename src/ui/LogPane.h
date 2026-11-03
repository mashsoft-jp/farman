#pragma once

#include "core/Logger.h"

#include <QList>
#include <QPlainTextEdit>

namespace Farman {

// 操作ログ表示用の読み取り専用テキストペイン。`Logger::entryAppended` を購読して
// 新規行を追記する。構築時に Logger の現バッファを流し込んで履歴を再現する。
//
// 表示するレベル (ERROR のみ / WARN 以上 / すべて) と WARN / ERROR 行の文字色は
// Settings に従う。設定が変わると保持している行から表示を作り直す。ファイルへの
// 出力には影響しない (Logger は常に全レベルを書き出す)。
//
// フォーカスがあるときは Cmd(Ctrl)+C で選択範囲をクリップボードへコピーし、
// Cmd(Ctrl)+A ですべて選択する。どちらのキーもファイルマネージャー側のコマンド
// (パスのコピー / すべて選択) に割り当てられており、パネル内の子ウィジェットでも
// 効くショートカットになっているため、ログ側で先に受け取る (event() 参照)。
class LogPane : public QPlainTextEdit {
  Q_OBJECT

public:
  explicit LogPane(QWidget* parent = nullptr);

protected:
  bool event(QEvent* event) override;
  void keyPressEvent(QKeyEvent* event) override;

private:
  static constexpr int kMaxEntries = 2000;

  bool shows(Logger::Level level) const;
  void appendEntry(const Logger::Entry& entry);
  // 保持している全行から表示を作り直す (表示レベル / 色の変更時)。
  void rebuild();

  QList<Logger::Entry> m_entries;
  int                  m_displayLevel = 2;
  QColor               m_warnColor;
  QColor               m_errorColor;
};

} // namespace Farman
