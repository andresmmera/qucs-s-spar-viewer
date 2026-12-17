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

Dim dimension(const Net &n, int sgn);

// Branches of a parallel group, widest first (stable). The widest one is placed
// on the signal line, so the wires that join the group to the rest of the
// circuit are as short as possible
std::vector<const Net *> orderedBranches(const Net &n) {
  std::vector<const Net *> kids;
  for (const Net &k : n.kids) {
    kids.push_back(&k);
  }
  std::stable_sort(kids.begin(), kids.end(), [](const Net *a, const Net *b) {
    return dimension(*a, 1).Lg > dimension(*b, 1).Lg;
  });
  return kids;
}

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
  for (const Net *k : orderedBranches(n)) {
    Dim d = dimension(*k, sgn);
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
  // where the terminals are. If the network is a parallel group, 'entry' can
  // be an existing node (placed at a0) to be used as the entry of the group,
  // instead of creating a new one
  TwoTerm place(const Net &n, double a0, double line, int sgn,
                const Terminal *entry = nullptr) {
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
    if (entry) {
      A.id = entry->id; // Existing node
    } else {
      A.id = newNodeId();
      xy(a0, line, A.x, A.y);
      circ.nodes.push_back(A);
    }
    B.id = newNodeId();
    xy(a0 + dm.Lg, line, B.x, B.y);
    circ.nodes.push_back(B);

    const std::vector<const Net *> branches = orderedBranches(n);
    const double inner = dm.Lg - U; // Length of the longest branch

    double childLine = line;
    Dim prev = {0, 0, 0};
    for (size_t i = 0; i < branches.size(); i++) {
      Dim d = dimension(*branches[i], sgn);
      if (i > 0) {
        if (sgn > 0) {
          childLine += (prev.Ex - prev.mo) + d.mo;
        } else {
          childLine -= prev.mo + (d.Ex - d.mo);
        }
      }
      // The shorter branches are centered, so both ends look the same
      TwoTerm t = place(*branches[i], a0 + U / 2 + (inner - d.Lg) / 2,
                        childLine, sgn);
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

  // Compact layout, as in the elliptic filters: the junction of a shunt branch
  // is also the entry of the next series arm (and the exit of a parallel arm is
  // the junction of the next shunt branch). The components are separated from
  // the junctions by wires of G units.
  const double G = U / 2;

  Terminal cur = {"T1", 0};
  bool curIsNode = false;      // The current rail terminal is a junction
  double curX = 10;            // Position of the current rail terminal (the
                               // pin of T1 is 10 units from its center)
  bool haveShunt = false;      // Position and extent of the last shunt branch
  double lastShuntX = 0;
  double lastShuntRight = 0;

  for (const Item &it : items) {
    Net phys = transform(it.net, P);
    if (!it.shunt) {
      // Series arm on the rail. The branches of a parallel network are stacked
      // upwards, to avoid the shunt branches
      Dim d = dimension(phys, -1);
      bld.horiz = true;
      const bool parallel = (phys.kind == Net::Parallel);

      TwoTerm t;
      double a0;
      if (parallel && curIsNode) {
        // The entry of the arm is the junction of the previous shunt branch
        a0 = curX;
        t = bld.place(phys, a0, 0, -1, &cur);
      } else {
        a0 = curX + G;
        t = bld.place(phys, a0, 0, -1);
        bld.wire(cur, t.a);
      }
      cur = t.b;
      curIsNode = parallel; // The exit of a parallel arm is a node
      curX = a0 + d.Lg;
    } else {
      // Shunt branch: junction on the rail and branch hanging down to ground
      Dim d = dimension(phys, +1);
      double x = curIsNode ? curX : curX + G;
      // Wide branches must not touch the previous one
      if (haveShunt) {
        x = std::max(x, lastShuntX + lastShuntRight + d.mo + G);
      }

      Terminal node;
      if (curIsNode && std::fabs(x - curX) < 1e-9) {
        node = cur; // Reuse the exit node of the previous arm
      } else {
        Node nd;
        nd.id = bld.newNodeId();
        nd.x = x;
        nd.y = 0;
        circ.nodes.push_back(nd);
        node = {nd.id, 0};
        bld.wire(cur, node);
      }

      bld.horiz = false;
      TwoTerm t = bld.place(phys, U / 2, x, +1);
      bld.wire(node, t.a);

      // The Qucs-S exporter doesn't route the wires to ground. It relies on the
      // ground symbol touching the last terminal of the branch. A component pin
      // is 25 units from the symbol of the schematic, but a node is 20, because
      // the symbols of Qucs-S (pins at +-30) are longer than the ones used here
      // (pins at +-25)
      bool endsInNode = false;
      for (const Node &n : circ.nodes) {
        if (n.id == t.b.id) {
          endsInNode = true;
        }
      }

      Comp g;
      g.kind = CompKind::Ground;
      g.id = bld.newId(CompKind::Ground);
      g.rotation = 0;
      g.x = x;
      g.y = U / 2 + d.Lg + (endsInNode ? 20 : 25);
      g.value = 0;
      circ.comps.push_back(g);
      bld.wire(t.b, {g.id, 0});

      cur = node;
      curIsNode = true;
      curX = x;
      haveShunt = true;
      lastShuntX = x;
      lastShuntRight = d.Ex - d.mo;
    }
  }

  // Load. The pin of T2 is 10 units from its center
  Comp T2;
  T2.id = "T2";
  T2.kind = CompKind::Term;
  T2.rotation = 180;
  T2.x = curX + G + 10;
  T2.y = 0;
  T2.value = P.ZS;
  circ.comps.push_back(T2);
  bld.wire(cur, {"T2", 0});

  return circ;
}

} // namespace LadderNet
