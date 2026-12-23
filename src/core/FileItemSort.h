#pragma once

#include "types.h"
#include <Qt>
#include <functional>

namespace Farman {

class FileItem;

// ファイル一覧の並び順の設定。
struct FileSortOptions {
  SortKey             key      = SortKey::Name;
  Qt::SortOrder       order    = Qt::AscendingOrder;
  SortKey             key2nd   = SortKey::Name;
  SortDirsType        dirsType = SortDirsType::First;
  bool                dotFirst = true;
  Qt::CaseSensitivity cs       = Qt::CaseInsensitive;
};

// サイズ順の比較に使うバイト数を返す関数。空なら FileItem::size() を使う。
// ファイル一覧は、算出済みのディレクトリ合計サイズを返すために渡す。
using FileItemSizeOf = std::function<qint64(const FileItem*)>;

// 1 つのキーで比べる (負 / 0 / 正)。昇順 / 降順は反映しない。
int compareFileItems(const FileItem* a, const FileItem* b, SortKey key,
                     const FileSortOptions& options,
                     const FileItemSizeOf& sizeOf = {});

// 一覧の並び順で a が b より前なら true。".." は常に先頭。
// ファイル一覧とスライドショーの並びを一致させるため、両方がこれを使う。
bool fileItemLess(const FileItem* a, const FileItem* b,
                  const FileSortOptions& options,
                  const FileItemSizeOf& sizeOf = {});

} // namespace Farman
