#pragma once

#include <QTextBrowser>

class QLabel;
class QTextDocument;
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

// 画像などのリソースを勝手に読みに行かない QTextBrowser。
// 既定の QTextBrowser は Markdown の `![](\\\\host\\share\\x.png)` や
// `![](/dev/zero)` もそのまま QFile で開くため、プレビューを表示しただけで
// Windows では SMB 接続 (NTLM 認証情報の送信) が起き、Unix では GUI が固まる。
//   - qrc (`:/`・`qrc:`) のリソースは常に読む
//   - allowLocalImages = true のときだけ、searchPaths 基準の相対パスで指した
//     通常ファイル (上限 32 MiB) の画像を読む。絶対パス・UNC・URL は読まない
//   - それ以外は読まない (空を返す)
//
// loadResource の制限だけでは足りない。Qt の画像描画は、loadResource が空を返すと
// 画像の名前をそのままファイルとして開き、高 DPI では先に "@2x" 付きのファイルも
// 探す。そのため文書は必ず SafeTextBrowser::setMarkdown で設定する (document() に
// 直接 setMarkdown しない)。ここで画像を先に読み、文書に残る名前をアプリ内蔵
// リソースの名前へ置き換えてから表示する。
class SafeTextBrowser : public QTextBrowser {
 public:
  explicit SafeTextBrowser(QWidget* parent = nullptr, bool allowLocalImages = false);
  QVariant loadResource(int type, const QUrl& name) override;

  // 生の HTML は解釈しない。document() は新しい文書に差し替わる。
  void setMarkdown(const QString& markdown);
  // 画像の名前を置き換えない経路なので使わせない。
  void setHtml(const QString& html) = delete;

 private:
  void replaceImages(QTextDocument* document);

  bool           m_allowLocalImages = false;
  QTextDocument* m_document         = nullptr;  // setMarkdown で作った文書
};

} // namespace SafeLinks
} // namespace Farman
