#include "FileItemSort.h"
#include "FileItem.h"
#include <QDateTime>
#include <QStringView>

namespace Farman {

int compareFileItems(const FileItem* a, const FileItem* b, SortKey key,
                     const FileSortOptions& options, const FileItemSizeOf& sizeOf) {
  switch (key) {
    case SortKey::None:
      return 0;
    case SortKey::Name: {
      const QString nameA = a->name();
      const QString nameB = b->name();
      if (options.dotFirst) return nameA.compare(nameB, options.cs);
      // 「ドットファイルを先頭に」が OFF のときは、先頭のドット 1 つを除いた名前で
      // 比べて、ドットファイルを名前の並びに混ぜる (".bashrc" は "b" の位置)。
      // そのままだと "." が英数字より前なので、OFF でもほぼ先頭に固まってしまう。
      const bool aDot = nameA.startsWith(QLatin1Char('.'));
      const bool bDot = nameB.startsWith(QLatin1Char('.'));
      const int cmp = QStringView(nameA).sliced(aDot ? 1 : 0)
                        .compare(QStringView(nameB).sliced(bDot ? 1 : 0), options.cs);
      if (cmp != 0) return cmp;
      // ".bashrc" と "bashrc" のようにドットを除くと同じ名前なら、ドット無しを先にする。
      if (aDot != bDot) return aDot ? 1 : -1;
      return nameA.compare(nameB, options.cs);
    }
    case SortKey::Size: {
      const qint64 sizeA = sizeOf ? sizeOf(a) : a->size();
      const qint64 sizeB = sizeOf ? sizeOf(b) : b->size();
      if (sizeA < sizeB) return -1;
      if (sizeA > sizeB) return 1;
      return 0;
    }
    case SortKey::Type: {
      // ディレクトリは Type 列を持たない扱いにするため、ソート時も
      // 空文字として比較する (suffix() を見ない)。
      QString typeA = a->isDir() ? QString() : a->suffix();
      QString typeB = b->isDir() ? QString() : b->suffix();
      return typeA.compare(typeB, options.cs);
    }
    case SortKey::LastModified: {
      QDateTime dtA = a->lastModified();
      QDateTime dtB = b->lastModified();
      if (dtA < dtB) return -1;
      if (dtA > dtB) return 1;
      return 0;
    }
  }
  return 0;
}

bool fileItemLess(const FileItem* a, const FileItem* b,
                  const FileSortOptions& options, const FileItemSizeOf& sizeOf) {
  // ".." は常に先頭（ソート設定に関わらず）
  if (a->isDotDot()) return true;
  if (b->isDotDot()) return false;

  // ディレクトリのソート位置
  if (options.dirsType == SortDirsType::First) {
    if (a->isDir() && !b->isDir()) return true;
    if (!a->isDir() && b->isDir()) return false;
  } else if (options.dirsType == SortDirsType::Last) {
    if (a->isDir() && !b->isDir()) return false;
    if (!a->isDir() && b->isDir()) return true;
  }

  // ドットで始まるエントリを同一グループ（ディレクトリ／ファイル）内で先頭に。
  // ディレクトリ・ファイル双方に適用。
  if (options.dotFirst) {
    const bool aDot = a->name().startsWith('.');
    const bool bDot = b->name().startsWith('.');
    if (aDot != bDot) return aDot;
  }

  // 主ソートキー
  int cmp = compareFileItems(a, b, options.key, options, sizeOf);
  if (cmp != 0) {
    return options.order == Qt::AscendingOrder ? cmp < 0 : cmp > 0;
  }

  // 第2ソートキー
  if (options.key2nd != SortKey::None) {
    cmp = compareFileItems(a, b, options.key2nd, options, sizeOf);
    return options.order == Qt::AscendingOrder ? cmp < 0 : cmp > 0;
  }

  return false;
}

} // namespace Farman
