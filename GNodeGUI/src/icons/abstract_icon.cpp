/* Copyright (c) 2024 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <QGraphicsSceneMouseEvent>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QToolTip>

#include "gnodegui/icons/abstract_icon.hpp"
#include "gnodegui/logger.hpp"

namespace gngui
{

AbstractIcon::AbstractIcon(float          width,
                           QColor         color,
                           float          pen_width,
                           QGraphicsItem *parent)
    : QGraphicsPathItem(parent), width(width), color(color), pen_width(pen_width)
{
  this->setAcceptHoverEvents(true);
  this->setOpacity(this->pen_opacity);
  this->setZValue(0);

  QPen pen(this->color);
  pen.setWidthF(this->pen_width);
  pen.setCapStyle(Qt::RoundCap);
  pen.setJoinStyle(Qt::RoundJoin);
  this->setPen(pen);
}

QRectF AbstractIcon::chip_rect() const
{
  return QRectF(-this->chip_margin,
                -this->chip_margin,
                this->width + 2.f * this->chip_margin,
                this->width + 2.f * this->chip_margin);
}

QRectF AbstractIcon::boundingRect() const
{
  // the raised chip, plus 1px so the border is never clipped
  return this->chip_rect().adjusted(-1, -1, 1, 1);
}

QPainterPath AbstractIcon::shape() const
{
  // the whole chip is the hit target (not just the thin glyph strokes)
  QPainterPath p;
  p.addRoundedRect(this->chip_rect(), 3.0, 3.0);
  return p;
}

void AbstractIcon::paint(QPainter                       *painter,
                         const QStyleOptionGraphicsItem * /*option*/,
                         QWidget * /*widget*/)
{
  painter->setRenderHint(QPainter::Antialiasing, true);

  const QRectF chip = this->chip_rect();
  const qreal  radius = 3.0;
  const QColor accent("#e08a2e");

  // --- raised chip: two-stop gradient, states from reference-tokens.md
  QColor top, bottom, border;
  if (this->is_active)
  {
    top = QColor("#4a4a4a");
    bottom = QColor("#3a3a3a");
    border = accent;
  }
  else if (this->is_pressed)
  {
    top = QColor("#303030");
    bottom = QColor("#282828");
    border = QColor("#565656");
  }
  else if (this->is_hovered)
  {
    top = QColor("#404040");
    bottom = QColor("#363636");
    border = QColor("#565656");
  }
  else
  {
    top = QColor("#3a3a3a");
    bottom = QColor("#313131");
    border = QColor("#222222");
  }

  QLinearGradient grad(chip.topLeft(), chip.bottomLeft());
  grad.setColorAt(0.0, top);
  grad.setColorAt(1.0, bottom);

  painter->setPen(Qt::NoPen);
  painter->setBrush(grad);
  painter->drawRoundedRect(chip, radius, radius);

  // 1px top bevel (white @0.07), inset 1px each side
  {
    QPainterPath clip;
    clip.addRoundedRect(chip, radius, radius);
    painter->save();
    painter->setClipPath(clip);
    painter->setPen(QPen(QColor(255, 255, 255, 18), 1.f));
    painter->drawLine(QPointF(chip.left() + radius, chip.top() + 0.5),
                      QPointF(chip.right() - radius, chip.top() + 0.5));
    painter->setPen(QPen(QColor(0, 0, 0, 90), 1.f));
    painter->drawLine(QPointF(chip.left() + radius, chip.bottom() - 0.5),
                      QPointF(chip.right() - radius, chip.bottom() - 0.5));
    painter->restore();
  }

  // chip border
  painter->setBrush(Qt::NoBrush);
  painter->setPen(QPen(border, 1.f));
  painter->drawRoundedRect(chip, radius, radius);

  // --- glyph on top; adopts the accent when the icon is active
  QPen glyph_pen(this->is_active ? accent : this->color);
  glyph_pen.setWidthF(this->is_pressed ? this->pen_width + 0.3f : this->pen_width);
  glyph_pen.setCapStyle(Qt::RoundCap);
  glyph_pen.setJoinStyle(Qt::RoundJoin);
  painter->setPen(glyph_pen);
  painter->setBrush(Qt::NoBrush);
  painter->setOpacity(this->is_hovered || this->is_active ? 1.0 : 0.9);
  painter->drawPath(this->path());
}

void AbstractIcon::hoverEnterEvent(QGraphicsSceneHoverEvent *event)
{
  this->is_hovered = true;
  QToolTip::showText(event->screenPos(), this->tooltip, nullptr);
  this->update();
  QGraphicsPathItem::hoverEnterEvent(event);
}

void AbstractIcon::hoverLeaveEvent(QGraphicsSceneHoverEvent *event)
{
  this->is_hovered = false;
  this->is_pressed = false;
  QToolTip::hideText();
  this->update();
  QGraphicsPathItem::hoverLeaveEvent(event);
}

void AbstractIcon::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
  if (event->button() == Qt::LeftButton)
  {
    this->is_pressed = true;
    this->update();
    Q_EMIT this->hit_icon();
  }
  QGraphicsPathItem::mousePressEvent(event);
}

void AbstractIcon::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
  this->is_pressed = false;
  this->update();
  QGraphicsPathItem::mouseReleaseEvent(event);
}

} // namespace gngui
