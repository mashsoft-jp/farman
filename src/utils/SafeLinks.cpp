#include "SafeLinks.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QLabel>
#include <QTextBrowser>
#include <QTextDocument>
#include <QUrl>

namespace Farman::SafeLinks {

bool isAllowed(const QUrl& url) {
  if (!url.isValid()) return false;
  const QString scheme = url.scheme().toLower();
  return scheme == QLatin1String("https") || scheme == QLatin1String("http")
      || scheme == QLatin1String("mailto");
}

bool open(const QUrl& url) {
  if (!isAllowed(url)) return false;
  return QDesktopServices::openUrl(url);
}

void install(QTextBrowser* browser) {
  if (!browser) return;
  browser->setOpenExternalLinks(false);
  browser->setOpenLinks(false);
  QObject::connect(browser, &QTextBrowser::anchorClicked, browser,
    [browser](const QUrl& url) {
      // 同じ文書内のアンカー。
      if (url.scheme().isEmpty() && url.path().isEmpty() && url.hasFragment()) {
        browser->scrollToAnchor(url.fragment());
        return;
      }
      open(url);
    });
}

void install(QLabel* label) {
  if (!label) return;
  label->setOpenExternalLinks(false);
  QObject::connect(label, &QLabel::linkActivated, label,
    [](const QString& link) { open(QUrl(link)); });
}

namespace {
constexpr qint64 kMaxLocalImageBytes = 32LL * 1024 * 1024;
} // namespace

SafeTextBrowser::SafeTextBrowser(QWidget* parent, bool allowLocalImages)
  : QTextBrowser(parent), m_allowLocalImages(allowLocalImages) {}

QVariant SafeTextBrowser::loadResource(int type, const QUrl& name) {
  const QString scheme = name.scheme().toLower();
  const QString path = name.path();
  // アプリに埋め込んだリソースは信頼できる。
  if (scheme == QLatin1String("qrc") || (scheme.isEmpty() && path.startsWith(QLatin1String(":/")))) {
    return QTextBrowser::loadResource(type, name);
  }
  if (!m_allowLocalImages || type != QTextDocument::ImageResource) return {};
  // 相対パスだけ (スキーム・ホスト・絶対パス・ドライブ指定・UNC は読まない)。
  if (!scheme.isEmpty() || !name.host().isEmpty() || path.isEmpty()) return {};
  if (path.startsWith(QLatin1Char('/')) || path.startsWith(QLatin1Char('\\'))
      || path.contains(QLatin1Char(':'))) {
    return {};
  }
  for (const QString& base : searchPaths()) {
    const QFileInfo fi(QDir(base).filePath(path));
    const QString abs = fi.absoluteFilePath();
    if (abs.startsWith(QLatin1String("//")) || abs.startsWith(QLatin1String("\\\\"))) continue;
    if (!fi.exists()) continue;
    // FIFO・デバイスなどは読まない (isFile は通常ファイルだけ true)。
    if (!fi.isFile() || fi.size() > kMaxLocalImageBytes) return {};
    QFile f(abs);
    if (!f.open(QIODevice::ReadOnly)) return {};
    const QByteArray data = f.read(kMaxLocalImageBytes + 1);
    if (data.size() > kMaxLocalImageBytes) return {};
    return data;
  }
  return {};
}

} // namespace Farman::SafeLinks
