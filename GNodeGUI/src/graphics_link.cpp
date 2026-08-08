/* Copyright (c) 2024 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <cmath>

#include <QGraphicsScene>
#include <QPainter>
#include <QPainterPath>
#include <QPen>

#include "gnodegui/graphics_link.hpp"
#include "gnodegui/logger.hpp"
#include "gnodegui/style.hpp"
#include "gnodegui/utils.hpp"

namespace gngui
{

GraphicsLink::GraphicsLink(QColor color, LinkType link_type, QGraphicsItem *parent)
    : QGraphicsPathItem(parent), color(color), link_type(link_type)
{
  // item flags

  this->setFlag(QGraphicsItem::ItemIsSelectable, true);
  this->setFlag(QGraphicsItem::ItemIsMovable, false);
  this->setAcceptHoverEvents(true);

  if (this->color == QColor(0, 0, 0, 0))
    this->color = GN_STYLE->link.color_default;

  this->setPen(QPen(this->color, GN_STYLE->link.pen_width));
  this->setZValue(-1);
}

GraphicsLink::~GraphicsLink()
{
  if (is_valid(this->node_out))
    this->node_out->set_is_port_connected(this->port_out_index, nullptr);
  if (is_valid(this->node_in))
    this->node_in->set_is_port_connected(this->port_in_index, nullptr);
}

QRectF GraphicsLink::boundingRect() const
{
  QRectF bbox = this->path().boundingRect();
  // margin covers the port tips and the wide splice-candidate glow stroke
  const qreal m = std::max<qreal>(GN_STYLE->link.port_tip_radius, 8.0);
  bbox.adjust(-m, -m, m, m);
  return bbox;
}

void GraphicsLink::hoverEnterEvent(QGraphicsSceneHoverEvent *event)
{
  this->is_link_hovered = true;
  this->setCursor(Qt::PointingHandCursor);
  this->update();

  QGraphicsPathItem::hoverEnterEvent(event);
}

void GraphicsLink::hoverLeaveEvent(QGraphicsSceneHoverEvent *event)
{
  this->is_link_hovered = false;
  this->setCursor(Qt::ArrowCursor);
  this->update();

  QGraphicsPathItem::hoverLeaveEvent(event);
}

nlohmann::json GraphicsLink::json_to() const
{
  nlohmann::json json;

  if (is_valid(this->node_out))
  {
    json["node_out_id"] = this->node_out->get_id();
    json["port_out_id"] = this->node_out->get_port_id(this->port_out_index);
  }

  if (is_valid(this->node_in))
  {
    json["node_in_id"] = this->node_in->get_id();
    json["port_in_id"] = this->node_in->get_port_id(this->port_in_index);
  }

  json["link_type"] = this->link_type;

  return json;
}

void GraphicsLink::paint(QPainter                       *painter,
                         const QStyleOptionGraphicsItem *option,
                         QWidget                        *widget)
{
  Q_UNUSED(option);
  Q_UNUSED(widget);

  painter->save();

  // is either endpoint node currently selected or hovered? such a wire is
  // brightened and widened so it stands out from the surrounding graph
  const bool endpoint_active =
      (this->node_out && (this->node_out->isSelected() || this->node_out->is_hovered())) ||
      (this->node_in && (this->node_in->isSelected() || this->node_in->is_hovered()));

  QColor pcolor;
  float  pwidth;

  if (this->is_splice_candidate)
  {
    // the wire a dragged node is about to be spliced into: chrome accent,
    // widened, with a soft glow drawn underneath (below)
    pcolor = GN_STYLE->link.color_selected;
    pwidth = GN_STYLE->link.pen_width_hovered + 0.5f;
  }
  else if (this->isSelected())
  {
    pcolor = GN_STYLE->link.color_selected;
    pwidth = GN_STYLE->link.pen_width_selected;
  }
  else if (this->is_link_hovered)
  {
    pcolor = this->color.lighter(135);
    pwidth = GN_STYLE->link.pen_width_hovered;
  }
  else if (endpoint_active)
  {
    // visibly brighter when a connected node is selected / hovered
    pcolor = this->color.lighter(140);
    pwidth = GN_STYLE->link.pen_width_active;
  }
  else
  {
    // raised base contrast so wires stay legible across the canvas
    pcolor = this->color.lighter(112);
    pwidth = GN_STYLE->link.pen_width;
  }

  // a dashed pen marks the link being dragged; it reads lighter so the
  // eye keeps tracking the ports, not the wire
  const bool is_dragging = (this->pen_style == Qt::DashLine);
  if (is_dragging)
    painter->setOpacity(0.8);

  // splice-candidate glow: a translucent wide accent stroke under the wire
  if (this->is_splice_candidate)
  {
    QColor glow = GN_STYLE->link.color_selected;
    glow.setAlphaF(0.28f);
    QPen glow_pen(glow);
    glow_pen.setWidthF(pwidth + 6.f);
    glow_pen.setCapStyle(Qt::RoundCap);
    glow_pen.setJoinStyle(Qt::RoundJoin);
    painter->setPen(glow_pen);
    painter->setBrush(Qt::NoBrush);
    painter->drawPath(this->path());
  }

  // link
  QPen pen(pcolor);
  pen.setWidthF(pwidth);
  pen.setStyle(this->is_splice_candidate ? Qt::SolidLine : this->pen_style);
  pen.setCapStyle(Qt::RoundCap);
  pen.setJoinStyle(Qt::RoundJoin);
  painter->setPen(pen);
  painter->setBrush(Qt::NoBrush);

  // draw path
  painter->drawPath(this->path());

  // port tips
  if (this->path().elementCount() > 0)
  {
    QPointF start_point = this->path().elementAt(0);
    QPointF end_point = this->path().elementAt(this->path().elementCount() - 1);

    painter->setBrush(pcolor);
    painter->drawEllipse(start_point,
                         GN_STYLE->link.port_tip_radius,
                         GN_STYLE->link.port_tip_radius);
    painter->drawEllipse(end_point,
                         GN_STYLE->link.port_tip_radius,
                         GN_STYLE->link.port_tip_radius);
  }

  painter->restore();
}

void GraphicsLink::set_endnodes(GraphicsNode *from,
                                int           port_from_index,
                                GraphicsNode *to,
                                int           port_to_index)
{
  if (!from || !to)
  {
    Logger::log()->warn("GraphicsLink::set_endnodes: invalid nodes provided.");
    return;
  }

  // put the ports in the right order (from output to input)
  if (from->get_proxy_ref()->get_port_type(port_from_index) == PortType::OUT)
  {
    // 'from' is the output node, 'to' is the input node
    this->node_out = from;
    this->port_out_index = port_from_index;
    this->node_in = to;
    this->port_in_index = port_to_index;
  }
  else
  {
    // 'from' is the input node, 'to' is the output node
    this->node_in = from;
    this->port_in_index = port_from_index;
    this->node_out = to;
    this->port_out_index = port_to_index;
  }
}

void GraphicsLink::set_endpoints(const QPointF &start_point, const QPointF &end_point)
{
  QPainterPath new_path(start_point);

  if (this->link_type == LinkType::BROKEN_LINE)
  {
    float dx = std::copysign(20.f, end_point.x() - start_point.x());
    new_path.lineTo(QPointF(start_point.x() + dx, start_point.y()));
    new_path.lineTo(QPointF(end_point.x() - dx, end_point.y()));
    new_path.lineTo(end_point);
  }
  else if (this->link_type == LinkType::CIRCUIT)
  {
    // orthogonal H/V route with rounded corners (Gaea-style "mathematical"
    // wire): out a short stub, drop vertically at the midpoint, then in
    const float mid_x = 0.5f * (start_point.x() + end_point.x());
    const QPointF c1(mid_x, start_point.y());
    const QPointF c2(mid_x, end_point.y());

    // corner radius, clamped so it never exceeds half a segment
    const float seg_v = std::abs(end_point.y() - start_point.y());
    const float seg_h1 = std::abs(mid_x - start_point.x());
    const float seg_h2 = std::abs(end_point.x() - mid_x);
    float r = std::min({12.f, 0.5f * seg_v, seg_h1, seg_h2});
    if (r < 1.f)
    {
      // degenerate (nearly straight): a plain elbow is fine
      new_path.lineTo(c1);
      new_path.lineTo(c2);
      new_path.lineTo(end_point);
    }
    else
    {
      const float sgn_h1 = (mid_x >= start_point.x()) ? 1.f : -1.f;
      const float sgn_v = (end_point.y() >= start_point.y()) ? 1.f : -1.f;
      const float sgn_h2 = (end_point.x() >= mid_x) ? 1.f : -1.f;

      // horizontal stub from start toward the first corner
      new_path.lineTo(QPointF(c1.x() - sgn_h1 * r, start_point.y()));
      new_path.quadTo(c1, QPointF(c1.x(), c1.y() + sgn_v * r));
      // vertical drop to the second corner
      new_path.lineTo(QPointF(c2.x(), c2.y() - sgn_v * r));
      new_path.quadTo(c2, QPointF(c2.x() + sgn_h2 * r, end_point.y()));
      // horizontal into the end
      new_path.lineTo(end_point);
    }
  }
  else if (this->link_type == LinkType::CUBIC)
  {
    // horizontal tangents with a minimum tension so short links still bow
    float   dx = std::max(GN_STYLE->link.min_tension,
                        float(std::abs(end_point.x() - start_point.x())) *
                            GN_STYLE->link.curvature);
    QPointF control_point1(start_point.x() + dx, start_point.y());
    QPointF control_point2(end_point.x() - dx, end_point.y());
    new_path.cubicTo(control_point1, control_point2, end_point);
  }
  else if (this->link_type == LinkType::DEPORTED)
  {
    QPointF mid_point = QPointF(0.5f * (start_point.x() + end_point.x()),
                                start_point.y());
    new_path.lineTo(mid_point);

    float   dx = std::abs(end_point.x() - mid_point.x()) * GN_STYLE->link.curvature;
    QPointF control_point1(mid_point.x() + dx, mid_point.y());
    QPointF control_point2(end_point.x() - dx, end_point.y());
    new_path.cubicTo(control_point1, control_point2, end_point);
  }
  else if (this->link_type == LinkType::LINEAR)
  {
    new_path.lineTo(end_point);
  }
  else if (this->link_type == LinkType::QUADRATIC)
  {
    QPointF control_point((start_point.x() + end_point.x()) * 0.5f,
                          std::min(start_point.y(), end_point.y()) - 20.f);
    new_path.quadTo(control_point, end_point);
  }
  else if (this->link_type == LinkType::JAGGED)
  {
    int segments = 6; // number of zig-zag segments
    for (int i = 1; i <= segments; ++i)
    {
      float t = float(i) / segments;
      float x = start_point.x() + t * (end_point.x() - start_point.x());
      float y = start_point.y() + t * (end_point.y() - start_point.y()) +
                ((i % 2 == 0) ? -10.f : 10.f); // alternate up/down
      new_path.lineTo(QPointF(x, y));
    }
    new_path.lineTo(end_point);
  }

  this->setPath(new_path);
}

void GraphicsLink::set_link_type(const LinkType &new_link_type)
{
  this->link_type = new_link_type;
  this->update();
}

void GraphicsLink::set_pen_style(const Qt::PenStyle &new_pen_style)
{
  this->pen_style = new_pen_style;
}

void GraphicsLink::set_splice_candidate(bool state)
{
  if (this->is_splice_candidate == state)
    return;
  this->is_splice_candidate = state;
  this->update();
}

QPainterPath GraphicsLink::shape() const
{
  QPainterPathStroker stroker;
  stroker.setWidth(40);
  QPainterPath widened_path = stroker.createStroke(path());
  return widened_path.united(path());
}

LinkType GraphicsLink::toggle_link_type()
{
  // current link type in the list
  auto it = std::find(this->link_types.begin(), this->link_types.end(), this->link_type);

  size_t index = std::distance(this->link_types.begin(), it);
  index = (index + 1) % this->link_types.size();

  this->set_link_type(this->link_types[index]);
  this->update_path();

  return this->link_types[index];
}

void GraphicsLink::update_path()
{
  // update path (only establisged ones, not the temporary one)
  if (is_valid(this->node_out) && is_valid(this->node_in))
  {
    // guards
    if (port_out_index >= (int)this->node_out->get_geometry().port_rects.size())
      return;
    if (port_in_index >= (int)this->node_in->get_geometry().port_rects.size())
      return;

    QPointF start_point = this->node_out->scenePos() + this->node_out->get_geometry()
                                                           .port_rects[port_out_index]
                                                           .center();
    QPointF end_point = this->node_in->scenePos() +
                        this->node_in->get_geometry().port_rects[port_in_index].center();

    this->set_endpoints(start_point, end_point);
  }

  this->update();
}

} // namespace gngui
