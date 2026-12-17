/// @file graphwidget.cpp
/// @brief Schematic editor graphics widget (definition)
/// @author Andrés Martínez Mera - andresmmera@protonmail.com
/// @date Jan 3, 2026
/// @copyright Copyright (C) 2026 Andrés Martínez Mera
/// @license GPL-3.0-or-later

#ifndef GRAPHWIDGET_H
#define GRAPHWIDGET_H

#include <QGraphicsView>
#include <QMap>
#include <QtGui>
#include <deque>
#include <math.h>

#include "SchematicContent.h"
#include "component.h"
#include "node.h"
#include "structures.h"
#include "wire.h"

class Node;
class Wire;

/// @class Component
/// @brief Schematic editor graphics widget
class GraphWidget : public QGraphicsView {
  Q_OBJECT

public:
  /// @brief Construct graph widget
  /// @param parent Parent widget
  GraphWidget(QWidget* parent = 0);

  /// @brief Modify existing component parameters
  /// @param CI Component information with updated values
  void ModifyComponent(ComponentInfo);

  /// @brief Set complete schematic content
  /// @details Any previous content is removed first. The widget creates and
  /// owns all the graphics items, so the same SchematicContent can be
  /// displayed any number of times.
  /// @param SchContent Schematic content structure
  void setSchematic(SchematicContent);

  /// @brief Clear all items from scene
  void clear();

  /// @brief Tells whether the scene has no items
  /// @return true if there is nothing to display
  bool isEmpty() const { return scene()->items().isEmpty(); }

  /// @brief Renders the schematic as an SVG document (vector)
  /// @return SVG document. Empty if there is nothing to render or if the
  /// application was built without Qt SVG support
  QByteArray renderSVG();

  /// @brief Renders the schematic as an image
  /// @param scale Resolution factor with respect to the scene units
  /// @return Image with white background. Null if there is nothing to render
  QImage renderImage(qreal scale = 2.0);

  /// @brief Export the schematic as an SVG image (vector)
  /// @param path Output file
  /// @return true on success. Always false if the application was built
  /// without Qt SVG support
  bool exportSVG(const QString& path);

  /// @brief Export the schematic as a PNG image
  /// @param path Output file
  /// @param scale Resolution factor with respect to the scene units
  /// @return true on success
  bool exportPNG(const QString& path, qreal scale = 2.0);

  /// @brief Export the schematic as a PDF document (vector)
  /// @param path Output file
  /// @return true on success
  bool exportPDF(const QString& path);

public slots:
  /// @brief Randomize component positions
  void shuffle();

  /// @brief Zoom in view
  void zoomIn() { scaleView(qreal(1.2)); }

  /// @brief Zoom out view
  void zoomOut() { scaleView(1 / qreal(1.2)); }

  /// @brief Handle component selection events
  /// @param CI Selected component information
  void ComponentSelectionHandler(ComponentInfo CI) {
    emit this->SendComponentSelectionToMainFunction(CI);
  }

protected:
  /// @brief Handle key press events
  void keyPressEvent(QKeyEvent* /*event*/){}

  /// @brief Handle mouse wheel events
  void wheelEvent(QWheelEvent* event) {
    scaleView(pow((double)2, -event->angleDelta().y() / 240.0));
  }

  /// @brief Scale view by factor
  /// @param scaleFactor Scaling factor
  void scaleView(qreal scaleFactor);

private:
  /// @brief Set components (position, type, values) in the schematic
  /// @param cmps List of component information
  void setComponents(const QList<ComponentInfo>&);

  /// @brief Set wires (position and connection properties) in the schematic
  /// @details The components and nodes must have been set before
  /// @param wrs List of wire information
  void setWires(const QList<WireInfo>&);

  /// @brief Set nodes in the schematic
  /// @param nds List of node information
  void setNodes(const QList<NodeInfo>&);

  /// @brief Set text annotations in the schematic
  /// @param texts List of text information
  void setTexts(const QList<TextInfo>&);

  /// @brief Resolution (dpi) at which the scene is displayed on the screen
  int screenDpi() const;

  /// @brief Area of the scene to be exported
  QRectF exportRect() const;

  /// @brief Renders the scene in a painter, without the item caches
  /// @param painter Painter
  /// @param target Area of the paint device
  /// @param source Area of the scene
  void renderScene(QPainter* painter, const QRectF& target,
                   const QRectF& source);

  std::deque<Component*> Components;     ///< Component list
  std::deque<Wire*> Wires;               ///< Wire list
  std::deque<Node*> Nodes;               ///< Node list
  std::deque<QGraphicsTextItem*> Texts;  ///< Text item list

signals:
  /// @brief Send component selection to main function
  /// @param CI Selected component information
  void SendComponentSelectionToMainFunction(ComponentInfo);
};

#endif
