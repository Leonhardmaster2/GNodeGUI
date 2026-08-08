/* Copyright (c) 2025 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <QApplication>
#include <QGraphicsScene>
#include <QGraphicsView>
#include <QInputDialog>
#include <QPainter>
#include <QPainterPath>

#include "gnodegui/graphics_comment.hpp"
#include "gnodegui/logger.hpp"
#include "gnodegui/style.hpp"

namespace gngui
{

GraphicsComment::GraphicsComment(QGraphicsItem *parent) : QGraphicsRectItem(parent)
{
  this->setFlag(QGraphicsItem::ItemIsSelectable, true);
  this->setFlag(QGraphicsItem::ItemIsMovable, true);
  this->setAcceptHoverEvents(true);
  this->setRect(0.f, 0.f, GN_STYLE->comment.width, 128.f);
  this->setZValue(-2);

  this->set_comment_text("Comment.");
}

void GraphicsComment::json_from(const nlohmann::json &json)
{
  if (json.contains("position") && json["position"].is_array() &&
      json["position"].size() == 2)
  {
    float x = json["position"][0].get<float>();
    float y = json["position"][1].get<float>();
    this->setPos(x, y);
  }

  if (json.contains("comment_text"))
    this->set_comment_text(json["comment_text"].get<std::string>());
}

nlohmann::json GraphicsComment::json_to() const
{
  nlohmann::json json;

  json["comment_text"] = this->comment_text;
  json["position"] = {this->pos().x(), this->pos().y()};

  return json;
}

void GraphicsComment::mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event)
{
  // use the window that displays the scene as parent
  QWidget *parent = nullptr;

  if (this->scene() && !this->scene()->views().isEmpty())
    parent = this->scene()->views().first()->window();

  // dialog
  bool    ok = false;
  QString new_caption = QInputDialog::getMultiLineText(parent,
                                                       "Edit Caption",
                                                       "Enter new caption:",
                                                       this->comment_text.c_str(),
                                                       &ok);

  if (ok && !new_caption.isEmpty())
    this->set_comment_text(new_caption.toStdString());

  QGraphicsRectItem::mouseDoubleClickEvent(event);
}

void GraphicsComment::paint(QPainter                       *painter,
                            const QStyleOptionGraphicsItem *option,
                            QWidget                        *widget)
{
  Q_UNUSED(option);
  Q_UNUSED(widget);

  painter->save();
  painter->setRenderHint(QPainter::Antialiasing, true);

  const QRectF r = this->rect();
  const float  radius = GN_STYLE->comment.rounding_radius;

  // solid panel background so the comment reads as an object
  painter->setPen(Qt::NoPen);
  painter->setBrush(GN_STYLE->comment.color_bg);
  painter->drawRoundedRect(r, radius, radius);

  // 1px light top bevel, clipped to the rounded panel
  {
    QPainterPath clip;
    clip.addRoundedRect(r, radius, radius);
    painter->save();
    painter->setClipPath(clip);
    painter->setPen(QPen(GN_STYLE->comment.color_bevel_top, 1.f));
    painter->drawLine(QPointF(r.left() + radius, r.top() + 0.5f),
                      QPointF(r.right() - radius, r.top() + 0.5f));
    painter->restore();
  }

  // 1px dark border
  painter->setBrush(Qt::NoBrush);
  painter->setPen(QPen(GN_STYLE->comment.color_border, 1.f));
  painter->drawRoundedRect(r, radius, radius);

  // comment text
  painter->setPen(QPen(GN_STYLE->comment.color_text));

  QRectF text_rect = r.adjusted(8.f, 6.f, -8.f, -6.f);

  painter->drawText(text_rect,
                    Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
                    this->comment_text.c_str());

  painter->restore();
}

void GraphicsComment::set_comment_text(const std::string &new_comment_text)
{
  this->comment_text = new_comment_text;

  // measure text against the same inner padding used when painting
  const float pad_x = 8.f;
  const float pad_y = 6.f;

  QFontMetrics fm(QApplication::font());
  QRect        bounding_rect = fm.boundingRect(
      QRect(0, 0, (int)(GN_STYLE->comment.width - 2.f * pad_x), INT_MAX),
      Qt::AlignLeft | Qt::AlignTop | Qt::TextWordWrap,
      QString::fromStdString(new_comment_text));

  float height = (float)bounding_rect.height() + 2.f * pad_y;

  this->setRect(0.f, 0.f, GN_STYLE->comment.width, height);

  this->update();
}

} // namespace gngui
