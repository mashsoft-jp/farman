#include "WorkerBase.h"
#include <QDir>
#include <QFile>
#include <QDirIterator>
#include <QFileInfo>
#include "utils/FsLink.h"

namespace Farman {

namespace {

// パス区切りを含まない 1 要素のファイル名か (`.` / `..` / 空も不可)。
bool isPlainFileName(const QString& name) {
  if (name.isEmpty() || name == QLatin1String(".") || name == QLatin1String("..")) return false;
  if (name.contains(QLatin1Char('/')) || name.contains(QLatin1Char('\\'))) return false;
  if (name.contains(QChar(0))) return false;
#ifdef Q_OS_WIN
  if (name.contains(QLatin1Char(':'))) return false;
  if (name.endsWith(QLatin1Char('.')) || name.endsWith(QLatin1Char(' '))) return false;
#endif
  return true;
}

} // namespace

WorkerBase::WorkerBase(QObject* parent) : QThread(parent) {
}

WorkerBase::~WorkerBase() = default;

void WorkerBase::requestCancel() {
  m_cancelRequested.store(true);
}

bool WorkerBase::isCancelled() const {
  return m_cancelRequested.load();
}

void WorkerBase::setOverwriteMode(OverwriteMode mode) {
  m_overwriteMode = mode;
}

void WorkerBase::setAutoRenameTemplate(const QString& tmpl) {
  m_autoRenameTemplate = tmpl;
}

OverwriteResolution WorkerBase::resolveOverwrite(
  const QString& srcPath,
  const QString& dstPath) {
  OverwriteResolution resolution;
  resolution.targetPath = dstPath;

  switch (m_overwriteMode) {
    case OverwriteMode::AutoOverwrite:
      resolution.action = OverwriteResolution::Action::Overwrite;
      return resolution;

    case OverwriteMode::AutoRename:
      resolution.action     = OverwriteResolution::Action::Rename;
      resolution.targetPath = generateUniqueName(dstPath);
      return resolution;

    case OverwriteMode::Ask: {
      // 前回のダイアログで「以降の重複にも適用」が選ばれていれば、
      // ダイアログを出さずにその選択を使い回す。
      if (m_stickyAction.has_value()) {
        switch (*m_stickyAction) {
          case OverwriteDecision::Action::Overwrite:
            resolution.action = OverwriteResolution::Action::Overwrite;
            break;
          case OverwriteDecision::Action::Rename:
            // ユーザーが入力した名前は 1 件目にしか使えないので、以降は
            // 自動リネームテンプレートで一意な名前を付ける。
            resolution.action     = OverwriteResolution::Action::Rename;
            resolution.targetPath = generateUniqueName(dstPath);
            break;
          case OverwriteDecision::Action::Skip:
            resolution.action = OverwriteResolution::Action::Skip;
            break;
          case OverwriteDecision::Action::Cancel:
            resolution.action = OverwriteResolution::Action::Cancel;
            break;
        }
        return resolution;
      }

      OverwriteDecision decision;
      emit overwriteRequired(srcPath, dstPath, &decision);
      switch (decision.action) {
        case OverwriteDecision::Action::Overwrite:
          resolution.action = OverwriteResolution::Action::Overwrite;
          break;
        case OverwriteDecision::Action::Rename: {
          resolution.action = OverwriteResolution::Action::Rename;
          // 新しい名前は 1 要素のファイル名だけ受け付ける (`../x` や `a/b` で
          // 別の場所に書かせない)。不正ならこの項目はスキップする。
          if (isPlainFileName(decision.newName)) {
            const QString parent = QFileInfo(dstPath).absolutePath();
            resolution.targetPath = parent + "/" + decision.newName;
          } else {
            resolution.action = OverwriteResolution::Action::Skip;
          }
          break;
        }
        case OverwriteDecision::Action::Skip:
          resolution.action = OverwriteResolution::Action::Skip;
          break;
        case OverwriteDecision::Action::Cancel:
          resolution.action = OverwriteResolution::Action::Cancel;
          break;
      }
      if (decision.applyToAll &&
          decision.action != OverwriteDecision::Action::Cancel) {
        m_stickyAction = decision.action;
      }
      return resolution;
    }
  }
  return resolution;
}

WorkerBase::ExtractTarget WorkerBase::resolveExtractTarget(
    const QString& srcLabel, const QString& rootDir, QString& dstPath, bool entryIsDir,
    QString* error) {
  // リネーム先がさらに既存と衝突したら、もう一度確認する (上限付き)。
  for (int attempt = 0; attempt < 100; ++attempt) {
    // 途中にリンクがあると、存在確認も削除も書き込みもリンクの先 (展開先の外)
    // に及ぶので拒否する。
    if (FsLink::hasLinkInParents(rootDir, dstPath)) {
      if (error) {
        *error = QStringLiteral("Refused to extract through a symbolic link: %1").arg(dstPath);
      }
      return ExtractTarget::Error;
    }
    if (!FsLink::entryExists(dstPath)) return ExtractTarget::Proceed;

    const QFileInfo fi(dstPath);
    const bool isLink = FsLink::isLink(fi);
    if (entryIsDir) {
      // 既存の実ディレクトリへはそのまま中身を書き足す (コピーのマージと同じ)。
      if (!isLink && fi.isDir()) return ExtractTarget::Proceed;
      if (error) {
        *error = isLink
          ? QStringLiteral("Destination is a symbolic link: %1").arg(dstPath)
          : QStringLiteral("Destination exists and is not a directory: %1").arg(dstPath);
      }
      return ExtractTarget::Error;
    }

    const OverwriteResolution res = resolveOverwrite(srcLabel, dstPath);
    switch (res.action) {
      case OverwriteResolution::Action::Overwrite: {
        bool removed = false;
        if (isLink) {
          removed = FsLink::removeLink(dstPath);
        } else if (fi.isDir()) {
          removed = FsLink::removeTree(dstPath);
        } else {
          removed = QFile::remove(dstPath);
        }
        if (!removed) {
          if (error) {
            *error = QStringLiteral("Could not remove existing file: %1").arg(dstPath);
          }
          return ExtractTarget::Error;
        }
        return ExtractTarget::Proceed;
      }
      case OverwriteResolution::Action::Rename:
        if (res.targetPath.isEmpty() || res.targetPath == dstPath) {
          if (error) *error = QStringLiteral("Invalid new name for %1").arg(dstPath);
          return ExtractTarget::Error;
        }
        dstPath = res.targetPath;
        continue;
      case OverwriteResolution::Action::Skip:
        return ExtractTarget::Skip;
      case OverwriteResolution::Action::Cancel:
        return ExtractTarget::Cancel;
    }
  }
  if (error) *error = QStringLiteral("Could not find a free name for %1").arg(dstPath);
  return ExtractTarget::Error;
}

QString WorkerBase::generateUniqueName(const QString& path) const {
  QFileInfo info(path);
  const QString dir      = info.absolutePath();
  const QString fileName = info.fileName();

  // dot-file 保護: 先頭 '.' を含まない最初の '.' を区切りとする
  int firstDot = -1;
  for (int i = 1; i < fileName.length(); ++i) {
    if (fileName[i] == QLatin1Char('.')) {
      firstDot = i;
      break;
    }
  }
  const QString base = (firstDot >= 0) ? fileName.left(firstDot) : fileName;
  const QString ext  = (firstDot >= 0) ? fileName.mid(firstDot)  : QString();

  // テンプレート正規化: 空 or {n} を含まなければ末尾に " ({n})" を補う
  QString tmpl = m_autoRenameTemplate;
  if (tmpl.isEmpty()) tmpl = QStringLiteral(" ({n})");
  if (!tmpl.contains(QStringLiteral("{n}"))) tmpl += QStringLiteral(" ({n})");

  for (int n = 1; n < 10000; ++n) {
    QString suffix = tmpl;
    suffix.replace(QStringLiteral("{n}"), QString::number(n));
    const QString candidate     = base + suffix + ext;
    const QString candidatePath = dir + "/" + candidate;
    // リンク切れのシンボリックリンクも「ある」とみなす (上書きしない)。
    if (!FsLink::entryExists(candidatePath)) {
      return candidatePath;
    }
  }
  // フォールバック（まずあり得ないが念のため）
  return path + " (copy)";
}

int WorkerBase::countAllFiles(const QStringList& paths) {
  int count = 0;
  for (const QString& path : paths) {
    QFileInfo info(path);
    // シンボリックリンク / ジャンクションは辿らず 1 件と数える (ワーカーもリンク
    // 自体を 1 件として削除・複製する)。
    if (FsLink::isLink(info)) {
      ++count;
      continue;
    }
    if (!info.exists()) continue;
    if (info.isDir()) {
      // Subdirectories はリンク先ディレクトリへは潜らない (FollowSymlinks なし)。
      // ディレクトリへのリンクは Files に入らないので、AllEntries で列挙して
      // 「リンク、またはディレクトリ以外」を数える。
      QDirIterator it(path,
                      QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
                      QDirIterator::Subdirectories);
      while (it.hasNext()) {
        it.next();
        const QFileInfo fi = it.fileInfo();
        if (FsLink::isLink(fi) || !fi.isDir()) {
          ++count;
        }
      }
    } else if (info.isFile()) {
      ++count;
    }
  }
  return count;
}

} // namespace Farman
