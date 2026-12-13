#include "SafeLinks.h"

#include <QDesktopServices>
#include <QLabel>
#include <QTextBrowser>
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

} // namespace Farman::SafeLinks
