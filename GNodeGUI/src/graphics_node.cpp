/* Copyright (c) 2024 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <cmath>
#include <sstream>

#include <QApplication>
#include <QGraphicsProxyWidget>
#include <QGraphicsRectItem>
#include <QGraphicsScene>
#include <QGraphicsSceneMouseEvent>
#include <QGraphicsView>
#include <QLinearGradient>
#include <QPainter>
#include <QPainterPath>

#include "gnodegui/graphics_link.hpp"
#include "gnodegui/graphics_node.hpp"
#include "gnodegui/icons/reload_icon.hpp"
#include "gnodegui/icons/show_settings_icon.hpp"
#include "gnodegui/logger.hpp"
#include "gnodegui/style.hpp"
#include "gnodegui/utils.hpp"

namespace gngui
{

// active alignment guides for the node currently being dragged (only one
// node drags at a time); the viewer reads these to draw the guide lines
static std::vector<GraphicsNode::SnapGuide> g_snap_guides;

// shared phase of the indeterminate build sweep, advanced by the viewer's
// single animation timer so every building node stays in step
static float g_compute_phase = 0.f;

const std::vector<GraphicsNode::SnapGuide> &GraphicsNode::active_snap_guides()
{
  return g_snap_guides;
}

void GraphicsNode::clear_snap_guides() { g_snap_guides.clear(); }

GraphicsNode::GraphicsNode(QPointer<NodeProxy> p_proxy, QGraphicsItem *parent)
    : QGraphicsRectItem(parent), p_proxy(p_proxy)
{
  if (!this->p_proxy)
  {
    Logger::log()->error("GraphicsNode::GraphicsNode: input p_proxy is nullptr");
    return;
  }

  // item flags
  this->setFlag(QGraphicsItem::ItemIsSelectable, true);
  this->setFlag(QGraphicsItem::ItemIsMovable, true);
  this->setFlag(QGraphicsItem::ItemDoesntPropagateOpacityToChildren, false);
  this->setFlag(QGraphicsItem::ItemIsFocusable, true);
  this->setFlag(QGraphicsItem::ItemClipsChildrenToShape, false);
  this->setFlag(QGraphicsItem::ItemSendsScenePositionChanges, true);

  this->setAcceptHoverEvents(true);
  this->setOpacity(1.f);
  this->setZValue(0);

  // tooltip
  const std::string tooltip = this->p_proxy->get_tool_tip_text();
  if (!tooltip.empty())
    this->setToolTip(QString::fromStdString(tooltip));

  // initialize port states
  this->is_port_hovered.resize(this->get_nports());
  this->connected_link_ref.resize(this->get_nports());

  // geometry
  this->update_geometry();
}

GraphicsNode::~GraphicsNode()
{
  Logger::log()->debug("GraphicsNode::~GraphicsNode: {}", this->get_id());

  // stop interactions
  this->setEnabled(false);
  this->setAcceptHoverEvents(false);
  this->setAcceptedMouseButtons(Qt::NoButton);

  // destroy proxy widget safely
  if (this->proxy_widget)
  {
    this->proxy_widget->setWidget(nullptr);
    this->proxy_widget->deleteLater();
    this->proxy_widget = nullptr;
  }
}

std::string GraphicsNode::get_caption() const
{
  if (!this->p_proxy)
    return std::string();

  return this->p_proxy->get_caption();
}

std::string GraphicsNode::get_category() const
{
  if (!this->p_proxy)
    return std::string();

  return this->p_proxy->get_category();
}

std::vector<std::string> GraphicsNode::get_category_splitted(char delimiter) const
{
  return split_string(this->get_category(), delimiter);
}

std::string GraphicsNode::get_data_type(int port_index) const
{
  if (!this->p_proxy)
    return std::string();

  return this->p_proxy->get_data_type(port_index);
}

const GraphicsNodeGeometry &GraphicsNode::get_geometry() const { return this->geometry; }

int GraphicsNode::get_hovered_port_index() const
{
  auto it = std::find(this->is_port_hovered.begin(), this->is_port_hovered.end(), true);

  // if found, calculate the index; otherwise, return -1
  if (it != this->is_port_hovered.end())
  {
    int index = std::distance(this->is_port_hovered.begin(), it);
    return index;
  }
  else
    return -1;
}

std::string GraphicsNode::get_id() const
{
  if (!this->p_proxy)
    return std::string();

  return this->p_proxy->get_id();
}

std::string GraphicsNode::get_main_category() const
{
  std::string node_category = this->get_category();
  int         pos = node_category.find("/");
  return node_category.substr(0, pos);
}

int GraphicsNode::get_nports() const
{
  if (!this->p_proxy)
    return 0;

  return this->p_proxy->get_nports();
}

std::string GraphicsNode::get_port_caption(int port_index) const
{
  if (!this->p_proxy)
    return std::string();

  return this->p_proxy->get_port_caption(port_index);
}

std::string GraphicsNode::get_port_id(int port_index) const
{
  if (!this->p_proxy)
    return std::string();

  return this->p_proxy->get_port_id(port_index);
}

int GraphicsNode::get_port_index(const std::string &id) const
{
  for (int k = 0; k < this->get_nports(); k++)
    if (this->get_port_id(k) == id)
      return k;

  return -1;
}

PortType GraphicsNode::get_port_type(int port_index) const
{
  if (!this->p_proxy)
    return PortType::OUT;

  return this->p_proxy->get_port_type(port_index);
}

const NodeProxy *GraphicsNode::get_proxy_ref() const { return this->p_proxy; }

QSizeF GraphicsNode::get_widget_size() const
{
  QSizeF size = QSizeF();

  // a hidden widget must not reserve its footprint, otherwise turning the
  // thumbnail off leaves a node-sized hole where it used to be
  if (this->proxy_widget && this->is_widget_visible)
  {
    if (QWidget *widget = this->proxy_widget->widget())
      size = widget->size();
  }

  return size;
}

void GraphicsNode::hoverEnterEvent(QGraphicsSceneHoverEvent *event)
{
  this->is_node_hovered = true;
  this->update();
  this->redraw_links(); // wires brighten while this node is hovered

  QGraphicsRectItem::hoverEnterEvent(event);
}

void GraphicsNode::hoverLeaveEvent(QGraphicsSceneHoverEvent *event)
{
  this->is_node_hovered = false;
  this->setCursor(Qt::ArrowCursor);
  this->update();
  this->redraw_links();

  QGraphicsRectItem::hoverLeaveEvent(event);
}

void GraphicsNode::hoverMoveEvent(QGraphicsSceneHoverEvent *event)
{
  QPointF pos = event->pos();
  QPointF scene_pos = this->mapToScene(pos);
  QPointF item_pos = scene_pos - this->scenePos();

  if (this->update_is_port_hovered(item_pos))
    this->update();

  QGraphicsRectItem::hoverMoveEvent(event);
}

bool GraphicsNode::is_port_available(int port_index)
{
  return this->get_port_type(port_index) == PortType::OUT ||
         !this->connected_link_ref[port_index];
}

QVariant GraphicsNode::itemChange(GraphicsItemChange change, const QVariant &value)
{
  // alignment snapping: adjust the proposed position before it is applied,
  // unless the user holds Alt for free placement. Only while this node is
  // the one being dragged (not during programmatic moves).
  if (change == QGraphicsItem::ItemPositionChange && this->is_node_dragged &&
      !(QApplication::keyboardModifiers() & Qt::AltModifier))
  {
    QPointF proposed = value.toPointF();
    return this->snapped_position(proposed);
  }

  if (change == QGraphicsItem::ItemSelectedHasChanged)
  {
    const bool new_selection_state = value.toBool();

    if (new_selection_state)
    {
      if (this->selected)
        this->selected(this->get_id());
    }
    else
    {
      if (this->deselected)
        this->deselected(this->get_id());
    }
  }

  if (change == QGraphicsItem::ItemSelectedHasChanged)
  {
    // selecting a node lights up its wires
    this->redraw_links();
  }

  if (change == QGraphicsItem::ItemPositionHasChanged)
  {
    // move the rest of the selection rigidly with the anchor node
    if (this->is_node_dragged && !this->group_followers.empty())
    {
      const QPointF anchor = this->pos();
      for (auto &f : this->group_followers)
        if (f.first)
        {
          f.first->setPos(anchor + f.second);
          f.first->update_links();
        }
    }

    this->update_links();
    // keep the alignment guides painted where the node now sits
    if (this->is_node_dragged && this->scene())
      this->scene()->update();

    // live splice-target highlight (single-node drag only)
    if (this->is_node_dragged && this->group_followers.empty() &&
        this->node_drag_moved)
      this->node_drag_moved(this);
  }

  return QGraphicsItem::itemChange(change, value);
}

void GraphicsNode::json_from(const nlohmann::json &json)
{
  json_safe_get(json, "is_widget_visible", this->is_widget_visible);
  json_safe_get(json, "show_port_labels", this->show_port_labels);

  // hidden ports are stored by port id, not index, so the layout survives a
  // node gaining or losing ports between sessions
  this->port_visible.assign(this->get_nports(), true);

  if (json.contains("hidden_ports") && json["hidden_ports"].is_array())
    for (const auto &entry : json["hidden_ports"])
      if (entry.is_string())
      {
        const int index = this->get_port_index(entry.get<std::string>());
        if (index >= 0 && index < (int)this->port_visible.size())
          this->port_visible[index] = false;
      }

  this->set_widget_visibility(this->is_widget_visible);
  this->update_geometry();

  float x = 0;
  float y = 0;
  json_safe_get(json, "scene_position.x", x);
  json_safe_get(json, "scene_position.y", y);
  this->setPos(QPointF(x, y));
}

nlohmann::json GraphicsNode::json_to() const
{
  nlohmann::json json;

  json["is_widget_visible"] = this->is_widget_visible;
  json["show_port_labels"] = this->show_port_labels;

  {
    std::vector<std::string> hidden;
    for (int k = 0; k < (int)this->port_visible.size(); k++)
      if (!this->port_visible[k])
        hidden.push_back(this->get_port_id(k));
    json["hidden_ports"] = hidden;
  }

  json["scene_position.x"] = this->scenePos().x();
  json["scene_position.y"] = this->scenePos().y();

  // for info only
  {
    json["id"] = this->get_id();
    json["caption"] = this->get_caption();
  }

  return json;
}

void GraphicsNode::mouseMoveEvent(QGraphicsSceneMouseEvent *event)
{
  // let the base class handle normal movement
  QGraphicsItem::mouseMoveEvent(event);
}

void GraphicsNode::mousePressEvent(QGraphicsSceneMouseEvent *event)
{
  if (event->button() == Qt::LeftButton)
  {
    int hovered_port_index = this->get_hovered_port_index();

    if (hovered_port_index >= 0)
    {
      Logger::log()->trace("GraphicsNode::mousePressEvent: connection_started {}:{}",
                           this->get_id(),
                           hovered_port_index);

      this->has_connection_started = true;
      this->setFlag(QGraphicsItem::ItemIsMovable, false);
      this->port_index_from = hovered_port_index;
      this->data_type_connecting = this->get_data_type(hovered_port_index);
      if (this->connection_started)
        this->connection_started(this, hovered_port_index);
      event->accept();
    }
    else
    {
      // alt-drag pulls the node out of its wire chain: the viewer
      // reconnects the neighbours before the node moves
      if ((event->modifiers() & Qt::AltModifier) && this->alt_drag_started)
        this->alt_drag_started(this);

      this->is_node_dragged = true;

      // if part of a multi-selection, this pressed node becomes the anchor;
      // the other selected nodes follow it rigidly (see itemChange) so the
      // whole group snaps together instead of drifting apart
      this->group_followers.clear();
      if (this->isSelected() && this->scene())
        for (QGraphicsItem *it : this->scene()->selectedItems())
        {
          GraphicsNode *n = dynamic_cast<GraphicsNode *>(it);
          if (n && n != this)
          {
            this->group_followers.emplace_back(n, n->pos() - this->pos());
            // stop Qt moving them independently; the anchor drives them
            n->setFlag(QGraphicsItem::ItemIsMovable, false);
          }
        }
    }
  }

  else if (event->button() == Qt::RightButton)
  {
    QPointF pos = event->pos();
    QPointF scene_pos = this->mapToScene(pos);
    if (this->right_clicked)
      this->right_clicked(this->get_id(), scene_pos);
  }

  QGraphicsRectItem::mousePressEvent(event);
}

void GraphicsNode::mouseReleaseEvent(QGraphicsSceneMouseEvent *event)
{
  if (event->button() == Qt::LeftButton)
  {
    if (this->is_node_dragged)
    {
      this->is_node_dragged = false;

      // restore movability of the followers that were locked to the anchor
      for (auto &f : this->group_followers)
        if (f.first)
          f.first->setFlag(QGraphicsItem::ItemIsMovable, true);
      const bool was_group_drag = !this->group_followers.empty();
      this->group_followers.clear();

      // drop the alignment guides and repaint the canvas foreground
      if (!g_snap_guides.empty())
      {
        g_snap_guides.clear();
        if (this->scene())
          this->scene()->update();
      }
      // let the viewer splice this node into a link it was dropped onto
      // (only for a single-node drag; a group drag never splices)
      if (!was_group_drag && this->node_drag_finished)
        this->node_drag_finished(this);
    }
    else if (this->has_connection_started)
    {
      bool                   is_dropped = true;
      QList<QGraphicsItem *> items_under_mouse = scene()->items(event->scenePos());

      for (QGraphicsItem *item : items_under_mouse)
      {
        if (GraphicsNode *p_target_node = dynamic_cast<GraphicsNode *>(item))
        {

          int hovered_port_index = p_target_node ? p_target_node->get_hovered_port_index()
                                                 : -1;
          if (hovered_port_index >= 0 && p_target_node != this)
          {
            Logger::log()->trace(
                "GraphicsNode::mouseReleaseEvent: connection_finished {}:{}",
                p_target_node->get_id(),
                hovered_port_index);

            if (this->connection_finished)
              this->connection_finished(this,
                                        this->port_index_from,
                                        p_target_node,
                                        hovered_port_index);

            is_dropped = false;
            break;
          }
          else
          {
            is_dropped = true;
            break;
          }
        }
      }

      this->reset_is_port_hovered();
      this->update();

      if (is_dropped)
      {
        Logger::log()->trace("GraphicsNode::mouseReleaseEvent connection_dropped {}",
                             this->get_id());

        if (this->connection_dropped)
          this->connection_dropped(this, this->port_index_from, event->scenePos());
      }

      this->has_connection_started = false;

      // clean-up port color state
      for (QGraphicsItem *item : this->scene()->items())
      {
        if (GraphicsNode *node = dynamic_cast<GraphicsNode *>(item))
        {
          node->data_type_connecting = "";
          node->update();
        }
      }

      this->setFlag(QGraphicsItem::ItemIsMovable, true);
    }
  }

  QGraphicsRectItem::mouseReleaseEvent(event);
}

void GraphicsNode::set_compute_phase(float phase) { g_compute_phase = phase; }

float GraphicsNode::get_compute_phase() { return g_compute_phase; }

void GraphicsNode::on_compute_finished()
{
  Logger::log()->trace("GraphicsNode::on_compute_finished, node {}", this->get_caption());

  if (this->is_node_computing)
    this->compute_ms = std::chrono::duration<double, std::milli>(
                           std::chrono::steady_clock::now() - this->compute_start)
                           .count();

  this->is_node_computing = false;

  // the progress strip is released, so the node shrinks back
  this->update_geometry();
  this->update_links();
  this->update();
}

void GraphicsNode::on_compute_started()
{
  Logger::log()->trace("GraphicsNode::on_compute_started, node {}", this->get_caption());

  this->compute_start = std::chrono::steady_clock::now();
  this->is_node_computing = true;

  // the node grows by the progress strip's band
  this->update_geometry();
  this->update_links();
  this->update();
}

void GraphicsNode::paint(QPainter *painter,
                         const QStyleOptionGraphicsItem * /* option */,
                         QWidget * /* widget */)
{
  if (!this->p_proxy)
    return;

  if (current_widget_size != this->get_widget_size())
    this->update_geometry();

  painter->save();
  painter->setRenderHint(QPainter::Antialiasing, true);

  const float  radius = GN_STYLE->node.rounding_radius;
  const QRectF body = this->geometry.body_rect;

  // rounded body path, reused as a clip so the caption strip and bevels
  // stay inside the node's corners
  QPainterPath body_path;
  body_path.addRoundedRect(body, radius, radius);

  // --- Body

  painter->setBrush(QBrush(GN_STYLE->node.color_bg));
  painter->setPen(Qt::NoPen);
  painter->drawPath(body_path);

  // --- Caption strip (one beveled Section-style header)

  std::string main_category = this->get_main_category();
  QColor      accent = get_color_from_category(main_category);

  if (this->is_node_computing)
  {
    QColor dim_color = accent;
    dim_color.setAlphaF(0.5f * accent.alphaF());
    accent = dim_color;
  }

  const QRectF strip = this->geometry.header_rect;

  painter->save();
  painter->setClipPath(body_path); // keep the strip within the rounded top

  // strip surface
  painter->setBrush(QBrush(GN_STYLE->node.color_caption_strip));
  painter->setPen(Qt::NoPen);
  painter->drawRect(strip);

  // 1px light top bevel + 1px dark bottom bevel (the machined edge)
  painter->setPen(QPen(GN_STYLE->node.color_bevel_top, 1.f));
  painter->drawLine(QPointF(strip.left(), strip.top() + 0.5f),
                    QPointF(strip.right(), strip.top() + 0.5f));
  painter->setPen(QPen(GN_STYLE->node.color_bevel_bottom, 1.f));
  painter->drawLine(QPointF(strip.left(), strip.bottom() - 0.5f),
                    QPointF(strip.right(), strip.bottom() - 0.5f));

  painter->restore();

  // --- Accent index mark: the category accent lives here, not in a stripe

  {
    const QRectF idx = this->geometry.caption_index_rect;
    painter->setPen(Qt::NoPen);
    painter->setBrush(accent);
    painter->drawRoundedRect(idx, 1.f, 1.f);
    // tiny top bevel on the mark for the same raised feel
    QColor mark_bevel(255, 255, 255, 40);
    painter->setPen(QPen(mark_bevel, 1.f));
    painter->drawLine(QPointF(idx.left() + 0.5f, idx.top() + 0.5f),
                      QPointF(idx.right() - 0.5f, idx.top() + 0.5f));
  }

  // --- Caption title: bold, uppercase, tracked, in the section-title ink

  {
    QFont title_font = painter->font();
    title_font.setBold(true);
    title_font.setCapitalization(QFont::AllUppercase);
    title_font.setLetterSpacing(QFont::AbsoluteSpacing, 1.2);
    painter->setFont(title_font);
    painter->setPen(GN_STYLE->node.color_caption);
    painter->drawText(this->geometry.caption_rect,
                      Qt::AlignLeft | Qt::AlignVCenter,
                      this->geometry.caption_display);
    painter->setFont(QFont()); // restore default for port labels
  }

  // --- Build duration: small, right-aligned in the caption strip, in the
  //     faint ink. Only text carries this, never a fill.

  if (GN_STYLE->node.show_compute_time && this->compute_ms >= 0.0 &&
      !this->is_node_computing)
  {
    QString label;
    if (this->compute_ms < 1.0)
      label = "<1 ms";
    else if (this->compute_ms < 1000.0)
      label = QString::number(int(this->compute_ms + 0.5)) + " ms";
    else
      label = QString::number(this->compute_ms / 1000.0, 'f', 2) + " s";

    QFont time_font = painter->font();
    time_font.setPointSizeF(std::max(6.0, time_font.pointSizeF() - 2.0));
    painter->setFont(time_font);

    // keep clear of the error/warning badge when one is shown
    const float badge_room = (this->badge != NodeBadge::BADGE_NONE) ? 20.f : 0.f;
    QRectF      time_rect = this->geometry.header_rect.adjusted(
        0.f, 0.f, -(GN_STYLE->node.padding + badge_room), 0.f);

    painter->setPen(GN_STYLE->node.color_compute_time);
    painter->drawText(time_rect, Qt::AlignRight | Qt::AlignVCenter, label);
    painter->setFont(QFont());
  }

  // --- Body bevels: 1px light line inside the top, dark line inside the
  //     bottom, so the whole node reads as a raised machined surface

  painter->save();
  painter->setClipPath(body_path);
  painter->setBrush(Qt::NoBrush);
  painter->setPen(QPen(QColor(255, 255, 255, 18), 1.f));
  painter->drawLine(QPointF(body.left() + radius, body.top() + 0.5f),
                    QPointF(body.right() - radius, body.top() + 0.5f));
  painter->setPen(QPen(QColor(0, 0, 0, 90), 1.f));
  painter->drawLine(QPointF(body.left() + radius, body.bottom() - 0.5f),
                    QPointF(body.right() - radius, body.bottom() - 0.5f));
  painter->restore();

  // --- Build progress: a thin indeterminate sweep across the foot of the
  //     body. There is no percentage to report, so a lit segment travels the
  //     track; the accent is the fill, as everywhere else.

  if (this->is_node_computing && !this->geometry.compute_bar_rect.isNull())
  {
    const QRectF track = this->geometry.compute_bar_rect;

    painter->save();
    painter->setPen(Qt::NoPen);

    // recessed track
    painter->setBrush(GN_STYLE->node.color_compute_track);
    painter->drawRoundedRect(track, 1.f, 1.f);

    // travelling segment, wrapping at the ends
    const float sweep_w = std::max(8.f,
                                   float(track.width()) *
                                       GN_STYLE->node.compute_bar_sweep);
    const float span = float(track.width()) + sweep_w;
    const float x = track.left() - sweep_w + g_compute_phase * span;

    QRectF lit(x, track.top(), sweep_w, track.height());
    lit = lit.intersected(track);

    if (!lit.isEmpty())
    {
      painter->setBrush(GN_STYLE->node.color_compute_bar);
      painter->drawRoundedRect(lit, 1.f, 1.f);
    }

    painter->restore();
  }

  // --- Border: state is encoded by the border, never by a fill

  painter->setBrush(Qt::NoBrush);
  if (this->isSelected())
    painter->setPen(
        QPen(GN_STYLE->node.color_selected, GN_STYLE->node.pen_width_selected));
  else if (this->is_node_hovered)
    painter->setPen(
        QPen(GN_STYLE->node.color_border_hovered, GN_STYLE->node.pen_width_hovered));
  else
    painter->setPen(QPen(GN_STYLE->node.color_border, GN_STYLE->node.pen_width));

  painter->drawRoundedRect(body, radius, radius);

  // --- Pinned: dashed accent border outside the body

  if (this->is_node_pinned)
  {
    painter->setBrush(Qt::NoBrush);

    QPen pen = QPen(GN_STYLE->node.color_pinned, 2.f * GN_STYLE->node.pen_width_selected);
    pen.setStyle(Qt::DashLine);
    painter->setPen(pen);

    float w = GN_STYLE->node.pen_width_selected;

    painter->drawRoundedRect(this->geometry.body_rect.adjusted(-w, -w, w, w),
                             radius,
                             radius);
  }

  // --- Ports: square, filled with the data-type accent, always

  for (int k = 0; k < this->p_proxy->get_nports(); k++)
  {
    // a hidden port has no geometry: nothing to draw, nothing to hit
    if (!this->geometry.is_port_visible(k))
      continue;

    // port labels, secondary ink (suppressed when the labels are turned off,
    // which is also why the layout above packed the ports tighter)
    if (this->show_port_labels && !this->geometry.port_label_rects[k].isNull())
    {
      int align_flag = (this->get_port_type(k) == PortType::IN) ? Qt::AlignLeft
                                                                : Qt::AlignRight;

      painter->setPen(GN_STYLE->node.color_port_label);
      painter->drawText(this->geometry.port_label_rects[k],
                        align_flag | Qt::AlignVCenter,
                        this->get_port_caption(k).c_str());
    }

    // port: a small machined chip filled with the data-type accent and
    // finished with a dark border + a 1px top bevel, like the slider thumb
    std::string data_type = this->get_data_type(k);
    QRectF      port_rect = this->geometry.port_rects[k];
    QColor      port_fill = get_color_from_data_type(data_type);

    bool incompatible = !this->data_type_connecting.empty() &&
                        data_type != this->data_type_connecting;

    if (incompatible)
    {
      // incompatible with the connection being built: dim and shrink
      port_fill = GN_STYLE->node.color_port_not_selectable;
      float shrink = GN_STYLE->node.port_radius -
                     GN_STYLE->node.port_radius_not_selectable;
      port_rect = port_rect.adjusted(shrink, shrink, -shrink, -shrink);
    }

    // fill with a subtle vertical two-stop gradient off the type colour so
    // the chip catches light at the top and settles into shadow below
    QLinearGradient port_grad(port_rect.topLeft(), port_rect.bottomLeft());
    port_grad.setColorAt(0.0, port_fill.lighter(118));
    port_grad.setColorAt(1.0, port_fill.darker(112));

    painter->setPen(QPen(GN_STYLE->node.color_border, 1.f));
    painter->setBrush(incompatible ? QBrush(port_fill) : QBrush(port_grad));
    painter->drawRoundedRect(port_rect, 2.f, 2.f);

    // 1px light top bevel inside the chip
    if (!incompatible)
    {
      painter->setPen(QPen(QColor(255, 255, 255, 60), 1.f));
      painter->drawLine(QPointF(port_rect.left() + 1.5f, port_rect.top() + 1.f),
                        QPointF(port_rect.right() - 1.5f, port_rect.top() + 1.f));
    }

    // hover ring around the (larger) hit target
    if (this->is_port_hovered[k])
    {
      painter->setPen(QPen(GN_STYLE->node.color_port_hovered, 1.5f));
      painter->setBrush(Qt::NoBrush);
      painter->drawRoundedRect(this->geometry.port_rects[k].adjusted(-3, -3, 3, 3),
                               2.f,
                               2.f);
    }
  }

  // --- Comment, secondary ink

  std::string comment = this->p_proxy->get_comment();

  if (!comment.empty())
  {
    if (comment != this->current_comment)
      this->update_geometry();

    painter->setPen(GN_STYLE->node.color_comment);
    painter->drawText(this->geometry.comment_rect,
                      Qt::TextWordWrap | Qt::AlignLeft | Qt::AlignTop,
                      comment.c_str());

    this->current_comment = comment;
  }

  // --- Error / warning badge, top-right of the caption strip

  if (this->badge != NodeBadge::BADGE_NONE)
  {
    const float size = 12.f;
    QRectF      badge_rect(this->geometry.header_rect.right() - size - 4.f,
                      this->geometry.header_rect.top() +
                          0.5f * (this->geometry.header_rect.height() - size),
                      size,
                      size);

    QColor badge_color = (this->badge == NodeBadge::BADGE_ERROR)
                             ? GN_STYLE->node.color_badge_error
                             : GN_STYLE->node.color_badge_warning;

    painter->setPen(QPen(GN_STYLE->node.color_border, 1.f));
    painter->setBrush(badge_color);
    painter->drawRoundedRect(badge_rect, 1.f, 1.f);

    QFont badge_font = painter->font();
    badge_font.setPointSizeF(8.f);
    badge_font.setBold(true);
    painter->setFont(badge_font);
    painter->setPen(GN_STYLE->node.color_badge_ink);
    painter->drawText(badge_rect, Qt::AlignCenter, QStringLiteral("!"));
  }

  painter->restore();
}

void GraphicsNode::set_is_node_pinned(bool new_state)
{
  this->is_node_pinned = new_state;
  this->update();
}

void GraphicsNode::set_is_port_connected(int port_index, GraphicsLink *p_link)
{
  this->connected_link_ref[port_index] = p_link;
}

void GraphicsNode::set_badge(NodeBadge new_badge)
{
  this->badge = new_badge;
  this->update();
}

void GraphicsNode::reset_is_port_hovered()
{
  this->is_port_hovered.assign(this->is_port_hovered.size(), false);
}

bool GraphicsNode::sceneEventFilter(QGraphicsItem *watched, QEvent *event)
{
  // Try to cast the watched item to a GraphicsNode
  if (GraphicsNode *p_node = dynamic_cast<GraphicsNode *>(watched))
  {
    // Check for mouse move while connection started
    if (event->type() == QEvent::GraphicsSceneMouseMove && p_node &&
        p_node->has_connection_started)
    {
      QGraphicsSceneMouseEvent *mouse_event = static_cast<QGraphicsSceneMouseEvent *>(
          event);
      QPointF item_pos = mouse_event->scenePos() - this->scenePos();

      // Update current data type of the building connection
      if (p_node && this->data_type_connecting != p_node->data_type_connecting)
      {
        this->data_type_connecting = p_node->data_type_connecting;
        this->update();
      }

      if (!p_node)
        return false; // one got deleted during update

      // Update hovering port status
      if (this->update_is_port_hovered(item_pos))
      {
        for (int k = 0; k < this->get_nports(); k++)
        {
          if (this->is_port_hovered[k])
          {
            if (!p_node)
              break; // avoid deref if deleted mid-loop

            int      from_pidx = p_node->port_index_from;
            PortType from_ptype = p_node->get_port_type(from_pidx);
            PortType to_ptype = this->get_port_type(k);

            std::string from_pdata = p_node->get_data_type(from_pidx);
            std::string to_pdata = this->get_data_type(k);

            // Incompatible or same type → deactivate hover
            if (from_ptype == to_ptype || from_pdata != to_pdata)
              this->is_port_hovered[k] = false;
          }
        }
      }
    }
  }

  return QGraphicsRectItem::sceneEventFilter(watched, event);
}

void GraphicsNode::set_p_proxy(QPointer<NodeProxy> new_p_proxy)
{
  this->p_proxy = new_p_proxy;
}

void GraphicsNode::set_widget(QWidget *new_widget, QSize new_widget_size)
{
  Logger::log()->debug("GraphicsNode::set_widget");

  if (!this->p_proxy || !new_widget)
    return;

  // erase current parenting
  if (new_widget->parentWidget())
    new_widget->setParent(nullptr);

  // clean-up existing container
  if (this->proxy_widget)
  {
    QWidget *old = this->proxy_widget->widget();
    this->proxy_widget->setWidget(nullptr);
    if (old)
      old->deleteLater();
    this->proxy_widget->deleteLater();
  }

  // eventually set widget
  this->proxy_widget = new QGraphicsProxyWidget(this);

  // keep embedded widgets on the node palette instead of stock white
  QPalette pal = new_widget->palette();
  pal.setColor(QPalette::Window, QColor("#333333"));
  pal.setColor(QPalette::Base, QColor("#1f1f1f"));
  pal.setColor(QPalette::Button, QColor("#3a3a3a"));
  pal.setColor(QPalette::ButtonText, QColor("#e0e0e0"));
  pal.setColor(QPalette::WindowText, QColor("#e0e0e0"));
  pal.setColor(QPalette::Text, QColor("#e0e0e0"));
  new_widget->setPalette(pal);
  new_widget->setAutoFillBackground(true);

  this->proxy_widget->setWidget(new_widget);

  if (!new_widget_size.isValid())
    new_widget_size = new_widget->sizeHint();
  this->proxy_widget->resize(new_widget_size);

  // update the geometry
  this->update_geometry();
  this->proxy_widget->setPos(this->geometry.widget_pos);
  this->update();
}

void GraphicsNode::set_widget_visibility(bool is_visible)
{
  // remember the choice even when there is no widget yet: json_from can set
  // it before the embedded widget is attached
  this->is_widget_visible = is_visible;

  if (!this->proxy_widget)
    return;

  QWidget *widget = this->proxy_widget->widget();

  if (!widget)
    return;

  widget->setVisible(is_visible);

  this->update_geometry();
  this->update();
}

QWidget *GraphicsNode::get_widget() const
{
  return this->proxy_widget ? this->proxy_widget->widget() : nullptr;
}

bool GraphicsNode::is_port_connected(int port_index) const
{
  if (port_index < 0 || port_index >= (int)this->connected_link_ref.size())
    return false;
  return this->connected_link_ref[port_index] != nullptr;
}

bool GraphicsNode::is_port_visible(int port_index) const
{
  if (port_index < 0 || port_index >= (int)this->port_visible.size())
    return true; // nothing recorded yet: every port shows
  return this->port_visible[port_index];
}

void GraphicsNode::set_port_visible(int port_index, bool state)
{
  if (!this->p_proxy || port_index < 0 || port_index >= this->get_nports())
    return;

  // a wired port must stay visible: hiding it would strand the link on a
  // pin the user can no longer see or grab
  if (!state && this->is_port_connected(port_index))
    return;

  if (this->port_visible.size() != (size_t)this->get_nports())
    this->port_visible.assign(this->get_nports(), true);

  if (this->port_visible[port_index] == state)
    return;

  this->port_visible[port_index] = state;

  this->update_geometry();
  this->update_links();
  this->update();
}

void GraphicsNode::set_all_ports_visible(bool state)
{
  if (!this->p_proxy)
    return;

  const int n = this->get_nports();
  this->port_visible.assign(n, true);

  if (!state)
    for (int k = 0; k < n; k++)
      if (!this->is_port_connected(k))
        this->port_visible[k] = false;

  this->update_geometry();
  this->update_links();
  this->update();
}

void GraphicsNode::set_show_port_labels(bool state)
{
  if (this->show_port_labels == state)
    return;

  this->show_port_labels = state;

  this->update_geometry();
  this->update_links();
  this->update();
}

void GraphicsNode::update_geometry()
{
  if (!this->p_proxy)
    return;

  // determine widget size (if any)
  QSizeF widget_size = this->get_widget_size();

  GraphicsNodeGeometry::PortDisplay display;
  display.visible = this->port_visible;
  display.show_labels = this->show_port_labels;
  display.computing = this->is_node_computing;

  // geometry
  this->geometry = GraphicsNodeGeometry(this->p_proxy, widget_size, display);
  this->setRect(0.f, 0.f, this->geometry.full_width, this->geometry.full_height);

  // hiding ports or their labels moves the body up, so the embedded widget
  // has to follow the new layout rather than stay where it was first placed
  if (this->proxy_widget && this->is_widget_visible)
    this->proxy_widget->setPos(this->geometry.widget_pos);
}

QPointF GraphicsNode::snapped_position(const QPointF &proposed)
{
  g_snap_guides.clear();

  if (!this->scene())
    return proposed;

  if (!GN_STYLE->node.snap_enabled)
    return proposed;

  const QRectF r = this->rect();
  const qreal  w = r.width();
  const qreal  h = r.height();
  const qreal  threshold = GN_STYLE->node.snap_threshold;

  // nodes moving with this one (group drag) are not valid snap targets
  auto is_follower = [this](GraphicsNode *n)
  {
    for (const auto &f : this->group_followers)
      if (f.first == n)
        return true;
    return false;
  };

  // --- Candidate filter.
  // Snapping against every node in the scene means a big graph offers an
  // alignment almost everywhere and the node feels magnetic to nothing in
  // particular. Only near neighbours that are actually on screen count.
  QRectF visible;
  bool   have_visible = false;

  if (GN_STYLE->node.snap_viewport_only)
    if (const auto views = this->scene()->views(); !views.isEmpty())
      if (const QGraphicsView *view = views.first())
      {
        visible = view->mapToScene(view->viewport()->rect()).boundingRect();
        // a view that is not realized yet reports an empty rect; filtering on
        // it would silently disable snapping altogether
        have_visible = !visible.isEmpty();
      }

  const QRectF my_rect(proposed, QSizeF(w, h));
  const qreal  search_radius = GN_STYLE->node.snap_search_radius;

  auto is_candidate = [&](GraphicsNode *other)
  {
    if (!other || other == this || is_follower(other))
      return false;

    const QRectF orect = other->sceneBoundingRect();

    if (have_visible && !orect.intersects(visible))
      return false;

    // gap between the two rects, zero when they overlap
    const qreal gap_x = std::max({my_rect.left() - orect.right(),
                                  orect.left() - my_rect.right(),
                                  qreal(0)});
    const qreal gap_y = std::max({my_rect.top() - orect.bottom(),
                                  orect.top() - my_rect.bottom(),
                                  qreal(0)});

    return std::hypot(gap_x, gap_y) <= search_radius;
  };

  // this node's candidate lines (edges + centre) at the proposed position
  const qreal my_x[3] = {proposed.x(), proposed.x() + 0.5 * w, proposed.x() + w};
  const qreal my_y[3] = {proposed.y(), proposed.y() + 0.5 * h, proposed.y() + h};

  qreal best_dx = threshold, best_dy = threshold;
  bool  snap_x = false, snap_y = false;
  qreal snapped_x = proposed.x(), snapped_y = proposed.y();
  // remember which target line matched, to draw the guide, and whether the
  // match was a centre-to-centre alignment
  qreal guide_x = 0, guide_y = 0;
  bool  guide_x_center = false, guide_y_center = false;

  // extents used to size the guide lines so they span both nodes
  qreal gx_top = proposed.y(), gx_bot = proposed.y() + h;
  qreal gy_left = proposed.x(), gy_rgt = proposed.x() + w;

  // --- pin snapping: for each wire connected to this node, snap so the two
  //     connected ports line up (a horizontal or vertical straight wire).
  //     This takes priority over edge/centre alignment and reads with a
  //     slightly wider threshold since it is a deliberate "straighten" move.
  const qreal pin_threshold = GN_STYLE->node.snap_pin_threshold;
  bool  pin_snap_x = false, pin_snap_y = false;
  qreal pin_guide_x = 0, pin_guide_y = 0;
  qreal pin_gx_top = proposed.y(), pin_gx_bot = proposed.y() + h;
  qreal pin_gy_left = proposed.x(), pin_gy_rgt = proposed.x() + w;
  {
    qreal best_pdx = pin_threshold, best_pdy = pin_threshold;

    for (QGraphicsItem *item : this->scene()->items())
    {
      GraphicsLink *link = dynamic_cast<GraphicsLink *>(item);
      if (!link)
        continue;

      GraphicsNode *no = link->get_node_out();
      GraphicsNode *ni = link->get_node_in();
      if (no != this && ni != this)
        continue;
      GraphicsNode *other = (no == this) ? ni : no;
      if (!is_candidate(other))
        continue; // off-screen, too far, or a follower that moves with us

      const int my_pidx = (no == this) ? link->get_port_out_index()
                                       : link->get_port_in_index();
      const int ot_pidx = (no == this) ? link->get_port_in_index()
                                       : link->get_port_out_index();

      const auto &my_ports = this->geometry.port_rects;
      const auto &ot_ports = other->get_geometry().port_rects;
      if (my_pidx < 0 || my_pidx >= (int)my_ports.size() || ot_pidx < 0 ||
          ot_pidx >= (int)ot_ports.size())
        continue;

      // port centre offset within this node, and the other port's scene pos
      const QPointF my_off = my_ports[my_pidx].center();
      const QPointF ot_scene = other->scenePos() + ot_ports[ot_pidx].center();

      // horizontal wire: my port Y == other port Y
      const qreal my_port_y = proposed.y() + my_off.y();
      const qreal dy = std::abs(my_port_y - ot_scene.y());
      if (dy < best_pdy)
      {
        best_pdy = dy;
        pin_snap_y = true;
        snapped_y = ot_scene.y() - my_off.y();
        pin_guide_y = ot_scene.y();
        pin_gy_left = std::min(proposed.x() + my_off.x(), ot_scene.x());
        pin_gy_rgt = std::max(proposed.x() + my_off.x(), ot_scene.x());
      }

      // vertical wire: my port X == other port X
      const qreal my_port_x = proposed.x() + my_off.x();
      const qreal dx = std::abs(my_port_x - ot_scene.x());
      if (dx < best_pdx)
      {
        best_pdx = dx;
        pin_snap_x = true;
        snapped_x = ot_scene.x() - my_off.x();
        pin_guide_x = ot_scene.x();
        pin_gx_top = std::min(proposed.y() + my_off.y(), ot_scene.y());
        pin_gx_bot = std::max(proposed.y() + my_off.y(), ot_scene.y());
      }
    }

    // a matched pin snap locks that axis and pre-seeds the result
    if (pin_snap_x)
      snap_x = true;
    if (pin_snap_y)
      snap_y = true;
  }

  for (QGraphicsItem *item : this->scene()->items())
  {
    // pinned axes are already decided by connected-port alignment
    if (pin_snap_x && pin_snap_y)
      break;
    GraphicsNode *other = dynamic_cast<GraphicsNode *>(item);
    if (!is_candidate(other))
      continue;

    const QRectF orect = other->rect();
    const QPointF opos = other->scenePos();
    const qreal   ox[3] = {opos.x(), opos.x() + 0.5 * orect.width(),
                           opos.x() + orect.width()};
    const qreal   oy[3] = {opos.y(), opos.y() + 0.5 * orect.height(),
                           opos.y() + orect.height()};

    // X alignment: compare each of my vertical lines to each of theirs
    if (!pin_snap_x)
      for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
        {
          const qreal d = std::abs(my_x[i] - ox[j]);
          if (d < best_dx)
          {
            best_dx = d;
            snap_x = true;
            snapped_x = proposed.x() + (ox[j] - my_x[i]);
            guide_x = ox[j];
            guide_x_center = (i == 1 && j == 1);
            gx_top = std::min(proposed.y(), opos.y());
            gx_bot = std::max(proposed.y() + h, opos.y() + orect.height());
          }
        }

    // Y alignment
    if (!pin_snap_y)
      for (int i = 0; i < 3; i++)
        for (int j = 0; j < 3; j++)
        {
          const qreal d = std::abs(my_y[i] - oy[j]);
          if (d < best_dy)
          {
            best_dy = d;
            snap_y = true;
            snapped_y = proposed.y() + (oy[j] - my_y[i]);
            guide_y = oy[j];
            guide_y_center = (i == 1 && j == 1);
            gy_left = std::min(proposed.x(), opos.x());
            gy_rgt = std::max(proposed.x() + w, opos.x() + orect.width());
          }
        }
  }

  QPointF result(snap_x ? snapped_x : proposed.x(),
                 snap_y ? snapped_y : proposed.y());

  // build guide segments spanning both aligned nodes, with a little bleed.
  // pin-alignment guides run exactly along the (now straight) wire and read
  // as centre guides (brighter).
  if (pin_snap_x)
    g_snap_guides.push_back(
        {QLineF(pin_guide_x, pin_gx_top - 12, pin_guide_x, pin_gx_bot + 12), true});
  else if (snap_x)
    g_snap_guides.push_back(
        {QLineF(guide_x, gx_top - 12, guide_x, gx_bot + 12), guide_x_center});

  if (pin_snap_y)
    g_snap_guides.push_back(
        {QLineF(pin_gy_left - 12, pin_guide_y, pin_gy_rgt + 12, pin_guide_y), true});
  else if (snap_y)
    g_snap_guides.push_back(
        {QLineF(gy_left - 12, guide_y, gy_rgt + 12, guide_y), guide_y_center});

  return result;
}

bool GraphicsNode::update_is_port_hovered(QPointF item_pos)
{
  // set hover state (against the enlarged invisible hit targets)
  for (size_t k = 0; k < this->geometry.port_hit_rects.size(); k++)
    if (this->geometry.port_hit_rects[k].contains(item_pos))
    {
      this->is_port_hovered[k] = true;
      return true;
    }

  // if we end up here and one the flag is still true, it means we
  // just left a hovered port
  for (size_t k = 0; k < this->geometry.port_hit_rects.size(); k++)
    if (this->is_port_hovered[k])
    {
      this->is_port_hovered[k] = false;
      return true;
    }

  return false;
}

void GraphicsNode::update_links()
{
  if (!this->scene())
    return;

  for (QGraphicsItem *item : this->scene()->items())
    if (GraphicsLink *p_link = dynamic_cast<GraphicsLink *>(item))
    {
      if (p_link->get_node_out() == this || p_link->get_node_in() == this)
        p_link->update_path();
    }
}

void GraphicsNode::redraw_links()
{
  if (!this->scene())
    return;

  // just trigger a repaint of the wires touching this node so they can
  // pick up this node's hover / selection state (no path recompute)
  for (QGraphicsItem *item : this->scene()->items())
    if (GraphicsLink *p_link = dynamic_cast<GraphicsLink *>(item))
      if (p_link->get_node_out() == this || p_link->get_node_in() == this)
        p_link->update();
}

// --- helper

bool is_valid(GraphicsNode *node) { return node && node->scene() != nullptr; }

bool is_valid(GraphicsLink *link) { return link && link->scene() != nullptr; }

} // namespace gngui
