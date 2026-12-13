#pragma once

#include <QByteArray>
#include <QSet>
#include <QString>

namespace Farman {

// ダウンロード由来の印 (macOS の quarantine 属性 / Windows の Mark-of-the-Web)
// を、アーカイブから展開したファイルへ引き継ぐための小さなヘルパ。
// これが無いと、Web から落とした zip を farman で展開して中の未署名アプリや
// スクリプトを開いたとき、Gatekeeper / SmartScreen の警告が出ない
// (Archive Utility や Explorer の展開は引き継ぐ)。
//
// - macOS:   拡張属性 com.apple.quarantine
// - Windows: 代替データストリーム :Zone.Identifier (ファイルのみ)
// - その他:  何もしない (read は常に空)
namespace Quarantine {

// path に付いている印を読む。無ければ空。
QByteArray read(const QString& path);

// path に印を付ける。data が空なら何もしない。シンボリックリンクは辿らない
// (リンク自体には付けない)。失敗しても展開は続けたいので戻り値は参考程度。
bool apply(const QString& path, const QByteArray& data);

// path と、rootDir より下にある path の親ディレクトリ (rootDir 自身は含まない)
// に印を付ける。アーカイブにディレクトリのエントリが無く、親 (例: Foo.app)
// が暗黙に作られた場合も印を付けるため。done には処理済みのディレクトリを
// 覚えて、同じディレクトリに何度も付けないようにする。
void applyWithParents(const QString& path, const QString& rootDir,
                      const QByteArray& data, QSet<QString>* done);

} // namespace Quarantine
} // namespace Farman
