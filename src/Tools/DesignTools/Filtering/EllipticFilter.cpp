/// @file EllipticFilter.cpp
/// @brief Elliptic filter synthesis with equiripple passband and stopband
/// (implementation)
/// @author Andrés Martínez Mera - andresmmera@protonmail.com
/// @date Jan 4, 2026
/// @copyright Copyright (C) 2019-2025 Andrés Martínez Mera
/// @license GPL-3.0-or-later

#include "EllipticFilter.h"
#include <algorithm>
#include <cmath>
#include <complex>
#include <numeric>
#include <vector>

/* Reference:
 *  [1] "Elliptic Approximation and Elliptic Filter Design on Small Computers",
 Pierre Amstutz, IEEE Transactions on Circuits and Systems, vol. CAS-25, No 12,
 December 1978
    [2] Semilumped conversion:
         Microstrip Filters for RF/Microwave Applications. JIA-SHENG HONG. M. J.
         LANCASTER. JOHN WILEY & SONS, INC. 2001. page 119. Eq. 5.9
*/

//*****************************************************************************
//  Chebyshev Type II (inverse Chebyshev) prototype
//*****************************************************************************
// The response is |S21|^2 = e^2 Tn^2(1/w) / (1 + e^2 Tn^2(1/w)), with
// e = 1/sqrt(10^(As/10) - 1), so that the attenuation is As dB at w = 1 and
// the stopband is equiripple, with transmission zeros at
// w_k = 1/cos((2k-1)pi/(2n)).
//
// The ladder is synthesised from the reactance function z11 of the lossless
// two-port (Darlington). With x = s^2, the shunt-first admittance is
// Y11 = s a(x)/b(x), where b = Even(D) and a = (Odd(D) + s^n)/s, being D(s)
// the Hurwitz denominator of S21. Each transmission zero is then removed by
// taking out a partial shunt capacitor, which moves a zero of Y11 to the
// jw_k axis, followed by the full removal of the resulting pole as a parallel
// LC series arm. The result is the same C - (L||C) - C - ... ladder as the
// elliptic Type S filter, hence the schematic builders are shared.
//
// Only odd orders are realisable. An even-order Chebyshev II filter has 0 dB
// attenuation at DC but a finite attenuation (As) at infinity. A lossless
// ladder with a resistive load can't do that without a transformer.
namespace {

typedef long double ld;
typedef std::vector<ld> Poly; // Ascending coefficients

ld polyEval(const Poly &p, ld x) {
  ld y = 0;
  for (int i = static_cast<int>(p.size()) - 1; i >= 0; i--) {
    y = y * x + p[i];
  }
  return y;
}

// Divides p(x) by (x - r) and returns the quotient. The remainder is discarded
Poly polyDeflate(const Poly &p, ld r) {
  int n = static_cast<int>(p.size()) - 1;
  Poly q(n > 0 ? n : 1, 0.0L);
  if (n < 1) {
    return q;
  }
  q[n - 1] = p[n];
  for (int i = n - 1; i >= 1; i--) {
    q[i - 1] = p[i] + r * q[i];
  }
  return q;
}

struct ChebIILadder {
  std::vector<ld> Cshunt; // m+1 shunt capacitors, in physical order
  std::vector<ld> L;      // m inductors of the parallel LC arms
  std::vector<ld> Carm;   // m capacitors of the parallel LC arms
};

// Extracts the ladder for an odd order n and a stopband attenuation as (dB).
// 'order' is the sequence in which the transmission zeros (sorted by
// ascending frequency) are removed. Returns false if the numbers are not
// finite
bool chebIIExtract(int n, double as, const std::vector<int> &order,
                   ChebIILadder &out) {
  const int m = (n - 1) / 2;
  const ld eps = 1.0L / sqrtl(powl(10.0L, as / 10.0L) - 1.0L);
  const ld v = asinhl(1.0L / eps) / n;
  const ld pi = 3.14159265358979323846264338327950288L;

  // Denominator D(s) = prod (s - p_k), with
  // p_k = 1/(-sinh(v) sin(th_k) + j cosh(v) cos(th_k))
  std::vector<std::complex<ld>> d(1, std::complex<ld>(1.0L, 0.0L));
  for (int k = 1; k <= n; k++) {
    ld th = (2 * k - 1) * pi / (2.0L * n);
    std::complex<ld> pk =
        1.0L / std::complex<ld>(-sinhl(v) * sinl(th), coshl(v) * cosl(th));
    std::vector<std::complex<ld>> nd(d.size() + 1, std::complex<ld>(0, 0));
    for (size_t i = 0; i < d.size(); i++) {
      nd[i + 1] += d[i];
      nd[i] -= pk * d[i];
    }
    d = nd;
  }

  // Split D(s) in even and odd parts as polynomials of x = s^2
  Poly b(m + 1), a(m + 1);
  for (int i = 0; i <= m; i++) {
    b[i] = d[2 * i].real();
    a[i] = d[2 * i + 1].real();
  }
  a[m] += 1.0L; // + s^n

  out.Cshunt.clear();
  out.L.clear();
  out.Carm.clear();

  for (size_t t = 0; t < order.size(); t++) {
    ld wz = 1.0L / cosl((2 * (order[t] + 1) - 1) * pi / (2.0L * n));
    ld xz = -wz * wz;

    // Partial removal of a shunt capacitor: Y' = Y - s c has a zero at x = xz
    ld c = polyEval(a, xz) / polyEval(b, xz);
    Poly a2(a.size());
    for (size_t i = 0; i < a.size(); i++) {
      a2[i] = a[i] - c * b[i];
    }
    Poly q = polyDeflate(a2, xz);

    // Z' = b/(s (x - xz) q) = k s/(s^2 + wz^2) + ...
    ld k = polyEval(b, xz) / (xz * polyEval(q, xz));

    // Parallel LC arm: Z = k s/(s^2 + wz^2) -> C = 1/k; L = k/wz^2
    out.Cshunt.push_back(c);
    out.Carm.push_back(1.0L / k);
    out.L.push_back(k / (wz * wz));

    // Remainder
    Poly num(b.size());
    for (size_t i = 0; i < b.size(); i++) {
      num[i] = b[i] - (i >= 1 && i - 1 < q.size() ? k * q[i - 1] : 0.0L);
    }
    b = polyDeflate(num, xz);
    a = q;
  }

  // What's left is the last shunt capacitor: Y = s a0/b0
  out.Cshunt.push_back(a[0] / b[0]);

  // Sanity check
  for (size_t i = 0; i < out.L.size(); i++) {
    if (!std::isfinite(static_cast<double>(out.Cshunt[i])) ||
        !std::isfinite(static_cast<double>(out.L[i])) ||
        !std::isfinite(static_cast<double>(out.Carm[i]))) {
      return false;
    }
  }
  return std::isfinite(static_cast<double>(out.Cshunt.back()));
}

// Smallest element value of the ladder (used to rank the zero orderings)
ld chebIIMinElement(const ChebIILadder &lad) {
  ld mn = lad.Cshunt[0];
  for (ld x : lad.Cshunt) {
    mn = std::min(mn, x);
  }
  for (ld x : lad.L) {
    mn = std::min(mn, x);
  }
  for (ld x : lad.Carm) {
    mn = std::min(mn, x);
  }
  return mn;
}

// Maximum deviation (dB) between the response of the ladder and the analytic
// Chebyshev II response. It guards against ill-conditioned designs (high order
// and very high attenuation) where the polynomial arithmetic loses accuracy.
double chebIIResponseError(int n, double as, const ChebIILadder &lad) {
  const ld eps = 1.0L / sqrtl(powl(10.0L, as / 10.0L) - 1.0L);
  const double freqs[] = {0.2, 0.5, 0.8, 0.95, 1.0, 1.2, 1.6, 2.5, 4.0, 8.0};
  const size_t m = lad.L.size();
  ld maxerr = 0;

  for (double w : freqs) {
    std::complex<ld> s(0.0L, w);
    std::complex<ld> A(1, 0), B(0, 0), C(0, 0), D(1, 0);
    for (size_t i = 0; i <= m; i++) {
      // Shunt capacitor
      std::complex<ld> c1 = s * lad.Cshunt[i];
      C += D * c1;
      A += B * c1;
      if (i < m) {
        // Series parallel LC arm
        std::complex<ld> Z = 1.0L / (1.0L / (s * lad.L[i]) + s * lad.Carm[i]);
        B += A * Z;
        D += C * Z;
      }
    }
    ld got = std::abs(2.0L / (A + B + C + D));
    ld x = 1.0L / w;
    ld T = (x <= 1.0L) ? cosl(n * acosl(x)) : coshl(n * acoshl(x));
    ld ref = eps * fabsl(T) / sqrtl(1.0L + eps * eps * T * T);
    if (ref > 1e-8L && got > 0) {
      maxerr = std::max(maxerr, fabsl(20.0L * log10l(got / ref)));
    }
  }
  return static_cast<double>(maxerr);
}

// Looks for the zero removal sequence that gives a ladder with positive
// elements. Among those, the one with the largest smallest element is chosen
bool chebIIDesign(int n, double as, ChebIILadder &best) {
  const int m = (n - 1) / 2;
  std::vector<int> order(m);
  std::iota(order.begin(), order.end(), 0);

  bool found = false;
  ld bestMin = 0;
  do {
    ChebIILadder lad;
    if (!chebIIExtract(n, as, order, lad)) {
      continue;
    }
    ld mn = chebIIMinElement(lad);
    if (mn > 0 && (!found || mn > bestMin) &&
        chebIIResponseError(n, as, lad) < 1e-3) {
      found = true;
      bestMin = mn;
      best = lad;
    }
  } while (std::next_permutation(order.begin(), order.end()));

  return found;
}

} // namespace

bool EllipticFilter::ChebyshevTypeII() {
  Error = false;
  ErrorMessage.clear();

  const int n = static_cast<int>(Specification.order);
  const double as = Specification.as;

  if (n < 3 || n > 11 || (n % 2) == 0) {
    Error = true;
    ErrorMessage = QString("Chebyshev II: the order must be odd and between 3 "
                           "and 11.");
    return false;
  }
  if (as <= 0) {
    Error = true;
    ErrorMessage = QString("Chebyshev II: the stopband attenuation must be "
                           "positive.");
    return false;
  }

  const int m = (n - 1) / 2; // Number of transmission zero pairs (peaks)

  ChebIILadder lad;
  if (!chebIIDesign(n, as, lad)) {
    // Find the minimum attenuation for which the ladder is realisable to give
    // the user some guidance
    QString hint;
    for (double a = std::ceil(as); a <= 150.0; a += 1.0) {
      ChebIILadder tmp;
      if (chebIIDesign(n, a, tmp)) {
        hint = QString(" The stopband attenuation should be at least %1 dB for "
                       "order %2.")
                   .arg(a, 0, 'f', 0)
                   .arg(n);
        break;
      }
    }
    if (hint.isEmpty()) {
      hint = QString(" Reduce the filter order.");
    }
    Error = true;
    ErrorMessage =
        QString("Chebyshev II: no LC ladder with positive element values "
                "exists for these specifications.") +
        hint;
    return false;
  }

  // Map the ladder (C0 A0 C1 A1 ... A(m-1) Cm) to the Type S layout used by
  // the schematic builders. The builders place, starting from the load:
  //   - the sections j = 0, 2, 4, ... (shunt capacitor, then the LC arm)
  //   - the central shunt capacitor Cshunt[m]
  //   - the sections K, K-2, ..., 1 (LC arm, then the shunt capacitor)
  Specification.order = m;
  Specification.EllipticType = QString("Type S");

  std::fill(Cshunt_LP->begin(), Cshunt_LP->end(), 0.0);
  std::fill(Lseries_LP->begin(), Lseries_LP->end(), 0.0);
  std::fill(Cseries_LP->begin(), Cseries_LP->end(), 0.0);

  const int c = (m + 1) / 2; // Sections on the load side
  for (int q = 0; q < c; q++) {
    int j = 2 * q;
    Cshunt_LP->at(j) = static_cast<double>(lad.Cshunt[q]);
    Lseries_LP->at(j) = static_cast<double>(lad.L[q]);
    Cseries_LP->at(j) = static_cast<double>(lad.Carm[q]);
  }
  Cshunt_LP->at(m) = static_cast<double>(lad.Cshunt[c]);

  int K = m - (m % 2) - 1;
  for (int r = 0; r < m - c; r++) {
    Cshunt_LP->at(K) = static_cast<double>(lad.Cshunt[c + 1 + r]);
    Lseries_LP->at(K) = static_cast<double>(lad.L[c + r]);
    Cseries_LP->at(K) = static_cast<double>(lad.Carm[c + r]);
    K -= 2;
  }
  return true;
}

void EllipticFilter::synthesize() {
  Error = false;
  ErrorMessage.clear();

  if (Specification.FilterResponse == ChebyshevII) {
    // The prototype is mapped to the Type S layout. The same schematic
    // builders are used (lowpass, highpass, bandpass, bandstop and semilumped)
    if (!ChebyshevTypeII()) {
      return; // Error set. The schematic is left empty
    }
    SynthesizeEllipticFilter();
    return;
  }

  if (semilumped) {
    Specification.EllipticType =
        QString("Type S"); // Semilumped synthesis is only valid for type S
  }

  if (Specification.EllipticType == QString("Type S")) {
    EllipticTypeS();
  } else {
    EllipticTypesABC();
  }

  SynthesizeEllipticFilter();
}

void EllipticFilter::EllipticTypeS() {
  double as = Specification.as;     // Stopband attenuation
  double ap = Specification.Ripple; // Passband ripple
  int N = Specification.order;      // Number of peaks
  double dbn = 0.23025851;          // dB -> Np conversion

  int M = 2 * N + 1;
  double u =
      (M_PI * M_PI) / (log(16 * (exp(as * dbn) - 1) / (exp(ap * dbn) - 1)));
  double w =
      (u / (2 * M_PI)) * log((exp(ap * dbn / 2) + 1) / (exp(ap * dbn / 2) - 1));
  // Resize elliptic network parameters
  std::vector<double> E(N), F(M - 1);
  E[N - 1] = tan(w);
  double a0;// = 1 / tan(u * (as + log(2)) / M_PI);

  // Calculation of the natural frequencies = Sn(M*u, j*u) j \in [1, M-1]
  for (int j = 1; j < M; j++) {
    F[j - 1] = Sn(M * u, j * u);
  }

  // Calculation of a0 Eqn (4.34)
  double K = 1;
  int j = 1;
  double delta = 1, Kaux;
  while (delta > 1e-6) {
    Kaux = K * (pow(tan(w), 2) + pow(tanh(j * M * u), 2)) /
           (1 + pow(tan(w) * tanh(j * M * u), 2));
    delta = std::abs(K - Kaux);
    K = Kaux;
    j++;
  }
  a0 = tan(w) * K;
  E[N - 1] = a0;

  // Delay group at the natural frequencies
  for (int j = 0; j < N; j++) {
    Cseries_LP->at(j) = F[2 * j + 1] * (1 - pow(F[j], 4)) / F[j]; // Eqn 5.7
  }

  std::vector<double> C(N);
  C[0] = (1 / (a0 * F[N])); // Starting value for dB/dw calculation
  for (int j = 1; j < N; j++) {
    C[j] = (C[j - 1] - a0 * F[N - j - 1]) / (1 + C[j - 1] * a0 * F[N - j - 1]);
    E[N - j - 1] =
        E[N - j] + E[N - 1] * Cseries_LP->at(j - 1) /
                       (1 + pow(a0 * F[j - 1], 2)); // Ej=(Dj/Fj)*dB/dw(1/Fj)
  }

  for (int j = 0; j < N; j++) {
    Lseries_LP->at(j) =
        ((1 + pow(C[j], 2)) * E[j] / Cseries_LP->at(j) - C[j] / F[j]) / 2.;
    Cshunt_LP->at(j) = C[j] * F[j];
  }
  Lseries_LP->at(N) = Lseries_LP->at(N - 1);
  Cshunt_LP->at(N) = Cshunt_LP->at(N - 1);
  // Permutations method Eqn (3.6)
  for (int l = 0; l < 2; l++) {
    for (int k = l + 2; k < N + 1; k += 2) {
      for (int j = l; j <= k - 2; j += 2) {
        double U = Cshunt_LP->at(j) - Cshunt_LP->at(k);
        double V =
            1 / (U / ((F[k] * F[k] - F[j] * F[j]) * Lseries_LP->at(j)) - 1);
        Cshunt_LP->at(k) = U * V;
        Lseries_LP->at(k) =
            (V * V) * Lseries_LP->at(k) - (pow(V + 1, 2)) * Lseries_LP->at(j);
      }
    }
  }

  // Impedance and frequency scaling
  for (int j = 0; j < N; j++) {
    Cseries_LP->at(j) = Lseries_LP->at(j) * F[j] * F[j];
    Lseries_LP->at(j) = 1 / Lseries_LP->at(j);
  }
  Lseries_LP->pop_back();
}

void EllipticFilter::EllipticTypesABC() {
  double as = Specification.as;     // Stopband attenuation
  double ap = Specification.Ripple; // Passband ripple
  int M = Specification.order;      // Number of peaks
  double RS = Specification.ZS;     // Source impedance
  double dbn = 0.23025851;          // dB -> Np conversion

  int N = 2 * M;

  double u = M_PI * M_PI / log(16 * (exp(as * dbn) - 1) / (exp(ap * dbn) - 1));
  double W =
      (u / (2 * M_PI)) * log((exp(ap * dbn / 2) + 1) / (exp(ap * dbn / 2) - 1));

  std::vector<double> E(N);
  std::vector<double> R(M);
  std::vector<double> S(M);
  std::vector<double> B(M + 1);
  std::vector<double> F(M + 1);
  std::vector<double> D(M + 1);

  for (int j = 0; j < N; j++) {
    E[j] = Sn(M * u, (j + 1 - M) * u / 2);
  }

  // Calculation of a0 Eqn (4.34)
  double K = 1;
  int j = 1;
  double delta = 1, Kaux, a0;

  while (delta > 1e-6) {
    Kaux = K * (pow(tan(W), 2) + pow(tanh(j * M * u), 2)) /
           (1 + pow(tan(W) * tanh(j * M * u), 2));
    delta = abs(K - Kaux);
    K = Kaux;
    j = j + 1;
  }
  a0 = tan(W) * K;

  std::vector<std::complex<double>> RS_(M);
  std::complex<double> i = std::complex<double>(0, 1);
  // Calculation of the natural frequencies for the Type S
  for (int j = 0; j < M; j++) {
    RS_[j] = i * Sn(M * u, i * W + (M + 1 - 2 * (j + 1)) * u / 2);
  }

  for (int i = 0; i < M; i++) {
    R[i] = real(RS_[i]), S[i] = imag(RS_[i]);
  }

  double E8, E0;
  int IT;
  if (Specification.EllipticType == QString("Type A")) {
    E8 = E[N - 1];
    IT = 1;
  } else {
    IT = 2;
    E8 = -E[0];
  }

  if (Specification.EllipticType == QString("Type C")) {
    E0 = -E[0];
  } else {
    E0 = E[N - 1];
  }

  // The normalized passband and stopband edges for a type S
  // characteristic are given by Eq. 4.15
  double FP =
      Sn(N * u, N * u / 2); // Normalized passband edge. Originally, it is
  // estimated as: sqrt((E(N)+E0)/(1+E(N)*E8));

  // Calculation of the attenuation peaks
  for (int j = IT; j <= M; j++) {
    D[j - 1] = (E[2 * j - 2] + E8) / (1 + E0 * E[2 * j - 2]);
  }

  double TQ = 0, T0 = 0;

  int I = 1;

  for (int i = 0; i < M; i++) {
    F[i] = sqrt(1 / D[i]);
  }
  for (int j = 0; j < M; j++) {
    double W = (a0 * a0 + pow(E[2 * j], 2)) / (1 + pow(a0 * E[2 * j], 2));
    double U =
        sqrt((E0 * E0 + 2 * E0 * S[j] + W) / (1 + 2 * E8 * S[j] + W * E8 * E8));
    double V = ((1 + E0 * E8) * S[j] + E0 + E8 * W) /
               (1 + 2 * E8 * S[j] + W * E8 * E8);
    R[j] = sqrt((U - V) / 2);
    S[j] = sqrt((U + V) / 2);
    I = -I;
    W = I * R[j] / S[j];
    TQ = (TQ + W) / (1 - TQ * W);
    if (Specification.EllipticType == QString("Type A")) {
      U = (F[1] - S[j]) / R[j];
      V = (F[1] + S[j]) / R[j];
      W = I * (V - U) / (1 + U * V);
      T0 = (T0 + W) / (1 - T0 * W);
    }
    B[0] = B[0] + R[j];
  }

  if (Specification.EllipticType == QString("Type A")) {
    T0 = T0 / (1 + sqrt(1 + T0 * T0));
  }

  std::vector<double> DB(M + 1, 0), TB(M + 1, 0), C(M + 1, 0);
  // Calculation of the derivative of the phase at F(K)
  for (int k = IT - 1; k < M; k++) {
    DB[k] = 0;
    TB[k] = T0;
    I = 1;
    for (int j = 0; j < M; j++) {
      DB[k] = DB[k] + 1 / (R[j] + pow(F[k] - S[j], 2) / R[j]);
      DB[k] = DB[k] + 1 / (R[j] + pow(F[k] + S[j], 2) / R[j]);
      I = -I;
      W = (F[k] - I * S[j]) / R[j];
      TB[k] = (TB[k] + W) / (1 - TB[k] * W);
    }
  }

  D[M] = D[M - 1];
  F[M] = F[M - 1];
  DB[M] = DB[M - 1];
  TB[M] = TB[M - 1];

  for (int j = 0; j < M + 1 - IT; j += 2) {
    TB[M - j - 1] = -1 / TB[M - j - 1];
  }

  for (int j = IT - 1; j <= M; j++) {
    B[j] = (1 + pow(TB[j], 2)) * DB[j] / (4 * D[j]) - TB[j] * F[j] / 2;
    C[j] = TB[j] / F[j];
  }
  RL = RS / W;

  // Permutations method Eq 3.6
  for (int l = 0; l < 2; l++) {
    for (int k = l + 2; k < M + 1; k += 2) {
      for (int j = l; j <= k - 2; j += 2) {
        double U = C[j] - C[k];
        double V = 1 / (U / (B[j] * (D[k] - D[j])) - 1);
        C[k] = U * V;
        B[k] = (B[k] - B[j]) * V * V - B[j] * (V + V + 1);
      }
    }
  }

  if (Specification.EllipticType != QString("Type C")) {
    W = pow((1 - TQ * T0) / (TQ + T0), 2); // Types A and B have RL != RS
  } else {
    W = 1;
  }

  for (int j = 0; j < M + 1; j += 2) {
    B[j] = B[j] * W;
    C[j] = C[j] * W;
  }

  RL = RS / W; // Load resistance

  // Create netlist
  int Ci = 1, Li = 1, Ni = 0;

  if (Specification.EllipticType != QString("Type A")) {
    Lseries_LP->at(0) = FP / B[0];
    Li = Li + 1;
    Ni = Ni + 1;
  }

  double V = 0, w, L_, C_;

  for (int j = IT - 1; j < M - 1; j++) {
    V = V * C[j];
    // Calculation of the capacitor of the resonator
    w = F[j] / FP;
    L_ = FP / B[j];
    C_ = 1 / (w * w * L_);
    Cseries_LP->at(j) = C_;
    Lseries_LP->at(j) = FP / B[j];
    Cshunt_LP->at(j) = FP * C[j];

    K = K - 2;
    Ci = Ci + 2;
    Ni = Ni + 1;
    Li = Li + 1;
  }

  w = F[M - 1] / FP;
  L_ = FP / B[M - 1];
  C_ = 1 / (w * w * L_);
  Cseries_LP->at(M - 1) = C_;
  Lseries_LP->at(M - 1) = FP / B[M - 1];
  Cshunt_LP->at(M - 1) = FP * C[M - 1];
  Cshunt_LP->at(M) = FP * C[M];
}

std::complex<double> EllipticFilter::Sn(double u, std::complex<double> z) {
  std::complex<double> x = tanh(z);
  for (int j = 1; j < 10; j++) {
    x = x * (tanh(j * u - z) * tanh(j * u + z));
  }
  return x;
}

double EllipticFilter::Sn(double u, double z) {
  double x = tanh(z);
  for (int j = 1; j < 10; j++) {
    x = x * (tanh(j * u - z) * tanh(j * u + z));
  }
  return x;
}

/* This function takes the prototype values calculated at EllipticTypeS() and
 * EllipticTypesABC() and put that in schematic format According to that
 * functions the synthesis starts form the load end.
 */
void EllipticFilter::SynthesizeEllipticFilter() {
  WireInfo WI;
  NodeInfo NI;
  unsigned int N = Specification.order;

  // Synthesize CLC of LCL network
  int posx = 0; // Index used for painting. It indicates the current x position
  QMap<QString, unsigned int>
      UnconnectedComponents; // The UnconnectedComponents map contains one or
  // more (componentID, pin number) pair so that the
  // next iteration can wire the current elliptic
  // section to the previos one

  unsigned int M = 2 * N + 1;
  double l = (0.5 * (N + 1)) * 2.;
  unsigned int K = M - l - N % 2 - 1;

  if ((Specification.FilterType == Lowpass) ||
      (Specification.FilterType == Highpass)) {
    posx = N * 50;
  } else {
    posx = N * 300;
  }

  if (Specification.EllipticType == "Type S") {
    RL = Specification.ZS;
  }

  // Change the load impedance according to the filter type
  if ((Specification.FilterType == Lowpass) && (!Specification.isCLC)) {
    RL = Specification.ZS * Specification.ZS / RL;
  }
  if ((Specification.FilterType == Highpass) && (Specification.isCLC)) {
    RL = Specification.ZS * Specification.ZS / RL;
  }

  // Add Term 1 (Load)
  ComponentInfo TermSpar1(QString("T2"), Term, 180, posx, 0);
  TermSpar1.val["Z"] = num2str(RL, Resistance);
  Schematic.appendComponent(TermSpar1);
  UnconnectedComponents[TermSpar1.ID] = 0;
  posx -= 100;

  // M/2 sections starting from the load
  for (unsigned int j = 0; j < N; j += 2) {
    InsertEllipticSection(posx, UnconnectedComponents, j, true, false);

    if ((Specification.FilterType == Lowpass) ||
        (Specification.FilterType == Highpass)) {
      posx -= 150;
    } else {
      posx -= 300;
    }
  }

  // Central shunt capacitor
  InsertEllipticSection(posx, UnconnectedComponents, N, false, true);

  // Now draw the last M/2 sections (after the central capacitor)
  for (unsigned int j = l + 2; j <= M; j += 2) {
    InsertEllipticSection(posx, UnconnectedComponents, K, false, false);
    K = K - 2;

    if ((Specification.FilterType == Lowpass) ||
        (Specification.FilterType == Highpass)) {
      posx -= 150;
    } else {
      posx -= 300;
    }
  }

  posx += 100;
  // Add Term 2 (Source)
  ComponentInfo TermSpar2(QString("T1"), Term, 0, posx, 0);
  TermSpar2.val["Z"] = num2str(Specification.ZS, Resistance);
  Schematic.appendComponent(TermSpar2);

  // Connect the last components to the load (taking into account the pinout)
  QMap<QString, unsigned int>::const_iterator i =
      UnconnectedComponents.constBegin();
  while (i != UnconnectedComponents.constEnd()) {
    Schematic.appendWire(TermSpar2.ID, 0, i.key(), i.value());
    ++i;
  }
}

// This function just handles the type of elliptic section to implement. That
// could be done at SynthesizeEllipticFilter() but that'd be a complete mesh
void EllipticFilter::InsertEllipticSection(
    int &posx, QMap<QString, unsigned int> &UnconnectedComponents, int j,
    bool flip, bool CentralSection) {

  if (semilumped) {
    if (Specification.FilterType == Lowpass) {
      Insert_LowpassSemilumpedMinC_Section(posx, UnconnectedComponents, j, flip,
                                           CentralSection);
    }
    if (Specification.FilterType == Highpass) {
      Insert_HighpassSemilumpedMinL_Section(posx, UnconnectedComponents, j,
                                            flip, CentralSection);
    }
    return;
  }

  if (Specification.FilterType == Lowpass && Specification.isCLC) {
    Insert_LowpassMinL_Section(posx, UnconnectedComponents, j, flip,
                               CentralSection);
  }
  if (Specification.FilterType == Highpass && !Specification.isCLC) {
    Insert_HighpassMinC_Section(posx, UnconnectedComponents, j, flip,
                                CentralSection);
  }
  if (Specification.FilterType == Lowpass && !Specification.isCLC) {
    Insert_LowpassMinC_Section(posx, UnconnectedComponents, j, flip,
                               CentralSection);
  }
  if (Specification.FilterType == Highpass && Specification.isCLC) {
    Insert_HighpassMinL_Section(posx, UnconnectedComponents, j, flip,
                                CentralSection);
  }
  if (Specification.FilterType == Bandpass && Specification.isCLC) {
    Insert_Bandpass_1_Section(posx, UnconnectedComponents, j, flip,
                              CentralSection);
  }
  if (Specification.FilterType == Bandpass && !Specification.isCLC) {
    Insert_Bandpass_2_Section(posx, UnconnectedComponents, j, flip,
                              CentralSection);
  }
  if (Specification.FilterType == Bandstop && Specification.isCLC) {
    Insert_Bandstop_1_Section(posx, UnconnectedComponents, j, flip,
                              CentralSection);
  }
  if (Specification.FilterType == Bandstop && !Specification.isCLC) {
    Insert_Bandstop_2_Section(posx, UnconnectedComponents, j, flip,
                              CentralSection);
  }
}

// Draw and generate the netlist of a lowpass min L elliptic section
void EllipticFilter::Insert_LowpassMinL_Section(
    int &posx, QMap<QString, unsigned int> &UnconnectedComponents,
    unsigned int j, bool flip, bool CentralSection) {
  ComponentInfo Cshunt, Ground, Lseries, Cseries;
  NodeInfo NI;
  QMapIterator<QString, unsigned int> mapIT(UnconnectedComponents);

  if (CentralSection) {
    Cshunt.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        0, posx + 50, 50);
    Cshunt.val["C"] = num2str(
        Cshunt_LP->at(j) * 1 / (2 * M_PI * Specification.fc * Specification.ZS),
        Capacitance);
    Schematic.appendComponent(Cshunt);

    // GND
    Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                     GND, 0, posx + 50, 100);
    Schematic.appendComponent(Ground);

    //***** GND to capacitor *****
    Schematic.appendWire(Ground.ID, 0, Cshunt.ID, 0);

    // UnconnectedComponents[Cshunt.ID] = 0;

    // Node
    NI.setParams(
        QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]),
        posx + 50, 0);
    Schematic.appendNode(NI);

    // Wires
    //***** Capacitor to node *****
    Schematic.appendWire(NI.ID, 0, Cshunt.ID, 1);

    // Connect components from the previous section
    while (mapIT.hasNext()) {
      mapIT.next();
      Schematic.appendWire(NI.ID, 0, mapIT.key(), mapIT.value());
    }
    UnconnectedComponents.clear();
    UnconnectedComponents[NI.ID] = 0;
    posx -= 100;

    return;
  }
  // Scale lowpass prototype values
  Cshunt_LP->at(j) *= 1 / (2 * M_PI * Specification.fc * Specification.ZS);
  Cseries_LP->at(j) *= 1 / (2 * M_PI * Specification.fc * Specification.ZS);
  Lseries_LP->at(j) *= Specification.ZS / (2 * M_PI * Specification.fc);

  // Shunt capacitor
  (flip) ? posx += 50 : posx += 50;

  if (Cshunt_LP->at(j) != 0) {
    Cshunt.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        0, posx, 50);
    Cshunt.val["C"] = num2str(Cshunt_LP->at(j), Capacitance);
    Schematic.appendComponent(Cshunt);

    // GND
    Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                     GND, 0, posx, 100);
    Schematic.appendComponent(Ground);
  }
  // Node
  NI.setParams(
      QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]), posx,
      0);
  Schematic.appendNode(NI);

  //********************************************************************************

  (flip) ? posx -= 50 : posx += 50;

  // Series inductor
  Lseries.setParams(QString("L%1").arg(++Schematic.NumberComponents[Inductor]),
                    Inductor, -90, posx, 0);
  Lseries.val["L"] = num2str(Lseries_LP->at(j), Inductance);
  Schematic.appendComponent(Lseries);

  if (Cseries_LP->at(j) != 0) {
    // Series capacitor
    Cseries.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        90, posx, -80);
    Cseries.val["C"] = num2str(Cseries_LP->at(j), Capacitance);
    Schematic.appendComponent(Cseries);
  }

  if (flip) {
    // Wires
    if (Cshunt_LP->at(j) != 0) {
      //***** Capacitor to node *****
      Schematic.appendWire(NI.ID, 0, Cshunt.ID, 1);

      //***** GND to shunt cap *****
      Schematic.appendWire(Ground.ID, 0, Cshunt.ID, 0);
    }

    //***** Inductor to node *****
    Schematic.appendWire(NI.ID, 0, Lseries.ID, 0);

    if (Cseries_LP->at(j) != 0) {
      //***** Series cap to node *****
      Schematic.appendWire(NI.ID, 0, Cseries.ID, 1);
    }
  } else {
    // Wires
    if (Cshunt_LP->at(j) != 0) {
      //***** Capacitor to node *****
      Schematic.appendWire(NI.ID, 0, Cshunt.ID, 1);

      //***** GND to shunt cap *****
      Schematic.appendWire(Ground.ID, 0, Cshunt.ID, 0);
    }

    //***** Inductor to node *****
    Schematic.appendWire(NI.ID, 0, Lseries.ID, 1);

    if (Cseries_LP->at(j) != 0) {
      //***** Series cap to node *****
      Schematic.appendWire(NI.ID, 0, Cseries.ID, 0);
    }
  }
  //***** Connect components from the previous section *****
  if (flip) {
    //***** Inductor to node *****
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(NI.ID, 1, mapIT.key(), mapIT.value());

    //***** Series cap to node *****
    if (mapIT.hasNext()) {
      mapIT.next();
      Schematic.appendWire(NI.ID, 1, mapIT.key(), mapIT.value());
    }
    posx += 50;
    UnconnectedComponents.clear();
    UnconnectedComponents[Lseries.ID] = 1;
    if (Cseries_LP->at(j) != 0) {
      UnconnectedComponents[Cseries.ID] = 0;
    }
  } else {
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(Lseries.ID, 0, mapIT.key(), mapIT.value());

    if (Cseries_LP->at(j) != 0) {
      if (mapIT.hasNext()) {
        mapIT.next();
      }
      Schematic.appendWire(mapIT.key(), mapIT.value(), Cseries.ID, 1);
    }
    UnconnectedComponents.clear(); // Remove previous section elements
    UnconnectedComponents[NI.ID];

    posx -= 50;
  }
}

// Draw and generate the netlist of a lowpass min L elliptic section
void EllipticFilter::Insert_HighpassMinC_Section(
    int &posx, QMap<QString, unsigned int> &UnconnectedComponents,
    unsigned int j, bool flip, bool CentralSection) {
  ComponentInfo Lshunt, Ground, Lseries, Cseries;
  NodeInfo NI;
  WireInfo WI;

  double Kl = Specification.ZS / (2 * M_PI * Specification.fc);
  double Kc = 1 / (2 * M_PI * Specification.fc * Specification.ZS);
  QMapIterator<QString, unsigned int> mapIT(UnconnectedComponents);

  if (CentralSection) {
    Lshunt.setParams(QString("L%1").arg(++Schematic.NumberComponents[Inductor]),
                     Inductor, 0, posx + 50, 50);
    Lshunt.val["L"] = num2str(Kl / Cshunt_LP->at(j), Inductance);
    Schematic.appendComponent(Lshunt);

    // GND
    Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                     GND, 0, posx + 50, 100);
    Schematic.appendComponent(Ground);

    //***** GND to capacitor *****
    Schematic.appendWire(Ground.ID, 0, Lshunt.ID, 0);

    // Node
    NI.setParams(
        QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]),
        posx + 50, 0);
    Schematic.appendNode(NI);

    // Wires
    //***** Capacitor to node *****
    Schematic.appendWire(NI.ID, 1, Lshunt.ID, 1);

    // Connect components from the previous section
    while (mapIT.hasNext()) {
      mapIT.next();
      Schematic.appendWire(NI.ID, 0, mapIT.key(), mapIT.value());
    }
    UnconnectedComponents.clear(); // Remove previous section elements
    UnconnectedComponents[NI.ID] = 0;
    posx -= 100;

    return;
  }
  // Scale lowpass prototype values
  double Lshunt_HP = Kl / Cshunt_LP->at(j);
  double Cseries_HP = Kc / Lseries_LP->at(j);
  double Lseries_HP = Kl / Cseries_LP->at(j);

  // Shunt capacitor
  (flip) ? posx += 50 : posx += 50;

  if (Cshunt_LP->at(j) != 0) {
    Lshunt.setParams(QString("L%1").arg(++Schematic.NumberComponents[Inductor]),
                     Inductor, 0, posx, 50);
    Lshunt.val["L"] = num2str(Lshunt_HP, Inductance);
    Schematic.appendComponent(Lshunt);

    // GND
    Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                     GND, 0, posx, 100);
    Schematic.appendComponent(Ground);
  }
  // Node
  NI.setParams(
      QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]), posx,
      0);
  Schematic.appendNode(NI);

  //********************************************************************************

  (flip) ? posx -= 50 : posx += 50;

  // Series inductor
  if (Cshunt_LP->at(j) != 0) {
    Lseries.setParams(
        QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
        -90, posx, -80);
    Lseries.val["L"] = num2str(Lseries_HP, Inductance);
    Schematic.appendComponent(Lseries);
  }

  // Series capacitor
  Cseries.setParams(QString("C%1").arg(++Schematic.NumberComponents[Capacitor]),
                    Capacitor, 90, posx, 0);
  Cseries.val["C"] = num2str(Cseries_HP, Capacitance);
  Schematic.appendComponent(Cseries);

  if (flip) {
    // Wires
    if (Cshunt_LP->at(j) != 0) {
      Schematic.appendWire(NI.ID, 0, Lshunt.ID, 1);     // Lshunt to node
      Schematic.appendWire(Ground.ID, 0, Lshunt.ID, 0); // Lshunt to ground
      Schematic.appendWire(NI.ID, 0, Lseries.ID, 0);    // Lseries to node
    }
    Schematic.appendWire(NI.ID, 0, Cseries.ID, 1); // Series cap to node

  } else {
    // Wires
    if (Cshunt_LP->at(j) != 0) {
      Schematic.appendWire(NI.ID, 0, Lshunt.ID, 1);     // Lshunt to node
      Schematic.appendWire(Ground.ID, 0, Lshunt.ID, 0); // Lshunt to ground
      Schematic.appendWire(NI.ID, 0, Lseries.ID, 1); // Series inductor to node
    }
    Schematic.appendWire(NI.ID, 0, Cseries.ID, 0); // Series cap to node
  }
  //***** Connect components from the previous section *****
  if (flip) {
    //***** Inductor to node *****
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(NI.ID, 1, mapIT.key(), mapIT.value());

    if (mapIT.hasNext()) {
      //***** Series cap to node *****
      mapIT.next();
      Schematic.appendWire(NI.ID, 1, mapIT.key(), mapIT.value());
    }
    posx += 50;

    UnconnectedComponents.clear();
    if (Cshunt_LP->at(j) != 0) {
      UnconnectedComponents[Lseries.ID] = 1;
    }
    UnconnectedComponents[Cseries.ID] = 0;
  } else {
    if (Cseries_LP->at(j) != 0) {
      if (mapIT.hasNext()) {
        mapIT.next();
      }
      Schematic.appendWire(mapIT.key(), mapIT.value(), Lseries.ID, 0);
    }
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(mapIT.key(), mapIT.value(), Cseries.ID, 1);

    UnconnectedComponents.clear(); // Remove previous section elements
    UnconnectedComponents[NI.ID] = 0;

    posx -= 50;
  }
}

void EllipticFilter::Insert_LowpassMinC_Section(
    int &posx, QMap<QString, unsigned int> &UnconnectedComponents,
    unsigned int j, bool flip, bool CentralSection) {
  ComponentInfo Lshunt, Ground, Lseries, Cshunt;
  NodeInfo NI;

  double Kl = Specification.ZS / (2 * M_PI * Specification.fc);
  double Kc = 1 / (2 * M_PI * Specification.fc * Specification.ZS);
  QMapIterator<QString, unsigned int> mapIT(UnconnectedComponents);

  if (CentralSection) {
    Lseries.setParams(
        QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
        -90, posx + 50, 0);
    Lseries.val["L"] = num2str(Kl * Cshunt_LP->at(j), Inductance);
    Schematic.appendComponent(Lseries);

    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(Lseries.ID, 0, mapIT.key(), mapIT.value());

    UnconnectedComponents.clear(); // Remove previous section elements
    UnconnectedComponents[Lseries.ID] = 1;
    posx -= 100;

    return;
  }
  // Scale lowpass prototype values
  double Lshunt_LP_MINC = Kl * Cseries_LP->at(j);
  double Cshunt_LP_MINC = Kc * Lseries_LP->at(j);
  double Lseries_LP_MINC = Kl * Cshunt_LP->at(j);

  // Shunt capacitor
  (flip) ? posx += 50 : posx += 50;

  if (Lseries_LP_MINC != 0) {
    Lseries.setParams(
        QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
        -90, posx, 0);
    Lseries.val["L"] = num2str(Lseries_LP_MINC, Inductance);
    Schematic.appendComponent(Lseries);
  }

  // Node
  if (flip) {
    NI.setParams(
        QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]),
        posx - 50, 0);
  } else {
    NI.setParams(
        QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]),
        posx + 50, 0);
  }
  Schematic.appendNode(NI);

  //********************************************************************************

  (flip) ? posx -= 50 : posx += 50;

  // Shunt inductor
  if (Lshunt_LP_MINC != 0) {
    Lshunt.setParams(QString("L%1").arg(++Schematic.NumberComponents[Inductor]),
                     Inductor, 0, posx, 30);
    Lshunt.val["L"] = num2str(Lshunt_LP_MINC, Inductance);
    Schematic.appendComponent(Lshunt);
  }

  // Series capacitor
  if (Lseries_LP_MINC != 0) {
    Cshunt.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        0, posx, 100);
  } else {
    Cshunt.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        0, posx, 100);
  }
  Cshunt.val["C"] = num2str(Cshunt_LP_MINC, Capacitance);
  Schematic.appendComponent(Cshunt);

  // GND
  Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]), GND,
                   0, posx, 140);
  Schematic.appendComponent(Ground);

  //***** Inductor to node *****
  if (Lshunt_LP_MINC != 0) {
    Schematic.appendWire(NI.ID, 0, Lshunt.ID, 1);
  }

  //***** GND to shunt cap *****
  Schematic.appendWire(Ground.ID, 0, Cshunt.ID, 0);

  if (Lshunt_LP_MINC != 0) {
    Schematic.appendWire(Lshunt.ID, 0, Cshunt.ID,
                         1); // Inductor to capacitor in the shunt branch
  } else {
    Schematic.appendWire(NI.ID, 0, Cshunt.ID, 1); // Shunt capacitor to node
  }

  if (Lseries_LP_MINC != 0) {
    Schematic.appendWire(NI.ID, 0, Lseries.ID, flip); // Series inductor to node
  }
  //***** Connect components from the previous section *****
  if (flip) {
    //***** Inductor to node *****
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    if (Lseries_LP_MINC != 0) {
      Schematic.appendWire(Lseries.ID, 0, mapIT.key(), mapIT.value());
    } else {
      Schematic.appendWire(NI.ID, 1, mapIT.key(), mapIT.value());
    }

    posx += 50;

    UnconnectedComponents.clear();
    UnconnectedComponents[NI.ID] = 0;
  } else {
    //***** Inductor to node *****
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(NI.ID, 0, mapIT.key(), mapIT.value());

    UnconnectedComponents.clear();
    if (Lseries_LP_MINC != 0) {
      UnconnectedComponents[Lseries.ID] = 1;
    } else {
      UnconnectedComponents[NI.ID] = 0;
    }
    posx -= 50;
  }
}

void EllipticFilter::Insert_LowpassSemilumpedMinC_Section(
    int &posx, QMap<QString, unsigned int> &UnconnectedComponents,
    unsigned int j, bool flip, bool CentralSection) {
  ComponentInfo Lshunt, Lseries, Cshunt, Ground;
  ComponentInfo MSOPEN;
  NodeInfo NI;
  double L_li, L_ci, lambda0 = SPEED_OF_LIGHT / Specification.fc;

  double Kl = Specification.ZS / (2 * M_PI * Specification.fc);
  double Kc = 1 / (2 * M_PI * Specification.fc * Specification.ZS);
  QMapIterator<QString, unsigned int> mapIT(UnconnectedComponents);

  if (CentralSection) {
    // Microstrip Filters for RF/Microwave Applications. JIA-SHENG HONG. M. J.
    // LANCASTER. JOHN WILEY & SONS, INC. 2001. page 119. Eq. 5.9
    L_li = lambda0 / (2 * M_PI) *
           asin(2 * M_PI * Specification.fc * Kl * Cshunt_LP->at(j) /
                Specification.maxZ);

    if (Specification.TL_implementation == TransmissionLineType::Ideal) {
      // Ideal transmission line

      Lseries.setParams(
          QString("TLIN%1").arg(++Schematic.NumberComponents[TransmissionLine]),
          TransmissionLine, -90, posx + 50, 0);
      Lseries.val["Z0"] = num2str(Specification.maxZ, Resistance);
      Lseries.val["Length"] = ConvertLengthFromM("mm", L_li);
    } else if (Specification.TL_implementation == TransmissionLineType::MLIN) {
      // Microstrip transmission line

      MicrostripClass MSL; // Synthesize MS parameters

      MSL.Substrate = Specification.MS_Subs;
      MSL.synthesizeMicrostrip(Specification.maxZ, L_li * 1e3,
                               Specification.fc);

      double MS_Width = MSL.Results.width; // MicrostripClass calculations are
                                           // in mm. It's needed to convert to m
      double MS_Length = MSL.Results.length * 1e-3;

      // Instantiate component

      // Physical parameters
      Lseries.setParams(
          QString("MLIN%1").arg(++Schematic.NumberComponents[MicrostripLine]),
          MicrostripLine, -90, posx + 50, 0);
      Lseries.val["Width"] = ConvertLengthFromM("mm", MS_Width);
      Lseries.val["Length"] = ConvertLengthFromM("mm", MS_Length);

      // Substrate-related parameters
      Lseries.val["er"] = num2str(Specification.MS_Subs.er);
      Lseries.val["h"] = num2str(Specification.MS_Subs.height);
      Lseries.val["cond"] = num2str(Specification.MS_Subs.MetalConductivity);
      Lseries.val["th"] = num2str(Specification.MS_Subs.MetalThickness);
      Lseries.val["tand"] = num2str(Specification.MS_Subs.tand);
    }

    Schematic.appendComponent(Lseries);

    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(Lseries.ID, 0, mapIT.key(), mapIT.value());

    UnconnectedComponents.clear(); // Remove previous section elements
    UnconnectedComponents[Lseries.ID] = 1;
    posx -= 100;
    return;
  }
  // Scale lowpass prototype values
  double Lshunt_LP_MINC = Kl * Cseries_LP->at(j);
  double Cshunt_LP_MINC = Kc * Lseries_LP->at(j);
  double Lseries_LP_MINC = Kl * Cshunt_LP->at(j);

  // Shunt capacitor
  (flip) ? posx += 50 : posx += 50;

  if (Lseries_LP_MINC != 0) {
    // Microstrip Filters for RF/Microwave Applications. JIA-SHENG HONG. M. J.
    // LANCASTER. JOHN WILEY & SONS, INC. 2001. page 119. Eq. 5.9
    L_li = lambda0 / (2 * M_PI) *
           asin(2 * M_PI * Specification.fc * Lseries_LP_MINC /
                Specification.maxZ);

    if (Specification.TL_implementation == TransmissionLineType::Ideal) {
      // Ideal transmission line
      Lseries.setParams(
          QString("TLIN%1").arg(++Schematic.NumberComponents[TransmissionLine]),
          TransmissionLine, 90, posx, 0);
      Lseries.val["Z0"] = num2str(Specification.maxZ, Resistance);
      Lseries.val["Length"] = ConvertLengthFromM("mm", L_li);
    } else if (Specification.TL_implementation == TransmissionLineType::MLIN) {
      // Microstrip transmission line

      MicrostripClass MSL; // Synthesize MS parameters

      MSL.Substrate = Specification.MS_Subs;
      MSL.synthesizeMicrostrip(Specification.maxZ, L_li * 1e3,
                               Specification.fc);

      double MS_Width = MSL.Results.width; // MicrostripClass calculations are
                                           // in mm. It's needed to convert to m
      double MS_Length = MSL.Results.length * 1e-3;

      // Instantiate component

      // Physical parameters
      Lseries.setParams(
          QString("MLIN%1").arg(++Schematic.NumberComponents[MicrostripLine]),
          MicrostripLine, 90, posx, 0);
      Lseries.val["Width"] = ConvertLengthFromM("mm", MS_Width);
      Lseries.val["Length"] = ConvertLengthFromM("mm", MS_Length);

      // Substrate-related parameters
      Lseries.val["er"] = num2str(Specification.MS_Subs.er);
      Lseries.val["h"] = num2str(Specification.MS_Subs.height);
      Lseries.val["cond"] = num2str(Specification.MS_Subs.MetalConductivity);
      Lseries.val["th"] = num2str(Specification.MS_Subs.MetalThickness);
      Lseries.val["tand"] = num2str(Specification.MS_Subs.tand);
    }
    Schematic.appendComponent(Lseries);
  }

  // Node
  if (flip) {
    NI.setParams(
        QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]),
        posx - 50, 0);
  } else {
    NI.setParams(
        QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]),
        posx + 50, 0);
  }
  Schematic.appendNode(NI);

  //********************************************************************************

  (flip) ? posx -= 50 : posx += 50;

  // Shunt inductor
  if (Lshunt_LP_MINC != 0) {
    // Microstrip Filters for RF/Microwave Applications. JIA-SHENG HONG. M. J.
    // LANCASTER. JOHN WILEY & SONS, INC. 2001. page 119. Eq. 5.9
    L_li =
        lambda0 / (2 * M_PI) *
        asin(2 * M_PI * Specification.fc * Lshunt_LP_MINC / Specification.maxZ);

    if (Specification.TL_implementation == TransmissionLineType::Ideal) {
      // Ideal transmission line
      Lshunt.setParams(
          QString("TLIN%1").arg(++Schematic.NumberComponents[TransmissionLine]),
          TransmissionLine, 0, posx, 30);
      Lshunt.val["Z0"] = num2str(Specification.maxZ, Resistance);
      Lshunt.val["Length"] = ConvertLengthFromM("mm", L_li);
    } else if (Specification.TL_implementation == TransmissionLineType::MLIN) {
      // Microstrip transmission line
      MicrostripClass MSL; // Synthesize MS parameters

      MSL.Substrate = Specification.MS_Subs;
      MSL.synthesizeMicrostrip(Specification.maxZ, L_li * 1e3,
                               Specification.fc);

      double MS_Width = MSL.Results.width; // MicrostripClass calculations are
                                           // in mm. It's needed to convert to m
      double MS_Length = MSL.Results.length * 1e-3;

      // Instantiate component

      // Physical parameters
      Lshunt.setParams(
          QString("MLIN%1").arg(++Schematic.NumberComponents[MicrostripLine]),
          MicrostripLine, 0, posx, 30);
      Lshunt.val["Width"] = ConvertLengthFromM("mm", MS_Width);
      Lshunt.val["Length"] = ConvertLengthFromM("mm", MS_Length);

      // Substrate-related parameters
      Lshunt.val["er"] = num2str(Specification.MS_Subs.er);
      Lshunt.val["h"] = num2str(Specification.MS_Subs.height);
      Lshunt.val["cond"] = num2str(Specification.MS_Subs.MetalConductivity);
      Lshunt.val["th"] = num2str(Specification.MS_Subs.MetalThickness);
      Lshunt.val["tand"] = num2str(Specification.MS_Subs.tand);
    }
    Schematic.appendComponent(Lshunt);
  }

  // Shunt capacitor
  // Microstrip Filters for RF/Microwave Applications. JIA-SHENG HONG. M. J.
  // LANCASTER. JOHN WILEY & SONS, INC. 2001. page 119. Eq. 5.9
  if (Specification.SemiLumpedISettings == ONLY_INDUCTORS) {
    if (Lseries_LP_MINC != 0) {
      Cshunt.setParams(
          QString("C%1").arg(++Schematic.NumberComponents[Capacitor]),
          Capacitor, 0, posx, 100);
    } else {
      Cshunt.setParams(
          QString("C%1").arg(++Schematic.NumberComponents[Capacitor]),
          Capacitor, 0, posx, 100);
    }
    Cshunt.val["C"] = num2str(Cshunt_LP_MINC, Capacitance);
    Schematic.appendComponent(Cshunt);

    // GND
    Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                     GND, 0, posx, 140);
    Schematic.appendComponent(Ground);
    Schematic.appendWire(Ground.ID, 0, Cshunt.ID, 0);

  } else {
    // Series capacitor
    if (Lseries_LP_MINC != 0) {
      Cshunt.setParams(
          QString("OSTUB%1").arg(++Schematic.NumberComponents[OpenStub]),
          OpenStub, 0, posx, 75);
    } else {
      Cshunt.setParams(
          QString("OSTUB%1").arg(++Schematic.NumberComponents[OpenStub]),
          OpenStub, 0, posx, 75);
    }
    L_ci =
        lambda0 / (2 * M_PI) *
        asin(2 * M_PI * Specification.fc * Specification.minZ * Cshunt_LP_MINC);

    if (Specification.TL_implementation == TransmissionLineType::Ideal) {
      // Ideal transmission line
      Cshunt.val["Z0"] = num2str(Specification.minZ, Resistance);
      Cshunt.val["Length"] = ConvertLengthFromM("mm", L_ci);
      Schematic.appendComponent(Cshunt);
    } else if (Specification.TL_implementation == TransmissionLineType::MLIN) {
      // Microstrip transmission line
      MicrostripClass MSL; // Synthesize MS parameters

      MSL.Substrate = Specification.MS_Subs;
      MSL.synthesizeMicrostrip(Specification.minZ, L_ci * 1e3,
                               Specification.fc);

      double MS_Width = MSL.Results.width; // MicrostripClass calculations are
                                           // in mm. It's needed to convert to m
      double MS_Length = MSL.Results.length * 1e-3;

      // Instantiate component
      Cshunt.setParams(
          QString("MLIN%1").arg(++Schematic.NumberComponents[MicrostripLine]),
          MicrostripLine, 0, posx, 75);

      // Physical parameters
      Cshunt.val["Width"] = ConvertLengthFromM("mm", MS_Width);
      Cshunt.val["Length"] = ConvertLengthFromM("mm", MS_Length);

      // Substrate-related parameters
      Cshunt.val["er"] = num2str(Specification.MS_Subs.er);
      Cshunt.val["h"] = num2str(Specification.MS_Subs.height);
      Cshunt.val["cond"] = num2str(Specification.MS_Subs.MetalConductivity);
      Cshunt.val["th"] = num2str(Specification.MS_Subs.MetalThickness);
      Cshunt.val["tand"] = num2str(Specification.MS_Subs.tand);
      Schematic.appendComponent(Cshunt);

      // Microstrip open
      MSOPEN.setParams(
          QString("MOPEN%1").arg(++Schematic.NumberComponents[MicrostripOpen]),
          MicrostripOpen, 0, posx, 125);

      // Physical parameters
      MSOPEN.val["Width"] = ConvertLengthFromM("mm", MS_Width);

      // Substrate-related parameters
      MSOPEN.val["er"] = num2str(Specification.MS_Subs.er);
      MSOPEN.val["h"] = num2str(Specification.MS_Subs.height);
      MSOPEN.val["cond"] = num2str(Specification.MS_Subs.MetalConductivity);
      MSOPEN.val["th"] = num2str(Specification.MS_Subs.MetalThickness);
      MSOPEN.val["tand"] = num2str(Specification.MS_Subs.tand);
      Schematic.appendComponent(MSOPEN);
      Schematic.appendWire(Cshunt.ID, 0, MSOPEN.ID,
                           0); // Wire: Stub to open circuit model
    }
  }

  if (Lshunt_LP_MINC != 0) {
    Schematic.appendWire(NI.ID, 0, Lshunt.ID, 1); // Inductor to node
  }

  if (Lshunt_LP_MINC != 0) {
    Schematic.appendWire(Lshunt.ID, 0, Cshunt.ID, 1); // Inductor to capacitor
  } else {
    Schematic.appendWire(NI.ID, 0, Cshunt.ID, 1); // Capacitor to node
  }

  if (Lseries_LP_MINC != 0) {
    Schematic.appendWire(NI.ID, 0, Lseries.ID,
                         !flip); // Series inductor to node
  }
  //***** Connect components from the previous section *****
  if (flip) {
    //***** Inductor to node *****
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    if (Lseries_LP_MINC != 0) {
      Schematic.appendWire(Lseries.ID, 1, mapIT.key(), mapIT.value());
    } else {
      Schematic.appendWire(NI.ID, 1, mapIT.key(), mapIT.value());
    }

    posx += 50;

    UnconnectedComponents.clear();
    UnconnectedComponents[NI.ID] = 0;
  } else {
    //***** Inductor to node *****
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(NI.ID, 0, mapIT.key(), mapIT.value());
    UnconnectedComponents.clear();
    if (j == Specification.order) {
      UnconnectedComponents.clear();
    }
    if (Lseries_LP_MINC != 0) {
      UnconnectedComponents[Lseries.ID] = 0;
    } else {
      UnconnectedComponents[NI.ID] = 0;
    }
    posx -= 50;
  }
}

void EllipticFilter::Insert_HighpassMinL_Section(
    int &posx, QMap<QString, unsigned int> &UnconnectedComponents,
    unsigned int j, bool flip, bool CentralSection) {
  ComponentInfo Lshunt, Ground, Cseries, Cshunt;
  NodeInfo NI;

  double Kl = Specification.ZS / (2 * M_PI * Specification.fc);
  double Kc = 1 / (2 * M_PI * Specification.fc * Specification.ZS);
  QMapIterator<QString, unsigned int> mapIT(UnconnectedComponents);

  if (CentralSection) {
    Cseries.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        90, posx + 50, 0);
    Cseries.val["C"] = num2str(Kc / Cshunt_LP->at(j), Capacitance);
    Schematic.appendComponent(Cseries);

    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(Cseries.ID, 1, mapIT.key(), mapIT.value());

    UnconnectedComponents.clear(); // Remove previous section elements
    UnconnectedComponents[Cseries.ID] = 0;
    posx -= 100;

    return;
  }
  // Scale lowpass prototype values
  double Lshunt_HP_MINL = Kl / Lseries_LP->at(j);
  double Cshunt_HP_MINL = Kc / Cseries_LP->at(j);
  double Cseries_HP_MINL = Kc / Cshunt_LP->at(j);

  // Shunt capacitor
  (flip) ? posx += 50 : posx += 50;

  if (Cshunt_LP->at(j) != 0) {
    Cseries.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        90, posx, 0);
    Cseries.val["C"] = num2str(Cseries_HP_MINL, Capacitance);
    Schematic.appendComponent(Cseries);
  }
  // Node
  if (flip) {
    NI.setParams(
        QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]),
        posx - 50, 0);
  } else {
    NI.setParams(
        QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]),
        posx + 50, 0);
  }
  Schematic.appendNode(NI);

  (flip) ? posx -= 50 : posx += 50;

  // Shunt inductor
  if (Cseries_LP->at(j) != 0) {
    Lshunt.setParams(QString("L%1").arg(++Schematic.NumberComponents[Inductor]),
                     Inductor, 0, posx, 30);

  } else {
    Lshunt.setParams(QString("L%1").arg(++Schematic.NumberComponents[Inductor]),
                     Inductor, 0, posx, 30);
    // GND
    Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                     GND, 0, posx, 80);
    Schematic.appendComponent(Ground);
  }
  Lshunt.val["L"] = num2str(Lshunt_HP_MINL, Inductance);
  Schematic.appendComponent(Lshunt);

  // Series capacitor
  if (Cseries_LP->at(j) != 0) {
    Cshunt.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        0, posx, 100);
    Cshunt.val["C"] = num2str(Cshunt_HP_MINL, Capacitance);
    Schematic.appendComponent(Cshunt);

    // GND
    Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                     GND, 0, posx, 150);
    Schematic.appendComponent(Ground);
  }

  //***** Inductor to node *****
  Schematic.appendWire(NI.ID, 0, Lshunt.ID, 1);

  //***** GND to shunt cap *****
  if (Cseries_LP->at(j) != 0) {
    Schematic.appendWire(Ground.ID, 0, Cshunt.ID, 0);
  }

  if (Cseries_LP->at(j) != 0) {
    //***** Inductor to capacitor *****
    Schematic.appendWire(Lshunt.ID, 0, Cshunt.ID, 1);
  } else {
    //***** Inductor to node *****
    Schematic.appendWire(Ground.ID, 0, Lshunt.ID, 0);
  }

  // Series inductor to node
  if (Cshunt_LP->at(j) != 0) {

    Schematic.appendWire(NI.ID, 0, Cseries.ID, !flip);
  }
  //***** Connect components from the previous section *****
  if (flip) {
    //***** Inductor to node *****
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    if (Cshunt_LP->at(j) != 0) {
      Schematic.appendWire(Cseries.ID, 1, mapIT.key(), mapIT.value());
    } else {
      Schematic.appendWire(NI.ID, 1, mapIT.key(), mapIT.value());
    }

    posx += 50;

    UnconnectedComponents.clear();
    UnconnectedComponents[NI.ID] = 0;
  } else {
    //***** Inductor to node *****
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(NI.ID, 0, mapIT.key(), mapIT.value());

    UnconnectedComponents.clear();
    if (Cshunt_LP->at(j) != 0) {
      UnconnectedComponents[Cseries.ID] = 0;
    } else {
      UnconnectedComponents[NI.ID] = 0;
    }

    posx -= 50;
  }
}

void EllipticFilter::Insert_HighpassSemilumpedMinL_Section(
    int &posx, QMap<QString, unsigned int> &UnconnectedComponents,
    unsigned int j, bool flip, bool CentralSection) {

  ComponentInfo Lshunt, Cseries, Cshunt, Ground, MSOPEN;
  NodeInfo NI;

  double Kl = Specification.ZS / (2 * M_PI * Specification.fc);
  double Kc = 1 / (2 * M_PI * Specification.fc * Specification.ZS);
  double L_li, L_ci, lambda0 = SPEED_OF_LIGHT / Specification.fc;
  QMapIterator<QString, unsigned int> mapIT(UnconnectedComponents);

  if (CentralSection) {
    Cseries.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        90, posx + 50, 0);
    Cseries.val["C"] = num2str(Kc / Cshunt_LP->at(j), Capacitance);
    Schematic.appendComponent(Cseries);

    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(Cseries.ID, 1, mapIT.key(), mapIT.value());

    UnconnectedComponents.clear(); // Remove previous section elements
    UnconnectedComponents[Cseries.ID] = 0;
    posx -= 100;

    return;
  }
  // Scale lowpass prototype values
  double Lshunt_HP_MINL = Kl / Lseries_LP->at(j);
  double Cshunt_HP_MINL = Kc / Cseries_LP->at(j);
  double Cseries_HP_MINL = Kc / Cshunt_LP->at(j);

  // Shunt capacitor
  (flip) ? posx += 50 : posx += 50;

  if (Cshunt_LP->at(j) != 0) {
    Cseries.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        90, posx, 0);
    Cseries.val["C"] = num2str(Cseries_HP_MINL, Capacitance);
    Schematic.appendComponent(Cseries);
  }
  // Node
  if (flip) {
    NI.setParams(
        QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]),
        posx - 50, 0);
  } else {
    NI.setParams(
        QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]),
        posx + 50, 0);
  }
  Schematic.appendNode(NI);

  (flip) ? posx -= 50 : posx += 50;

  // Shunt inductor
  if (Cseries_LP->at(j) != 0) {
    Lshunt.setParams(
        QString("TLIN%1").arg(++Schematic.NumberComponents[TransmissionLine]),
        TransmissionLine, 0, posx, 30);
  } else {
    Lshunt.setParams(
        QString("TLIN%1").arg(++Schematic.NumberComponents[TransmissionLine]),
        TransmissionLine, 0, posx, 30);
  }

  // Microstrip Filters for RF/Microwave Applications. JIA-SHENG HONG. M.
  // J. LANCASTER. JOHN WILEY & SONS, INC. 2001. page 119. Eq. 5.9
  L_li =
      lambda0 / (2 * M_PI) *
      asin(2 * M_PI * Specification.fc * Lshunt_HP_MINL / Specification.maxZ);

  if (Specification.TL_implementation == TransmissionLineType::Ideal) {
    // Ideal transmission line
    Lshunt.val["Z0"] = num2str(Specification.maxZ, Resistance);
    Lshunt.val["Length"] = ConvertLengthFromM("mm", L_li);
  } else if (Specification.TL_implementation == TransmissionLineType::MLIN) {
    // Microstrip transmission line
    MicrostripClass MSL; // Synthesize MS parameters

    MSL.Substrate = Specification.MS_Subs;
    MSL.synthesizeMicrostrip(Specification.maxZ, L_li * 1e3, Specification.fc);

    double MS_Width = MSL.Results.width; // MicrostripClass calculations are in
                                         // mm. It's needed to convert to m
    double MS_Length = MSL.Results.length * 1e-3;

    // Instantiate component
    Lshunt.setParams(
        QString("MLIN%1").arg(++Schematic.NumberComponents[MicrostripLine]),
        MicrostripLine, 0, posx, 30);

    // Physical parameters
    Lshunt.val["Width"] = ConvertLengthFromM("mm", MS_Width);
    Lshunt.val["Length"] = ConvertLengthFromM("mm", MS_Length);

    // Substrate-related parameters
    Lshunt.val["er"] = num2str(Specification.MS_Subs.er);
    Lshunt.val["h"] = num2str(Specification.MS_Subs.height);
    Lshunt.val["cond"] = num2str(Specification.MS_Subs.MetalConductivity);
    Lshunt.val["th"] = num2str(Specification.MS_Subs.MetalThickness);
    Lshunt.val["tand"] = num2str(Specification.MS_Subs.tand);
  }
  Schematic.appendComponent(Lshunt);

  // Shunt capacitor
  if (Cseries_LP->at(j) != 0) {
    if (Specification.SemiLumpedISettings == ONLY_INDUCTORS) {
      Cshunt.setParams(
          QString("C%1").arg(++Schematic.NumberComponents[Capacitor]),
          Capacitor, 0, posx, 100);
      Cshunt.val["C"] = num2str(Cshunt_HP_MINL, Capacitance);
      Schematic.appendComponent(Cshunt);

      // GND
      Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                       GND, 0, posx, 140);
      Schematic.appendComponent(Ground);
      Schematic.appendWire(Ground.ID, 0, Cshunt.ID, 0);
    } else {
      // Microstrip Filters for RF/Microwave Applications. JIA-SHENG HONG. M. J.
      // LANCASTER. JOHN WILEY & SONS, INC. 2001. page 119. Eq. 5.9
      L_ci = lambda0 / (2 * M_PI) *
             asin(2 * M_PI * Specification.fc * Specification.minZ *
                  Cshunt_HP_MINL);

      if (Specification.TL_implementation == TransmissionLineType::Ideal) {
        // Ideal transmission line
        Cshunt.setParams(
            QString("OSTUB%1").arg(++Schematic.NumberComponents[OpenStub]),
            OpenStub, 0, posx, 75);
        Cshunt.val["Z0"] = num2str(Specification.minZ, Resistance);
        Cshunt.val["Length"] = ConvertLengthFromM("mm", L_ci);
        Schematic.appendComponent(Cshunt);
      } else if (Specification.TL_implementation ==
                 TransmissionLineType::MLIN) {
        // Microstrip transmission line

        MicrostripClass MSL; // Synthesize MS parameters

        MSL.Substrate = Specification.MS_Subs;
        MSL.synthesizeMicrostrip(Specification.minZ, L_ci * 1e3,
                                 Specification.fc);

        double MS_Width =
            MSL.Results.width; // MicrostripClass calculations are in mm. It's
                               // needed to convert to m
        double MS_Length = MSL.Results.length * 1e-3;

        // Instantiate component
        Cshunt.setParams(
            QString("MLIN%1").arg(++Schematic.NumberComponents[MicrostripLine]),
            MicrostripLine, 0, posx, 75);

        // Physical parameters
        Cshunt.val["Width"] = ConvertLengthFromM("mm", MS_Width);
        Cshunt.val["Length"] = ConvertLengthFromM("mm", MS_Length);

        // Substrate-related parameters
        Cshunt.val["er"] = num2str(Specification.MS_Subs.er);
        Cshunt.val["h"] = num2str(Specification.MS_Subs.height);
        Cshunt.val["cond"] = num2str(Specification.MS_Subs.MetalConductivity);
        Cshunt.val["th"] = num2str(Specification.MS_Subs.MetalThickness);
        Cshunt.val["tand"] = num2str(Specification.MS_Subs.tand);
        Schematic.appendComponent(Cshunt);

        // Microstrip open
        MSOPEN.setParams(QString("MOPEN%1").arg(
                             ++Schematic.NumberComponents[MicrostripOpen]),
                         MicrostripOpen, 0, posx, 125);

        // Physical parameters
        MSOPEN.val["Width"] = ConvertLengthFromM("mm", MS_Width);

        // Substrate-related parameters
        MSOPEN.val["er"] = num2str(Specification.MS_Subs.er);
        MSOPEN.val["h"] = num2str(Specification.MS_Subs.height);
        MSOPEN.val["cond"] = num2str(Specification.MS_Subs.MetalConductivity);
        MSOPEN.val["th"] = num2str(Specification.MS_Subs.MetalThickness);
        MSOPEN.val["tand"] = num2str(Specification.MS_Subs.tand);
        Schematic.appendComponent(MSOPEN);

        Schematic.appendWire(Lshunt.ID, 0, Cshunt.ID,
                             1); // Wire: Shunt inductor to stub
        Schematic.appendWire(Cshunt.ID, 0, MSOPEN.ID,
                             0); // Wire: Stub to open circuit model
      }

      Schematic.appendWire(NI.ID, 0, Lshunt.ID, 1); // Inductor to node
    }
  }

  if (Cseries_LP->at(j) != 0) {
    Schematic.appendWire(Lshunt.ID, 0, Cshunt.ID, 1);
  }

  // Series inductor to node
  if (Cshunt_LP->at(j) != 0) {
    Schematic.appendWire(NI.ID, 0, Cseries.ID, !flip);
  }
  //***** Connect components from the previous section *****
  if (flip) {
    //***** Inductor to node *****
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    if (Cshunt_LP->at(j) != 0) {
      Schematic.appendWire(Cseries.ID, 1, mapIT.key(), mapIT.value());
    } else {
      Schematic.appendWire(NI.ID, 1, mapIT.key(), mapIT.value());
    }

    posx += 50;

    UnconnectedComponents.clear();
    UnconnectedComponents[NI.ID] = 0;
  } else {
    //***** Inductor to node *****
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(NI.ID, 0, mapIT.key(), mapIT.value());

    UnconnectedComponents.clear();
    if (Cshunt_LP->at(j) != 0) {
      UnconnectedComponents[Cseries.ID] = 0;
    } else {
      UnconnectedComponents[NI.ID] = 0;
    }
    posx -= 50;
  }
}

void EllipticFilter::Insert_Bandpass_1_Section(
    int &posx, QMap<QString, unsigned int> &UnconnectedComponents,
    unsigned int j, bool flip, bool CentralSection) {
  ComponentInfo Lshunt, Ground, Cseries1, Cseries2, Lseries1, Lseries2, Cshunt;
  NodeInfo NI;
  QMapIterator<QString, unsigned int> mapIT(UnconnectedComponents);

  double Kl = Specification.ZS / (2 * M_PI * Specification.fc);
  double Kc = 1 / (2 * M_PI * Specification.fc * Specification.ZS);

  double delta = Specification.bw / Specification.fc;

  if (CentralSection) {
    double Cshunt_BP_T1 = Kc * Cshunt_LP->at(j) / delta;
    double Lshunt_BP_T1 = Kl * delta / Cshunt_LP->at(j);

    // Node
    NI.setParams(
        QString("N%1").arg(Schematic.NumberComponents[ConnectionNodes]++),
        posx + 25, 0);
    Schematic.appendNode(NI);

    // Shunt resonator
    Cshunt.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        0, posx + 50, 50);
    Cshunt.val["C"] = num2str(Cshunt_BP_T1, Capacitance);
    Schematic.appendComponent(Cshunt);

    // GND
    Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                     GND, 0, posx + 50, 100);
    Schematic.appendComponent(Ground);

    Schematic.appendWire(Cshunt.ID, 0, Ground.ID, 0);

    Lshunt.setParams(QString("L%1").arg(++Schematic.NumberComponents[Inductor]),
                     Inductor, 0, posx, 50);
    Lshunt.val["L"] = num2str(Lshunt_BP_T1, Inductance);
    Schematic.appendComponent(Lshunt);

    // GND
    Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                     GND, 0, posx, 100);
    Schematic.appendComponent(Ground);

    Schematic.appendWire(Lshunt.ID, 0, Ground.ID, 0);
    Schematic.appendWire(Lshunt.ID, 1, NI.ID, 0);
    Schematic.appendWire(Cshunt.ID, 1, NI.ID, 0);

    // Connect components from previous sections
    while (mapIT.hasNext()) {
      mapIT.next();
      Schematic.appendWire(NI.ID, 0, mapIT.key(), mapIT.value());
    }

    UnconnectedComponents.clear(); // Remove previous section elements
    UnconnectedComponents[NI.ID] = 0;
    posx -= 200;
    return;
  }

  // Scale lowpass prototype values
  double Cshunt_BP_T1 = Kc * Cshunt_LP->at(j) / delta;
  double Lshunt_BP_T1 = Kl * delta / Cshunt_LP->at(j);

  double Cseries1_BP_T1 = Kc * Cseries_LP->at(j) / delta;
  double Lseries1_BP_T1 = Kl * delta / Cseries_LP->at(j);

  double Cseries2_BP_T1 = Kc * delta / Lseries_LP->at(j);
  double Lseries2_BP_T1 = Kl * Lseries_LP->at(j) / delta;

  (flip) ? posx += 50 : posx += 50;

  // Node
  NI.setParams(
      QString("N%1").arg(Schematic.NumberComponents[ConnectionNodes]++),
      posx - 25, 0);
  Schematic.appendNode(NI);

  if (Cshunt_BP_T1 != 0) {
    // Shunt resonator
    Cshunt.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        0, posx - 50, 50);
    Cshunt.val["C"] = num2str(Cshunt_BP_T1, Capacitance);
    Schematic.appendComponent(Cshunt);

    // GND
    Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                     GND, 0, posx - 50, 100);
    Schematic.appendComponent(Ground);

    Schematic.appendWire(Cshunt.ID, 0, Ground.ID, 0);

    Lshunt.setParams(QString("L%1").arg(++Schematic.NumberComponents[Inductor]),
                     Inductor, 0, posx, 50);
    Lshunt.val["L"] = num2str(Lshunt_BP_T1, Inductance);
    Schematic.appendComponent(Lshunt);

    // GND
    Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                     GND, 0, posx, 100);
    Schematic.appendComponent(Ground);

    Schematic.appendWire(Lshunt.ID, 0, Ground.ID, 0);
    Schematic.appendWire(Lshunt.ID, 1, NI.ID, 0);
    Schematic.appendWire(Cshunt.ID, 1, NI.ID, 0);
  }

  if (flip) {
    posx -= 200;
  }

  if (!flip) {

    if (Cseries1_BP_T1 != 0) {
      Cseries1.setParams(
          QString("C%1").arg(++Schematic.NumberComponents[Capacitor]),
          Capacitor, 90, posx + 75, -50);
      Cseries1.val["C"] = num2str(Cseries1_BP_T1, Capacitance);
      Schematic.appendComponent(Cseries1);

      Lseries1.setParams(
          QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
          -90, posx + 75, -100);
      Lseries1.val["L"] = num2str(Lseries1_BP_T1, Inductance);
      Schematic.appendComponent(Lseries1);
    }

    Cseries2.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        90, posx + 40, 0);
    Cseries2.val["C"] = num2str(Cseries2_BP_T1, Capacitance);
    Schematic.appendComponent(Cseries2);

    Lseries2.setParams(
        QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
        -90, posx + 110, 0);
    Lseries2.val["L"] = num2str(Lseries2_BP_T1, Inductance);
    Schematic.appendComponent(Lseries2);
  } else {
    if (Cseries1_BP_T1 != 0) {
      Cseries1.setParams(
          QString("C%1").arg(++Schematic.NumberComponents[Capacitor]),
          Capacitor, 90, posx + 75, -50);
      Cseries1.val["C"] = num2str(Cseries1_BP_T1, Capacitance);
      Schematic.appendComponent(Cseries1);

      Lseries1.setParams(
          QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
          -90, posx + 75, -100);
      Lseries1.val["L"] = num2str(Lseries1_BP_T1, Inductance);
      Schematic.appendComponent(Lseries1);
    }
    Cseries2.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        -90, posx + 40, 0);
    Cseries2.val["C"] = num2str(Cseries2_BP_T1, Capacitance);
    Schematic.appendComponent(Cseries2);

    Lseries2.setParams(
        QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
        -90, posx + 110, 0);
    Lseries2.val["L"] = num2str(Lseries2_BP_T1, Inductance);
    Schematic.appendComponent(Lseries2);
  }

  //***** Connect components from the previous section *****
  if (flip) {
    while (mapIT.hasNext()) {
      mapIT.next();
      Schematic.appendWire(NI.ID, 0, mapIT.key(), mapIT.value());
    }
    posx += 250;
  } else { // Here it connects all the two resonators to the previous node
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(mapIT.key(), mapIT.value(), Lseries2.ID, 0);
    if (Cseries1_BP_T1 != 0) {
      if (mapIT.hasNext()) {
        mapIT.next();
      }
      Schematic.appendWire(mapIT.key(), mapIT.value(), Cseries1.ID, 1);
      if (mapIT.hasNext()) {
        mapIT.next();
      }
      Schematic.appendWire(mapIT.key(), mapIT.value(), Lseries1.ID, 0);
      posx += 50;
    }
  }

  if (flip) {
    Schematic.appendWire(Lseries2.ID, 1, Cseries2.ID, 0);
    Schematic.appendWire(NI.ID, 1, Lseries2.ID, 0);

    UnconnectedComponents.clear();

    if (Cseries1_BP_T1 != 0) {
      Schematic.appendWire(NI.ID, 1, Lseries1.ID, 0);
      Schematic.appendWire(NI.ID, 1, Cseries1.ID, 1);

      UnconnectedComponents[Cseries1.ID] = 0;
      UnconnectedComponents[Lseries1.ID] = 1;
    }
    UnconnectedComponents[Cseries2.ID] = 1;
  } else {
    Schematic.appendWire(Lseries2.ID, 1, Cseries2.ID, 1);

    if (Cseries1_BP_T1 != 0) {
      Schematic.appendWire(NI.ID, 1, Lseries1.ID, 1);
      Schematic.appendWire(NI.ID, 1, Cseries1.ID, 0);
    }
    Schematic.appendWire(NI.ID, 1, Cseries2.ID, 0);

    UnconnectedComponents.clear();
    UnconnectedComponents[NI.ID] = 0;
  }
}

void EllipticFilter::Insert_Bandpass_2_Section(
    int &posx, QMap<QString, unsigned int> &UnconnectedComponents,
    unsigned int j, bool flip, bool CentralSection) {
  ComponentInfo Ground, Cshunt1, Cshunt2, Lshunt1, Lshunt2, Lseries, Cseries;
  NodeInfo NI;

  double Kl = Specification.ZS / (2 * M_PI * Specification.fc);
  double Kc = 1 / (2 * M_PI * Specification.fc * Specification.ZS);
  double delta = Specification.bw / Specification.fc;

  QMapIterator<QString, unsigned int> mapIT(UnconnectedComponents);

  if (CentralSection) {
    double Cseries_BP_T2 = Kc * delta / Cshunt_LP->at(j);
    double Lseries_BP_T2 = Kl * Cshunt_LP->at(j) / delta;

    // Series resonator
    Lseries.setParams(
        QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
        -90, posx + 50, 0);
    Lseries.val["L"] = num2str(Lseries_BP_T2, Inductance);
    Schematic.appendComponent(Lseries);

    Cseries.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        90, posx - 25, 0);
    Cseries.val["C"] = num2str(Cseries_BP_T2, Capacitance);
    Schematic.appendComponent(Cseries);

    Schematic.appendWire(Lseries.ID, 1, Cseries.ID, 1);

    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(mapIT.key(), mapIT.value(), Lseries.ID, 0);

    UnconnectedComponents.clear();
    UnconnectedComponents[Cseries.ID] = 0;

    posx -= 200;

    return;
  }

  // Scale lowpass prototype values
  double Cseries_BP_T2 = Kc * delta / Cshunt_LP->at(j);
  double Lseries_BP_T2 = Kl * Cshunt_LP->at(j) / delta;

  double Cshunt1_BP_T2 = Kc * delta / Cseries_LP->at(j);
  double Lshunt1_BP_T2 = Kl * Cseries_LP->at(j) / delta;

  double Cshunt2_BP_T2 = Kc * Lseries_LP->at(j) / delta;
  double Lshunt2_BP_T2 = Kl * delta / Lseries_LP->at(j);

  // Shunt capacitor
  (flip) ? posx += 50 : posx += 50;

  // Series resonator
  if (Lseries_BP_T2 != 0) {
    if (!flip) {

      Lseries.setParams(
          QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
          -90, posx - 0, 0);
      Lseries.val["L"] = num2str(Lseries_BP_T2, Inductance);
      Schematic.appendComponent(Lseries);

      Cseries.setParams(
          QString("C%1").arg(++Schematic.NumberComponents[Capacitor]),
          Capacitor, 90, posx - 75, 0);
      Cseries.val["C"] = num2str(Cseries_BP_T2, Capacitance);
      Schematic.appendComponent(Cseries);

    } else {
      Lseries.setParams(
          QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
          -90, posx - 0, 0);
      Lseries.val["L"] = num2str(Lseries_BP_T2, Inductance);
      Schematic.appendComponent(Lseries);

      Cseries.setParams(
          QString("C%1").arg(++Schematic.NumberComponents[Capacitor]),
          Capacitor, 90, posx - 75, 0);
      Cseries.val["C"] = num2str(Cseries_BP_T2, Capacitance);
      Schematic.appendComponent(Cseries);
    }
  } else {
    Schematic.NumberComponents[ConnectionNodes]--;
  }

  if (flip) {
    posx -= 200;
  }

  // Node
  NI.setParams(
      QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]),
      posx + 75, 0);
  Schematic.appendNode(NI);

  if (Lseries_BP_T2 != 0) {
    if (!flip) {
      Schematic.appendWire(NI.ID, 0, Lseries.ID, 0);
      Schematic.appendWire(Lseries.ID, 1, Cseries.ID, 1);
    } else {
      Schematic.appendWire(Lseries.ID, 1, Cseries.ID, 1);
      Schematic.appendWire(Cseries.ID, 0, NI.ID, 0);
    }
  } else {
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(NI.ID, 0, mapIT.key(), mapIT.value());
  }

  if (Lseries_BP_T2 !=
      0) { // If Lshunt -> 0 and Cshunt->+infty we should skip these components.
    Cshunt1.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        0, posx + 75, 50);
    Cshunt1.val["C"] = num2str(Cshunt1_BP_T2, Capacitance);
    Schematic.appendComponent(Cshunt1);

    Lshunt1.setParams(
        QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor, 0,
        posx + 75, 100);
    Lshunt1.val["L"] = num2str(Lshunt1_BP_T2, Inductance);
    Schematic.appendComponent(Lshunt1);
    virtual_nodes++;

    Schematic.appendWire(Cshunt1.ID, 0, Lshunt1.ID, 1);
  }

  if (Lseries_BP_T2 != 0) {
    Cshunt2.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        0, posx + 40, 150);
    Cshunt2.val["C"] = num2str(Cshunt2_BP_T2, Capacitance);
    Schematic.appendComponent(Cshunt2);
  } else {
    Cshunt2.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        0, posx + 40, 150);
    Cshunt2.val["C"] = num2str(Cshunt2_BP_T2, Capacitance);
    Schematic.appendComponent(Cshunt2);
  }
  // GND
  Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]), GND,
                   0, posx + 40, 200);
  Schematic.appendComponent(Ground);
  Schematic.appendWire(Cshunt2.ID, 0, Ground.ID, 0);

  if (Lseries_BP_T2 != 0) {
    Lshunt2.setParams(
        QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor, 0,
        posx + 110, 150);
    Lshunt2.val["L"] = num2str(Lshunt2_BP_T2, Inductance);
    Schematic.appendComponent(Lshunt2);
  } else {
    Lshunt2.setParams(
        QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor, 0,
        posx + 110, 150);
    Lshunt2.val["L"] = num2str(Lshunt2_BP_T2, Inductance);
    Schematic.appendComponent(Lshunt2);
  }

  // GND
  Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]), GND,
                   0, posx + 110, 200);
  Schematic.appendComponent(Ground);

  Schematic.appendWire(Lshunt2.ID, 0, Ground.ID, 0);

  if (Lseries_BP_T2 != 0) {
    // Add a node
    // Node
    NodeInfo NodeShunt;
    NodeShunt.setParams(
        QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]),
        posx + 75, 130);
    Schematic.appendNode(NodeShunt);

    // Connect Lshunt1 to the node
    Schematic.appendWire(Lshunt1.ID, 0, NodeShunt.ID, 0);
    // Connect the parallel shunt elements to the node
    Schematic.appendWire(NodeShunt.ID, 0, Lshunt2.ID, 1);
    Schematic.appendWire(NodeShunt.ID, 0, Cshunt2.ID, 1);
    // Finally, connect the shunt series capacitor to the main line node
    Schematic.appendWire(Cshunt1.ID, 1, NI.ID, 1);
  } else {
    Schematic.appendWire(NI.ID, 1, Cshunt2.ID, 1);
    Schematic.appendWire(NI.ID, 1, Lshunt2.ID, 1);
  }

  //***** Connect components from the previous section *****
  if (flip) {
    if (Lseries_BP_T2 != 0) {
      if (mapIT.hasNext()) {
        mapIT.next();
      }
      Schematic.appendWire(mapIT.key(), mapIT.value(), Lseries.ID, 0);
    }
    posx += 250;
  } else {
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(NI.ID, 0, mapIT.key(), mapIT.value());
    posx += 50;
  }

  UnconnectedComponents.clear();
  if (flip) {
    UnconnectedComponents[NI.ID] = 0;
  } else {
    UnconnectedComponents[Cseries.ID] = 0;
  }
}

void EllipticFilter::Insert_Bandstop_2_Section(
    int &posx, QMap<QString, unsigned int> &UnconnectedComponents,
    unsigned int j, bool flip, bool CentralSection) {
  ComponentInfo Lshunt, Ground, Cseries1, Cseries2, Lseries1, Lseries2, Cshunt;
  NodeInfo NI;
  QMapIterator<QString, unsigned int> mapIT(UnconnectedComponents);

  double Kl = Specification.ZS / (2 * M_PI * Specification.fc);
  double Kc = 1 / (2 * M_PI * Specification.fc * Specification.ZS);
  double delta = Specification.bw / Specification.fc;

  if (CentralSection) {
    double Cshunt_BS_T1 = Kc * Cshunt_LP->at(j) * delta;
    double Lshunt_BS_T1 = Kl / (delta * Cshunt_LP->at(j));

    // Series resonator
    Cshunt.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        0, posx + 25, 100);
    Cshunt.val["C"] = num2str(Cshunt_BS_T1, Capacitance);
    Schematic.appendComponent(Cshunt);

    Lshunt.setParams(QString("L%1").arg(++Schematic.NumberComponents[Inductor]),
                     Inductor, 0, posx + 25, 50);
    Lshunt.val["L"] = num2str(Lshunt_BS_T1, Inductance);
    Schematic.appendComponent(Lshunt);

    // GND
    Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                     GND, 0, posx + 25, 150);
    Schematic.appendComponent(Ground);

    // Node
    NI.setParams(
        QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]),
        posx + 25, 0);
    Schematic.appendNode(NI);

    Schematic.appendWire(Lshunt.ID, 0, Cshunt.ID, 1);
    Schematic.appendWire(Lshunt.ID, 1, NI.ID, 0);
    Schematic.appendWire(Cshunt.ID, 0, Ground.ID, 0);

    while (mapIT.hasNext()) {
      mapIT.next();
      Schematic.appendWire(NI.ID, 0, mapIT.key(), mapIT.value());
    }

    UnconnectedComponents.clear(); // Remove previous section elements
    UnconnectedComponents[NI.ID] = 0;
    posx -= 200;

    return;
  }

  // Scale lowpass prototype values
  double Cseries1_BS_T2 = Kc / (delta * Lseries_LP->at(j));
  double Lseries1_BS_T2 = Kl * Lseries_LP->at(j) * delta;

  double Cseries2_BS_T2 = Kc * delta * Cseries_LP->at(j);
  double Lseries2_BS_T2 = Kl / (Cseries_LP->at(j) * delta);

  double Cshunt_BS_T2 = Kc * Cshunt_LP->at(j) * delta;
  double Lshunt_BS_T2 = Kl / (delta * Cshunt_LP->at(j));
  // Shunt capacitor
  (flip) ? posx += 50 : posx += 50;

  // Node
  NI.setParams(
      QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]),
      posx - 25, 0);
  Schematic.appendNode(NI);

  if (Cshunt_BS_T2 != 0) {
    if (flip) {
      // Shunt resonator
      Cshunt.setParams(
          QString("C%1").arg(++Schematic.NumberComponents[Capacitor]),
          Capacitor, 0, posx - 25, 100);
      Cshunt.val["C"] = num2str(Cshunt_BS_T2, Capacitance);
      Schematic.appendComponent(Cshunt);
    } else {
      // Shunt resonator
      Cshunt.setParams(
          QString("C%1").arg(++Schematic.NumberComponents[Capacitor]),
          Capacitor, 0, posx - 25, 100);
      Cshunt.val["C"] = num2str(Cshunt_BS_T2, Capacitance);
      Schematic.appendComponent(Cshunt);
    }

    Lshunt.setParams(QString("L%1").arg(++Schematic.NumberComponents[Inductor]),
                     Inductor, 0, posx - 25, 50);
    Lshunt.val["L"] = num2str(Lshunt_BS_T2, Inductance);
    Schematic.appendComponent(Lshunt);

    // GND
    Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                     GND, 0, posx - 25, 150);
    Schematic.appendComponent(Ground);

    Schematic.appendWire(Cshunt.ID, 0, Ground.ID, 0);
    Schematic.appendWire(Lshunt.ID, 1, NI.ID, 0);
    Schematic.appendWire(Cshunt.ID, 1, Lshunt.ID, 0);
  }

  if (flip) {
    posx -= 200;
  }

  if (flip) {
    Cseries1.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        90, posx + 75, -50);
    Cseries1.val["C"] = num2str(Cseries1_BS_T2, Capacitance);
    Schematic.appendComponent(Cseries1);

    Lseries1.setParams(
        QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
        -90, posx + 75, -100);
    Lseries1.val["L"] = num2str(Lseries1_BS_T2, Inductance);
    Schematic.appendComponent(Lseries1);

    if (Cshunt_BS_T2 != 0) {
      Lseries2.setParams(
          QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
          -90, posx + 110, 0);
      Lseries2.val["L"] = num2str(Lseries2_BS_T2, Inductance);
      Schematic.appendComponent(Lseries2);

      Cseries2.setParams(
          QString("C%1").arg(++Schematic.NumberComponents[Capacitor]),
          Capacitor, 90, posx + 40, 0);
      Cseries2.val["C"] = num2str(Cseries2_BS_T2, Capacitance);
      Schematic.appendComponent(Cseries2);
    }
  } else {
    Cseries1.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        90, posx + 75, -50);
    Cseries1.val["C"] = num2str(Cseries1_BS_T2, Capacitance);
    Schematic.appendComponent(Cseries1);

    Lseries1.setParams(
        QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
        -90, posx + 75, -100);
    Lseries1.val["L"] = num2str(Lseries1_BS_T2, Inductance);
    Schematic.appendComponent(Lseries1);

    if (Cshunt_BS_T2 != 0) {
      Lseries2.setParams(
          QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
          -90, posx + 110, 0);
      Lseries2.val["L"] = num2str(Lseries2_BS_T2, Inductance);
      Schematic.appendComponent(Lseries2);

      Cseries2.setParams(
          QString("C%1").arg(++Schematic.NumberComponents[Capacitor]),
          Capacitor, 90, posx + 40, 0);
      Cseries2.val["C"] = num2str(Cseries2_BS_T2, Capacitance);
      Schematic.appendComponent(Cseries2);
    }
  }
  //***** Connect components from the previous section *****
  if (flip) {
    while (mapIT.hasNext()) {
      mapIT.next();
      Schematic.appendWire(NI.ID, 0, mapIT.key(), mapIT.value());
    }
    posx += 250;
  } else { // Here it connects all the two resonators to the previous node
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(mapIT.key(), mapIT.value(), Lseries1.ID, 0);
    if (Cshunt_BS_T2 != 0) {
      if (mapIT.hasNext()) {
        mapIT.next();
      }
      Schematic.appendWire(mapIT.key(), mapIT.value(), Lseries2.ID, 0);
    }
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(mapIT.key(), mapIT.value(), Cseries1.ID, 1);
    posx += 50;
  }

  UnconnectedComponents.clear();
  if (flip) {

    UnconnectedComponents[Cseries1.ID] = 0;
    UnconnectedComponents[Lseries1.ID] = 1;

    if (Cshunt_BS_T2 != 0) {
      Schematic.appendWire(Lseries2.ID, 1, Cseries2.ID, 1);
      Schematic.appendWire(NI.ID, 1, Lseries2.ID, 0);

      UnconnectedComponents[Cseries2.ID] = 0;
    }
    Schematic.appendWire(NI.ID, 1, Lseries1.ID, 0);
    Schematic.appendWire(NI.ID, 1, Cseries1.ID, 1);
  } else {
    if (Cshunt_BS_T2 != 0) {
      Schematic.appendWire(Lseries2.ID, 1, Cseries2.ID, 1);
      Schematic.appendWire(NI.ID, 1, Cseries2.ID, 0);
    }

    Schematic.appendWire(NI.ID, 1, Lseries1.ID, 1);
    Schematic.appendWire(NI.ID, 1, Cseries1.ID, 0);

    UnconnectedComponents[NI.ID] = 0;
  }
}

void EllipticFilter::Insert_Bandstop_1_Section(
    int &posx, QMap<QString, unsigned int> &UnconnectedComponents,
    unsigned int j, bool flip, bool CentralSection) {
  ComponentInfo Ground, Cshunt1, Cshunt2, Lshunt1, Lshunt2, Lseries, Cseries;
  NodeInfo NI;
  QMapIterator<QString, unsigned int> mapIT(UnconnectedComponents);

  double Kl = Specification.ZS / (2 * M_PI * Specification.fc);
  double Kc = 1 / (2 * M_PI * Specification.fc * Specification.ZS);
  double delta = Specification.bw / Specification.fc;

  if (CentralSection) {
    double Cseries_BS_T1 = Kc / (delta * Cshunt_LP->at(j));
    double Lseries_BS_T1 = Kl * Cshunt_LP->at(j) * delta;

    // Series resonator
    Cseries.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        90, posx + 25, -50);
    Cseries.val["C"] = num2str(Cseries_BS_T1, Capacitance);
    Schematic.appendComponent(Cseries);

    Lseries.setParams(
        QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
        -90, posx + 25, 0);
    Lseries.val["L"] = num2str(Lseries_BS_T1, Inductance);
    Schematic.appendComponent(Lseries);

    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(mapIT.key(), mapIT.value(), Cseries.ID, 1);

    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(mapIT.key(), mapIT.value(), Lseries.ID, 0);

    UnconnectedComponents.clear();
    UnconnectedComponents[Lseries.ID] = 1;
    UnconnectedComponents[Cseries.ID] = 0;

    posx -= 200;

    return;
  }

  // Scale lowpass prototype values
  double Cseries_BS_T1 = Kc / (delta * Cshunt_LP->at(j));
  double Lseries_BS_T1 = Kl * Cshunt_LP->at(j) * delta;

  double Cshunt1_BS_T1 = Kc * Lseries_LP->at(j) * delta;
  double Lshunt1_BS_T1 = Kl / (delta * Lseries_LP->at(j));

  double Cshunt2_BS_T1 = Kc / (Cseries_LP->at(j) * delta);
  double Lshunt2_BS_T1 = Kl * delta * Cseries_LP->at(j);

  // Shunt capacitor
  (flip) ? posx += 50 : posx += 50;

  if (Lseries_BS_T1 != 0) {
    if (flip) {
      // Series resonator
      Cseries.setParams(
          QString("C%1").arg(++Schematic.NumberComponents[Capacitor]),
          Capacitor, 90, posx - 25, -50);
      Cseries.val["C"] = num2str(Cseries_BS_T1, Capacitance);
      Schematic.appendComponent(Cseries);

      Lseries.setParams(
          QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
          -90, posx - 25, 0);
      Lseries.val["L"] = num2str(Lseries_BS_T1, Inductance);
      Schematic.appendComponent(Lseries);
    } else {
      // Series resonator
      Cseries.setParams(
          QString("C%1").arg(++Schematic.NumberComponents[Capacitor]),
          Capacitor, 90, posx - 25, -50);
      Cseries.val["C"] = num2str(Cseries_BS_T1, Capacitance);
      Schematic.appendComponent(Cseries);

      Lseries.setParams(
          QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor,
          -90, posx - 25, 0);
      Lseries.val["L"] = num2str(Lseries_BS_T1, Inductance);
      Schematic.appendComponent(Lseries);
    }
  } else {
    Schematic.NumberComponents[ConnectionNodes]--;
  }

  if (flip) {
    posx -= 200;
  }

  // Node
  NI.setParams(
      QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]),
      posx + 75, 0);
  Schematic.appendNode(NI);

  if (Lseries_BS_T1 != 0) {
    if (!flip) {
      Schematic.appendWire(Lseries.ID, 0, NI.ID, 0);
      Schematic.appendWire(NI.ID, 0, Cseries.ID, 1);
    } else {
      Schematic.appendWire(Lseries.ID, 1, NI.ID, 0);
      Schematic.appendWire(NI.ID, 0, Cseries.ID, 0);
    }
  } else {
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(NI.ID, 0, mapIT.key(), mapIT.value());
  }

  Cshunt1.setParams(QString("C%1").arg(++Schematic.NumberComponents[Capacitor]),
                    Capacitor, 0, posx + 75, 50);
  Cshunt1.val["C"] = num2str(Cshunt1_BS_T1, Capacitance);
  Schematic.appendComponent(Cshunt1);

  if (Lseries_BS_T1 != 0) {
    Lshunt1.setParams(
        QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor, 0,
        posx + 75, 100);
  } else {
    Lshunt1.setParams(
        QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor, 0,
        posx + 75, 100);
  }
  virtual_nodes++;
  Lshunt1.val["L"] = num2str(Lshunt1_BS_T1, Inductance);
  Schematic.appendComponent(Lshunt1);

  Schematic.appendWire(Cshunt1.ID, 0, Lshunt1.ID, 1);
  Schematic.appendWire(Cshunt1.ID, 1, NI.ID, 1);

  if (Lseries_BS_T1 != 0) {
    Cshunt2.setParams(
        QString("C%1").arg(++Schematic.NumberComponents[Capacitor]), Capacitor,
        0, posx + 40, 150);
    Cshunt2.val["C"] = num2str(Cshunt2_BS_T1, Capacitance);
    Schematic.appendComponent(Cshunt2);

    // GND
    Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                     GND, 0, posx + 40, 200);
    Schematic.appendComponent(Ground);
    Schematic.appendWire(Cshunt2.ID, 0, Ground.ID, 0);

    Lshunt2.setParams(
        QString("L%1").arg(++Schematic.NumberComponents[Inductor]), Inductor, 0,
        posx + 110, 150);
    Lshunt2.val["L"] = num2str(Lshunt2_BS_T1, Inductance);
    Schematic.appendComponent(Lshunt2);

    // GND
    Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                     GND, 0, posx + 110, 200);
    Schematic.appendComponent(Ground);

    // Insert a node
    NodeInfo NodeShunt;
    NodeShunt.setParams(
        QString("N%1").arg(++Schematic.NumberComponents[ConnectionNodes]),
        posx + 75, 130);
    Schematic.appendNode(NodeShunt);

    // Connect shunt element to node
    Schematic.appendWire(Lshunt1.ID, 0, NodeShunt.ID, 1);

    // Connect parallel shunt components to the node
    Schematic.appendWire(Lshunt2.ID, 0, Ground.ID, 0);
    Schematic.appendWire(NodeShunt.ID, 0, Lshunt2.ID, 1);
    Schematic.appendWire(NodeShunt.ID, 0, Cshunt2.ID, 1);
  } else { // Cshunt -> +infty and Lshunt -> 0
    // GND
    Ground.setParams(QString("GND%1").arg(++Schematic.NumberComponents[GND]),
                     GND, 0, posx + 75, 200);
    Schematic.appendComponent(Ground);

    Schematic.appendWire(Lshunt1.ID, 0, Ground.ID, 0);
  }

  //***** Connect components from the previous section *****
  if (flip) {
    if (Lseries_BS_T1 != 0) {
      if (mapIT.hasNext()) {
        mapIT.next();
      }
      Schematic.appendWire(mapIT.key(), mapIT.value(), Cseries.ID, 1);

      if (mapIT.hasNext()) {
        mapIT.next();
      }
      Schematic.appendWire(Lseries.ID, 0, mapIT.key(), mapIT.value());
    }

    posx += 250;
  } else {
    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(NI.ID, 0, mapIT.key(), mapIT.value());

    if (mapIT.hasNext()) {
      mapIT.next();
    }
    Schematic.appendWire(NI.ID, 0, mapIT.key(), mapIT.value());
    posx += 50;
  }

  UnconnectedComponents.clear();
  if (flip) {
    UnconnectedComponents[NI.ID] = 0;
  } else {
    UnconnectedComponents[Lseries.ID] = 1;
    UnconnectedComponents[Cseries.ID] = 0;
  }
}
