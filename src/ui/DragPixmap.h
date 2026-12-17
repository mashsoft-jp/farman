#pragma once

#include <QList>
#include <QPixmap>
#include <QUrl>

class QWidget;

namespace Farman {

// ファイルを外部へドラッグするときの表示画像 (アイコン + ファイル名) を作る。
//
// QDrag に画像を渡さないと、macOS の Qt は URL の文字列 (フルパス) を描いた
// 画像を自動で使う。ファイル名だけを見せるため、自前で描いて渡す。
// 複数ファイルは先頭から数件を並べ、残りは "+N" と件数だけ示す。
QPixmap makeFileDragPixmap(const QList<QUrl>& urls, const QWidget* source);

} // namespace Farman
