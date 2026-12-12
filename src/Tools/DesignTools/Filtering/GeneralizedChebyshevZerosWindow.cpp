/// @file GeneralizedChebyshevZerosWindow.cpp
/// @brief Dialog to set the transmission zeros of the generalized Chebyshev
/// filter (implementation)
/// @license GPL-3.0-or-later

#include "FilterDesignTool.h"

#include <QCheckBox>
#include <QDialog>
#include <QDialogButtonBox>
#include <QGridLayout>
#include <QLabel>
#include <QPushButton>
#include <QVBoxLayout>
#include <algorithm>
#include <cmath>

// Dedicated panel to edit the finite transmission zeros. One row per zero that
// the filter order can accommodate. The normalised frequency of each zero (with
// respect to the passband edge) is shown to help locating it.
void FilterDesignTool::openTransmissionZerosDialog() {
  const int maxZeros =
      (Filter_SP.order > 0) ? static_cast<int>((Filter_SP.order - 1) / 2) : 0;
  const LadderNet::FilterClass cls = ladderClass(Filter_SP.FilterType);
  const bool isBand = (Filter_SP.FilterType == Bandpass) ||
                      (Filter_SP.FilterType == Bandstop);

  QDialog dialog(this);
  dialog.setWindowTitle("Transmission zeros");
  QVBoxLayout *mainLayout = new QVBoxLayout(&dialog);

  QString infoText =
      QString("Frequencies of the finite transmission zeros. A filter of "
              "order %1 can have up to %2 finite zero(s). The remaining zeros "
              "are at infinity.")
          .arg(Filter_SP.order)
          .arg(maxZeros);
  if (isBand) {
    infoText += " Each zero defines a pair that is symmetric around the "
                "center frequency.";
  }
  QLabel *info = new QLabel(infoText);
  info->setWordWrap(true);
  mainLayout->addWidget(info);

  QGridLayout *grid = new QGridLayout();
  mainLayout->addLayout(grid);
  grid->addWidget(new QLabel("Zero"), 0, 0);
  grid->addWidget(new QLabel("Frequency"), 0, 1, 1, 2);
  grid->addWidget(new QLabel("Normalised"), 0, 3);

  struct Row {
    QCheckBox *enable;
    CustomDoubleSpinBox *value;
    QComboBox *unit;
    QLabel *norm;
  };
  QVector<Row> rows;

  // Shows a frequency (Hz) using the most suitable unit
  auto setRowFrequency = [this](Row &r, double hz) {
    QString unit = "Hz";
    if (hz >= 1e9) {
      unit = "GHz";
    } else if (hz >= 1e6) {
      unit = "MHz";
    } else if (hz >= 1e3) {
      unit = "kHz";
    }
    r.unit->setCurrentText(unit);
    r.value->setValue(hz / getScale(unit));
  };

  auto rowFrequencyHz = [this](const Row &r) {
    return r.value->value() * getScale(r.unit->currentText());
  };

  for (int i = 0; i < maxZeros; i++) {
    Row r;
    r.enable = new QCheckBox(QString("Zero %1").arg(i + 1));
    r.value = new CustomDoubleSpinBox();
    r.value->setDecimals(4);
    r.value->setRange(0.0001, 1e6);
    r.value->setSingleStep(0.1);
    r.unit = new QComboBox();
    r.unit->addItem("GHz");
    r.unit->addItem("MHz");
    r.unit->addItem("kHz");
    r.unit->addItem("Hz");
    r.norm = new QLabel();

    double hz;
    if (i < TransmissionZerosHz.size()) {
      hz = TransmissionZerosHz[i];
      r.enable->setChecked(true);
    } else {
      // Suggestion for the zeros that are not used yet
      hz = LadderNet::prototypeToFrequency(cls, 1.5 + i, Filter_SP.fc,
                                           Filter_SP.bw);
      r.enable->setChecked(false);
    }
    setRowFrequency(r, hz);

    grid->addWidget(r.enable, i + 1, 0);
    grid->addWidget(r.value, i + 1, 1);
    grid->addWidget(r.unit, i + 1, 2);
    grid->addWidget(r.norm, i + 1, 3);
    rows.append(r);
  }

  QLabel *status = new QLabel();
  status->setWordWrap(true);
  status->setStyleSheet("color: #c0392b;");
  mainLayout->addWidget(status);

  QDialogButtonBox *buttons = new QDialogButtonBox(
      QDialogButtonBox::Ok | QDialogButtonBox::Cancel, &dialog);
  QPushButton *resetButton =
      buttons->addButton("Reset to defaults", QDialogButtonBox::ResetRole);
  mainLayout->addWidget(buttons);
  QPushButton *okButton = buttons->button(QDialogButtonBox::Ok);

  bool useDefaults = !TransmissionZerosEdited;

  // Updates the normalised frequencies and validates the zeros
  auto refresh = [&]() {
    QString problem;
    QVector<double> normalised;
    for (Row &r : rows) {
      const bool on = r.enable->isChecked();
      r.value->setEnabled(on);
      r.unit->setEnabled(on);
      r.norm->setEnabled(on);
      double w = LadderNet::frequencyToPrototype(cls, rowFrequencyHz(r),
                                                 Filter_SP.fc, Filter_SP.bw);
      r.norm->setText(QString::number(w, 'f', 3));
      if (!on) {
        continue;
      }
      if (!(w > 1.0 + 1e-6)) {
        problem = "A zero lies inside the passband. It must be in the "
                  "stopband (normalised frequency > 1).";
      }
      normalised.append(w);
    }
    if (problem.isEmpty()) {
      std::sort(normalised.begin(), normalised.end());
      for (int i = 1; i < normalised.size(); i++) {
        if (normalised[i] - normalised[i - 1] < 1e-3) {
          problem = "Two zeros are too close to each other.";
        }
      }
    }
    status->setText(problem);
    okButton->setEnabled(problem.isEmpty());
  };

  auto edited = [&]() {
    useDefaults = false;
    refresh();
  };

  for (Row &r : rows) {
    connect(r.enable, &QCheckBox::toggled, &dialog, [&edited](bool) { edited(); });
    connect(r.value, &QDoubleSpinBox::valueChanged, &dialog,
            [&edited](double) { edited(); });
    connect(r.unit, &QComboBox::currentIndexChanged, &dialog,
            [&edited](int) { edited(); });
  }

  connect(resetButton, &QPushButton::clicked, &dialog, [&]() {
    QVector<double> def = defaultTransmissionZeros();
    for (int i = 0; i < rows.size(); i++) {
      if (i < def.size()) {
        rows[i].enable->setChecked(true);
        setRowFrequency(rows[i], def[i]);
      } else {
        rows[i].enable->setChecked(false);
      }
    }
    useDefaults = true; // After the signals of the widgets
    refresh();
  });

  connect(buttons, &QDialogButtonBox::accepted, &dialog, &QDialog::accept);
  connect(buttons, &QDialogButtonBox::rejected, &dialog, &QDialog::reject);

  refresh();

  if (dialog.exec() != QDialog::Accepted) {
    return;
  }

  QVector<double> zeros;
  for (const Row &r : rows) {
    if (r.enable->isChecked()) {
      zeros.append(rowFrequencyHz(r));
    }
  }
  std::sort(zeros.begin(), zeros.end());
  TransmissionZerosHz = zeros;
  TransmissionZerosEdited = !useDefaults;
  UpdateDesignParameters();
}
