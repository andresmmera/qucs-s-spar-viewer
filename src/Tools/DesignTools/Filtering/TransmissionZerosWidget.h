/// @file TransmissionZerosWidget.h
/// @brief Table widget to add, edit and remove the finite transmission zeros
/// of the generalized Chebyshev filter (definition)
/// @license GPL-3.0-or-later

#ifndef TRANSMISSIONZEROSWIDGET_H
#define TRANSMISSIONZEROSWIDGET_H

#include "LadderNetlist.h"
#include "UI/CustomWidgets/CustomDoubleSpinBox.h"

#include <QGroupBox>
#include <QLabel>
#include <QPushButton>
#include <QTableWidget>
#include <QVector>

/// @class TransmissionZerosWidget
/// @brief Editable table with the frequencies of the finite transmission zeros
/// @details Every row has the frequency of a zero (value and unit), its
/// normalised frequency with respect to the passband edge (read-only) and a
/// button to remove it. The number of zeros is limited by the filter order.
///
/// Until the user adds, edits or removes a zero, the table follows the filter
/// specifications and shows a sensible default set. This is reset when the
/// filter class changes, because the zeros of a lowpass filter make no sense
/// in a highpass one.
class TransmissionZerosWidget : public QGroupBox {
  Q_OBJECT

public:
  /// @brief Constructor
  /// @param parent Parent widget
  explicit TransmissionZerosWidget(QWidget *parent = nullptr);

  /// @brief Updates the filter specifications that the zeros depend on
  /// @details It updates the normalised frequencies, the limits and, if the
  /// user hasn't edited the zeros, the default zeros. It doesn't emit
  /// zerosChanged().
  /// @param cls Filter class
  /// @param fc Cutoff (lowpass/highpass) or center (bandpass/bandstop)
  /// frequency (Hz)
  /// @param bw Bandwidth (Hz). Bandpass and bandstop only
  /// @param order Filter order
  void setContext(LadderNet::FilterClass cls, double fc, double bw, int order);

  /// @brief Frequencies of the zeros (Hz), in the order shown in the table
  QVector<double> zeros() const { return zerosHz; }

signals:
  /// @brief Emitted when the user adds, edits or removes a zero, or resets
  /// them
  void zerosChanged();

private slots:
  void addZero();
  void resetToDefaults();
  void onEdited();

private:
  QTableWidget *table;
  QPushButton *addButton;
  QPushButton *resetButton;
  QLabel *status;

  QVector<double> zerosHz;  ///< Zeros (Hz)
  bool userEdited = false;  ///< The user has changed the default zeros
  bool updating = false;    ///< The table is being rebuilt
  int lastClass = -1;       ///< Filter class of the last setContext() call

  LadderNet::FilterClass cls = LadderNet::FilterClass::Lowpass;
  double fc = 1e9;
  double bw = 1e8;
  int order = 3;

  int maxZeros() const { return (order >= 3) ? (order - 1) / 2 : 0; }
  QVector<double> defaultZeros() const;
  double normalised(double hz) const;
  void addRow(double hz);
  void removeRowOf(QWidget *button);
  void rebuildTable();
  void readTable();
  void refreshInfo();
  void fitHeight();
};

#endif // TRANSMISSIONZEROSWIDGET_H
