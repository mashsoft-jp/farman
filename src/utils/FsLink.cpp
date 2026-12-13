#include "FsLink.h"

#include <QDir>
#include <QDirIterator>
#include <QFile>

#include <filesystem>
#include <system_error>

namespace Farman::FsLink {

namespace {

std::filesystem::path toFsPath(const QString& path) {
#ifdef Q_OS_WIN
  return std::filesystem::path(path.toStdWString());
#else
  return std::filesystem::path(QFile::encodeName(path).toStdString());
#endif
}

} // namespace

bool isLink(const QFileInfo& info) {
  // isSymLink() はエイリアスや .lnk でも true になるので使わない。
  return info.isSymbolicLink() || info.isJunction();
}

bool isLink(const QString& path) {
  return isLink(QFileInfo(path));
}

bool hasLinkInParents(const QString& root, const QString& path) {
  const QString r = QDir::cleanPath(root);
  const QString p = QDir::cleanPath(path);
  const QString prefix = r.endsWith(QLatin1Char('/')) ? r : r + QLatin1Char('/');
  if (!p.startsWith(prefix)) return true;
  const QStringList parts = p.mid(prefix.size()).split(QLatin1Char('/'), Qt::SkipEmptyParts);
  QString cur = r;
  for (qsizetype i = 0; i + 1 < parts.size(); ++i) {
    cur += QLatin1Char('/') + parts.at(i);
    if (isLink(cur)) return true;
  }
  return false;
}

bool entryExists(const QString& path) {
  const QFileInfo info(path);
  return info.exists() || isLink(info);
}

bool removeLink(const QString& path) {
  if (QFile::remove(path)) {
    return true;
  }
#ifdef Q_OS_WIN
  // ディレクトリ symlink / ジャンクションはディレクトリとして消す。
  // RemoveDirectory はリパースポイント自体を消し、リンク先には触れない。
  return QDir().rmdir(path);
#else
  return false;
#endif
}

bool copyLink(const QString& src, const QString& dst, QString* error) {
  const QFileInfo info(src);
  if (info.isJunction()) {
    if (error) *error = QStringLiteral("Junctions are not copied");
    return false;
  }
  std::error_code ec;
  std::filesystem::copy_symlink(toFsPath(src), toFsPath(dst), ec);
  if (ec) {
    if (error) *error = QString::fromStdString(ec.message());
    return false;
  }
  return true;
}

bool renameLink(const QString& src, const QString& dst) {
  std::error_code ec;
  std::filesystem::rename(toFsPath(src), toFsPath(dst), ec);
  return !ec;
}

bool removeTree(const QString& path) {
  const QFileInfo info(path);
  if (isLink(info)) {
    return removeLink(path);
  }
  if (!info.isDir()) {
    return QFile::remove(path);
  }

  bool success = true;
  QDirIterator it(path,
                  QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot);
  while (it.hasNext()) {
    it.next();
    if (!removeTree(it.filePath())) {
      success = false;
    }
  }
  if (success && !QDir().rmdir(path)) {
    success = false;
  }
  return success;
}

} // namespace Farman::FsLink
