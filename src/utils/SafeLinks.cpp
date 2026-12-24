#include "SafeLinks.h"

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QHash>
#include <QLabel>
#include <QPixmap>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextCursor>
#include <QTextDocument>
#include <QTextImageFormat>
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
// ":/" で始まる名前はアプリ内蔵リソースとしてだけ探され、ディスクには触れない。
constexpr QLatin1String kImagePrefix(":/farman-document-image/");
constexpr QLatin1String kMissingImage(":/qt-project.org/styles/commonstyle/images/file-16.png");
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

void SafeTextBrowser::setMarkdown(const QString& markdown) {
  // 表示中の文書に直接読み込むと、読み込みの途中でレイアウトが走り、名前を置き換える
  // 前の画像を Qt が開いてしまう。表示していない文書で組み立ててから差し替える。
  const QTextDocument* current = document();
  auto* next = new QTextDocument(this);
  next->setUndoRedoEnabled(false);
  next->setDefaultFont(current->defaultFont());
  next->setDefaultTextOption(current->defaultTextOption());
  next->setDefaultStyleSheet(current->defaultStyleSheet());
  next->setDocumentMargin(current->documentMargin());
  next->setMarkdown(markdown, QTextDocument::MarkdownFeatures(QTextDocument::MarkdownDialectGitHub)
                                | QTextDocument::MarkdownNoHTML);
  replaceImages(next);
  setDocument(next);
  // 自分で作った文書は QTextEdit が破棄しないので、差し替え後に消す。
  delete m_document;
  m_document = next;
}

void SafeTextBrowser::replaceImages(QTextDocument* document) {
  struct Image {
    int     position;
    int     length;
    QString name;
  };
  QList<Image> images;
  for (QTextBlock block = document->begin(); block.isValid(); block = block.next()) {
    for (auto it = block.begin(); !it.atEnd(); ++it) {
      const QTextFragment fragment = it.fragment();
      if (fragment.charFormat().isImageFormat()) {
        images.append({fragment.position(), fragment.length(),
                       fragment.charFormat().toImageFormat().name()});
      }
    }
  }

  QHash<QString, QString> replaced;  // 同じ画像は一度だけ読む
  QTextCursor cursor(document);
  for (const Image& image : std::as_const(images)) {
    QString& name = replaced[image.name];
    if (name.isEmpty()) {
      const QVariant data = loadResource(QTextDocument::ImageResource, QUrl(image.name));
      QPixmap pixmap;
      if (pixmap.loadFromData(data.toByteArray())) {
        name = kImagePrefix + QString::number(replaced.size());
        // Qt は ":/" の名前を "qrc:/" の URL に直してから文書のリソースを探す。
        document->addResource(QTextDocument::ImageResource,
                              QUrl(QLatin1String("qrc") + name), pixmap);
      } else {
        name = kMissingImage;
      }
    }
    QTextImageFormat format;
    format.setName(name);
    cursor.setPosition(image.position);
    cursor.setPosition(image.position + image.length, QTextCursor::KeepAnchor);
    cursor.mergeCharFormat(format);
  }
}

} // namespace Farman::SafeLinks
