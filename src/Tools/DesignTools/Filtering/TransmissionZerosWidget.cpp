/// @file TransmissionZerosWidget.cpp
/// @brief Table widget to add, edit and remove the finite transmission zeros
/// of the generalized Chebyshev filter (implementation)
/// @license GPL-3.0-or-later

#include "TransmissionZerosWidget.h"

#include <QComboBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>

namespace {

const int ROW_HEIGHT = 28;
const int COL_VALUE = 0;
const int COL_UNIT = 1;
const int COL_NORM = 2;
const int COL_REMOVE = 3;

double unitScale(const QString &unit) {
  if (unit == "GHz") {
    return 1e9;
  }
  if (unit == "MHz") {
    return 1e6;
  }
  if (unit == "kHz") {
    return 1e3;
  }
  return 1.0;
}

} // namespace

TransmissionZerosWidget::TransmissionZerosWidget(QWidget *parent)
    : QGroupBox("Transmission zeros", parent) {
  QVBoxLayout *layout = new QVBoxLayout(this);

  table = new QTableWidget(0, 4);
  table->setHorizontalHeaderLabels({"Frequency", "Unit", "Norm.", ""});
  table->horizontalHeaderItem(COL_NORM)->setToolTip(
      "Frequency normalised to the passband edge (the zero must be > 1)");
  table->verticalHeader()->setVisible(false);
  table->verticalHeader()->setDefaultSectionSize(ROW_HEIGHT);
  table->setSelectionMode(QAbstractItemView::NoSelection);
  table->setEditTriggers(QAbstractItemView::NoEditTriggers);
  table->setFocusPolicy(Qt::NoFocus);
  table->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  table->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  table->horizontalHeader()->setSectionResizeMode(COL_VALUE,
                                                  QHeaderView::Stretch);
  table->horizontalHeader()->setSectionResizeMode(
      COL_UNIT, QHeaderView::ResizeToContents);
  table->horizontalHeader()->setSectionResizeMode(
      COL_NORM, QHeaderView::ResizeToContents);
  table->horizontalHeader()->setSectionResizeMode(
      COL_REMOVE, QHeaderView::ResizeToContents);
  layout->addWidget(table);

  QHBoxLayout *buttons = new QHBoxLayout();
  addButton = new QPushButton("Add zero");
  addButton->setToolTip("Add a transmission zero");
  resetButton = new QPushButton("Defaults");
  resetButton->setToolTip("Restore the default transmission zeros");
  buttons->addWidget(addButton);
  buttons->addWidget(resetButton);
  buttons->addStretch();
  layout->addLayout(buttons);

  status = new QLabel();
  status->setWordWrap(true);
  layout->addWidget(status);

  connect(addButton, &QPushButton::clicked, this,
          &TransmissionZerosWidget::addZero);
  connect(resetButton, &QPushButton::clicked, this,
          &TransmissionZerosWidget::resetToDefaults);

  fitHeight();
  refreshInfo();
}

// Up to two zeros at 1.5 and 2.5 times the passband edge (in terms of the
// lowpass prototype). These give a valid design for all the supported orders
// and ripples
QVector<double> TransmissionZerosWidget::defaultZeros() const {
  QVector<double> zeros;
  const double prototypeZeros[] = {1.5, 2.5};
  for (int i = 0; i < 2 && i < maxZeros(); i++) {
    zeros.append(
        LadderNet::prototypeToFrequency(cls, prototypeZeros[i], fc, bw));
  }
  return zeros;
}

double TransmissionZerosWidget::normalised(double hz) const {
  return LadderNet::frequencyToPrototype(cls, hz, fc, bw);
}

void TransmissionZerosWidget::setContext(LadderNet::FilterClass cls_,
                                         double fc_, double bw_, int order_) {
  const int clsInt = static_cast<int>(cls_);
  const bool classChanged = (lastClass != clsInt);
  lastClass = clsInt;
  cls = cls_;
  fc = fc_;
  bw = bw_;
  order = order_;

  // The zeros set for a filter class make no sense for another one
  if (classChanged) {
    userEdited = false;
  }

  if (!userEdited) {
    QVector<double> def = defaultZeros();
    if (def != zerosHz || table->rowCount() != def.size()) {
      zerosHz = def;
      rebuildTable();
    }
  }
  refreshInfo();
}

void TransmissionZerosWidget::addRow(double hz) {
  const int r = table->rowCount();
  table->insertRow(r);

  CustomDoubleSpinBox *spin = new CustomDoubleSpinBox();
  spin->setDecimals(4);
  spin->setRange(0.0001, 1e6);
  spin->setSingleStep(0.1);
  // Update when editing finishes, not on every keystroke (typing "1.5" would
  // go through the invalid value "1")
  spin->setKeyboardTracking(false);

  QComboBox *unit = new QComboBox();
  unit->addItem("GHz");
  unit->addItem("MHz");
  unit->addItem("kHz");
  unit->addItem("Hz");

  // Show the frequency with the most suitable unit
  QString u = "Hz";
  if (hz >= 1e9) {
    u = "GHz";
  } else if (hz >= 1e6) {
    u = "MHz";
  } else if (hz >= 1e3) {
    u = "kHz";
  }
  unit->setCurrentText(u);
  spin->setValue(hz / unitScale(u));

  QTableWidgetItem *norm = new QTableWidgetItem();
  norm->setFlags(Qt::ItemIsEnabled); // Read-only
  norm->setTextAlignment(Qt::AlignCenter);

  QToolButton *remove = new QToolButton();
  remove->setText(QString::fromUtf8("\xc3\x97")); // Multiplication sign
  remove->setToolTip("Remove this zero");

  table->setCellWidget(r, COL_VALUE, spin);
  table->setCellWidget(r, COL_UNIT, unit);
  table->setItem(r, COL_NORM, norm);
  table->setCellWidget(r, COL_REMOVE, remove);

  connect(spin, &QDoubleSpinBox::valueChanged, this,
          &TransmissionZerosWidget::onEdited);
  connect(unit, &QComboBox::currentIndexChanged, this,
          &TransmissionZerosWidget::onEdited);
  connect(remove, &QToolButton::clicked, this,
          [this, remove]() { removeRowOf(remove); });
}

void TransmissionZerosWidget::removeRowOf(QWidget *button) {
  for (int r = 0; r < table->rowCount(); r++) {
    if (table->cellWidget(r, COL_REMOVE) == button) {
      // The cell widgets are deleted with deleteLater(), so it's safe to do
      // this from the slot of the button
      table->removeRow(r);
      break;
    }
  }
  userEdited = true;
  readTable();
  fitHeight();
  refreshInfo();
  emit zerosChanged();
}

void TransmissionZerosWidget::rebuildTable() {
  updating = true;
  table->setRowCount(0);
  for (double hz : zerosHz) {
    addRow(hz);
  }
  updating = false;
  fitHeight();
}

// Gets the zeros from the table
void TransmissionZerosWidget::readTable() {
  zerosHz.clear();
  for (int r = 0; r < table->rowCount(); r++) {
    QDoubleSpinBox *spin =
        qobject_cast<QDoubleSpinBox *>(table->cellWidget(r, COL_VALUE));
    QComboBox *unit = qobject_cast<QComboBox *>(table->cellWidget(r, COL_UNIT));
    if (spin && unit) {
      zerosHz.append(spin->value() * unitScale(unit->currentText()));
    }
  }
}

void TransmissionZerosWidget::onEdited() {
  if (updating) {
    return;
  }
  userEdited = true;
  readTable();
  refreshInfo();
  emit zerosChanged();
}

void TransmissionZerosWidget::addZero() {
  if (table->rowCount() >= maxZeros()) {
    return;
  }
  // Place the new zero beyond the farthest one
  double w = 1.5;
  for (double hz : zerosHz) {
    double wz = normalised(hz);
    if (wz > 1.0) {
      w = std::max(w, 1.5 * wz);
    }
  }

  updating = true;
  addRow(LadderNet::prototypeToFrequency(cls, w, fc, bw));
  updating = false;

  userEdited = true;
  readTable();
  fitHeight();
  refreshInfo();
  emit zerosChanged();
}

void TransmissionZerosWidget::resetToDefaults() {
  userEdited = false;
  zerosHz = defaultZeros();
  rebuildTable();
  refreshInfo();
  emit zerosChanged();
}

// Normalised frequencies, messages and button states
void TransmissionZerosWidget::refreshInfo() {
  QString problem;
  for (int r = 0; r < table->rowCount(); r++) {
    QTableWidgetItem *item = table->item(r, COL_NORM);
    if (!item || r >= zerosHz.size()) {
      continue;
    }
    const double w = normalised(zerosHz[r]);
    item->setText(QString::number(w, 'f', 3));
    if (w > 1.0 + 1e-6) {
      item->setForeground(QBrush());
      item->setToolTip(QString());
    } else {
      item->setForeground(QBrush(QColor("#c0392b")));
      item->setToolTip("This zero lies inside the passband");
      problem = "A zero lies inside the passband (norm. <= 1).";
    }
  }

  const int n = table->rowCount();
  const int maxN = maxZeros();
  if (n > maxN) {
    problem = QString("Order %1 supports up to %2 zero(s). Remove zeros or "
                      "increase the order.")
                  .arg(order)
                  .arg(maxN);
  }

  if (!problem.isEmpty()) {
    status->setStyleSheet("color: #c0392b;");
    status->setText(problem);
  } else {
    status->setStyleSheet(QString());
    if (n == 0) {
      status->setText(QString("No finite zeros (classical Chebyshev). Up to %1 "
                              "zero(s) allowed.")
                          .arg(maxN));
    } else {
      status->setText(QString("%1 of %2 zero(s). For bandpass and bandstop "
                              "filters, each zero defines a symmetric pair.")
                          .arg(n)
                          .arg(maxN));
    }
  }

  addButton->setEnabled(n < maxN);
  resetButton->setEnabled(userEdited);
}

// Makes the table as tall as its rows, so that there are no empty areas
void TransmissionZerosWidget::fitHeight() {
  const int rows = table->rowCount();
  table->setVisible(rows > 0);
  int h = table->horizontalHeader()->height() + 2 * table->frameWidth();
  h += rows * ROW_HEIGHT;
  table->setFixedHeight(h);
}
