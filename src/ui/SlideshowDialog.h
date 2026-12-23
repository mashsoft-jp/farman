#pragma once

#include <QDialog>

class QCheckBox;
class QSpinBox;

namespace Farman {

// スライドショーの開始ダイアログ。初期値は設定 (設定 → ビュアー) から取る。
// ここでの変更はその回だけのもので、設定には書き戻さない。
class SlideshowDialog : public QDialog {
  Q_OBJECT

public:
  // targetText: 対象の説明 (何件選んだか、どこから始めるか)。
  // hasDirectories: 対象にディレクトリを含むか。含まなければ再帰の指定は無効。
  SlideshowDialog(const QString& targetText, bool hasDirectories,
                  QWidget* parent = nullptr);

  int  intervalSeconds() const;
  bool recurse()         const;
  int  maxDepth()        const;  // 0 = 無制限
  bool loop()            const;

private:
  void setupUi(const QString& targetText, bool hasDirectories);

  QSpinBox*  m_secondsSpin  = nullptr;
  QCheckBox* m_recurseCheck = nullptr;
  QSpinBox*  m_depthSpin    = nullptr;
  QCheckBox* m_loopCheck    = nullptr;
};

} // namespace Farman
