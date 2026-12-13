#include "UserCommandRunner.h"
#include "Logger.h"

#include <QFileInfo>
#include <QProcess>
#include <QObject>
#include <QStandardPaths>

namespace Farman {

namespace {

// ログとユーザー向けメッセージで使う「コマンド + 引数」の表示。
// QStringList の各要素に空白が含まれる場合は引用符で囲んで読みやすくする。
QString prettyCommandLine(const QString& program, const QStringList& args) {
  QStringList parts;
  parts << program;
  for (const QString& a : args) {
    if (a.contains(QLatin1Char(' ')) || a.contains(QLatin1Char('\t')) || a.isEmpty()) {
      parts << (QLatin1Char('"') + a + QLatin1Char('"'));
    } else {
      parts << a;
    }
  }
  return parts.join(QLatin1Char(' '));
}

#ifdef Q_OS_WIN
// Windows で program がバッチファイル (.bat / .cmd) に解決されるか。
// `code` のように拡張子なしで書いても PATH 上の code.cmd になることがある。
bool isBatchProgram(const QString& program) {
  auto isBatch = [](const QString& p) {
    const QString suffix = QFileInfo(p).suffix().toLower();
    return suffix == QLatin1String("bat") || suffix == QLatin1String("cmd");
  };
  if (isBatch(program)) return true;
  if (!QFileInfo(program).suffix().isEmpty()) return false;
  const QString found = QFileInfo(program).isAbsolute()
    ? QString() : QStandardPaths::findExecutable(program);
  return !found.isEmpty() && isBatch(found);
}

// バッチファイルの引数は cmd.exe が解釈し直すため、Qt の引用 (空白を含むときだけ
// "..." で囲む) では `&` `|` などがコマンドの区切りとして効いてしまう
// (`a&calc&.txt` のようなファイル名で任意のコマンドが走る)。そうした文字を
// 含む引数は渡さない。
bool hasCmdMetaChar(const QString& arg) {
  static const QString kMeta = QStringLiteral("&|<>^%\"\r\n");
  for (const QChar c : arg) {
    if (kMeta.contains(c)) return true;
  }
  return false;
}
#endif

} // anonymous namespace

bool runUserCommand(const UserCommand& cmd,
                    const PaneContext& ctx,
                    QString*           errorOut) {
  // 1. 事前チェック
  if (cmd.program.trimmed().isEmpty()) {
    const QString msg = QObject::tr("External command \"%1\" has no program set.")
                         .arg(cmd.name);
    Logger::instance().warn(msg);
    if (errorOut) *errorOut = msg;
    return false;
  }

  // 2. 展開
  const QStringList args   = expandArgs(cmd.argsTemplate, ctx);
  const QString     cwd    = expandWorkingDir(cmd.workingDirTemplate, ctx);

#ifdef Q_OS_WIN
  if (isBatchProgram(cmd.program)) {
    for (const QString& a : args) {
      if (!hasCmdMetaChar(a)) continue;
      const QString msg = QObject::tr(
        "External command \"%1\" is a batch file, and an argument contains characters "
        "that cmd.exe would interpret (& | < > ^ % \"). It was not run: %2")
        .arg(cmd.name, a);
      Logger::instance().warn(msg);
      if (errorOut) *errorOut = msg;
      return false;
    }
  }
#endif

  // 3. 起動 (デタッチ)。farman を閉じても外部アプリは生存する。
  const QString line = prettyCommandLine(cmd.program, args);
  qint64 pid = 0;
  const bool ok = QProcess::startDetached(cmd.program, args, cwd, &pid);

  if (ok) {
    Logger::instance().info(
      QObject::tr("Launched: %1 [%2] (pid=%3)").arg(cmd.name, line).arg(pid));
    return true;
  }

  // 4. 失敗
  const QString msg = QObject::tr("Failed to launch \"%1\". Command: %2")
                       .arg(cmd.name, line);
  Logger::instance().error(msg);
  if (errorOut) *errorOut = msg;
  return false;
}

} // namespace Farman
