// SafeTextBrowser が、許可した画像以外のファイルに一切触れないことの確認。
// 読み込みの成否だけでなく、存在確認 (Windows の UNC では、それだけで SMB 接続が
// 起きる) も見るため、Qt が開こうとしたファイル名をすべて記録する。
#include "settings/Settings.h"
#include "ui/UpdateAvailableDialog.h"
#include "ui/WhatsNewDialog.h"
#include "utils/SafeLinks.h"
#include "viewer/MarkdownView.h"

#include <QApplication>
#include <QBuffer>
#include <QComboBox>
#include <QDir>
#include <QImage>
#include <QMutex>
#include <QStandardPaths>
#include <QTemporaryDir>
#include <QTextBlock>
#include <QTextBrowser>
#include <QTextDocumentWriter>
#include <QtCore/private/qabstractfileengine_p.h>
#include <QtTest>

using namespace Farman;

namespace {

class Recorder : public QAbstractFileEngineHandler {
 public:
  std::unique_ptr<QAbstractFileEngine> create(const QString& name) const override {
    QMutexLocker lock(&m_mutex);
    m_names << name;
    return {};
  }
  void clear() { QMutexLocker lock(&m_mutex); m_names.clear(); }
  QStringList touched(const QString& marker) const {
    QMutexLocker lock(&m_mutex);
    return m_names.filter(marker);
  }

 private:
  mutable QMutex m_mutex;
  mutable QStringList m_names;
};

const QColor kSecret(Qt::red);
const QColor kLocal(Qt::green);

bool shows(QWidget* w, const QColor& color) {
  const QImage image = w->grab().toImage();
  for (int y = 0; y < image.height(); ++y) {
    for (int x = 0; x < image.width(); ++x) {
      if (image.pixelColor(x, y) == color) return true;
    }
  }
  return false;
}

void writeImage(const QString& path, const QColor& color) {
  QImage image(40, 40, QImage::Format_RGB32);
  image.fill(color);
  QVERIFY(image.save(path));
}

} // namespace

class TestSafeTextBrowser : public QObject {
  Q_OBJECT

 private slots:
  void initTestCase();
  void blocks_data();
  void blocks();
  void copyDoesNotRead();
  void showsRelativeImage();
  void rerenderAndSource();
  void releaseNotes_data();
  void releaseNotes();

 private:
  QString write(const QString& markdown);
  void render(QWidget* w);

  Recorder m_recorder;
  QTemporaryDir m_docs;
  QTemporaryDir m_outside;  // 作業ディレクトリ兼、文書フォルダの外
};

void TestSafeTextBrowser::initTestCase() {
  QStandardPaths::setTestModeEnabled(true);
  writeImage(m_docs.filePath("local.png"), kLocal);
  writeImage(m_docs.filePath("with space.png"), kLocal);
  writeImage(m_outside.filePath("marker.png"), kSecret);
  writeImage(m_outside.filePath("marker@2x.png"), kSecret);
  QVERIFY(QDir::setCurrent(m_outside.path()));
}

QString TestSafeTextBrowser::write(const QString& markdown) {
  const QString path = m_docs.filePath("doc.md");
  QFile f(path);
  if (!f.open(QIODevice::WriteOnly)) return {};
  f.write(markdown.toUtf8());
  return path;
}

void TestSafeTextBrowser::render(QWidget* w) {
  w->resize(600, 500);
  w->show();
  QVERIFY(QTest::qWaitForWindowExposed(w));
  w->grab();
}

void TestSafeTextBrowser::blocks_data() {
  QTest::addColumn<QString>("body");
  const QString abs = m_outside.filePath("marker.png");
  QTest::newRow("absolute")  << QStringLiteral("![a](%1)").arg(abs);
  QTest::newRow("file-url")  << QStringLiteral("![a](file://%1)").arg(abs);
  QTest::newRow("cwd")       << QStringLiteral("![a](marker.png)");
  QTest::newRow("unc")       << QStringLiteral("![a](\\\\\\\\marker.invalid\\\\share\\\\x.png)");
  QTest::newRow("unc-slash") << QStringLiteral("![a](//marker.invalid/share/x.png)");
  QTest::newRow("file-unc")  << QStringLiteral("![a](file://marker.invalid/share/x.png)");
  QTest::newRow("encoded")   << QStringLiteral("![a](%5C%5Cmarker.invalid%5Cshare%5Cx.png)");
  QTest::newRow("reference") << QStringLiteral("![a][r]\n\n[r]: %1").arg(abs);
  QTest::newRow("in-link")   << QStringLiteral("[![a](%1)](https://example.com)").arg(abs);
  QTest::newRow("table")     << QStringLiteral("|a|\n|-|\n|![a](%1)|").arg(abs);
  QTest::newRow("adjacent")  << QStringLiteral("![a](%1)![b](%1)![c](marker.png)").arg(abs);
  // フェンスの長さを食い違わせると neutralizeRawHtml をすり抜けて HTML が残る。
  QTest::newRow("html")      << QStringLiteral("````\n```\n````\n\n<img src=\"%1\" width=\"50\">\n").arg(abs);
  QTest::newRow("html-inline")
    << QStringLiteral("````\n```\n````\n\nx <img src=\"%1\" width=\"50\"> y\n").arg(abs);
  QTest::newRow("html-bg")
    << QStringLiteral("````\n```\n````\n\n<table background=\"%1\"><tr><td style=\"background-image:url(%1)\">x</td></tr></table>\n").arg(abs);
}

void TestSafeTextBrowser::blocks() {
  QFETCH(QString, body);
  const QString path = write(body);
  MarkdownView view;
  m_recorder.clear();
  QVERIFY(view.loadFile(path));
  render(&view);
  const bool shown = shows(&view, kSecret);
  // 文書フォルダの中を探すのは正しい動作なので除く。
  QStringList touched;
  for (const QString& name : m_recorder.touched("marker")) {
    if (!name.contains(m_docs.path())) touched << name;
  }
  QVERIFY2(touched.isEmpty(), qPrintable(touched.join(" | ")));
  QVERIFY(!shown);
}

void TestSafeTextBrowser::copyDoesNotRead() {
  MarkdownView view;
  QVERIFY(view.loadFile(write(QStringLiteral("a ![a](%1) b").arg(m_outside.filePath("marker.png")))));
  render(&view);
  m_recorder.clear();
  // クリップボードの ODF 形式の書き出しは、画像を名前から直接開く別経路を持つ。
  QBuffer buffer;
  QVERIFY(buffer.open(QIODevice::WriteOnly));
  QTextDocumentWriter writer(&buffer, "odf");
  QVERIFY(writer.write(view.findChild<QTextBrowser*>()->document()));
  QCOMPARE(m_recorder.touched("marker"), QStringList());
}

void TestSafeTextBrowser::showsRelativeImage() {
  for (const QString& body : {QStringLiteral("![a](local.png)"), QStringLiteral("![a](./with%20space.png)"),
                              QStringLiteral("![a](%1/x.png) ![b](local.png)").arg(m_outside.path())}) {
    MarkdownView view;
    QVERIFY(view.loadFile(write(body)));
    render(&view);
    QVERIFY2(shows(&view, kLocal), qPrintable(body));
  }
}

void TestSafeTextBrowser::rerenderAndSource() {
  MarkdownView view;
  QVERIFY(view.loadFile(write(QStringLiteral("# 見出し\n\n![a](local.png)"))));
  render(&view);
  auto* browser = view.findChild<QTextBrowser*>();
  const QFont font = browser->document()->defaultFont();
  // 設定変更による再描画の後も、フォントと画像が保たれる。
  emit Settings::instance().settingsChanged();
  QCOMPARE(browser->document()->defaultFont(), font);
  QVERIFY(shows(&view, kLocal));
  QCOMPARE(browser->document()->begin().blockFormat().headingLevel(), 1);
  // ソース表示へ切り替えて戻しても、同じように整形表示される。
  QComboBox* mode = nullptr;
  for (QComboBox* combo : view.findChildren<QComboBox*>()) {
    if (combo->count() == 3 && !combo->isEditable()) mode = combo;
  }
  QVERIFY(mode);
  for (const int index : {1, 2, 0}) {
    mode->setCurrentIndex(index);
    emit mode->activated(index);
    QCOMPARE(browser->toPlainText().contains("![a]"), index == 1);
    QCOMPARE(shows(browser, kLocal), index != 1);
  }
  QCOMPARE(browser->document()->begin().blockFormat().headingLevel(), 1);
  // 以前の文書が残り続けない。
  QCOMPARE(browser->findChildren<QTextDocument*>().size(), 1);
}

void TestSafeTextBrowser::releaseNotes_data() {
  QTest::addColumn<bool>("update");
  QTest::newRow("whatsnew") << false;
  QTest::newRow("update")   << true;
}

void TestSafeTextBrowser::releaseNotes() {
  QFETCH(bool, update);
  const QString body = QStringLiteral("![a](%1) ![b](marker.png) ![c](//marker.invalid/s/x.png)")
                         .arg(m_outside.filePath("marker.png"));
  m_recorder.clear();
  std::unique_ptr<QDialog> dialog;
  if (update) {
    ReleaseInfo release;
    release.body = body;
    dialog = std::make_unique<UpdateAvailableDialog>(QStringLiteral("1.0.0"), release);
  } else {
    dialog = std::make_unique<WhatsNewDialog>(QStringLiteral("1.0.0"), body);
  }
  render(dialog.get());
  QCOMPARE(m_recorder.touched("marker"), QStringList());
  QVERIFY(!shows(dialog.get(), kSecret));
}

int main(int argc, char** argv) {
  // 高 DPI では Qt が "@2x" 付きのファイルも探しに行くので、その経路も通す。
  qputenv("QT_SCALE_FACTOR", "2");
  QApplication app(argc, argv);
  TestSafeTextBrowser test;
  return QTest::qExec(&test, argc, argv);
}

#include "tst_safetextbrowser.moc"
