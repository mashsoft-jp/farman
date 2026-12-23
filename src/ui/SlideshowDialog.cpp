#include "SlideshowDialog.h"
#include "settings/Settings.h"
#include "utils/Dialogs.h"
#include <QCheckBox>
#include <QDialogButtonBox>
#include <QFormLayout>
#include <QLabel>
#include <QPushButton>
#include <QSpinBox>
#include <QVBoxLayout>

namespace Farman {

SlideshowDialog::SlideshowDialog(const QString& targetText, bool hasDirectories,
                                 QWidget* parent)
  : QDialog(parent) {
  setupUi(targetText, hasDirectories);
}

void SlideshowDialog::setupUi(const QString& targetText, bool hasDirectories) {
  setWindowTitle(tr("Slideshow"));
  const Settings& s = Settings::instance();

  auto* main = new QVBoxLayout(this);
  auto* target = new QLabel(targetText, this);
  target->setWordWrap(true);
  main->addWidget(target);

  auto* form = new QFormLayout();
  m_secondsSpin = new QSpinBox(this);
  m_secondsSpin->setRange(Settings::kSlideshowMinSeconds, Settings::kSlideshowMaxSeconds);
  m_secondsSpin->setSuffix(tr(" sec"));
  m_secondsSpin->setValue(s.slideshowSeconds());
  m_secondsSpin->setToolTip(tr(
    "How long to show each file. Video and audio play to the end instead. "
    "Animated images repeat until this time has passed."));
  form->addRow(altBuddyLabel(tr("Display time:"), Qt::Key_T, m_secondsSpin, this),
               m_secondsSpin);

  m_recurseCheck = new QCheckBox(tr("Include subdirectories"), this);
  applyAltShortcut(m_recurseCheck, Qt::Key_S);
  m_recurseCheck->setChecked(s.slideshowRecurse());
  form->addRow(QString(), m_recurseCheck);

  m_depthSpin = new QSpinBox(this);
  m_depthSpin->setRange(0, Settings::kSlideshowMaxDepth);
  m_depthSpin->setSpecialValueText(tr("Unlimited"));
  m_depthSpin->setValue(s.slideshowDepth());
  m_depthSpin->setToolTip(tr(
    "How many levels below the selected directory to include."));
  form->addRow(altBuddyLabel(tr("Depth:"), Qt::Key_E, m_depthSpin, this),
               m_depthSpin);

  m_loopCheck = new QCheckBox(tr("Repeat from the beginning"), this);
  applyAltShortcut(m_loopCheck, Qt::Key_R);
  m_loopCheck->setChecked(s.slideshowLoop());
  form->addRow(QString(), m_loopCheck);
  main->addLayout(form);

  // ディレクトリを選んでいなければ、再帰の指定には意味が無い。
  m_recurseCheck->setEnabled(hasDirectories);
  auto updateDepth = [this, hasDirectories]() {
    m_depthSpin->setEnabled(hasDirectories && m_recurseCheck->isChecked());
  };
  connect(m_recurseCheck, &QCheckBox::toggled, this, updateDepth);
  updateDepth();

  auto* buttons = new QDialogButtonBox(
    QDialogButtonBox::Ok | QDialogButtonBox::Cancel, this);
  buttons->button(QDialogButtonBox::Ok)->setText(tr("Start"));
  applyAltShortcut(buttons->button(QDialogButtonBox::Ok),     Qt::Key_O);
  applyAltShortcut(buttons->button(QDialogButtonBox::Cancel), Qt::Key_X);
  connect(buttons, &QDialogButtonBox::accepted, this, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, this, &QDialog::reject);
  main->addWidget(buttons);

  setMinimumWidth(380);
}

int  SlideshowDialog::intervalSeconds() const { return m_secondsSpin->value(); }
bool SlideshowDialog::recurse() const {
  return m_recurseCheck->isEnabled() && m_recurseCheck->isChecked();
}
int  SlideshowDialog::maxDepth() const { return m_depthSpin->value(); }
bool SlideshowDialog::loop() const { return m_loopCheck->isChecked(); }

} // namespace Farman
