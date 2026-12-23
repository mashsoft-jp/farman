#pragma once

#include "FileItemSort.h"
#include <QStringList>
#include <atomic>

namespace Farman {

struct SlideshowCollectOptions {
  // 選択されたディレクトリの、さらに下のディレクトリも対象にするか。
  bool            recurse    = false;
  // recurse のとき何段下まで含めるか。0 で無制限。
  int             maxDepth   = 0;
  bool            showHidden = false;
  // ファイル名の絞り込み (glob)。空なら全部。一覧と同じくディレクトリには効かない。
  QStringList     nameFilters;
  FileSortOptions sort;
};

// 選択されたパスを、スライドショーで表示するファイルの並びに展開する。
//   - ファイルはそのまま、ディレクトリはその位置で中身に展開する
//   - ディレクトリの中は options.sort の順 (一覧と同じ並び順)
//   - 展開の途中で見つかったリンクのディレクトリはたどらない (循環を防ぐため)。
//     直接選択されたリンクは、選んだ意図が明らかなのでたどる
// 表示できる種類かどうかは判定しない (呼び出し側で絞り込む)。
// UI に触れないのでワーカースレッドから呼べる。cancel が true になったら途中で返る。
QStringList collectSlideshowFiles(const QStringList& paths,
                                  const SlideshowCollectOptions& options,
                                  const std::atomic<bool>* cancel = nullptr);

} // namespace Farman
