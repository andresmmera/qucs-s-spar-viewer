/// @file LadderNetlist.h
/// @brief Builds an abstract schematic (components, nodes and wires) from a
/// lowpass ladder prototype, for lowpass, highpass, bandpass or bandstop
/// responses (definition)
/// @details This module doesn't depend on Qt so it can be tested standalone.
/// The schematic generated here is converted to a SchematicContent by the
/// classes that use it.
/// @license GPL-3.0-or-later

#ifndef LADDERNETLIST_H
#define LADDERNETLIST_H

#include "GenChebPrototype.h"
#include <string>
#include <vector>

namespace LadderNet {

/// @brief Frequency response of the filter
enum class FilterClass { Lowpass, Highpass, Bandpass, Bandstop };

/// @brief Kind of schematic component
enum class CompKind { Inductor, Capacitor, Term, Ground };

/// @brief Abstract schematic component
struct Comp {
  std::string id;  ///< Unique identifier
  CompKind kind;   ///< Component kind
  double rotation; ///< Rotation (degrees)
  double x, y;     ///< Position
  double value;    ///< Henry, Farad or Ohm (Term). Unused for Ground
};

/// @brief Abstract schematic node
struct Node {
  std::string id; ///< Unique identifier
  double x, y;    ///< Position
};

/// @brief Abstract wire between two ports. A node has a single port (0)
struct Wire {
  std::string a; ///< First component/node
  int pa;        ///< Port of the first component/node
  std::string b; ///< Second component/node
  int pb;        ///< Port of the second component/node
};

/// @brief Abstract schematic
struct Circuit {
  std::vector<Comp> comps;
  std::vector<Node> nodes;
  std::vector<Wire> wires;
};

/// @brief Design parameters
struct Params {
  FilterClass cls = FilterClass::Lowpass;
  double fc = 1e9;  ///< Cutoff (lowpass, highpass) or center (bandpass,
                    ///< bandstop) frequency (Hz)
  double bw = 1e8;  ///< Bandwidth (Hz). Bandpass and bandstop only
  double ZS = 50;   ///< Terminations (Ohm)
  bool firstShunt = true; ///< true: shunt element first. false: series first
};

/// @brief Builds the schematic of the filter
/// @param proto Lowpass prototype (shunt-first ladder)
/// @param P Design parameters
/// @return Abstract schematic. T1 is the source and T2 is the load
Circuit buildFilter(const LadderProto::Ladder &proto, const Params &P);

/// @brief Normalised prototype frequency of a physical frequency
/// @details Lowpass: f/fc. Highpass: fc/f. Bandpass and bandstop use the
/// standard lowpass to bandpass/bandstop transformations.
/// @return Frequency of the lowpass prototype (passband edge = 1). 0 if
/// the frequency is not valid
double frequencyToPrototype(FilterClass cls, double f, double fc, double bw);

/// @brief Physical frequency of a lowpass prototype frequency
/// @details Inverse of frequencyToPrototype(). For bandpass and bandstop filters
/// the upper frequency of the pair is returned.
double prototypeToFrequency(FilterClass cls, double w, double fc, double bw);

} // namespace LadderNet

#endif // LADDERNETLIST_H
