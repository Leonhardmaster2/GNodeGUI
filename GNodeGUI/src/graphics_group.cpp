/* Copyright (c) 2024 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <QAction>
#include <QGraphicsProxyWidget>
#include <QGraphicsScene>
#include <QInputDialog>
#include <QLineEdit>
#include <QMenu>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QStyle>

#include "gnodegui/graphics_group.hpp"
#include "gnodegui/graphics_link.hpp"
#include "gnodegui/logger.hpp"
#include "gnodegui/style.hpp"

namespace gngui
{

QPixmap create_colored_pixmap(const QColor &color, QSize size = QSize(64, 16))
{
  QPixmap pixmap(size);
  pixmap.fill(Qt::transparent); // Transparent background
  QPainter painter(&pixmap);
  painter.setBrush(QBrush(color));
  painter.setPen(Qt::NoPen);
  painter.drawRect(0, 0, size.width(), size.height());
  return pixmap;
}

GraphicsGroup::GraphicsGroup(QGraphicsItem *parent)
    : QGraphicsRectItem(parent), resizing(false), resize_handle_size(20.f)
{
  this->setFlag(QGraphicsItem::ItemIsSelectable, true);
  this->setFlag(QGraphicsItem::ItemIsMovable, true);
  this->setAcceptHoverEvents(true);
  this->setZValue(-3.f); // behind nodes, links and comments
  this->setRect(0.f, 0.f, GN_STYLE->group.default_width, GN_STYLE->group.default_height);

  // Caption text item, left-aligned inside the beveled header strip
  this->caption_item = new QGraphicsTextItem("Double-click to edit caption", this);
  this->caption_item->setTextInteractionFlags(Qt::NoTextInteraction);
  this->caption_item->setFlag(QGraphicsItem::ItemIsSelectable, false);

  QFont font = this->caption_item->font();
  font.setBold(GN_STYLE->group.bold_caption);
  font.setCapitalization(QFont::AllUppercase);
  font.setLetterSpacing(QFont::AbsoluteSpacing, 1.2);
  this->caption_item->setFont(font);

  // section-title ink; state is encoded by the border, not the caption fill
  this->caption_item->setDefaultTextColor(GN_STYLE->node.color_caption);

  this->set_color(GN_STYLE->group.color);
  this->update_caption_position();
}

void GraphicsGroup::contextMenuEvent(QGraphicsSceneContextMenuEvent *event)
{
  // first check that there is no node underneath, if so, nothing is
  // done and priority is given to the node context menu
  for (auto &item : this->scene()->items())
    if (GraphicsNode *p_node = dynamic_cast<GraphicsNode *>(item))
      if (p_node->contains(p_node->mapFromScene(event->scenePos())))
        return;

  // if not, generate the context menu
  QMenu menu;

  // get the default icon size for the QMenu
  int   icon_size = menu.style()->pixelMetric(QStyle::PM_SmallIconSize);
  QSize psize = QSize(icon_size, icon_size);

  // create actions with colored rectangles
  std::vector<QAction *> actions = {};

  for (auto &[name, color] : GN_STYLE->group.color_map)
  {
    QAction *action = menu.addAction(create_colored_pixmap(color, psize),
                                     QString::fromStdString(name));
    actions.push_back(action);
  }

  // show the menu at the event's position
  QAction *selected_action = menu.exec(event->screenPos());

  // set the color based on the selected action
  auto it = std::find(actions.begin(), actions.end(), selected_action);
  if (it != actions.end())
  {
    size_t index = std::distance(actions.begin(), it);
    auto   color_it = std::next(GN_STYLE->group.color_map.begin(), index);
    this->set_color(color_it->second);
  }

  event->accept();
}

GraphicsGroup::Corner GraphicsGroup::get_resize_corner(const QPointF &pos) const
{
  QRectF rect = this->rect();
  QSizeF handle_size(this->resize_handle_size, this->resize_handle_size);

  QPointF top_left = rect.topLeft();
  QPointF top_right = rect.topRight() - QPointF(this->resize_handle_size, 0);
  QPointF bottom_left = rect.bottomLeft() - QPointF(0, this->resize_handle_size);
  QPointF bottom_right = rect.bottomRight() -
                         QPointF(this->resize_handle_size, this->resize_handle_size);

  QRectF top_left_rect(top_left, handle_size);
  QRectF top_right_rect(top_right, handle_size);
  QRectF bottom_left_rect(bottom_left, handle_size);
  QRectF bottom_right_rect(bottom_right, handle_size);

  if (top_left_rect.contains(pos))
    return Corner::TOP_LEFT;
  if (top_right_rect.contains(pos))
    return Corner::TOP_RIGHT;
  if (bottom_left_rect.contains(pos))
    return Corner::BOTTOM_LEFT;
  if (bottom_right_rect.contains(pos))
    return Corner::BOTTOM_RIGHT;

  return Corner::NONE;
}

void GraphicsGroup::hoverEnterEvent(QGraphicsSceneHoverEvent *event)
{
  this->is_hovered = true;
  QGraphicsRectItem::hoverEnterEvent(event);
}

void GraphicsGroup::hoverLeaveEvent(QGraphicsSceneHoverEvent *event)
{
  this->is_hovered = false;
  QGraphicsRectItem::hoverLeaveEvent(event);
}

void GraphicsGroup::hoverMoveEvent(QGraphicsSceneHoverEvent *event)
{
  // Change the cursor when hovering near the edges or corners for resizing
  Corner corner = get_resize_corner(event->pos());

  switch (corner)
  {
  case Corner::TOP_LEFT:
  case Corner::BOTTOM_RIGHT:
    setCursor(Qt::SizeFDiagCursor);
    break;
  case Corner::TOP_RIGHT:
  case Corner::BOTTOM_LEFT:
    setCursor(Qt::SizeBDiagCursor);
    break;
  default:
    setCursor(Qt::ArrowCursor);
    break;
  }

  QGraphicsRectItem::hoverMoveEvent(event);
}

QVariant GraphicsGroup::itemChange(GraphicsItemChange change, const QVariant &value)
{
  if (change == QGraphicsItem::ItemSceneChange && scene())
    rearrange_z_order_by_size();
  return QGraphicsRectItem::itemChange(change, value);
}

void GraphicsGroup::json_from(const nlohmann::json &json)
{
  // Caption
  if (json.contains("caption") && json["caption"].is_string())
    this->set_caption(json["caption"].get<std::string>());

  // Color
  if (json.contains("color") && json["color"].is_array() && json["color"].size() == 4)
  {
    auto cvec = json["color"];
    this->set_color(QColor(cvec[0].get<int>(),
                           cvec[1].get<int>(),
                           cvec[2].get<int>(),
                           cvec[3].get<int>()));
  }

  // Position
  if (json.contains("position") && json["position"].is_array() &&
      json["position"].size() >= 2)
  {
    auto  pos = json["position"];
    float x = pos[0].get<float>();
    float y = pos[1].get<float>();
    this->setPos(x, y);
  }

  // Width and height
  float width = GN_STYLE->group.default_width;
  float height = GN_STYLE->group.default_height;

  if (json.contains("width") && json["width"].is_number())
    width = json["width"].get<float>();
  if (json.contains("height") && json["height"].is_number())
    height = json["height"].get<float>();

  this->setRect(0, 0, width, height);

  this->update_caption_position();
}

nlohmann::json GraphicsGroup::json_to() const
{
  nlohmann::json json;

  json["caption"] = this->caption_item->document()->toRawText().toStdString();
  json["color"] = {this->color.red(),
                   this->color.green(),
                   this->color.blue(),
                   this->color.alpha()};

  QRectF box = this->sceneBoundingRect();
  json["position"] = {box.x(), box.y()};
  json["width"] = box.width();
  json["height"] = box.height();

  return json;
}

void GraphicsGroup::mouseDoubleClickEvent(QGraphicsSceneMouseEvent *event)
{
  // check if double-click is on the caption to start editing
  QRectF bbox = this->caption_item->boundingRect();
  bbox.moveTo(this->caption_item->pos());

  // event position with respect current graphic item
  QPointF item_pos = event->scenePos() - this->scenePos();

  if (bbox.contains(item_pos))
  {
    bool    ok;
    QString new_caption = QInputDialog::getText(nullptr,
                                                "Edit Caption",
                                                "Enter new caption:",
                                                QLineEdit::Normal,
                                                this->caption_item->toPlainText(),
                                                &ok);
    if (ok && !new_caption.isEmpty())
    {
      this->caption_item->setPlainText(new_caption);
      this->update_caption_position();
    }
  }
  QGraphicsRectItem::mouseDoubleClickEvent(event);
}

void GraphicsGroup::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
  // alt is reserved for pulling nodes out of wire chains: let the
  // press fall through to the node underneath
  if (event->modifiers() & Qt::AltModifier)
  {
    event->ignore();
    return;
  }

  if (event->button() == Qt::LeftButton)
  {
    // --- resizing and dragging

    // check if mouse is near a corner or edge for resizing
    this->current_corner = this->get_resize_corner(event->pos());

    if (this->current_corner != NONE)
    {
      this->resizing = true;
      this->resize_start_pos = event->pos();
    }
    else
    {
      // begin dragging all items inside the rectangle
      this->dragging = true;
      this->drag_start_pos = event->scenePos();

      QRectF bbox = this->rect();
      bbox.moveTo(this->scenePos());
      this->update_selected_items();
    }
  }

  QGraphicsRectItem::mousePressEvent(event);
}

void GraphicsGroup::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
  if (resizing)
  {
    // Resize the rectangle based on the corner being resized
    QRectF  new_rect = this->rect();
    QPointF delta = event->pos() - this->resize_start_pos;

    switch (this->current_corner)
    {
    case Corner::TOP_LEFT:
      new_rect.setTopLeft(new_rect.topLeft() + delta);
      break;
    case Corner::TOP_RIGHT:
      new_rect.setTopRight(new_rect.topRight() + delta);
      break;
    case Corner::BOTTOM_LEFT:
      new_rect.setBottomLeft(new_rect.bottomLeft() + delta);
      break;
    case Corner::BOTTOM_RIGHT:
      new_rect.setBottomRight(new_rect.bottomRight() + delta);
      break;
    default:
      break;
    }

    this->setRect(new_rect);
    this->resize_start_pos = event->pos();
    this->update_selected_items();

    this->update_caption_position();
    return;
  }
  else if (dragging)
  {
    // move the rectangle and items inside it
    QPointF delta = event->scenePos() - this->drag_start_pos;

    // move the nodes first
    for (QGraphicsItem *item : this->selected_items)
    {
      GraphicsNode  *p_node = dynamic_cast<GraphicsNode *>(item);
      GraphicsGroup *p_group = dynamic_cast<GraphicsGroup *>(item);

      if (p_node || p_group)
        item->moveBy(delta.x(), delta.y());
    }

    // then make the links follow (all of them)
    for (QGraphicsItem *item : this->scene()->items())
    {
      if (GraphicsLink *p_link = dynamic_cast<GraphicsLink *>(item))
        p_link->update_path();
    }

    // move the rectangle itself
    this->setPos(pos() + delta);
    this->drag_start_pos = event->scenePos();

    this->update_caption_position();
  }

  QGraphicsRectItem::mouseMoveEvent(event);
}

void GraphicsGroup::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
  this->resizing = false;
  this->dragging = false;
  this->rearrange_z_order_by_size();
  QGraphicsRectItem::mouseReleaseEvent(event);
}

void GraphicsGroup::paint(QPainter                       *painter,
                          const QStyleOptionGraphicsItem *option,
                          QWidget                        *widget)
{
  Q_UNUSED(option);
  Q_UNUSED(widget);

  painter->save();
  painter->setRenderHint(QPainter::Antialiasing, true);

  const QRectF r = this->rect();
  const float  radius = GN_STYLE->group.rounding_radius;
  const float  header_h = std::min(GN_STYLE->group.header_height, (float)r.height());

  QPainterPath body_path;
  body_path.addRoundedRect(r, radius, radius);

  // --- Section body: low-opacity #2b2b2b so nodes inside stay readable

  QColor body = GN_STYLE->group.color_body;
  body.setAlphaF(GN_STYLE->group.body_alpha);
  painter->setPen(Qt::NoPen);
  painter->setBrush(body);
  painter->drawPath(body_path);

  // --- Header strip: beveled #333333 band, clipped to the rounded top

  const QRectF strip(r.left(), r.top(), r.width(), header_h);

  painter->save();
  painter->setClipPath(body_path);

  QColor header = GN_STYLE->group.color_header;
  header.setAlphaF(GN_STYLE->group.header_alpha);
  painter->setPen(Qt::NoPen);
  painter->setBrush(header);
  painter->drawRect(strip);

  // 1px light top bevel + dark bottom bevel
  painter->setPen(QPen(GN_STYLE->node.color_bevel_top, 1.f));
  painter->drawLine(QPointF(strip.left(), strip.top() + 0.5f),
                    QPointF(strip.right(), strip.top() + 0.5f));
  painter->setPen(QPen(GN_STYLE->node.color_bevel_bottom, 1.f));
  painter->drawLine(QPointF(strip.left(), strip.bottom() - 0.5f),
                    QPointF(strip.right(), strip.bottom() - 0.5f));
  painter->restore();

  // --- Accent index mark on the header's left (the group colour)

  {
    const float sz = 10.f;
    const QRectF mark(r.left() + 10.f, r.top() + 0.5f * (header_h - sz), sz, sz);
    painter->setPen(Qt::NoPen);
    painter->setBrush(this->color);
    painter->drawRoundedRect(mark, 1.f, 1.f);
    painter->setPen(QPen(QColor(255, 255, 255, 40), 1.f));
    painter->drawLine(QPointF(mark.left() + 0.5f, mark.top() + 0.5f),
                      QPointF(mark.right() - 0.5f, mark.top() + 0.5f));
  }

  // --- Border: state is the accent border, never a fill

  QColor pen_color = GN_STYLE->node.color_border;
  qreal  pen_width = GN_STYLE->group.pen_width;
  if (this->isSelected())
  {
    pen_color = GN_STYLE->group.color_selected;
    pen_width = GN_STYLE->group.pen_width_selected;
  }
  else if (this->is_hovered)
  {
    pen_color = GN_STYLE->node.color_border_hovered;
    pen_width = GN_STYLE->group.pen_width_hovered;
  }
  painter->setBrush(Qt::NoBrush);
  painter->setPen(QPen(pen_color, pen_width));
  painter->drawRoundedRect(r, radius, radius);

  painter->restore();
}

void GraphicsGroup::rearrange_z_order_by_size()
{
  if (!this->scene())
    return;

  // reorder Z-order of groups by group size (smaller groups in front)
  std::vector<GraphicsGroup *> groups;

  for (QGraphicsItem *item : this->scene()->items())
  {
    if (GraphicsGroup *p_group = dynamic_cast<GraphicsGroup *>(item))
      groups.push_back(p_group);
  }

  if (groups.size() < 2)
    return;

  std::sort(groups.begin(),
            groups.end(),
            [](QGraphicsItem *a, QGraphicsItem *b)
            {
              QRectF rect_a = a->boundingRect();
              QRectF rect_b = b->boundingRect();
              qreal  area_a = rect_a.width() * rect_a.height();
              qreal  area_b = rect_b.width() * rect_b.height();
              return area_a > area_b; // smallest last, largest first
            });

  // groups sit behind nodes, links and comments; larger groups go furthest
  // back so a smaller nested group still reads on top of its container
  qreal z_value = -3.0;
  for (auto item : groups)
  {
    item->setZValue(z_value);
    z_value += 0.01; // each smaller group slightly in front of the previous
  }
}

void GraphicsGroup::set_caption(const std::string &new_caption)
{
  this->caption_item->setPlainText(new_caption.c_str());
  this->update_caption_position();
}

void GraphicsGroup::set_color(const QColor &new_color)
{
  this->color = new_color;
  this->update();
}

void GraphicsGroup::update_caption_position()
{
  QRectF rect = this->rect();
  QRectF caption_bbox = this->caption_item->boundingRect();

  // left-aligned inside the header strip, after the accent index mark,
  // vertically centred in the strip
  const float pad = 10.f;
  const float index = 10.f;
  const float text_x = rect.left() + pad + index + pad;
  const float text_y = rect.top() +
                       0.5f * (GN_STYLE->group.header_height - caption_bbox.height());
  this->caption_item->setPos(QPointF(text_x, text_y));
}

void GraphicsGroup::update_selected_items()
{
  if (!scene())
    return;

  QRectF bbox = this->sceneBoundingRect();

  this->selected_items.clear();
  for (QGraphicsItem *item : this->scene()->items(bbox))
  {
    if (item == this)
      continue;

    if (bbox.contains(item->sceneBoundingRect()))
      this->selected_items.push_back(item);
  }
}

} // namespace gngui
