#include "SlideshowFiles.h"
#include "FileItem.h"
#include "utils/FsLink.h"
#include <QDir>
#include <QFileInfo>
#include <algorithm>
#include <memory>
#include <vector>

namespace Farman {

namespace {

bool isCancelled(const std::atomic<bool>* cancel) {
  return cancel && cancel->load(std::memory_order_acquire);
}

// level: 選択されたディレクトリ自身を 0 とする深さ。
void appendDirectory(const QString& dirPath, int level,
                     const SlideshowCollectOptions& options,
                     const std::atomic<bool>* cancel, QStringList& out) {
  if (isCancelled(cancel)) return;

  const QFileInfoList infos = QDir(dirPath).entryInfoList(
    QDir::AllEntries | QDir::Hidden | QDir::System | QDir::NoDotAndDotDot,
    QDir::NoSort);
  std::vector<std::unique_ptr<FileItem>> items;
  items.reserve(infos.size());
  for (const QFileInfo& info : infos) {
    auto item = std::make_unique<FileItem>(info);
    if (!options.showHidden && item->isHidden()) continue;
    items.push_back(std::move(item));
  }
  std::stable_sort(items.begin(), items.end(),
    [&options](const std::unique_ptr<FileItem>& a, const std::unique_ptr<FileItem>& b) {
      return fileItemLess(a.get(), b.get(), options.sort);
    });

  const bool descend = options.recurse
                    && (options.maxDepth <= 0 || level < options.maxDepth);
  for (const auto& item : items) {
    if (isCancelled(cancel)) return;
    const QFileInfo& info = item->fileInfo();
    if (item->isDir()) {
      if (descend && !FsLink::isLink(info)) {
        appendDirectory(info.absoluteFilePath(), level + 1, options, cancel, out);
      }
      continue;
    }
    if (!info.isFile()) continue;  // リンク切れや FIFO など
    if (!options.nameFilters.isEmpty()
        && !QDir::match(options.nameFilters, item->name())) {
      continue;
    }
    out.append(info.absoluteFilePath());
  }
}

} // namespace

QStringList collectSlideshowFiles(const QStringList& paths,
                                  const SlideshowCollectOptions& options,
                                  const std::atomic<bool>* cancel) {
  QStringList out;
  for (const QString& path : paths) {
    if (isCancelled(cancel)) break;
    const QFileInfo info(path);
    if (info.isDir()) {
      appendDirectory(info.absoluteFilePath(), 0, options, cancel, out);
    } else if (info.isFile()) {
      out.append(info.absoluteFilePath());
    }
  }
  return out;
}

} // namespace Farman
