#include "DragPixmap.h"

#include <QDir>
#include <QFileIconProvider>
#include <QFileInfo>
#include <QFontMetrics>
#include <QPainter>
#include <QPainterPath>
#include <QWidget>

#include <algorithm>

namespace Farman {

namespace {
constexpr int kMaxRows     = 5;    // 名前を並べる最大件数
constexpr int kIconSize    = 16;
constexpr int kPadding     = 6;
constexpr int kSpacing     = 6;    // アイコンと名前の間
constexpr int kMaxNameWidth = 320; // 長い名前は末尾を省略
} // namespace

QPixmap makeFileDragPixmap(const QList<QUrl>& urls, const QWidget* source) {
  if (urls.isEmpty() || !source) return {};

  const QFont font = source->font();
  const QFontMetrics fm(font);
  const int rowHeight = std::max(kIconSize, fm.height()) + 2;

  struct Row {
    QIcon   icon;
    QString text;
  };
  QList<Row> rows;
  QFileIconProvider iconProvider;
  const int shown = std::min<int>(static_cast<int>(urls.size()), kMaxRows);
  for (int i = 0; i < shown; ++i) {
    const QUrl& url = urls.at(i);
    QString name;
    QIcon icon;
    if (url.isLocalFile()) {
      const QFileInfo info(url.toLocalFile());
      name = info.fileName();
      // ルート ("/" や "C:/") は fileName が空になるのでパスのまま見せる
      if (name.isEmpty()) name = QDir::toNativeSeparators(info.filePath());
      icon = iconProvider.icon(info);
    } else {
      name = url.fileName();
      if (name.isEmpty()) name = url.toDisplayString();
      icon = iconProvider.icon(QFileIconProvider::File);
    }
    rows.append({icon, fm.elidedText(name, Qt::ElideMiddle, kMaxNameWidth)});
  }
  if (urls.size() > shown) {
    rows.append({QIcon(), QStringLiteral("+%1").arg(urls.size() - shown)});
  }

  int textWidth = 0;
  for (const Row& row : rows) {
    textWidth = std::max(textWidth, fm.horizontalAdvance(row.text));
  }
  const QSize size(kPadding * 2 + kIconSize + kSpacing + textWidth,
                   kPadding * 2 + rowHeight * static_cast<int>(rows.size()));

  const qreal dpr = source->devicePixelRatioF();
  QPixmap pixmap(size * dpr);
  pixmap.setDevicePixelRatio(dpr);
  pixmap.fill(Qt::transparent);

  QPainter painter(&pixmap);
  painter.setRenderHint(QPainter::Antialiasing);
  const QPalette pal = source->palette();
  QColor background = pal.color(QPalette::Base);
  background.setAlpha(220);
  QPainterPath frame;
  frame.addRoundedRect(QRectF(0.5, 0.5, size.width() - 1, size.height() - 1), 4, 4);
  painter.fillPath(frame, background);
  painter.setPen(pal.color(QPalette::Mid));
  painter.drawPath(frame);

  painter.setFont(font);
  painter.setPen(pal.color(QPalette::Text));
  int y = kPadding;
  for (const Row& row : rows) {
    if (!row.icon.isNull()) {
      const int iconY = y + (rowHeight - kIconSize) / 2;
      row.icon.paint(&painter, QRect(kPadding, iconY, kIconSize, kIconSize));
    }
    const QRect textRect(kPadding + kIconSize + kSpacing, y, textWidth, rowHeight);
    painter.drawText(textRect, Qt::AlignVCenter | Qt::AlignLeft, row.text);
    y += rowHeight;
  }
  return pixmap;
}

} // namespace Farman
