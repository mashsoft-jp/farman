#pragma once

class QLabel;
class QTextBrowser;
class QUrl;

namespace Farman {

// 外部由来の文章 (GitHub のリリースノート、Markdown ファイル、プラグインの
// メタデータ) に含まれるリンクを、安全なスキームだけ開くためのヘルパ。
//
// setOpenExternalLinks(true) のままだと、`ms-msdt:` `search-ms:` `smb:` などの
// 任意の URL スキームが QDesktopServices::openUrl に渡り、OS に登録された
// ハンドラが起動する (細工したリンク 1 クリックでアプリ起動・外部共有への接続)。
// ここでは http / https / mailto だけを既定のアプリで開き、それ以外は無視する。
namespace SafeLinks {

// http / https / mailto か。
bool isAllowed(const QUrl& url);

// isAllowed なら既定のアプリで開いて true。そうでなければ何もせず false。
bool open(const QUrl& url);

// QTextBrowser のリンクを SafeLinks::open 経由にする。ページ内のアンカー
// (`#section`) はその場でスクロールする。それ以外のリンクで中身を差し替える
// (setSource) ことはしない。
void install(QTextBrowser* browser);

// QLabel (リッチテキスト) のリンクを SafeLinks::open 経由にする。
void install(QLabel* label);

} // namespace SafeLinks
} // namespace Farman
