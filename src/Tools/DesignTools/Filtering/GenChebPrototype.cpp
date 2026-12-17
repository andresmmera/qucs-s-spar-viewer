/// @file GenChebPrototype.cpp
/// @brief Generalized Chebyshev (pseudo-elliptic) lowpass prototype synthesis
/// (implementation)
/// @license GPL-3.0-or-later

#include "GenChebPrototype.h"

#include <algorithm>
#include <cmath>
#include <complex>

/* Method
 *
 * 1) Characteristic function (Cameron). With transmission zeros at +-z_k and
 *    the rest at infinity, F(w) = cosh(sum acosh(x_k)), where
 *    x_k = (w - 1/z_k)/(1 - w/z_k). Expanding the product in terms of w and
 *    sqrt(w^2 - 1) gives F(w) = P(w)/Pz(w), where P is a polynomial of degree
 *    n and Pz(w) = prod (1 - w^2/z_k^2).
 *
 * 2) |S21|^2 = 1/(1 + e^2 F^2) -> S21(s) = Pz(s)/E(s), with
 *    E(s)E(-s) = Pz(s)^2 - e^2 Q(s)^2, where Q(s) = sum p_i (-1)^((i-1)/2) s^i.
 *    The Hurwitz polynomial E is built from the left half plane roots. The
 *    reflection coefficient is S11 = F/E, with F = -+ e Q(s).
 *
 * 3) Darlington synthesis. The reactance function of the shunt-first ladder is
 *    Y11 = (Odd(E) - F)/Even(E) = s a(x)/b(x), with x = s^2. Each arm is
 *    extracted removing a shunt capacitor and a series element:
 *      - Finite zero: partial capacitor removal that moves a zero of Y11 to the
 *        zero frequency, then full removal of the pole as a parallel LC.
 *      - Zero at infinity: complete capacitor removal followed by a series L.
 *    The order in which zeros are removed matters for the sign of the element
 *    values. All the orderings are tried and the best one is chosen.
 */

namespace LadderProto {

namespace {

typedef long double ld;
typedef std::complex<ld> cld;
typedef std::vector<ld> Poly; // Ascending coefficients

const ld PI_LD = 3.14159265358979323846264338327950288L;

Poly polyMul(const Poly &a, const Poly &b) {
  Poly r(a.size() + b.size() - 1, 0.0L);
  for (size_t i = 0; i < a.size(); i++) {
    for (size_t j = 0; j < b.size(); j++) {
      r[i + j] += a[i] * b[j];
    }
  }
  return r;
}

Poly polyAdd(const Poly &a, const Poly &b) {
  Poly r(std::max(a.size(), b.size()), 0.0L);
  for (size_t i = 0; i < a.size(); i++) {
    r[i] += a[i];
  }
  for (size_t i = 0; i < b.size(); i++) {
    r[i] += b[i];
  }
  return r;
}

Poly polyScale(const Poly &a, ld k) {
  Poly r(a);
  for (ld &v : r) {
    v *= k;
  }
  return r;
}

ld polyEval(const Poly &p, ld x) {
  ld y = 0;
  for (int i = static_cast<int>(p.size()) - 1; i >= 0; i--) {
    y = y * x + p[i];
  }
  return y;
}

// Divides p(x) by (x - r) and returns the quotient (remainder is discarded)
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

// Roots of a real polynomial (ascending coefficients) using the Aberth method
bool polyRoots(const Poly &c, std::vector<cld> &roots) {
  const int n = static_cast<int>(c.size()) - 1;
  if (n < 1 || c[n] == 0) {
    return false;
  }
  ld r = powl(fabsl(c[0] / c[n]), 1.0L / n);
  if (!(r > 0) || !std::isfinite(static_cast<double>(r))) {
    r = 1.0L;
  }
  roots.assign(n, cld(0, 0));
  for (int k = 0; k < n; k++) {
    roots[k] = std::polar(r, 2.0L * PI_LD * k / n + 0.7L);
  }

  bool converged = false;
  for (int iter = 0; iter < 2000 && !converged; iter++) {
    ld maxCorr = 0;
    for (int k = 0; k < n; k++) {
      cld z = roots[k];
      cld p = c[n], dp = 0;
      for (int i = n - 1; i >= 0; i--) {
        dp = dp * z + p;
        p = p * z + c[i];
      }
      if (std::abs(dp) == 0) {
        z += cld(1e-6L, 1e-6L);
        continue;
      }
      cld w = p / dp;
      cld s = 0;
      for (int j = 0; j < n; j++) {
        if (j != k) {
          s += 1.0L / (z - roots[j]);
        }
      }
      cld corr = w / (1.0L - w * s);
      roots[k] = z - corr;
      maxCorr = std::max(maxCorr, std::abs(corr) / (std::abs(roots[k]) + 1e-300L));
    }
    converged = (maxCorr < 1e-17L);
  }

  // A few Newton iterations to polish the roots
  for (int pass = 0; pass < 3; pass++) {
    for (int k = 0; k < n; k++) {
      cld z = roots[k];
      cld p = c[n], dp = 0;
      for (int i = n - 1; i >= 0; i--) {
        dp = dp * z + p;
        p = p * z + c[i];
      }
      if (std::abs(dp) > 0) {
        roots[k] = z - p / dp;
      }
    }
  }
  for (const cld &z : roots) {
    if (!std::isfinite(static_cast<double>(z.real())) ||
        !std::isfinite(static_cast<double>(z.imag()))) {
      return false;
    }
  }
  return true;
}

// Everything that depends only on (order, ripple, zeros)
struct Characteristic {
  int N = 0;
  int m = 0;               // Finite zero pairs
  ld eps = 0;              // Ripple factor
  std::vector<ld> z;       // Zero frequencies (sorted ascending)
  Poly P;                  // Numerator of F(w), ascending in w
  Poly Ds, Fs;             // Monic Hurwitz polynomial and reflection numerator
};

// F(w) = P(w)/Pz(w) at a given w (denominator returned too)
ld evalPz(const Characteristic &ch, ld w) {
  ld d = 1;
  for (ld zk : ch.z) {
    d *= (1.0L - w * w / (zk * zk));
  }
  return d;
}

bool buildCharacteristic(int N, double rippleDB, const std::vector<double> &zin,
                         Characteristic &ch, std::string &err) {
  ch = Characteristic();
  ch.N = N;
  ch.m = static_cast<int>(zin.size());
  for (double v : zin) {
    ch.z.push_back(v);
  }
  std::sort(ch.z.begin(), ch.z.end());
  ch.eps = sqrtl(powl(10.0L, rippleDB / 10.0L) - 1.0L);

  // Numerator of the characteristic function
  Poly Pp(1, 1.0L), Qp(1, 0.0L);
  const Poly wsq1 = {-1.0L, 0.0L, 1.0L}; // w^2 - 1
  auto step = [&](const Poly &c1, ld c2) {
    Poly Pn = polyAdd(polyMul(Pp, c1), polyScale(polyMul(Qp, wsq1), c2));
    Poly Qn = polyAdd(polyScale(Pp, c2), polyMul(Qp, c1));
    Pp = Pn;
    Qp = Qn;
  };
  for (ld zk : ch.z) {
    ld c2 = sqrtl(1.0L - 1.0L / (zk * zk));
    step(Poly{-1.0L / zk, 1.0L}, c2); // Zero at +zk
    step(Poly{1.0L / zk, 1.0L}, c2);  // Zero at -zk
  }
  for (int i = 0; i < N - 2 * ch.m; i++) {
    step(Poly{0.0L, 1.0L}, 1.0L); // Zero at infinity
  }
  ch.P = Pp;
  ch.P.resize(N + 1, 0.0L);

  // DD(y) = Pz(y)^2 - e^2 y R(y)^2, y = s^2
  Poly PzY(1, 1.0L);
  for (ld zk : ch.z) {
    PzY = polyMul(PzY, Poly{1.0L, 1.0L / (zk * zk)});
  }
  Poly R((N - 1) / 2 + 1, 0.0L);
  for (int i = 1; i <= N; i += 2) {
    ld sign = (((i - 1) / 2) % 2 == 0) ? 1.0L : -1.0L;
    R[(i - 1) / 2] = ch.P[i] * sign;
  }
  Poly yR2 = polyMul(Poly{0.0L, 1.0L}, polyMul(R, R));
  Poly DD = polyAdd(polyMul(PzY, PzY), polyScale(yR2, -ch.eps * ch.eps));
  DD.resize(N + 1, 0.0L);

  std::vector<cld> yRoots;
  if (!polyRoots(DD, yRoots)) {
    err = "Numerical failure computing the poles of the response.";
    return false;
  }

  // Left half plane poles: s = -sqrt(y)
  std::vector<cld> sRoots;
  for (const cld &y : yRoots) {
    sRoots.push_back(-std::sqrt(y));
  }

  // Monic Hurwitz polynomial
  std::vector<cld> d(1, cld(1, 0));
  for (const cld &sr : sRoots) {
    std::vector<cld> nd(d.size() + 1, cld(0, 0));
    for (size_t i = 0; i < d.size(); i++) {
      nd[i + 1] += d[i];
      nd[i] -= sr * d[i];
    }
    d = nd;
  }
  ch.Ds.resize(N + 1);
  for (int i = 0; i <= N; i++) {
    ch.Ds[i] = d[i].real();
  }

  // Reflection numerator, normalised to the monic denominator
  ld pN = ch.P[N];
  if (pN == 0) {
    err = "Numerical failure: degenerate characteristic polynomial.";
    return false;
  }
  ld qN = pN * ((((N - 1) / 2) % 2 == 0) ? 1.0L : -1.0L);
  ld sgn = (qN > 0) ? 1.0L : -1.0L;
  ch.Fs.assign(N + 1, 0.0L);
  for (int i = 1; i <= N; i += 2) {
    ld sign = (((i - 1) / 2) % 2 == 0) ? 1.0L : -1.0L;
    ch.Fs[i] = -sgn * ch.P[i] * sign / fabsl(pN);
  }
  return true;
}

struct LadderLD {
  std::vector<ld> Cshunt, L, Carm;
};

// Extracts the ladder. 'order' contains, for every arm, the index of the finite
// zero to be removed or -1 for a zero at infinity
bool extractLadder(const Characteristic &ch, const std::vector<int> &order,
                   LadderLD &out) {
  const int A = (ch.N - 1) / 2;
  Poly a(A + 1), b(A + 1);
  for (int i = 0; i <= A; i++) {
    b[i] = ch.Ds[2 * i];
    a[i] = ch.Ds[2 * i + 1] - ch.Fs[2 * i + 1];
  }
  out = LadderLD();

  for (int idx : order) {
    const size_t d = a.size() - 1;
    if (d < 1) {
      return false;
    }
    if (idx < 0) {
      // Zero at infinity: full removal of the shunt capacitor and a series L
      ld c = a[d] / b[d];
      Poly a2(d);
      for (size_t i = 0; i < d; i++) {
        a2[i] = a[i] - c * b[i];
      }
      ld L = b[d] / a2[d - 1];
      Poly nb(d);
      for (size_t i = 0; i < d; i++) {
        nb[i] = b[i] - (i >= 1 ? L * a2[i - 1] : 0.0L);
      }
      out.Cshunt.push_back(c);
      out.L.push_back(L);
      out.Carm.push_back(0.0L);
      a = a2;
      b = nb;
    } else {
      ld wz = ch.z[idx];
      ld xz = -wz * wz;
      ld c = polyEval(a, xz) / polyEval(b, xz);
      Poly a2(a.size());
      for (size_t i = 0; i < a.size(); i++) {
        a2[i] = a[i] - c * b[i];
      }
      Poly q = polyDeflate(a2, xz);
      ld k = polyEval(b, xz) / (xz * polyEval(q, xz));
      out.Cshunt.push_back(c);
      out.Carm.push_back(1.0L / k);
      out.L.push_back(k / (wz * wz));
      Poly num(b.size());
      for (size_t i = 0; i < b.size(); i++) {
        num[i] = b[i] - ((i >= 1 && i - 1 < q.size()) ? k * q[i - 1] : 0.0L);
      }
      b = polyDeflate(num, xz);
      a = q;
    }
  }
  out.Cshunt.push_back(a[0] / b[0]);

  for (size_t i = 0; i < out.L.size(); i++) {
    if (!std::isfinite(static_cast<double>(out.Cshunt[i])) ||
        !std::isfinite(static_cast<double>(out.L[i])) ||
        !std::isfinite(static_cast<double>(out.Carm[i]))) {
      return false;
    }
  }
  return std::isfinite(static_cast<double>(out.Cshunt.back()));
}

ld ladderS21LD(const LadderLD &lad, ld w) {
  cld s(0.0L, w);
  cld A(1, 0), B(0, 0), C(0, 0), D(1, 0);
  const size_t n = lad.L.size();
  for (size_t i = 0; i <= n; i++) {
    cld y = s * lad.Cshunt[i];
    C += D * y;
    A += B * y;
    if (i < n) {
      cld Z;
      if (lad.Carm[i] > 0) {
        Z = 1.0L / (1.0L / (s * lad.L[i]) + s * lad.Carm[i]);
      } else {
        Z = s * lad.L[i];
      }
      B += A * Z;
      D += C * Z;
    }
  }
  return std::abs(2.0L / (A + B + C + D));
}

ld referenceS21(const Characteristic &ch, ld w) {
  ld pz = evalPz(ch, w);
  if (fabsl(pz) < 1e-9L) {
    return -1.0L;
  }
  ld F = polyEval(ch.P, w) / pz;
  return 1.0L / sqrtl(1.0L + ch.eps * ch.eps * F * F);
}

// Maximum deviation (dB) between the ladder and the ideal response
double responseError(const Characteristic &ch, const LadderLD &lad) {
  std::vector<ld> freqs = {0.1L, 0.3L, 0.55L, 0.8L, 0.93L, 1.0L,
                           1.1L, 1.4L, 2.0L,  3.5L, 7.0L};
  // Points between the zeros are useful to check the stopband
  for (size_t i = 0; i + 1 < ch.z.size(); i++) {
    freqs.push_back(0.5L * (ch.z[i] + ch.z[i + 1]));
  }
  ld maxerr = 0;
  for (ld w : freqs) {
    ld ref = referenceS21(ch, w);
    ld got = ladderS21LD(lad, w);
    if (ref > 1e-7L && got > 0) {
      maxerr = std::max(maxerr, fabsl(20.0L * log10l(got / ref)));
    }
  }
  return static_cast<double>(maxerr);
}

ld minElement(const LadderLD &lad) {
  ld mn = lad.Cshunt[0];
  for (ld x : lad.Cshunt) {
    mn = std::min(mn, x);
  }
  for (size_t i = 0; i < lad.L.size(); i++) {
    mn = std::min(mn, lad.L[i]);
    if (lad.Carm[i] != 0) {
      mn = std::min(mn, lad.Carm[i]);
    }
  }
  return mn;
}

} // namespace

bool designGeneralizedChebyshev(int order, double rippleDB,
                                const std::vector<double> &zeros, Ladder &out,
                                std::string &error) {
  error.clear();
  if (order < 3 || order > 11 || (order % 2) == 0) {
    error = "The order must be odd and between 3 and 11.";
    return false;
  }
  if (!(rippleDB > 0) || rippleDB > 3.0) {
    error = "The passband ripple must be between 0 and 3 dB.";
    return false;
  }
  const int m = static_cast<int>(zeros.size());
  const int A = (order - 1) / 2;
  if (m > A) {
    error = "Order " + std::to_string(order) + " supports up to " +
            std::to_string(A) + " transmission zero(s). Increase the order or "
                                "remove zeros.";
    return false;
  }
  std::vector<double> sorted = zeros;
  std::sort(sorted.begin(), sorted.end());
  for (size_t i = 0; i < sorted.size(); i++) {
    if (!(sorted[i] > 1.0 + 1e-6)) {
      error = "A transmission zero lies inside the passband.";
      return false;
    }
    if (sorted[i] > 1e4) {
      error = "A transmission zero is too far from the passband.";
      return false;
    }
    if (i > 0 && sorted[i] - sorted[i - 1] < 1e-4) {
      error = "Two transmission zeros are too close to each other.";
      return false;
    }
  }

  Characteristic ch;
  if (!buildCharacteristic(order, rippleDB, sorted, ch, error)) {
    return false;
  }

  // Arm sequence candidates: -1 (zero at infinity) and 0..m-1 (finite zeros)
  std::vector<int> seq;
  for (int i = 0; i < A - m; i++) {
    seq.push_back(-1);
  }
  for (int i = 0; i < m; i++) {
    seq.push_back(i);
  }
  std::sort(seq.begin(), seq.end());

  bool found = false;
  bool anyFinite = false;
  ld bestMin = 0;
  LadderLD best;
  do {
    LadderLD lad;
    if (!extractLadder(ch, seq, lad)) {
      continue;
    }
    anyFinite = true;
    ld mn = minElement(lad);
    if (mn > 0 && (!found || mn > bestMin) && responseError(ch, lad) < 1e-3) {
      found = true;
      bestMin = mn;
      best = lad;
    }
  } while (std::next_permutation(seq.begin(), seq.end()));

  if (!found) {
    if (anyFinite) {
      error = "No LC ladder with positive element values exists for these "
              "transmission zeros. Try placing the zeros farther from the "
              "passband, using fewer zeros or increasing the order.";
    } else {
      error = "Numerical failure during the ladder synthesis.";
    }
    return false;
  }

  out = Ladder();
  for (ld v : best.Cshunt) {
    out.Cshunt.push_back(static_cast<double>(v));
  }
  for (ld v : best.L) {
    out.L.push_back(static_cast<double>(v));
  }
  for (ld v : best.Carm) {
    out.Carm.push_back(static_cast<double>(v));
  }
  return true;
}

double generalizedChebyshevS21(int order, double rippleDB,
                               const std::vector<double> &zeros, double w) {
  Characteristic ch;
  std::string err;
  std::vector<double> sorted = zeros;
  std::sort(sorted.begin(), sorted.end());
  if (!buildCharacteristic(order, rippleDB, sorted, ch, err)) {
    return -1.0;
  }
  return static_cast<double>(referenceS21(ch, w));
}

double ladderS21(const Ladder &lad, double w) {
  LadderLD l;
  for (double v : lad.Cshunt) {
    l.Cshunt.push_back(v);
  }
  for (double v : lad.L) {
    l.L.push_back(v);
  }
  for (double v : lad.Carm) {
    l.Carm.push_back(v);
  }
  return static_cast<double>(ladderS21LD(l, w));
}

} // namespace LadderProto
