/// @file LadderNetlist.cpp
/// @brief Builds an abstract schematic from a lowpass ladder prototype
/// (implementation)
/// @license GPL-3.0-or-later

#include "LadderNetlist.h"

#include <algorithm>
#include <cmath>

namespace LadderNet {

namespace {

const double PI = 3.14159265358979323846;
const double U = 50.0; // Grid unit (distance between the pins of a component)

//*****************************************************************************
//  Series/parallel networks
//*****************************************************************************
struct Net {
  enum Kind { Elem, Series, Parallel } kind = Elem;
  char type = 'L';        // 'L' or 'C' (Elem only)
  double val = 0;         // Value (Elem only)
  std::vector<Net> kids;  // Series and Parallel only
};

Net makeElem(char type, double val) {
  Net n;
  n.kind = Net::Elem;
  n.type = type;
  n.val = val;
  return n;
}

Net makeGroup(Net::Kind kind, std::vector<Net> kids) {
  Net n;
  n.kind = kind;
  // Flatten groups of the same kind: Series(Series(a,b),c) = Series(a,b,c)
  for (Net &k : kids) {
    if (k.kind == kind) {
      for (Net &kk : k.kids) {
        n.kids.push_back(kk);
      }
    } else {
      n.kids.push_back(k);
    }
  }
  return n;
}

// Replaces every prototype element by its frequency-transformed network.
// Prototype elements are normalised to wp = 1 rad/s and 1 ohm
Net transform(const Net &n, const Params &P) {
  if (n.kind != Net::Elem) {
    std::vector<Net> kids;
    for (const Net &k : n.kids) {
      kids.push_back(transform(k, P));
    }
    return makeGroup(n.kind, kids);
  }

  const double Z = P.ZS;
  const double w0 = 2.0 * PI * P.fc;
  const double d = (P.fc > 0) ? P.bw / P.fc : 1.0;
  const double v = n.val;

  if (n.type == 'L') {
    switch (P.cls) {
    case FilterClass::Lowpass:
      return makeElem('L', Z * v / w0);
    case FilterClass::Highpass:
      return makeElem('C', 1.0 / (Z * v * w0));
    case FilterClass::Bandpass:
      return makeGroup(Net::Series, {makeElem('L', Z * v / (d * w0)),
                                     makeElem('C', d / (Z * v * w0))});
    case FilterClass::Bandstop:
      return makeGroup(Net::Parallel, {makeElem('C', 1.0 / (Z * v * d * w0)),
                                       makeElem('L', Z * v * d / w0)});
    }
  } else {
    switch (P.cls) {
    case FilterClass::Lowpass:
      return makeElem('C', v / (Z * w0));
    case FilterClass::Highpass:
      return makeElem('L', Z / (v * w0));
    case FilterClass::Bandpass:
      return makeGroup(Net::Parallel, {makeElem('C', v / (Z * d * w0)),
                                       makeElem('L', Z * d / (v * w0))});
    case FilterClass::Bandstop:
      return makeGroup(Net::Series, {makeElem('L', Z / (v * d * w0)),
                                     makeElem('C', v * d / (Z * w0))});
    }
  }
  return n;
}

//*****************************************************************************
//  Layout
//*****************************************************************************
// Dimensions of a network along the signal path (Lg), perpendicular to it (Ex)
// and the distance from the edge to the line where the terminals are (mo).
// sgn=+1: the parallel branches are stacked after the first one (down or
// right). sgn=-1: they are stacked before (up or left)
struct Dim {
  double Lg, Ex, mo;
};

Dim dimension(const Net &n, int sgn) {
  if (n.kind == Net::Elem) {
    return {U, U, U / 2};
  }
  if (n.kind == Net::Series) {
    Dim r = {0, 0, 0};
    double below = 0;
    for (const Net &k : n.kids) {
      Dim d = dimension(k, sgn);
      r.Lg += d.Lg;
      r.mo = std::max(r.mo, d.mo);
      below = std::max(below, d.Ex - d.mo);
    }
    r.Ex = r.mo + below;
    return r;
  }
  // Parallel: the terminals are on the line of the first child
  std::vector<Dim> ds;
  Dim r = {0, 0, 0};
  for (const Net &k : n.kids) {
    Dim d = dimension(k, sgn);
    ds.push_back(d);
    r.Lg = std::max(r.Lg, d.Lg);
    r.Ex += d.Ex;
  }
  r.Lg += U; // Room for the nodes at both ends
  if (sgn > 0) {
    r.mo = ds[0].mo;
  } else {
    r.mo = r.Ex - (ds[0].Ex - ds[0].mo);
  }
  return r;
}

struct Terminal {
  std::string id;
  int port;
};

struct TwoTerm {
  Terminal a, b; // Entry and exit
};

class Builder {
public:
  explicit Builder(Circuit &c) : circ(c) {}

  bool horiz = true; ///< true: the signal path is horizontal. false: vertical

  // Places the network. 'a0' is the coordinate where the network starts along
  // the signal path and 'line' is the coordinate (perpendicular) of the line
  // where the terminals are
  TwoTerm place(const Net &n, double a0, double line, int sgn) {
    if (n.kind == Net::Elem) {
      Comp c;
      c.kind = (n.type == 'L') ? CompKind::Inductor : CompKind::Capacitor;
      c.id = newId(c.kind);
      c.rotation = horiz ? -90 : 0;
      c.value = n.val;
      xy(a0 + U / 2, line, c.x, c.y);
      circ.comps.push_back(c);
      // Pin 1 is the first one along the path (left or top); pin 0 is the last
      return {{c.id, 1}, {c.id, 0}};
    }

    if (n.kind == Net::Series) {
      TwoTerm res;
      double a = a0;
      for (size_t i = 0; i < n.kids.size(); i++) {
        TwoTerm t = place(n.kids[i], a, line, sgn);
        a += dimension(n.kids[i], sgn).Lg;
        if (i == 0) {
          res.a = t.a;
        } else {
          wire(res.b, t.a);
        }
        res.b = t.b;
      }
      return res;
    }

    // Parallel
    Dim dm = dimension(n, sgn);
    Node A, B;
    A.id = newNodeId();
    B.id = newNodeId();
    xy(a0, line, A.x, A.y);
    xy(a0 + dm.Lg, line, B.x, B.y);
    circ.nodes.push_back(A);
    circ.nodes.push_back(B);

    double childLine = line;
    Dim prev = {0, 0, 0};
    for (size_t i = 0; i < n.kids.size(); i++) {
      Dim d = dimension(n.kids[i], sgn);
      if (i > 0) {
        if (sgn > 0) {
          childLine += (prev.Ex - prev.mo) + d.mo;
        } else {
          childLine -= prev.mo + (d.Ex - d.mo);
        }
      }
      TwoTerm t = place(n.kids[i], a0 + U / 2, childLine, sgn);
      // A wire is drawn as a vertical segment at the x of its first end,
      // followed by a horizontal segment. The nodes are the first end of both
      // wires, so that the elbows are at the nodes and the group is symmetric
      wire({A.id, 0}, t.a);
      wire({B.id, 0}, t.b);
      prev = d;
    }
    return {{A.id, 0}, {B.id, 0}};
  }

  void wire(const Terminal &p, const Terminal &q) {
    circ.wires.push_back({p.id, p.port, q.id, q.port});
  }

  std::string newNodeId() { return "N" + std::to_string(++nodeCount); }

  std::string newId(CompKind k) {
    switch (k) {
    case CompKind::Inductor:
      return "L" + std::to_string(++lCount);
    case CompKind::Capacitor:
      return "C" + std::to_string(++cCount);
    case CompKind::Ground:
      return "GND" + std::to_string(++gCount);
    default:
      return "T" + std::to_string(++tCount);
    }
  }

  int lCount = 0, cCount = 0, gCount = 0, tCount = 0, nodeCount = 0;

private:
  Circuit &circ;

  void xy(double along, double across, double &x, double &y) const {
    if (horiz) {
      x = along;
      y = across;
    } else {
      x = across;
      y = along;
    }
  }
};

struct Item {
  bool shunt; // true: shunt branch to ground. false: series arm
  Net net;    // Prototype network
};

} // namespace

double frequencyToPrototype(FilterClass cls, double f, double fc, double bw) {
  if (!(f > 0) || !(fc > 0)) {
    return 0;
  }
  const double d = bw / fc;
  switch (cls) {
  case FilterClass::Lowpass:
    return f / fc;
  case FilterClass::Highpass:
    return fc / f;
  case FilterClass::Bandpass: {
    if (!(d > 0)) {
      return 0;
    }
    return std::fabs(f / fc - fc / f) / d;
  }
  case FilterClass::Bandstop: {
    double x = std::fabs(f / fc - fc / f);
    if (!(d > 0) || x == 0) {
      return 0;
    }
    return d / x;
  }
  }
  return 0;
}

double prototypeToFrequency(FilterClass cls, double w, double fc, double bw) {
  const double d = bw / fc;
  switch (cls) {
  case FilterClass::Lowpass:
    return w * fc;
  case FilterClass::Highpass:
    return fc / w;
  case FilterClass::Bandpass: {
    double x = w * d;
    return fc * (x + std::sqrt(x * x + 4.0)) / 2.0;
  }
  case FilterClass::Bandstop: {
    double x = d / w;
    return fc * (x + std::sqrt(x * x + 4.0)) / 2.0;
  }
  }
  return 0;
}

Circuit buildFilter(const LadderProto::Ladder &proto, const Params &P) {
  Circuit circ;

  // Sequence of prototype branches, from the source: Cshunt0 Arm0 Cshunt1 ...
  std::vector<Item> items;
  const size_t n = proto.L.size();
  for (size_t i = 0; i <= n; i++) {
    Item shuntC;
    if (P.firstShunt) {
      shuntC.shunt = true;
      shuntC.net = makeElem('C', proto.Cshunt[i]);
    } else {
      // Dual network: shunt capacitor -> series inductor
      shuntC.shunt = false;
      shuntC.net = makeElem('L', proto.Cshunt[i]);
    }
    items.push_back(shuntC);

    if (i < n) {
      Item arm;
      if (P.firstShunt) {
        arm.shunt = false;
        if (proto.Carm[i] > 0) {
          arm.net = makeGroup(Net::Parallel, {makeElem('L', proto.L[i]),
                                              makeElem('C', proto.Carm[i])});
        } else {
          arm.net = makeElem('L', proto.L[i]);
        }
      } else {
        // Dual network: parallel LC arm -> series LC shunt branch
        arm.shunt = true;
        if (proto.Carm[i] > 0) {
          arm.net = makeGroup(Net::Series, {makeElem('L', proto.Carm[i]),
                                            makeElem('C', proto.L[i])});
        } else {
          arm.net = makeElem('C', proto.L[i]);
        }
      }
      items.push_back(arm);
    }
  }

  Builder bld(circ);

  // Source
  Comp T1;
  T1.id = "T1";
  T1.kind = CompKind::Term;
  T1.rotation = 0;
  T1.x = 0;
  T1.y = 0;
  T1.value = P.ZS;
  circ.comps.push_back(T1);

  Terminal cur = {"T1", 0};
  double x = 2 * U;

  for (const Item &it : items) {
    Net phys = transform(it.net, P);
    if (!it.shunt) {
      // Series arm on the rail. The branches of a parallel network are stacked
      // upwards, to avoid the shunt branches
      Dim d = dimension(phys, -1);
      bld.horiz = true;
      TwoTerm t = bld.place(phys, x, 0, -1);
      bld.wire(cur, t.a);
      cur = t.b;
      x += d.Lg + U;
    } else {
      // Shunt branch: junction on the rail and branch hanging down to ground
      Node nd;
      nd.id = bld.newNodeId();
      nd.x = x;
      nd.y = 0;
      circ.nodes.push_back(nd);
      bld.wire(cur, {nd.id, 0});

      Dim d = dimension(phys, +1);
      bld.horiz = false;
      TwoTerm t = bld.place(phys, U / 2, x, +1);
      bld.wire({nd.id, 0}, t.a);

      Comp g;
      g.kind = CompKind::Ground;
      g.id = bld.newId(CompKind::Ground);
      g.rotation = 0;
      g.x = x;
      g.y = U / 2 + d.Lg + U / 2;
      g.value = 0;
      circ.comps.push_back(g);
      bld.wire(t.b, {g.id, 0});

      cur = {nd.id, 0};
      x += (d.Ex - d.mo) + U;
    }
  }

  // Load
  Comp T2;
  T2.id = "T2";
  T2.kind = CompKind::Term;
  T2.rotation = 180;
  T2.x = x + U / 2;
  T2.y = 0;
  T2.value = P.ZS;
  circ.comps.push_back(T2);
  bld.wire(cur, {"T2", 0});

  return circ;
}

} // namespace LadderNet
