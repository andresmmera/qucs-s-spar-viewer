/// @file graphwidget.cpp
/// @brief Schematic editor graphics widget (implementation)
/// @author Andrés Martínez Mera - andresmmera@protonmail.com
/// @date Jan 3, 2026
/// @copyright Copyright (C) 2026 Andrés Martínez Mera
/// @license GPL-3.0-or-later

#include "graphwidget.h"

#include <QBuffer>
#include <QFile>
#include <QHash>
#include <QImage>
#include <QPageSize>
#include <QPdfWriter>
#ifdef HAVE_QT_SVG
#include <QSvgGenerator>
#endif

GraphWidget::GraphWidget(QWidget *parent) : QGraphicsView(parent) {
  QGraphicsScene *scene = new QGraphicsScene(this);
  scene->setItemIndexMethod(QGraphicsScene::NoIndex);
  setScene(scene);
  setCacheMode(CacheBackground);
  setViewportUpdateMode(BoundingRectViewportUpdate);
  setRenderHint(QPainter::Antialiasing);
  setTransformationAnchor(AnchorUnderMouse);
  setDragMode(QGraphicsView::ScrollHandDrag);
  setWindowTitle(tr("Schematic"));
}

void GraphWidget::scaleView(qreal scaleFactor) {
  qreal factor = transform()
                     .scale(scaleFactor, scaleFactor)
                     .mapRect(QRectF(0, 0, 1, 1))
                     .width();
  if ((factor < 0.07) || (factor > 100)) {
    return;
  }

  scale(scaleFactor, scaleFactor);
}

void GraphWidget::shuffle() {
  foreach (QGraphicsItem *item, scene()->items()) {
    if (qgraphicsitem_cast<Node *>(item)) {
      item->setPos(-150 + QRandomGenerator::global()->bounded(300),
                   -150 + QRandomGenerator::global()->bounded(300));
    }
  }
}

void GraphWidget::setComponents(const QList<ComponentInfo> &cmps) {
  for (int i = 0; i < cmps.length(); i++) {
    const ComponentInfo &CI = cmps.at(i);
    Component *comp = new Component(this, CI);
    Components.push_back(comp);
    scene()->addItem(comp);
    connect(comp, &Component::DoubleClicked, this,
            &GraphWidget::ComponentSelectionHandler);
  }
}

void GraphWidget::ModifyComponent(ComponentInfo CI) {
  for (unsigned int i = 0; i < Components.size(); i++) {
    if (!Components.at(i)->getID().compare(CI.ID)) {
      Components.at(i)->setParameters(CI.val);
      Components.at(i)->update();
    }
  }
}

void GraphWidget::setWires(const QList<WireInfo> &wrs) {
  // The wires refer to their endpoints (components or nodes) by ID. All the
  // IDs are looked up in a single table, so there is no need to infer the kind
  // of endpoint from the name
  QHash<QString, Symbol *> symbols;
  for (Node *n : Nodes) {
    symbols.insert(n->getID(), n);
  }
  for (Component *c : Components) {
    if (symbols.contains(c->getID())) {
      qWarning() << "Duplicated ID in the schematic:" << c->getID();
    }
    symbols.insert(c->getID(), c);
  }

  for (const WireInfo &info : wrs) {
    Symbol *origin = symbols.value(info.OriginID, nullptr);
    Symbol *destination = symbols.value(info.DestinationID, nullptr);

    // If either endpoint cannot be resolved, skip this wire
    if (!origin || !destination) {
      qWarning() << "Wire skipped: invalid endpoint"
                 << "origin =" << info.OriginID
                 << "destination =" << info.DestinationID;
      continue;
    }

    Wire *w = new Wire();
    w->setColor(info.WireColor);
    w->setSource(origin, info.PortOrigin);
    w->setDestination(destination, info.PortDestination);

    Wires.push_back(w);
    scene()->addItem(w);
    w->paintWire();
  }
}

void GraphWidget::setNodes(const QList<NodeInfo> &nds) {
  for (int i = 0; i < nds.length(); i++) {
    Node *nd = new Node(this, nds.at(i));
    Nodes.push_back(nd);
    scene()->addItem(nd);
  }
}

void GraphWidget::setTexts(const QList<TextInfo> &texts) {
  // The widget creates its own items, instead of sharing pointers with the
  // schematic content. Otherwise, displaying the same content twice would use
  // items deleted by clear()
  for (const TextInfo &TI : texts) {
    QGraphicsTextItem *item = new QGraphicsTextItem(TI.text);
    item->setDefaultTextColor(TI.color);
    item->setFont(TI.font);
    item->setPos(TI.position);
    Texts.push_back(item);
    scene()->addItem(item);
  }
}

void GraphWidget::setSchematic(SchematicContent SchContent) {
  clear(); // Never mix the new content with the previous one
  setNodes(SchContent.getNodes());
  setComponents(SchContent.getComponents());
  setWires(SchContent.getWires());
  setTexts(SchContent.getTexts());
}

void GraphWidget::clear() {
  // The wires go first, since they point to the components and the nodes
  for (Wire *w : Wires) {
    delete w;
  }
  Wires.clear();
  for (Component *c : Components) {
    delete c;
  }
  Components.clear();
  for (Node *n : Nodes) {
    delete n;
  }
  Nodes.clear();
  for (QGraphicsTextItem *t : Texts) {
    delete t;
  }
  Texts.clear();
}

//*****************************************************************************
//  Export
//*****************************************************************************
// Resolution (dpi) at which the scene is laid out on the screen. Fonts are
// defined in points, so the export devices must use the same resolution to
// get the text size that is shown on the screen
int GraphWidget::screenDpi() const {
  const int dpi = logicalDpiX();
  return (dpi > 0) ? dpi : 96;
}

QRectF GraphWidget::exportRect() const {
  return scene()->itemsBoundingRect().adjusted(-10, -10, 10, 10);
}

// The items use device coordinate caches, which are raster images. They are
// disabled while rendering to keep the vector output (SVG, PDF) as vector
void GraphWidget::renderScene(QPainter *painter, const QRectF &target,
                              const QRectF &source) {
  QList<QPair<QGraphicsItem *, QGraphicsItem::CacheMode>> modes;
  for (QGraphicsItem *item : scene()->items()) {
    modes.append({item, item->cacheMode()});
    item->setCacheMode(QGraphicsItem::NoCache);
  }

  painter->setRenderHint(QPainter::Antialiasing);
  painter->setRenderHint(QPainter::TextAntialiasing);
  scene()->render(painter, target, source);

  for (const auto &m : modes) {
    m.first->setCacheMode(m.second);
  }
}

QByteArray GraphWidget::renderSVG() {
#ifdef HAVE_QT_SVG
  const QRectF src = exportRect();
  if (src.isEmpty()) {
    return QByteArray();
  }

  QByteArray bytes;
  QBuffer buffer(&bytes);
  if (!buffer.open(QIODevice::WriteOnly)) {
    return QByteArray();
  }

  QSvgGenerator svg;
  svg.setOutputDevice(&buffer);
  svg.setSize(src.size().toSize());
  svg.setViewBox(QRectF(QPointF(0, 0), src.size()));
  svg.setResolution(screenDpi()); // The default is 90 dpi
  svg.setTitle(tr("Schematic"));

  QPainter painter;
  if (!painter.begin(&svg)) {
    return QByteArray();
  }
  renderScene(&painter, QRectF(QPointF(0, 0), src.size()), src);
  painter.end();
  buffer.close();
  return bytes;
#else
  return QByteArray();
#endif
}

QImage GraphWidget::renderImage(qreal scale) {
  const QRectF src = exportRect();
  if (src.isEmpty() || scale <= 0) {
    return QImage();
  }

  QImage image((src.size() * scale).toSize(), QImage::Format_ARGB32);
  image.fill(Qt::white);

  QPainter painter;
  if (!painter.begin(&image)) {
    return QImage();
  }
  renderScene(&painter, QRectF(QPointF(0, 0), QSizeF(image.size())), src);
  painter.end();
  return image;
}

bool GraphWidget::exportSVG(const QString &path) {
  const QByteArray data = renderSVG();
  if (data.isEmpty()) {
    return false;
  }

  QFile file(path);
  if (!file.open(QIODevice::WriteOnly)) {
    return false;
  }
  const bool ok = (file.write(data) == data.size());
  file.close();
  return ok;
}

bool GraphWidget::exportPNG(const QString &path, qreal scale) {
  const QImage image = renderImage(scale);
  return !image.isNull() && image.save(path, "PNG");
}

bool GraphWidget::exportPDF(const QString &path) {
  const QRectF src = exportRect();
  if (src.isEmpty()) {
    return false;
  }

  // QPdfWriter works at 1200 dpi by default. Fonts are sized in points, so at
  // that resolution the text would be (1200/screen dpi) times larger than on
  // the screen. The writer uses the screen resolution instead, and the page is
  // sized so that one scene unit is one device pixel (scale 1:1)
  const int dpi = screenDpi();
  QPdfWriter pdf(path);
  pdf.setResolution(dpi);
  const QSizeF pageSize(src.width() * 72.0 / dpi, src.height() * 72.0 / dpi);
  pdf.setPageSize(
      QPageSize(pageSize, QPageSize::Point, QString(), QPageSize::ExactMatch));
  pdf.setPageMargins(QMarginsF(0, 0, 0, 0), QPageLayout::Point);

  QPainter painter;
  if (!painter.begin(&pdf)) {
    return false;
  }
  renderScene(&painter, QRectF(0, 0, pdf.width(), pdf.height()), src);
  painter.end();
  return true;
}
