#include "Quarantine.h"

#include <QDir>
#include <QFile>
#include <QFileInfo>

#if defined(Q_OS_MACOS)
#include <cerrno>
#include <sys/stat.h>
#include <sys/xattr.h>
#include <unistd.h>
#elif defined(Q_OS_WIN)
#include <windows.h>
#endif

namespace Farman {
namespace Quarantine {

namespace {

// 異常に大きな値は付け替えない (正常な値は数十〜数百バイト)。
constexpr qint64 kMaxSize = 64 * 1024;

#if defined(Q_OS_MACOS)
constexpr const char* kAttr = "com.apple.quarantine";
#elif defined(Q_OS_WIN)
std::wstring zoneStreamPath(const QString& path) {
  return QDir::toNativeSeparators(path).toStdWString() + L":Zone.Identifier";
}
#endif

} // anonymous namespace

QByteArray read(const QString& path) {
#if defined(Q_OS_MACOS)
  const QByteArray p = QFile::encodeName(path);
  const ssize_t size = getxattr(p.constData(), kAttr, nullptr, 0, 0, 0);
  if (size <= 0 || size > kMaxSize) return QByteArray();
  QByteArray buf(static_cast<qsizetype>(size), Qt::Uninitialized);
  const ssize_t got = getxattr(p.constData(), kAttr, buf.data(), buf.size(), 0, 0);
  if (got <= 0) return QByteArray();
  buf.truncate(static_cast<qsizetype>(got));
  return buf;
#elif defined(Q_OS_WIN)
  HANDLE h = CreateFileW(zoneStreamPath(path).c_str(), GENERIC_READ,
                         FILE_SHARE_READ, nullptr, OPEN_EXISTING,
                         FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return QByteArray();
  QByteArray buf(static_cast<qsizetype>(kMaxSize), Qt::Uninitialized);
  DWORD got = 0;
  const BOOL ok = ReadFile(h, buf.data(), static_cast<DWORD>(buf.size()), &got, nullptr);
  CloseHandle(h);
  if (!ok || got == 0) return QByteArray();
  buf.truncate(static_cast<qsizetype>(got));
  return buf;
#else
  Q_UNUSED(path);
  return QByteArray();
#endif
}

bool apply(const QString& path, const QByteArray& data) {
  if (data.isEmpty()) return true;
  const QFileInfo fi(path);
  if (fi.isSymbolicLink() || fi.isJunction()) return false;
#if defined(Q_OS_MACOS)
  const QByteArray p = QFile::encodeName(path);
  auto set = [&]() {
    return setxattr(p.constData(), kAttr, data.constData(),
                    static_cast<size_t>(data.size()), 0, XATTR_NOFOLLOW) == 0;
  };
  if (set()) return true;
  // 読み取り専用 (0444 / 0555 など) のファイルは属性を書けない。自分の
  // ファイルなら一時的に所有者の書き込み権限を足して付け、元に戻す。
  struct stat st;
  if (errno != EACCES || lstat(p.constData(), &st) != 0
      || st.st_uid != geteuid() || (st.st_mode & S_IWUSR)) {
    return false;
  }
  const mode_t mode = st.st_mode & 07777;
  if (chmod(p.constData(), mode | S_IWUSR) != 0) return false;
  const bool ok = set();
  chmod(p.constData(), mode);
  return ok;
#elif defined(Q_OS_WIN)
  // Explorer / SmartScreen が見るのはファイルの Zone.Identifier だけ。
  if (!fi.isFile() || fi.isJunction()) return false;
  HANDLE h = CreateFileW(zoneStreamPath(path).c_str(), GENERIC_WRITE, 0, nullptr,
                         CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
  if (h == INVALID_HANDLE_VALUE) return false;
  DWORD written = 0;
  const BOOL ok = WriteFile(h, data.constData(), static_cast<DWORD>(data.size()),
                            &written, nullptr);
  CloseHandle(h);
  return ok && written == static_cast<DWORD>(data.size());
#else
  Q_UNUSED(fi);
  return false;
#endif
}

void applyWithParents(const QString& path, const QString& rootDir,
                      const QByteArray& data, QSet<QString>* done) {
  if (data.isEmpty()) return;
  apply(path, data);
#if defined(Q_OS_MACOS)
  // 親ディレクトリ (.app バンドルなど) にも付ける。Windows はファイルだけで
  // よいので不要。
  const QString root = QDir::cleanPath(rootDir);
  QString dir = QFileInfo(path).absolutePath();
  while (dir.size() > root.size()
         && dir.startsWith(root + QLatin1Char('/'))) {
    if (done) {
      if (done->contains(dir)) break;
      done->insert(dir);
    }
    apply(dir, data);
    dir = QFileInfo(dir).absolutePath();
  }
#else
  Q_UNUSED(rootDir);
  Q_UNUSED(done);
#endif
}

} // namespace Quarantine
} // namespace Farman
