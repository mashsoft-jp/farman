#pragma once

#include <QFileInfo>
#include <QString>

namespace Farman::FsLink {

// ファイル操作 (削除 / コピー / 移動) でシンボリックリンクを「辿らずに、リンク
// そのものとして」扱うためのユーティリティ。
//
// QFileInfo::isDir() / exists() はリンク先を見るため、そのまま再帰処理に使うと
// `cache -> ../../Documents` のようなリンクの先へ潜って中身を削除・複製してしまう
// (細工したアーカイブを展開しただけで仕込める)。ワーカーは再帰の前に必ず
// isLink() でリンクかどうかを判定し、リンクなら下の関数でリンク自体を扱う。

// シンボリックリンク、または (Windows の) ジャンクションなら true。
// リンク切れのリンクも true。macOS のエイリアスや Windows の .lnk (普通の
// ファイル) は含めない。
bool isLink(const QFileInfo& info);
bool isLink(const QString& path);

// root より下、path の親までの途中の要素にリンクがあれば true。path の最後の
// 要素は見ない (そこは呼び出し側が isLink で扱う)。path が root の配下でなければ
// 安全側に倒して true。アーカイブ展開では、先に展開したシンボリックリンク
// (`d -> /somewhere`) を経由して `d/x` を消したり書いたりしないために使う。
bool hasLinkInParents(const QString& root, const QString& path);

// パスにエントリがあれば true。QFileInfo::exists() と違い、リンク切れの
// シンボリックリンクも「ある」とみなす (上書き判定や書き込み前の確認用)。
bool entryExists(const QString& path);

// リンクそのものを削除する (リンク先には触れない)。
// Windows のディレクトリ symlink / ジャンクションは DeleteFile では消せないので
// rmdir (RemoveDirectory) にフォールバックする。
bool removeLink(const QString& path);

// リンクをリンクのまま dst に複製する (リンク先の文字列をそのまま使う)。
// Windows のジャンクションは複製せずに失敗を返す。
bool copyLink(const QString& src, const QString& dst, QString* error = nullptr);

// リンクを rename(2) だけで移動する (コピーへのフォールバックなし)。
// QFile::rename() も QDir::rename() も別ボリュームでは「リンク先の中身をコピーして
// 元を消す」動作に落ちるので、リンクの移動には使わない。dst は存在しない前提。
bool renameLink(const QString& src, const QString& dst);

// path 以下をリンクを辿らずに削除する。path 自体がリンクならリンクだけを消す。
// 進捗報告やキャンセルの要らない箇所 (上書き前の既存エントリ削除など) 用。
bool removeTree(const QString& path);

} // namespace Farman::FsLink
