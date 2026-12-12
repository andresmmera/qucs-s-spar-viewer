/// @file GeneralizedChebyshevFilter.cpp
/// @brief Generalized Chebyshev (pseudo-elliptic) filter synthesis
/// (implementation)
/// @license GPL-3.0-or-later

#include "GeneralizedChebyshevFilter.h"

#include "Misc/general.h"
#include <map>
#include <string>
#include <vector>

GeneralizedChebyshevFilter::GeneralizedChebyshevFilter(FilterSpecifications FS)
    : Specification(FS) {}

void GeneralizedChebyshevFilter::fail(const QString &msg) {
  Error = true;
  ErrorMessage = msg;
}

void GeneralizedChebyshevFilter::synthesize() {
  Error = false;
  ErrorMessage.clear();

  // Frequency response
  LadderNet::FilterClass cls = LadderNet::FilterClass::Lowpass;
  switch (Specification.FilterType) {
  case Lowpass:
    cls = LadderNet::FilterClass::Lowpass;
    break;
  case Highpass:
    cls = LadderNet::FilterClass::Highpass;
    break;
  case Bandpass:
    cls = LadderNet::FilterClass::Bandpass;
    break;
  case Bandstop:
    cls = LadderNet::FilterClass::Bandstop;
    break;
  }

  // Transmission zeros: from Hz to normalised prototype frequencies
  std::vector<double> zeros;
  for (double fz : Specification.TransmissionZeros) {
    double w = LadderNet::frequencyToPrototype(cls, fz, Specification.fc,
                                               Specification.bw);
    if (!(w > 1.0 + 1e-6)) {
      fail(QString("The transmission zero at %1 lies inside the passband. "
                   "Edit the zeros so that they are in the stopband.")
               .arg(num2str(fz, Frequency)));
      return;
    }
    zeros.push_back(w);
  }

  // Lowpass prototype
  LadderProto::Ladder proto;
  std::string err;
  if (!LadderProto::designGeneralizedChebyshev(
          static_cast<int>(Specification.order), Specification.Ripple, zeros,
          proto, err)) {
    fail(QString::fromStdString(err));
    return;
  }

  // Schematic
  LadderNet::Params P;
  P.cls = cls;
  P.fc = Specification.fc;
  P.bw = Specification.bw;
  P.ZS = Specification.ZS;
  P.firstShunt = Specification.isCLC;
  buildSchematic(LadderNet::buildFilter(proto, P));
}

// Converts the abstract schematic into a SchematicContent
void GeneralizedChebyshevFilter::buildSchematic(const LadderNet::Circuit &circ) {
  std::map<std::string, QString> ids; // Abstract ID -> schematic ID

  for (const LadderNet::Comp &c : circ.comps) {
    ComponentInfo CI;
    switch (c.kind) {
    case LadderNet::CompKind::Inductor:
      CI = ComponentInfo(
          QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
          c.rotation, c.x, c.y);
      CI.val["L"] = num2str(c.value, Inductance);
      break;
    case LadderNet::CompKind::Capacitor:
      CI = ComponentInfo(
          QString("C%1").arg(++Schematic.NumberComponents[Capacitor]),
          Capacitor, c.rotation, c.x, c.y);
      CI.val["C"] = num2str(c.value, Capacitance);
      break;
    case LadderNet::CompKind::Ground:
      CI = ComponentInfo(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                         GND, c.rotation, c.x, c.y);
      break;
    case LadderNet::CompKind::Term:
      CI = ComponentInfo(QString("T%1").arg(++Schematic.NumberComponents[Term]),
                         Term, c.rotation, c.x, c.y);
      CI.val["Z"] = num2str(c.value, Resistance);
      break;
    }
    ids[c.id] = CI.ID;
    Schematic.appendComponent(CI);
  }

  for (const LadderNet::Node &n : circ.nodes) {
    NodeInfo NI(
        QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]), n.x,
        n.y);
    ids[n.id] = NI.ID;
    Schematic.appendNode(NI);
  }

  for (const LadderNet::Wire &w : circ.wires) {
    Schematic.appendWire(ids[w.a], w.pa, ids[w.b], w.pb);
  }
}
