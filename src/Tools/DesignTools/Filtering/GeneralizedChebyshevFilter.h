/// @file GeneralizedChebyshevFilter.h
/// @brief Generalized Chebyshev (pseudo-elliptic) filter synthesis
/// (definition)
/// @details Equiripple passband with prescribed finite transmission zeros.
/// Lowpass, highpass, bandpass and bandstop responses, using LC ladders with
/// either a shunt-first or a series-first topology.
/// @license GPL-3.0-or-later

#ifndef GENERALIZEDCHEBYSHEVFILTER_H
#define GENERALIZEDCHEBYSHEVFILTER_H

#include "GenChebPrototype.h"
#include "LadderNetlist.h"
#include "Schematic/Network.h"
#include "Schematic/component.h"

/// @class GeneralizedChebyshevFilter
/// @brief Synthesises generalized Chebyshev filters
/// @details The frequency specifications (fc, bw) refer to the passband edge
/// (ripple bandwidth), as in the classical Chebyshev filter. The transmission
/// zeros are specified in Hz (Specification.TransmissionZeros). For bandpass
/// and bandstop filters, each zero represents a pair of zeros that are
/// symmetric around the center frequency (geometric symmetry).
class GeneralizedChebyshevFilter : public Network {
public:
  /// @brief Constructor
  /// @param FS Filter specifications
  explicit GeneralizedChebyshevFilter(FilterSpecifications FS);

  /// @brief Calculates the prototype and generates the schematic
  void synthesize() override;

  /// @brief Indicates whether the last synthesis failed
  bool hasError() const { return Error; }

  /// @brief Description of the last synthesis error
  QString errorMessage() const { return ErrorMessage; }

private:
  FilterSpecifications Specification; ///< Filter specifications
  bool Error = false;                 ///< Last synthesis failed
  QString ErrorMessage;               ///< Description of the error

  void fail(const QString &msg);
  void buildSchematic(const LadderNet::Circuit &circ);
};

#endif // GENERALIZEDCHEBYSHEVFILTER_H
