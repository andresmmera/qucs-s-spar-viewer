/// @file GenChebPrototype.h
/// @brief Generalized Chebyshev (pseudo-elliptic) lowpass prototype synthesis
/// (definition)
/// @details This module doesn't depend on Qt so it can be tested standalone.
/// @license GPL-3.0-or-later

#ifndef GENCHEBPROTOTYPE_H
#define GENCHEBPROTOTYPE_H

#include <string>
#include <vector>

namespace LadderProto {

/// @struct Ladder
/// @brief Lowpass LC ladder prototype (passband edge = 1 rad/s, R = 1 ohm)
/// @details The ladder starts and ends with a shunt capacitor:
///
///   C0 - A0 - C1 - A1 - ... - A(n-1) - Cn
///
/// where each series arm Ai is an inductor Li, in parallel with a capacitor
/// Carm[i]. If Carm[i] is zero, the arm is just a series inductor (transmission
/// zero at infinity). Otherwise, the arm resonates at 1/sqrt(Li*Carm[i]), which
/// is a finite transmission zero.
struct Ladder {
  std::vector<double> Cshunt; ///< n+1 shunt capacitors
  std::vector<double> L;      ///< n arm inductors
  std::vector<double> Carm;   ///< n arm capacitors (0 = no capacitor)
};

/// @brief Designs a generalized Chebyshev lowpass prototype
/// @details The response is |S21|^2 = 1/(1 + e^2 F(w)^2), where F is the
/// generalized Chebyshev function with equiripple passband in [-1, 1] and
/// transmission zeros at +-zeros[k] (w > 1). The remaining (order - 2*m)
/// transmission zeros are placed at infinity (m = number of finite zeros).
/// If no finite zeros are provided, the response is a classical Chebyshev.
///
/// Only odd orders are supported, because even-order equiripple responses need
/// unequal terminations.
/// @param order Filter order (odd, 3..11)
/// @param rippleDB Passband ripple (dB)
/// @param zeros Normalised frequencies of the finite transmission zeros (> 1).
/// Each one represents a symmetric pair (+-w)
/// @param out Resulting ladder
/// @param error Description of the problem if the function returns false
/// @return true on success
bool designGeneralizedChebyshev(int order, double rippleDB,
                                const std::vector<double> &zeros, Ladder &out,
                                std::string &error);

/// @brief Magnitude of S21 of the ideal generalized Chebyshev response
/// @details Reference used for self-checks and testing
/// @return |S21(jw)|. -1 if the point can't be evaluated (e.g. at a zero)
double generalizedChebyshevS21(int order, double rippleDB,
                               const std::vector<double> &zeros, double w);

/// @brief Magnitude of S21 of a ladder, terminated with 1 ohm at both ends
double ladderS21(const Ladder &lad, double w);

} // namespace LadderProto

#endif // GENCHEBPROTOTYPE_H
