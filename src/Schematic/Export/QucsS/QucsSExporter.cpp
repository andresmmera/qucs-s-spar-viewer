/// @file QucsSExporter.cpp
/// @brief Qucs-S schematic export class (implementation)
/// @author Andrés Martínez Mera - andresmmera@protonmail.com
/// @date Jan 3, 2026
/// @copyright Copyright (C) 2026 Andrés Martínez Mera
/// @license GPL-3.0-or-later

#include "QucsSExporter.h"
#include <QMap>
#include <QRegularExpression>
#include <QtMath>

QPoint QucsSExporter::lumpedPinPosition(const ComponentInfo &Comp, int x_pos,
                                        int y_pos, int pin) const {
  // Pin 0 is below the center and pin 1 is above it, before the rotation
  const int offset = (pin == 0) ? 30 : -30;
  const double r = qDegreesToRadians(Comp.Rotation);
  return QPoint(x_pos + qRound(-offset * qSin(r)),
                y_pos + qRound(offset * qCos(r)));
}

QucsSExporter::QucsSExporter(SchematicContent &sch)
    : schematic(sch), // store the reference
      x_offset(0.0), y_offset(0.0), scale_x(2.0), scale_y(1) {
  // Start with a clean map – Qt containers are empty by default,
  // but clearing makes the intention obvious.
  Export_Blacklists.clear();

  // -------------------------- NGSpice ------------------------------------
  // NGSpice cannot handle some microstrip components.
  Export_Blacklists["NGspice"].append(MicrostripVia);
  Export_Blacklists["NGspice"].append(MicrostripStep);
  Export_Blacklists["NGspice"].append(MicrostripCoupledLines);
  Export_Blacklists["NGspice"].append(Coupler);

  // ---------------------------- Xyce ------------------------------------
  // Xyce cannot handle several microstrip components.
  Export_Blacklists["Xyce"].append(MicrostripLine);
  Export_Blacklists["Xyce"].append(MicrostripOpen);
  Export_Blacklists["Xyce"].append(MicrostripVia);
  Export_Blacklists["Xyce"].append(MicrostripStep);
  Export_Blacklists["Xyce"].append(MicrostripCoupledLines);
  Export_Blacklists["Xyce"].append(Coupler);
}

QString QucsSExporter::exportSchematic() {
  if (schematic.Comps.isEmpty()) {
    return QString("");
  }

  QString qucsNetlist;

  // Qucs-S header
  qucsNetlist += QString("<Qucs Schematic %1>\n").arg(QUCS_S_VERSION);

  // Process components
  QString components = processComponents_QucsS(backend_simulator);

  // Was component processing ok?
  if (components == QString("-1")) {
    // Unsupported components were found -> Abort export
    return QString("-1");
  }
  qucsNetlist += components;

  // Process nodes. They are needed for the wiring
  processNodes_QucsS();

  // Process wires
  qucsNetlist += processWires_QucsS();

  // Process paintings
  qucsNetlist += processPaintings_QucsS();


  qDebug() << qucsNetlist;
  return qucsNetlist;
}

QString QucsSExporter::processComponents_QucsS(QString backend_simulator) {
  // Clear any wires left over from a previous export run
  m_pendingWires.clear();

  QString qucs_S_Components_Netlist = QString("");
  qucs_S_Components_Netlist += QString("<Components>\n");

  // Coordinates of the bottom left (needed for putting the simulation box, etc.
  // there)
  int x_bottom = 1e6, y_bottom = -1e6;

  QList<MS_Substrate>
      MS_Substrate_List; // Contains all substrates used in the design. So far
                         // the tool doesn't synthesize designs with multiple
                         // substrates, but at least, this handles the
                         // possibility

  // Unsupported components list. When the parser founds something it can't
  // parse, it put's the ID here to show that to the user at the end of the
  // export process
  QList<QPair<QString, ComponentType>> unsupported_components_list;

  // Get the blacklist for this backend
  const QList<ComponentType> &blacklist = Export_Blacklists[backend_simulator];

  for (int i = 0; i < schematic.Comps.length(); i++) {
    // Check if the component if supported by the simulator back-end
    ComponentType type = schematic.Comps[i].Type;
    if (blacklist.contains(type)) {
      unsupported_components_list.append(
          qMakePair(schematic.Comps[i].ID, type));
      continue;
    }
    // Update circuit bottom-left coordinate
    std::vector<double> coordinates = schematic.Comps[i].Coordinates;
    if (coordinates[0] < x_bottom) {
      x_bottom = coordinates[0];
    }
    if (coordinates[1] > y_bottom) {
      if (schematic.Comps[i].Type == Term) {
        y_bottom =
            coordinates[1] + y_offset +
            90; //  Terms in the internal schematic have no y-axis
                //  dimmension. It's needed to add some extra room accounting
                //  for the port's y-axis dimmension in Qucs-S and its GND
      } else {
        y_bottom = coordinates[1];
      }
    }

    // Convert component to Qucs format
    QString componentLine;

    ComponentPinMap[schematic.Comps[i].ID].resize(
        schematic.Comps[i].getNumberOfPorts());
    switch (schematic.Comps[i].Type) {
    case Resistor:
      componentLine = parseResistor_QucsS(schematic.Comps[i]);
      break;

    case ComplexImpedance:
      componentLine = parseComplexImpedance_QucsS(schematic.Comps[i]);
      break;

    case Capacitor:
      componentLine = parseCapacitor_QucsS(schematic.Comps[i]);
      break;

    case Inductor:
      componentLine = parseInductor_QucsS(schematic.Comps[i]);
      break;

    case OpenStub:
    case TransmissionLine:
      componentLine = parseIdealTransmissionLine_QucsS(schematic.Comps[i]);
      break;

    case CoupledLines:
      componentLine =
          parseIdealCoupledTransmissionLines_QucsS(schematic.Comps[i]);
      break;

    case ShortStub:
      componentLine = parseShortStub_QucsS(schematic.Comps[i]);
      break;

    case Term:
      componentLine = parseTerm_QucsS(schematic.Comps[i]);
      break;

    case SPAR_Block:
      componentLine = parseSPAR_Block_QucsS(schematic.Comps[i]);
      break;

    case GND:
      componentLine = parseGND_QucsS(schematic.Comps[i]);
      break;

    case Coupler:
      componentLine = parseIdealCoupler_QucsS(schematic.Comps[i]);
      break;

      ///////////////////////////////////////////////
      // Microstrip components
    case MicrostripLine: {
      MS_Substrate subs = get_MS_Substrate(schematic.Comps[i]);
      MS_Substrate_List.append(subs);
      componentLine = parseMicrostripLine_QucsS(schematic.Comps[i]);
      break;
    }

    case MicrostripCoupledLines: {
      MS_Substrate subs = get_MS_Substrate(schematic.Comps[i]);
      MS_Substrate_List.append(subs);
      componentLine = parseMicrostripCoupledLines_QucsS(schematic.Comps[i]);
      break;
    }

    case MicrostripStep: {
      MS_Substrate subs = get_MS_Substrate(schematic.Comps[i]);
      MS_Substrate_List.append(subs);
      componentLine = parseMicrostripStep_QucsS(schematic.Comps[i]);
      break;
    }

    case MicrostripOpen: {
      MS_Substrate subs = get_MS_Substrate(schematic.Comps[i]);
      MS_Substrate_List.append(subs);
      componentLine = parseMicrostripOpen_QucsS(schematic.Comps[i]);
      break;
    }
    case MicrostripVia: {
      MS_Substrate subs = get_MS_Substrate(schematic.Comps[i]);
      MS_Substrate_List.append(subs);
      componentLine = parseMicrostripVia_QucsS(schematic.Comps[i]);
      break;
    }

      ///////////////////////////////////////////////

    default:
      unsupported_components_list.append(
          qMakePair(schematic.Comps[i].ID, schematic.Comps[i].Type));

      break;
    }

    if (!componentLine.isEmpty()) {
      qucs_S_Components_Netlist += componentLine;
    }
  }

  // Show components with parsing problems
  if (!unsupported_components_list.isEmpty()) {
    QStringList messageLines;
    messageLines << "Unsupported components found:";

    for (const auto &pair : unsupported_components_list) {
      QString id = pair.first;
      ComponentType type = pair.second;

      QString line =
          QString("• %1 (Type: %2)").arg(id, ComponentTypeToString(type));
      messageLines << line;
    }

    QString message = messageLines.join("\n");
    QMessageBox::information(nullptr, "Parsing error", message);

    // Unsupported components found. Abort export process
    return QString("-1");
  }

  // Add extra room for the S-parameter simulation box, substrate and equations
  y_bottom += 100;

  // S-parameter simulation box
  qucs_S_Components_Netlist +=
      QString("<.SP SP1 1 %1 %2 0 60 0 0 \"log\" 1 \"%3\" 1 \"%4\" 1 "
              "\"%5\" 1 \"no\" 0 \"1\" 0 \"2\" 0 \"no\" 0 \"no\" 0>\n")
          .arg(x_bottom)
          .arg(y_bottom)
          .arg(schematic.f_start,
               schematic.f_stop)
          .arg(schematic.n_points);

  // NGspice requires a minimum of two ports for S-parameter analysis.
  // For single-port schematics, inject a dummy port next to the .SP box.
  qucs_S_Components_Netlist += addNGspiceDummyPort(x_bottom + 300, y_bottom);

  // Substrate box
  x_bottom += 170;
  QString SubstrateNetlist =
      addSubstrateBox(MS_Substrate_List, x_bottom, y_bottom + 30);

  if (SubstrateNetlist.isEmpty()) {
    // No substrate
    x_bottom -= 170; // Restore the x-axis coordinate
  } else {
    // One or more substrate definitions. Add them to the netlist
    qucs_S_Components_Netlist += SubstrateNetlist;
  }

  // Add equations
  x_bottom += 170;
  qucs_S_Components_Netlist += buildEquationsBlock(x_bottom, y_bottom);

  qucs_S_Components_Netlist +=
      QString("</Components>\n"); // Close the components section

  return qucs_S_Components_Netlist;
}

QString QucsSExporter::buildEquationsBlock(int x, int y) {
    // Xyce outputs S-parameters in dB directly, so no post-processing
    // equations are needed.
    if (backend_simulator == QString("Xyce"))
        return QString();

    QString s11, s21, s31, s32;
    if (backend_simulator == QString("NGspice")) {
        // NutmegEq: evaluated by NGspice's nutmeg post-processor
        s11 = "\"S11_dB=db(S_1_1)\" 1";
        s21 = "\"S21_dB=db(S_2_1)\" 1";
        s31 = "\"S31_dB=db(S_3_1)\" 1";
        s32 = "\"S32_dB=db(S_3_2)\" 1";
    } else {
        // Qucsator
        s11 = "\"S11_dB=dB(S[1,1])\" 1";
        s21 = "\"S21_dB=dB(S[2,1])\" 1";
        s31 = "\"S31_dB=dB(S[3,1])\" 1";
        s32 = "\"S32_dB=dB(S[3,2])\" 1";
    }

    // NGspice requires <NutmegEq>; Qucsator uses <Eqn> with an export flag.
    QString tag, suffix;
    if (backend_simulator == QString("NGspice")) {
        tag    = QString("<NutmegEq NutmegEq1 1 %1 %2 -28 15 0 0 \"ALL\" 1 ").arg(x).arg(y);
        suffix = QString(">\n");
    } else {
        tag    = QString("<Eqn Eqn1 1 %1 %2 -28 15 0 0 ").arg(x).arg(y);
        suffix = QString(" \"yes\" 0>\n");
    }

    if (schematic.Type == QString("Power Combiner"))
        return tag + s11 + " " + s21 + " " + s31 + " " + s32 + suffix;
    if (schematic.Type == QString("Matching-1-port"))
        return tag + s11 + suffix;
    return tag + s21 + " " + s11 + suffix;
}


MS_Substrate QucsSExporter::get_MS_Substrate(ComponentInfo Comp) {
    MS_Substrate subs;
    subs.er                = parseValueWithUnit(Comp.val["er"]);
    subs.height            = parseValueWithUnit(Comp.val["h"]);
    subs.MetalConductivity = parseValueWithUnit(Comp.val["cond"]);
    subs.MetalThickness    = parseValueWithUnit(Comp.val["th"]);
    subs.tand              = parseValueWithUnit(Comp.val["tand"]);
    return subs;
}

QString QucsSExporter::addSubstrateBox(QList<MS_Substrate> subs_list,
                                       int x_bottom, int y_bottom) {
  QString netlist_subs_box;
  QList<MS_Substrate> subs_list_simplified = removeDuplicates(subs_list);

  for (int i = 0; i < subs_list_simplified.size(); ++i) {
    const MS_Substrate &s = subs_list_simplified[i];
    // Format fields as requested (use mm and um for better readability)
    QString line =
        QString("<SUBST Subst%1 1 %2 %3 -30 24 0 0 \"%4\" 1 \"%5 mm\" 1 "
                "\"%6 um\" 1 \"%7\" 1 \"%8\" 1 \"%9\" 1>")
            .arg(i + 1)
            .arg(x_bottom)
            .arg(y_bottom)
            .arg(QString::number(s.er, 'g', 8),
            QString::number(s.height * 1000.0, 'g', 8), // convert m to mm
            QString::number(s.MetalThickness * 1e6, 'g', 8), // convert m to um
            QString::number(s.tand, 'g', 8),
            QString::number(s.MetalConductivity, 'g', 8),
            QString::number(0.15e-6, 'g',8)); // Roughness
    netlist_subs_box += line + "\n";
  }
  return netlist_subs_box;
}

void QucsSExporter::processNodes_QucsS() {
  for (int i = 0; i < schematic.Nodes.length(); i++) {

    QString NodeName = schematic.Nodes[i].ID;

    int x_pos = schematic.Nodes[i].Coordinates.at(0) * scale_x;
    int y_pos = schematic.Nodes[i].Coordinates.at(1) * scale_y;

    ComponentPinMap[NodeName].resize(1); // Allocate memory for 1 point
    ComponentPinMap[NodeName][0] = QPoint(x_pos, y_pos);
  }
}

QString QucsSExporter::processPaintings_QucsS() {
    QString qucsPaintings = "<Paintings>\n";
    if (!m_pendingPaintings.isEmpty()) {
        for (const QString &painting : std::as_const(m_pendingPaintings)) {
            qucsPaintings += painting + "\n";
        }
    }
    qucsPaintings += QString("</Paintings>\n");
    return qucsPaintings;
}

QString QucsSExporter::processWires_QucsS() {
  QString qucsWires = "<Wires>\n";

  for (int i = 0; i < schematic.Wires.size(); i++) {
    WireInfo wire = schematic.Wires.at(i);

    // Start point
    QString OriginID = wire.OriginID;
    if (OriginID.startsWith("GND"))
      continue; // Omit grounds. They don't need to be routed

    int portOrigin;
    if (OriginID.startsWith("N") ||
        (OriginID.startsWith("T") && !OriginID.startsWith("TLIN"))) {
      // Node
      portOrigin = 0;
    } else {
      // Component
      portOrigin = wire.PortOrigin;
    }
    QPointF start = ComponentPinMap[OriginID].at(portOrigin);

    // End point
    QString DestinationID = wire.DestinationID;
    if (DestinationID.startsWith("GND"))
      continue; // Omit grounds. They don't need to be routed

    int portDestination;
    if (DestinationID.startsWith("N") ||
        (DestinationID.startsWith("T") && !DestinationID.startsWith("TLIN"))) {
      // Node and terms are treated as 1 port devices
      portDestination = 0;
    } else {
      // Component
      portDestination = wire.PortDestination;
    }

    QPointF end = ComponentPinMap[DestinationID].at(portDestination);

    int x_start = qRound(start.x());
    int y_start = qRound(start.y());
    int x_end = qRound(end.x());
    int y_end = qRound(end.y());

    if ((x_start == x_end) && (y_start == y_end)) {
      continue;
    }

    if (x_end < x_start) {
      // Flip.
      int x_temp = x_start;
      int y_temp = y_start;

      x_start = x_end;
      y_start = y_end;

      x_end = x_temp;
      y_end = y_temp;
    }

    // Qucs-S requires wires to be either horizontal or vertical
    // If the wire is diagonal, we need to split it into segments
    if (x_start != x_end && y_start != y_end) {
      // Create a L-shaped path
      // First horizontal segment

      if (y_end < y_start) {

        // Do this:
        //       ------(end)
        //      |
        //      |
        // (start)

        // Horizontal wire
        qucsWires += QString("<%1 %2 %3 %4 \"\" 0 0 0 \"\">\n")
                         .arg(x_start)
                         .arg(y_end)
                         .arg(x_end)
                         .arg(y_end);

        // Vertical segment
        qucsWires += QString("<%1 %2 %3 %4 \"\" 0 0 0 \"\">\n")
                         .arg(x_start)
                         .arg(y_start)
                         .arg(x_start)
                         .arg(y_end);

      } else {
        // y_end < y_start

        // Do this:
        //   (start)  ----
        //                |
        //                |
        //               (end)

        // Horizontal wire
        qucsWires += QString("<%1 %2 %3 %4 \"\" 0 0 0 \"\">\n")
                         .arg(x_start)
                         .arg(y_start)
                         .arg(x_end)
                         .arg(y_start);

        // Vertical segment
        qucsWires += QString("<%1 %2 %3 %4 \"\" 0 0 0 \"\">\n")
                         .arg(x_end)
                         .arg(y_start)
                         .arg(x_end)
                         .arg(y_end);
      }

    } else {
      // Wire is already horizontal or vertical
      qucsWires += QString("<%1 %2 %3 %4 \"\" 0 0 0 \"\">\n")
                       .arg(x_start)
                       .arg(y_start)
                       .arg(x_end)
                       .arg(y_end);
    }
  }

  // ── Flush parallel-impedance wires ────────────────────────────────────
  if (!m_pendingWires.isEmpty()) {
      for (const QString &wire : std::as_const(m_pendingWires)) {
          qucsWires += wire + "\n";
      }
  }

  qucsWires += "</Wires>\n";

  return qucsWires;
}


QString QucsSExporter::addNGspiceDummyPort(int x, int y) {
    // NGspice cannot solve a single-port S-parameter analysis. A dummy port
    // with very high impedance (1 MΩ) is placed in parallel with the load.
    // It is electrically invisible but satisfies the two-port solver requirement.
    if (backend_simulator != QString("NGspice") ||
        schematic.Type != QString("Matching-1-port"))
        return QString();

    QString dummy_source = QString("<Pac T2 1 %1 %2 18 -26 0 1 \"2\" 1 \"1e6\" 1 "
                                   "\"0 dBm\" 0 \"1 GHz\" 0 \"26.85\" 0 \"true\" 0 \"false\" 0>\n").arg(x).arg(y);

    dummy_source += QString("<GND * 1 %1 %2 0 0 0 0>\n").arg(x).arg(y+30);

    return dummy_source;

}
