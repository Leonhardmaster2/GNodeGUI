/* Copyright (c) 2024 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>
#include <cmath>
#include <fstream>
#include <iostream>
#include <limits>

#include <QCoreApplication>
#include <QKeyEvent>
#include <QLineEdit>
#include <QMenu>
#include <QMimeData>
#include <QPainter>
#include <QPainterPath>
#include <QScrollBar>
#include <QTimer>
#include <QToolTip>
#include <QWidgetAction>

#include "gnodegui/graph_viewer.hpp"
#include "gnodegui/graphics_comment.hpp"
#include "gnodegui/graphics_group.hpp"
#include "gnodegui/logger.hpp"
#include "gnodegui/style.hpp"
#include "gnodegui/utils.hpp"

#include "gnodegui/icons/clear_all_icon.hpp"
#include "gnodegui/icons/dots_icon.hpp"
#include "gnodegui/icons/fit_content_icon.hpp"
#include "gnodegui/icons/group_icon.hpp"
#include "gnodegui/icons/import_icon.hpp"
#include "gnodegui/icons/link_type_icon.hpp"
#include "gnodegui/icons/load_icon.hpp"
#include "gnodegui/icons/new_icon.hpp"
#include "gnodegui/icons/reload_icon.hpp"
#include "gnodegui/icons/save_icon.hpp"
#include "gnodegui/icons/screenshot_icon.hpp"
#include "gnodegui/icons/select_all_icon.hpp"
#include "gnodegui/icons/viewport_icon.hpp"

#define MAX_SIZE 40000

namespace gngui
{

namespace
{
// A flat panel with the machined edge treatment used everywhere else: a
// dark border plus a 1px light top bevel and 1px dark bottom bevel. Used
// for the floating toolbar so it doesn't read as a plain rectangle.
class BeveledPanelItem : public QGraphicsRectItem
{
public:
  BeveledPanelItem(qreal w, qreal h) : QGraphicsRectItem(0, 0, w, h) {}

  void paint(QPainter *p, const QStyleOptionGraphicsItem *, QWidget *) override
  {
    const QRectF r = this->rect();
    const qreal  rad = 3.0;

    p->setRenderHint(QPainter::Antialiasing, true);
    p->setPen(Qt::NoPen);
    p->setBrush(GN_STYLE->viewer.color_toolbar_bg);
    p->drawRoundedRect(r, rad, rad);

    QPainterPath clip;
    clip.addRoundedRect(r, rad, rad);
    p->save();
    p->setClipPath(clip);
    p->setPen(QPen(GN_STYLE->node.color_bevel_top, 1.f));
    p->drawLine(QPointF(r.left() + rad, r.top() + 0.5),
                QPointF(r.right() - rad, r.top() + 0.5));
    p->setPen(QPen(GN_STYLE->node.color_bevel_bottom, 1.f));
    p->drawLine(QPointF(r.left() + rad, r.bottom() - 0.5),
                QPointF(r.right() - rad, r.bottom() - 0.5));
    p->restore();

    p->setBrush(Qt::NoBrush);
    p->setPen(QPen(GN_STYLE->viewer.color_toolbar_border, 1.f));
    p->drawRoundedRect(r, rad, rad);
  }
};
} // namespace

GraphViewer::GraphViewer(std::string id, QWidget *parent) : QGraphicsView(parent), id(id)
{
  Logger::log()->trace("GraphViewer::GraphViewer");
  this->setRenderHint(QPainter::Antialiasing);
  this->setRenderHint(QPainter::SmoothPixmapTransform);
  this->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  this->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  // left-drag on empty canvas rubber-bands; panning is middle- or
  // space-drag (handled manually in the mouse events)
  this->setDragMode(QGraphicsView::RubberBandDrag);
  this->setFocusPolicy(Qt::StrongFocus);
  this->setAcceptDrops(true);

  // The dot grid is expensive to rasterize and only changes when the view
  // transform does, so cache it: without this every hover repaint redrew the
  // whole grid. SmartViewportUpdate then keeps those repaints to the items
  // that actually changed instead of the whole viewport.
  this->setCacheMode(QGraphicsView::CacheBackground);
  this->setViewportUpdateMode(QGraphicsView::SmartViewportUpdate);

  this->setScene(new QGraphicsScene());
  this->scene()->setSceneRect(-MAX_SIZE, -MAX_SIZE, (MAX_SIZE * 2), (MAX_SIZE * 2));

  this->setBackgroundBrush(QBrush(GN_STYLE->viewer.color_bg));

  if (GN_STYLE->viewer.add_toolbar)
    this->add_toolbar(GN_STYLE->viewer.toolbar_window_pos);
}

void GraphViewer::add_item(QGraphicsItem *item, QPointF scene_pos)
{
  item->setPos(scene_pos);
  this->scene()->addItem(item);

  // if this item is GraphicsNode, install the required event filter
  if (GraphicsNode *node = dynamic_cast<GraphicsNode *>(item))
    for (QGraphicsItem *other_item : this->scene()->items())
      if (GraphicsNode *other_node = dynamic_cast<GraphicsNode *>(other_item))
        if (node != other_node)
        {
          node->installSceneEventFilter(other_node);
          other_node->installSceneEventFilter(node);
        }
}

void GraphViewer::add_link(const std::string &id_out,
                           const std::string &port_id_out,
                           const std::string &to_in,
                           const std::string &port_id_in)
{
  GraphicsNode *from_node = this->get_graphics_node_by_id(id_out);
  GraphicsNode *to_node = this->get_graphics_node_by_id(to_in);

  if (from_node && to_node)
  {
    int port_from_index = from_node->get_port_index(port_id_out);
    int port_to_index = to_node->get_port_index(port_id_in);

    this->create_graphics_link(from_node, port_from_index, to_node, port_to_index);
  }
  else
  {
    Logger::log()->error(
        "GraphViewer::json_from, nodes instance cannot be found, IDs: {} and/or {}",
        id_out,
        to_in);
  }
}

std::string GraphViewer::add_node(NodeProxy         *p_node_proxy,
                                  QPointF            scene_pos,
                                  const std::string &node_id)
{
  GraphicsNode *p_node = new GraphicsNode(p_node_proxy);
  this->add_item(p_node, scene_pos);

  p_node->right_clicked = [this](const std::string &port_index, QPointF scene_pos)
  { this->on_node_right_clicked(port_index, scene_pos); };

  p_node->connection_started = [this](GraphicsNode *from, int port_index)
  { this->on_connection_started(from, port_index); };

  p_node->connection_finished =
      [this](GraphicsNode *from, int port_from_index, GraphicsNode *to, int port_to_index)
  { this->on_connection_finished(from, port_from_index, to, port_to_index); };

  p_node->connection_dropped =
      [this](GraphicsNode *from, int port_index, QPointF scene_pos)
  { this->on_connection_dropped(from, port_index, scene_pos); };

  p_node->alt_drag_started = [this](GraphicsNode *node) { this->on_node_alt_drag(node); };

  p_node->node_drag_moved = [this](GraphicsNode *node)
  { this->on_node_drag_moved(node); };

  p_node->node_drag_finished = [this](GraphicsNode *node)
  { this->on_node_dropped_on_link(node); };

  p_node->selected = [this](const std::string &node_id)
  {
    Q_EMIT this->node_selected(node_id);
    Q_EMIT this->selection_has_changed();
  };

  p_node->deselected = [this](const std::string &node_id)
  {
    Q_EMIT this->node_deselected(node_id);
    Q_EMIT this->selection_has_changed();
  };

  // if nothing provided, generate a unique id based on the object address
  std::string nid = node_id.empty() ? std::to_string(reinterpret_cast<uintptr_t>(p_node))
                                    : node_id;

  p_node_proxy->set_id(nid);
  return nid;
}

GraphicsLink *GraphViewer::create_graphics_link(GraphicsNode *from,
                                                int           port_from_index,
                                                GraphicsNode *to,
                                                int           port_to_index)
{
  QColor color = get_color_from_data_type(from->get_data_type(port_from_index));

  GraphicsLink *p_new_link = new GraphicsLink(color, this->current_link_type);

  p_new_link->set_pen_style(Qt::SolidLine);
  p_new_link->set_endnodes(from, port_from_index, to, port_to_index);
  p_new_link->update_path();

  // mark those ports as connected
  p_new_link->get_node_out()->set_is_port_connected(p_new_link->get_port_out_index(),
                                                    p_new_link);
  p_new_link->get_node_in()->set_is_port_connected(p_new_link->get_port_in_index(),
                                                   p_new_link);

  this->scene()->addItem(p_new_link);
  return p_new_link;
}

// first port of the given type and data type; free ports win
static int find_port_for(GraphicsNode *node, PortType type, const std::string &data_type)
{
  int fallback = -1;

  for (int k = 0; k < node->get_nports(); k++)
  {
    if (node->get_port_type(k) != type || node->get_data_type(k) != data_type)
      continue;

    if (node->is_port_available(k))
      return k;

    if (fallback < 0)
      fallback = k;
  }

  return fallback;
}

void GraphViewer::add_static_item(QGraphicsItem *item, QPoint window_pos, float z_value)
{
  item->setFlag(QGraphicsItem::ItemIgnoresTransformations, true);
  item->setFlag(QGraphicsItem::ItemIsMovable, false);
  item->setZValue(z_value);

  this->add_item(item);
  this->static_items.push_back(item);
  this->static_items_positions.push_back(window_pos);
}

void GraphViewer::add_toolbar(QPoint window_pos)
{
  const float  width = GN_STYLE->viewer.toolbar_width;
  const QColor color = GN_STYLE->viewer.color_toolbar;
  const qreal  pen_width = 1.f;
  // room around each raised chip: the chip extends chip_margin (3px) past
  // the glyph, so the panel padding and row pitch account for it plus a gap
  const int    padding = 8;
  const int    dy = width + 12; // chip height (width+6) + ~6px gap
  const float  z_value = 1.f;

  int x = window_pos.x();
  int y = window_pos.y();

  auto group_icon = new GroupIcon(width, color, pen_width);
  if (GN_STYLE->viewer.add_group)
  {
    this->add_static_item(group_icon, QPoint(x, y), z_value);
    y += dy;
  }

  auto link_type_icon = new LinkTypeIcon(width, color, pen_width);
  this->link_type_icon = link_type_icon; // track for active-state updates
  this->add_static_item(link_type_icon, QPoint(x, y), z_value);
  y += dy;

  auto reload_icon = new ReloadIcon(width, color, pen_width);
  this->add_static_item(reload_icon, QPoint(x, y), z_value);
  y += dy;

  auto fit_content_icon = new FitContentIcon(width, color, pen_width);
  this->add_static_item(fit_content_icon, QPoint(x, y), z_value);
  y += dy;

  auto screenshot_icon = new ScreenshotIcon(width, color, pen_width);
  this->add_static_item(screenshot_icon, QPoint(x, y), z_value);
  y += dy;

  auto select_all_icon = new SelectAllIcon(width, color, pen_width);
  this->add_static_item(select_all_icon, QPoint(x, y), z_value);
  y += dy;

  auto clear_all_icon = new ClearAllIcon(width, color, pen_width);
  this->add_static_item(clear_all_icon, QPoint(x, y), z_value);
  y += dy;

  auto new_icon = new NewIcon(width, color, pen_width);
  if (GN_STYLE->viewer.add_new_icon)
  {
    y += 2.f * padding;
    this->add_static_item(new_icon, QPoint(x, y), z_value);
    y += dy;
  }

  auto load_icon = new LoadIcon(width, color, pen_width);
  auto save_icon = new SaveIcon(width, color, pen_width);
  if (GN_STYLE->viewer.add_load_save_icons)
  {
    this->add_static_item(load_icon, QPoint(x, y), z_value);
    y += dy;

    this->add_static_item(save_icon, QPoint(x, y), z_value);
    y += dy;
  }

  auto import_icon = new ImportIcon(width, color, pen_width);
  if (GN_STYLE->viewer.add_import_icon)
  {
    this->add_static_item(import_icon, QPoint(x, y), z_value);
    y += dy;
  }

  auto dots_icon = new DotsIcon(width, color, pen_width);
  this->add_static_item(dots_icon, QPoint(x, y), z_value);
  y += dy;

  auto viewport_icon = new ViewportIcon(width, color, pen_width);
  if (GN_STYLE->viewer.add_viewport_icon)
  {
    y += 2.f * padding;
    this->add_static_item(viewport_icon, QPoint(x, y), z_value);
    y += dy;
  }

  // add background (machined panel: fill + border + top/bottom bevel)
  BeveledPanelItem *background = new BeveledPanelItem(width + 2.f * padding,
                                                      y - dy + padding);

  QPoint pos = QPoint(window_pos.x() - padding, window_pos.y() - padding);
  this->add_static_item(background, pos, z_value - 0.001f);

  // add connections
  if (GN_STYLE->viewer.add_group)
  {
    this->connect(group_icon,
                  &AbstractIcon::hit_icon,
                  [this]()
                  { this->add_item(new GraphicsGroup(), this->get_mouse_scene_pos()); });
  }

  this->connect(reload_icon,
                &AbstractIcon::hit_icon,
                [this]() { Q_EMIT this->graph_reload_request(); });

  this->connect(link_type_icon,
                &AbstractIcon::hit_icon,
                [this]() { this->toggle_link_type(); });

  this->connect(fit_content_icon,
                &AbstractIcon::hit_icon,
                [this]() { this->zoom_to_content(); });

  this->connect(screenshot_icon,
                &AbstractIcon::hit_icon,
                [this]() { this->save_screenshot(); });

  this->connect(select_all_icon,
                &AbstractIcon::hit_icon,
                [this]() { this->select_all(); });

  this->connect(clear_all_icon,
                &AbstractIcon::hit_icon,
                [this]() { Q_EMIT this->graph_clear_request(); });

  this->connect(new_icon,
                &AbstractIcon::hit_icon,
                [this]() { Q_EMIT this->graph_new_request(); });

  if (GN_STYLE->viewer.add_load_save_icons)
  {
    this->connect(load_icon,
                  &AbstractIcon::hit_icon,
                  [this]() { Q_EMIT this->graph_load_request(); });

    this->connect(save_icon,
                  &AbstractIcon::hit_icon,
                  [this]() { Q_EMIT this->graph_save_as_request(); });
  }

  if (GN_STYLE->viewer.add_import_icon)
  {
    this->connect(import_icon,
                  &AbstractIcon::hit_icon,
                  [this]() { Q_EMIT this->graph_import_request(); });
  }

  this->connect(dots_icon,
                &AbstractIcon::hit_icon,
                [this]() { Q_EMIT this->graph_settings_request(); });

  if (GN_STYLE->viewer.add_viewport_icon)
  {
    this->connect(viewport_icon,
                  &AbstractIcon::hit_icon,
                  [this]() { Q_EMIT this->viewport_request(); });
  }
}

void GraphViewer::clear()
{
  std::vector<QGraphicsItem *> items_to_delete = {};

  for (QGraphicsItem *item : this->scene()->items())
    if (!this->is_item_static(item))
    {
      item->setSelected(false);
      this->scene()->removeItem(item);
      items_to_delete.push_back(item);
    }

  this->viewport()->update();

  for (auto item : items_to_delete)
    clean_delete_graphics_item(item);

  Q_EMIT this->selection_has_changed();
}

void GraphViewer::contextMenuEvent(QContextMenuEvent *event)
{
  // --- skip this if there is an item is under the cursor

  QGraphicsItem *item = this->itemAt(event->pos());

  if (item)
  {
    QGraphicsView::contextMenuEvent(event);
    return;
  }

  // --- if not keep going

  this->execute_new_node_context_menu();

  QGraphicsView::contextMenuEvent(event);
}

void GraphViewer::delete_graphics_link(GraphicsLink *p_link, bool link_will_be_replaced)
{
  if (!is_valid(p_link))
  {
    Logger::log()->error("GraphViewer::delete_graphics_link: invalid link provided.");
    return;
  }

  GraphicsNode *node_out = p_link->get_node_out();
  GraphicsNode *node_in = p_link->get_node_in();
  int           port_out = p_link->get_port_out_index();
  int           port_in = p_link->get_port_in_index();

  const std::string node_out_id = node_out ? node_out->get_id() : "";
  const std::string node_in_id = node_in ? node_in->get_id() : "";
  const std::string node_out_port_id = node_out ? node_out->get_port_id(port_out) : "";
  const std::string node_in_port_id = node_in ? node_in->get_port_id(port_in) : "";

  Logger::log()->trace("Deleting link: {}:{} -> {}:{}, will_be_replaced={}",
                       node_out_id,
                       node_out_port_id,
                       node_in_id,
                       node_in_port_id,
                       link_will_be_replaced ? "T" : "F");

  // Disconnect nodes safely
  if (node_out)
    node_out->set_is_port_connected(port_out, nullptr);
  if (node_in)
    node_in->set_is_port_connected(port_in, nullptr);

  // Delete the link
  clean_delete_graphics_item(p_link);

  // Emit signal
  if (node_out && node_in)
    Q_EMIT connection_deleted(node_out_id,
                              node_out_port_id,
                              node_in_id,
                              node_in_port_id,
                              link_will_be_replaced);
}

void GraphViewer::delete_graphics_node(GraphicsNode *p_node)
{
  if (!is_valid(p_node))
  {
    Logger::log()->error("GraphViewer::delete_graphics_node: invalid node provided.");
    return;
  }

  Logger::log()->trace("GraphicsNode removing, id: {}", p_node->get_id());

  // a node deleted mid-build must not stay in the animation set
  this->computing_nodes.erase(p_node);
  this->update_compute_animation();

  // Remove any connected links
  QList<QGraphicsItem *> items_copy = scene()->items();
  for (QGraphicsItem *item : items_copy)
  {
    if (GraphicsLink *p_link = dynamic_cast<GraphicsLink *>(item))
    {
      if (p_link->get_node_out() == p_node || p_link->get_node_in() == p_node)
        this->delete_graphics_link(p_link, false);
    }
  }

  // Delete node
  const std::string deleted_id = p_node->get_id();
  clean_delete_graphics_item(p_node);

  Q_EMIT node_deleted(deleted_id);
}

void GraphViewer::delete_selected_items()
{
  QGraphicsScene *scene = this->scene();
  if (!scene)
    return;

  this->set_enabled(false);

  auto selected_items = scene->selectedItems();

  std::vector<GraphicsLink *>  links_to_delete;
  std::vector<GraphicsNode *>  nodes_to_delete;
  std::vector<QGraphicsItem *> other_items;

  // Separate items in a single pass
  for (QGraphicsItem *item : selected_items)
  {
    if (!scene->items().contains(item))
      continue;

    if (auto p_link = dynamic_cast<GraphicsLink *>(item))
      links_to_delete.push_back(p_link);
    else if (auto p_node = dynamic_cast<GraphicsNode *>(item))
      nodes_to_delete.push_back(p_node);
    else
      other_items.push_back(item);
  }

  // Delete links first
  for (auto p_link : links_to_delete)
    this->delete_graphics_link(p_link);

  // Then nodes
  for (auto p_node : nodes_to_delete)
    this->delete_graphics_node(p_node);

  // Finally, any remaining items
  for (auto item : other_items)
    clean_delete_graphics_item(item);

  this->set_enabled(true);

  Q_EMIT this->selection_has_changed();
}

void GraphViewer::deselect_all()
{
  auto items = scene()->items();

  for (QGraphicsItem *item : items)
    if (!is_item_static(item))
      item->setSelected(false);

  Q_EMIT this->selection_has_changed();
}

void GraphViewer::dragEnterEvent(QDragEnterEvent *event)
{
  if (event->mimeData()->hasText())
    event->acceptProposedAction();
  else
    event->ignore();
}

void GraphViewer::dragMoveEvent(QDragMoveEvent *event)
{
  if (event->mimeData()->hasText())
    event->acceptProposedAction();
  else
    event->ignore();
}

void GraphViewer::drawBackground(QPainter *painter, const QRectF &rect)
{
  // solid canvas fill first
  painter->fillRect(rect, GN_STYLE->viewer.color_bg);

  if (!GN_STYLE->viewer.add_grid)
    return;

  // While the camera is moving, the background cache is invalid on every
  // frame, so the grid would be rebuilt from scratch each time and panning
  // is exactly when the frame budget matters. Drop it for the duration of
  // the gesture and restore it on release (end_pan / the fit animation's
  // finished handler both reset the cache).
  if (this->is_panning || (this->fit_anim && this->fit_anim->state() == QAbstractAnimation::Running))
    return;

  const float step = GN_STYLE->viewer.grid_step;
  const int   major = std::max(1, GN_STYLE->viewer.grid_major_every);

  // current zoom: skip the dot grid entirely when zoomed far out so it
  // never turns into noise
  const qreal zoom = this->transform().m11();
  if (step * zoom < 5.0)
    return;

  // fade the minor dots in as the view zooms in
  const qreal minor_vis = std::clamp((step * zoom - 6.0) / 10.0, 0.0, 1.0);

  const qreal left = std::floor(rect.left() / step) * step;
  const qreal top = std::floor(rect.top() / step) * step;

  QColor minor = GN_STYLE->viewer.color_grid;
  minor.setAlphaF(GN_STYLE->viewer.grid_minor_alpha * minor_vis);
  QColor majc = GN_STYLE->viewer.color_grid;
  majc.setAlphaF(GN_STYLE->viewer.grid_major_alpha);

  painter->save();

  // dot radius shrinks a touch with zoom-out so majors stay crisp
  const qreal r_minor = 0.9;
  const qreal r_major = 1.4;

  // The dots are batched into two drawPoints calls with a round-cap pen
  // rather than one drawEllipse (plus a setBrush) each. A full-screen grid
  // is several thousand dots and this runs on every viewport repaint, so the
  // per-dot version dominated the frame time and made hovering feel laggy.
  const bool draw_minor = minor_vis > 0.01;

  const int nx = int((rect.right() - left) / step) + 1;
  const int ny = int((rect.bottom() - top) / step) + 1;

  // safety valve: never let a pathological zoom/scene-rect combination queue
  // an unbounded number of points
  constexpr int max_dots = 40000;

  if (nx > 0 && ny > 0 && qint64(nx) * qint64(ny) <= max_dots)
  {
    QVector<QPointF> minor_pts;
    QVector<QPointF> major_pts;
    major_pts.reserve(nx * ny / std::max(1, major * major) + 8);
    if (draw_minor)
      minor_pts.reserve(nx * ny);

    for (int ix = 0; ix < nx; ix++)
    {
      const qreal x = left + ix * step;
      const bool  x_major = (std::llround(x / step) % major) == 0;

      for (int iy = 0; iy < ny; iy++)
      {
        const qreal y = top + iy * step;
        const bool  y_major = (std::llround(y / step) % major) == 0;

        if (x_major && y_major)
          major_pts.push_back(QPointF(x, y));
        else if (draw_minor)
          minor_pts.push_back(QPointF(x, y));
      }
    }

    if (!minor_pts.isEmpty())
    {
      QPen pen(minor, 2.0 * r_minor);
      pen.setCapStyle(Qt::RoundCap);
      painter->setPen(pen);
      painter->drawPoints(minor_pts.constData(), minor_pts.size());
    }

    if (!major_pts.isEmpty())
    {
      QPen pen(majc, 2.0 * r_major);
      pen.setCapStyle(Qt::RoundCap);
      painter->setPen(pen);
      painter->drawPoints(major_pts.constData(), major_pts.size());
    }
  }

  painter->restore();
}

void GraphViewer::drawForeground(QPainter *painter, const QRectF &rect)
{
  QGraphicsView::drawForeground(painter, rect);

  // alignment guides for the node currently being dragged
  const auto &guides = GraphicsNode::active_snap_guides();
  if (!guides.empty())
  {
    painter->save();
    for (const auto &g : guides)
    {
      QColor c("#e08a2e"); // chrome accent, like selection
      c.setAlphaF(g.is_center ? 0.9f : 0.6f);
      QPen pen(c, 0.f); // cosmetic: 1px on screen at any zoom
      pen.setCosmetic(true);
      pen.setStyle(Qt::DashLine);
      painter->setPen(pen);
      painter->drawLine(g.line);
    }
    painter->restore();
  }

  for (size_t k = 0; k < this->static_items.size(); k++)
  {
    // Keep the static item at a fixed position
    QPointF scene_pos = this->mapToScene(this->viewport()->rect().topLeft() +
                                         this->static_items_positions[k]);
    this->static_items[k]->setPos(scene_pos);
  }
}

void GraphViewer::dropEvent(QDropEvent *event)
{
  if (!event->mimeData()->hasText())
    return;

  std::string node_type = event->mimeData()->text().toStdString();

  // convert drop position to scene coordinates
  QPointF scene_pos = this->mapToScene(event->position().toPoint());

  Q_EMIT this->node_type_dropped(node_type, scene_pos);
  Q_EMIT this->new_node_request(node_type, scene_pos);
  event->acceptProposedAction();
}

bool GraphViewer::execute_new_node_context_menu()
{
  QMenu *menu = new QMenu(this);

  // backup mouse position
  QPointF mouse_scene_pos = this->get_mouse_scene_pos();

  // add filterbox to the context menu
  QLineEdit *text_box = new QLineEdit(menu);
  text_box->setPlaceholderText(QStringLiteral("Filter or [SPACE]"));
  text_box->setClearButtonEnabled(true);
  // hesiod::resize_font(text_box, -2);

  QWidgetAction *text_box_action = new QWidgetAction(menu);
  text_box_action->setDefaultWidget(text_box);

  menu->addAction(text_box_action);

  // sort node types by category (not by types for the treeview)
  std::vector<std::pair<std::string, std::string>> pairs;
  for (auto itr = this->node_inventory.begin(); itr != this->node_inventory.end(); ++itr)
    pairs.push_back(*itr);

  sort(pairs.begin(),
       pairs.end(),
       [=](std::pair<std::string, std::string> &a, std::pair<std::string, std::string> &b)
       {
         if (a.second == b.second)
           return a.first < b.first;
         else
           return a.second < b.second;
       });

  // to keep track of created submenus
  std::map<std::string, QMenu *> category_map;

  for (auto &p : pairs)
  {
    const std::string              &action_name = p.first;
    const std::vector<std::string> &action_categories = split_string(p.second, '/');

    QMenu *parent_menu = menu;

    // traverse the category hierarchy
    for (const std::string &category : action_categories)
    {
      // create submenu if it does not exist or add
      if (!category_map.contains(category))
        category_map[category] = parent_menu->addMenu(category.c_str());

      // and set the submenu as the "current" menu
      parent_menu = category_map.at(category);
    }

    // eventually add the action at the deepest category level
    parent_menu->addAction(action_name.c_str());
  }

  // setup filtering
  bool submenu_active = true;
  bool filtering_active = false;

  this->connect(
      text_box,
      &QLineEdit::textEdited,
      [this, menu, category_map, &submenu_active, &filtering_active](const QString &text)
      {
        // TODO not sure about this one, feels overly brute forcing

        // rebuild the menu from scratch
        if (submenu_active)
        {
          for (auto &[_, submenu] : category_map)
            menu->removeAction(submenu->menuAction());

          submenu_active = false;
        }
        // add everything
        if (!filtering_active)
        {
          for (const auto &[key, _] : this->node_inventory)
            menu->addAction(QString::fromStdString(key));

          filtering_active = true;
        }

        // determine who's visible
        std::map<std::string, bool> is_visible = {};

        for (const auto &[key, _] : this->node_inventory)
        {
          QString    key_qstr = QString::fromStdString(key);
          const bool match = key_qstr.contains(text, Qt::CaseInsensitive);

          if (text.isEmpty() || text.compare(" ") == 0)
            is_visible[key] = true;
          else
            is_visible[key] = match;
        }

        // apply visibility
        for (auto action : menu->actions())
        {
          std::string key = action->text().toStdString();
          if (key != "") // skip text box...
            action->setVisible(is_visible.at(key));
        }
      });

  // make sure the text box gets focus so the user doesn't have to click on it
  text_box->setFocus();

  QAction *selected_action = menu->exec(QCursor::pos());

  if (selected_action)
  {
    Q_EMIT this->new_node_request(selected_action->text().toStdString(), mouse_scene_pos);
    return true;
  }
  else
  {
    return false;
  }
}

void GraphViewer::export_to_graphviz(const std::string &fname)
{
  // after export: to convert, command line: dot export.dot -Tsvg > output.svg

  Logger::log()->trace("exporting to graphviz format...");

  std::ofstream file(fname);

  if (!file.is_open())
    throw std::runtime_error("Failed to open file: " + fname);

  file << "digraph root {\n";
  file << "label=\"" << "GraphViewer::export_to_graphviz" << "\";\n";
  file << "labelloc=\"t\";\n";
  file << "rankdir=TD;\n";
  file << "ranksep=0.5;\n";
  file << "node [shape=record];\n";

  // Output nodes with their labels
  for (QGraphicsItem *item : this->scene()->items())
    if (GraphicsNode *p_node = dynamic_cast<GraphicsNode *>(item))
      file << p_node->get_id() << " [label=\"" << p_node->get_caption() << "("
           << p_node->get_id() << ")" << "\"];\n";

  for (QGraphicsItem *item : this->scene()->items())
    if (GraphicsLink *p_link = dynamic_cast<GraphicsLink *>(item))
      file << "\"" << p_link->get_node_out()->get_id() << "\" -> \""
           << p_link->get_node_in()->get_id() << "\" [fontsize=8, label=\""
           << p_link->get_node_out()->get_port_id(p_link->get_port_out_index()) << " - "
           << p_link->get_node_in()->get_port_id(p_link->get_port_in_index()) << "\"]"
           << std::endl;

  file << "}\n";
}

QPointF GraphViewer::get_center() const
{
  if (!this->viewport())
    return QPointF();

  return this->mapToScene(this->viewport()->rect().center());
}

GraphicsNode *GraphViewer::get_graphics_node_by_id(const std::string &node_id)
{
  auto items = scene()->items();

  for (QGraphicsItem *item : items)
    if (GraphicsNode *p_node = dynamic_cast<GraphicsNode *>(item))
      if (p_node->get_id() == node_id)
        return p_node;

  return nullptr;
}

QRectF GraphViewer::get_bounding_box() const
{
  QRectF bbox;

  // if there are no static items, the built-in scene bounding
  // rectangle is used. If not, the bounding box is recomputed with the
  // static items excluded
  if (this->static_items.empty())
    bbox = this->scene()->itemsBoundingRect();
  else
  {
    std::vector<QGraphicsItem *> items_not_static;

    auto items = scene()->items();

    for (QGraphicsItem *item : items)
    {
      if (!this->is_item_static(item))
        items_not_static.push_back(item);

      bbox = compute_bounding_rect(items_not_static);
    }
  }

  return bbox;
}

std::string GraphViewer::get_id() const { return this->id; }

std::vector<GraphicsLink *> GraphViewer::get_links() const
{
  std::vector<GraphicsLink *> links;

  for (QGraphicsItem *item : this->scene()->items())
  {
    if (GraphicsLink *p_link = dynamic_cast<GraphicsLink *>(item))
      links.push_back(p_link);
  }

  return links;
}

QPointF GraphViewer::get_mouse_scene_pos() const
{
  QPoint  global_pos = QCursor::pos();
  QPoint  local_pos = this->mapFromGlobal(global_pos);
  QPointF scene_pos = this->mapToScene(local_pos);
  return scene_pos;
}

std::vector<std::string> GraphViewer::get_selected_node_ids(
    std::vector<QPointF> *p_scene_pos_list)
{
  std::vector<std::string> ids = {};
  auto                     items = scene()->items();

  for (QGraphicsItem *item : items)
    if (GraphicsNode *p_node = dynamic_cast<GraphicsNode *>(item))
      if (p_node->isSelected())
      {
        ids.push_back(p_node->get_id());

        // optional, returns node positions
        if (p_scene_pos_list)
          p_scene_pos_list->push_back(p_node->pos());
      }

  return ids;
}

bool GraphViewer::is_item_static(QGraphicsItem *item) const
{
  return !(std::find(this->static_items.begin(), this->static_items.end(), item) ==
           this->static_items.end());
}

void GraphViewer::json_from(nlohmann::json json, bool clear_existing_content)
{
  // generate graph from json data
  if (clear_existing_content)
  {
    this->clear();
    this->id = json["id"];
    this->current_link_type = json["current_link_type"].get<LinkType>();
  }

  if (!json["groups"].is_null())
  {
    for (auto &json_group : json["groups"])
    {
      GraphicsGroup *p_group = new GraphicsGroup();
      this->add_item(p_group);
      p_group->json_from(json_group);
    }
  }

  if (!json["comments"].is_null())
  {
    for (auto &json_comment : json["comments"])
    {
      GraphicsComment *p_comment = new GraphicsComment();
      this->add_item(p_comment);
      p_comment->json_from(json_comment);
    }
  }

  if (!json["nodes"].is_null())
  {
    for (auto &json_node : json["nodes"])
    {
      // failsafe
      if (!json_node.contains("id") || !json_node.contains("scene_position.x") ||
          !json_node.contains("scene_position.y"))
      {
        Logger::log()->error(
            "Invalid node entry in JSON (missing required fields). Entry:\n{}",
            json_node.dump(4));
        continue;
      }

      if (!json_node["id"].is_string() || !json_node["scene_position.x"].is_number() ||
          !json_node["scene_position.y"].is_number())
      {
        Logger::log()->error("Invalid node entry in JSON (wrong field types). Entry:\n{}",
                             json_node.dump(4));
        continue;
      }

      // load
      std::string nid = json_node["id"].get<std::string>();

      float x = json_node["scene_position.x"];
      float y = json_node["scene_position.y"];

      // nodes are not generated in this class, it is outsourced to the
      // outter headless nodes manager. THERE IS NO NODE FACTORY AVAILABLE
      Q_EMIT this->new_graphics_node_request(nid, QPointF(x, y));

      this->get_graphics_node_by_id(nid)->json_from(json_node);

      Logger::log()->trace("{}", json_node["caption"].get<std::string>());
      Logger::log()->trace("{}", this->get_graphics_node_by_id(nid)->get_nports());
    }
  }

  if (!json["links"].is_null())
  {
    for (auto &json_link : json["links"])
    {
      // failsafe
      if (!json_link.contains("node_out_id") || !json_link.contains("node_in_id") ||
          !json_link.contains("port_out_id") || !json_link.contains("port_in_id") ||
          json_link["node_out_id"].is_null() || json_link["node_in_id"].is_null() ||
          json_link["port_out_id"].is_null() || json_link["port_in_id"].is_null())
      {
        Logger::log()->error(
            "GraphViewer::json_from: Invalid link entry in JSON (missing or null "
            "fields). Graphic link cannot be created. Entry:\n{}",
            json_link.dump(4));
        continue;
      }

      // load
      std::string node_out_id = json_link.value("node_out_id", "");
      std::string node_in_id = json_link.value("node_in_id", "");
      std::string port_out_id = json_link.value("port_out_id", "");
      std::string port_in_id = json_link.value("port_in_id", "");

      // the graphic links are generated (but the model connections
      // itself are outsourced to the outter headless nodes manager)
      this->add_link(node_out_id, port_out_id, node_in_id, port_in_id);
    }
  }
}

nlohmann::json GraphViewer::json_to() const
{
  nlohmann::json json;

  json["id"] = this->id;
  json["current_link_type"] = this->current_link_type;

  std::vector<nlohmann::json> json_node_list = {};
  std::vector<nlohmann::json> json_link_list = {};
  std::vector<nlohmann::json> json_group_list = {};
  std::vector<nlohmann::json> json_comment_list = {};

  for (QGraphicsItem *item : this->scene()->items())
  {
    if (GraphicsNode *p_node = dynamic_cast<GraphicsNode *>(item))
      json_node_list.push_back(p_node->json_to());
    else if (GraphicsLink *p_link = dynamic_cast<GraphicsLink *>(item))
      json_link_list.push_back(p_link->json_to());
    else if (GraphicsGroup *p_group = dynamic_cast<GraphicsGroup *>(item))
      json_group_list.push_back(p_group->json_to());
    else if (GraphicsComment *p_comment = dynamic_cast<GraphicsComment *>(item))
      json_comment_list.push_back(p_comment->json_to());
  }

  json["nodes"] = json_node_list;
  json["links"] = json_link_list;
  json["groups"] = json_group_list;
  json["comments"] = json_comment_list;

  return json;
}

void GraphViewer::keyPressEvent(QKeyEvent *event)
{
  // hold Space to pan with the left button (like most DCC canvases)
  if (event->key() == Qt::Key_Space && !event->isAutoRepeat())
  {
    this->space_held = true;
    if (!this->is_panning)
      this->viewport()->setCursor(Qt::OpenHandCursor);
    event->accept();
    return;
  }

  if (event->key() == Qt::Key_Delete)
  {
    this->delete_selected_items();
    event->accept();
    return;
  }

  QGraphicsView::keyPressEvent(event);
}

void GraphViewer::keyReleaseEvent(QKeyEvent *event)
{
  if (event->key() == Qt::Key_Space && !event->isAutoRepeat())
  {
    this->space_held = false;
    if (!this->is_panning)
      this->viewport()->setCursor(Qt::ArrowCursor);
    event->accept();
    return;
  }
  else if (event->modifiers() == Qt::ControlModifier && event->key() == Qt::Key_A)
  {
    this->select_all();
  }
  else if (event->modifiers() == Qt::ControlModifier && event->key() == Qt::Key_C)
  {
    std::vector<QPointF>     scene_pos_list = {};
    std::vector<std::string> id_list = this->get_selected_node_ids(&scene_pos_list);

    if (id_list.size())
      Q_EMIT this->nodes_copy_request(id_list, scene_pos_list);
  }
  else if (event->modifiers() == Qt::ControlModifier && event->key() == Qt::Key_D)
  {
    std::vector<QPointF>     scene_pos_list = {};
    std::vector<std::string> id_list = this->get_selected_node_ids(&scene_pos_list);

    if (id_list.size())
      Q_EMIT this->nodes_duplicate_request(id_list, scene_pos_list);
  }
  else if (event->modifiers() == Qt::ControlModifier && event->key() == Qt::Key_B)
  {
    this->add_item(new GraphicsComment(), this->get_mouse_scene_pos());
  }
  else if (event->modifiers() == Qt::ControlModifier && event->key() == Qt::Key_G)
  {
    if (GN_STYLE->viewer.add_group)
      this->add_item(new GraphicsGroup(), this->get_mouse_scene_pos());
  }
  else if (event->modifiers() == Qt::ControlModifier && event->key() == Qt::Key_L)
  {
    this->toggle_link_type();
  }
  else if (event->modifiers() == Qt::ControlModifier && event->key() == Qt::Key_I)
  {
    Q_EMIT this->graph_import_request();
  }
  else if (event->modifiers() == Qt::ControlModifier && event->key() == Qt::Key_O)
  {
    Q_EMIT this->graph_load_request();
  }
  else if (event->modifiers() == (Qt::ControlModifier | Qt::ShiftModifier) &&
           event->key() == Qt::Key_S)
  {
    Q_EMIT this->graph_save_as_request();
  }
  else if (event->modifiers() == Qt::ControlModifier && event->key() == Qt::Key_P)
  {
    Q_EMIT this->graph_automatic_node_layout_request();
  }
  else if (event->modifiers() == Qt::ControlModifier && event->key() == Qt::Key_Q)
  {
    Q_EMIT this->quit_request();
  }
  else if (event->modifiers() == Qt::ControlModifier && event->key() == Qt::Key_S)
  {
    Q_EMIT this->graph_save_request();
  }
  else if (event->modifiers() == Qt::ControlModifier && event->key() == Qt::Key_V)
  {
    Q_EMIT this->nodes_paste_request();
  }
  else if (event->modifiers() == Qt::NoModifier && event->key() == Qt::Key_F)
  {
    // F frames the selection (or all content when nothing is selected)
    this->zoom_to_selection();
  }

  QGraphicsView::keyReleaseEvent(event);
}

void GraphViewer::mouseMoveEvent(QMouseEvent *event)
{
  // panning takes over the drag entirely
  if (this->is_panning)
  {
    this->do_pan(event->pos());
    event->accept();
    return;
  }

  // temporary link follows the mouse
  if (this->temp_link)
  {
    // Update the end of the temporary cubic spline to follow the mouse
    QPointF end_pos = this->mapToScene(event->pos());
    this->temp_link->set_endpoints(this->temp_link->path().pointAtPercent(0), end_pos);
    this->temp_link->update_path();
  }

  QGraphicsView::mouseMoveEvent(event);

  // additive rubber-band: keep the pre-band selection selected while the
  // band adds whatever it currently intersects
  if (this->dragMode() == QGraphicsView::RubberBandDrag &&
      !this->preband_selection.empty())
    for (QGraphicsItem *it : this->preband_selection)
      if (it)
        it->setSelected(true);
}

void GraphViewer::mousePressEvent(QMouseEvent *event)
{
  // ctrl-drag a wire: pick the link up and re-drop it, either on a port
  // (reroute) or on a node body (insert the node inline)
  if (event->button() == Qt::LeftButton &&
      (event->modifiers() & Qt::ControlModifier))
  {
    if (GraphicsLink *p_link = dynamic_cast<GraphicsLink *>(this->itemAt(event->pos())))
    {
      GraphicsNode *out_node = p_link->get_node_out();
      int           out_port = p_link->get_port_out_index();

      this->reroute_in_node = p_link->get_node_in();
      this->reroute_in_port = p_link->get_port_in_index();
      this->reroute_out_port = out_port;
      this->reroute_pending = true;

      // the wire follows the mouse from its out-end
      this->delete_graphics_link(p_link);

      this->source_node = out_node;
      QColor color = get_color_from_data_type(out_node->get_data_type(out_port));
      this->temp_link = new GraphicsLink(color, this->current_link_type);

      QPointF port_pos = out_node->scenePos() +
                         out_node->get_geometry().port_rects[out_port].center();
      this->temp_link->set_endpoints(port_pos, port_pos);
      this->scene()->addItem(this->temp_link);

      event->accept();
      return;
    }
  }

  if (event->button() == Qt::RightButton)
  {
    QGraphicsItem *item = this->itemAt(event->pos());

    if ((event->modifiers() & Qt::ControlModifier) && item)
    {
      // Ctrl + Right-Click on a link or a node to remove it
      if (GraphicsLink *p_link = dynamic_cast<GraphicsLink *>(item))
        this->delete_graphics_link(p_link);
      else if (GraphicsNode *p_node = dynamic_cast<GraphicsNode *>(item))
        this->delete_graphics_node(p_node);
      else if (GraphicsComment *p_comment = dynamic_cast<GraphicsComment *>(item))
        clean_delete_graphics_item(p_comment);

      // prevent context menu opening
      this->setContextMenuPolicy(Qt::NoContextMenu);

      // this is ugly... set context menu back
      QTimer::singleShot(200,
                         this,
                         [this]()
                         { this->setContextMenuPolicy(Qt::DefaultContextMenu); });

      event->accept();
      return;
    }

    QToolTip::hideText();
  }

  // --- Panning: middle-drag anywhere, or space + left-drag
  if (event->button() == Qt::MiddleButton ||
      (event->button() == Qt::LeftButton && this->space_held))
  {
    this->start_pan(event->pos());
    event->accept();
    return;
  }

  if (event->button() == Qt::LeftButton)
  {
    QGraphicsItem *item = this->itemAt(event->pos());
    const bool     on_empty = (item == nullptr) || this->is_item_static(item);

    if (on_empty)
    {
      // empty-canvas drag => rubber-band selection. with Shift, remember
      // the current selection so the band adds to it instead of replacing
      this->setDragMode(QGraphicsView::RubberBandDrag);

      this->preband_selection.clear();
      if (event->modifiers() & Qt::ShiftModifier)
        for (QGraphicsItem *it : this->scene()->selectedItems())
          this->preband_selection.push_back(it);

      this->rubber_band_active = true;
      Q_EMIT this->rubber_band_selection_started();
    }
  }

  QGraphicsView::mousePressEvent(event);
}

void GraphViewer::mouseReleaseEvent(QMouseEvent *event)
{
  // Alignment guides never outlive the gesture that drew them. The node
  // clears its own guides on release, but a drag can also end without that
  // release ever reaching the node (the node is deleted mid-drag, the scene
  // is rebuilt under it), which would leave a dashed guide painted on an
  // idle canvas. The viewer always sees the release, so clear here too.
  if (!GraphicsNode::active_snap_guides().empty())
  {
    GraphicsNode::clear_snap_guides();
    if (this->scene())
      this->scene()->update();
  }

  // end a pan gesture
  if (this->is_panning &&
      (event->button() == Qt::MiddleButton || event->button() == Qt::LeftButton))
  {
    this->end_pan();
    event->accept();
    return;
  }

  // the viewer owns the release of a ctrl-dragged wire: the node never
  // started that connection itself
  if (this->reroute_pending && this->temp_link && event->button() == Qt::LeftButton)
  {
    QPointF       scene_pos = this->mapToScene(event->pos());
    GraphicsNode *target = nullptr;
    int           port = -1;

    for (QGraphicsItem *item : this->scene()->items(scene_pos))
      if (GraphicsNode *p_node = dynamic_cast<GraphicsNode *>(item))
      {
        QPointF item_pos = scene_pos - p_node->scenePos();
        const auto &hits = p_node->get_geometry().port_hit_rects;

        for (size_t k = 0; k < hits.size(); k++)
          if (hits[k].contains(item_pos))
          {
            target = p_node;
            port = int(k);
          }
        break;
      }

    if (target && port >= 0)
      this->on_connection_finished(this->source_node,
                                   this->reroute_out_port,
                                   target,
                                   port);
    else
      this->on_connection_dropped(this->source_node, this->reroute_out_port, scene_pos);
  }

  QGraphicsView::mouseReleaseEvent(event);

  // rubber-band remains the default drag mode; just clear the additive
  // selection memory for the next gesture. This must pair with every
  // "started" - keying it off preband_selection instead left a plain
  // (no-Shift) band unterminated, and hosts that gate on the signal pair
  // then ignore every later selection change.
  if (this->rubber_band_active)
  {
    this->rubber_band_active = false;
    this->preband_selection.clear();
    Q_EMIT this->rubber_band_selection_finished();
  }
}

void GraphViewer::on_compute_finished(const std::string &node_id)
{
  GraphicsNode *p_node = this->get_graphics_node_by_id(node_id);
  if (!p_node)
    return;

  p_node->on_compute_finished();
  this->computing_nodes.erase(p_node);
  this->update_compute_animation();
}

void GraphViewer::on_compute_started(const std::string &node_id)
{
  GraphicsNode *p_node = this->get_graphics_node_by_id(node_id);
  if (!p_node)
    return;

  p_node->on_compute_started();
  this->computing_nodes.insert(p_node);
  this->update_compute_animation();
}

void GraphViewer::update_compute_animation()
{
  // no node building: stop the timer so an idle canvas costs nothing
  if (this->computing_nodes.empty())
  {
    if (this->compute_timer)
      this->compute_timer->stop();
    return;
  }

  if (!this->compute_timer)
  {
    this->compute_timer = new QTimer(this);
    this->compute_timer->setInterval(40); // 25 fps is plenty for a sweep

    this->connect(this->compute_timer,
                  &QTimer::timeout,
                  [this]()
                  {
                    float phase = GraphicsNode::get_compute_phase() + 0.02f;
                    if (phase > 1.f)
                      phase -= 1.f;
                    GraphicsNode::set_compute_phase(phase);

                    // repaint only the bars, not the whole canvas
                    for (GraphicsNode *p_node : this->computing_nodes)
                      if (is_valid(p_node))
                        p_node->update();
                  });
  }

  if (!this->compute_timer->isActive())
    this->compute_timer->start();
}

void GraphViewer::on_connection_dropped(GraphicsNode *from,
                                        int           port_index,
                                        QPointF       scene_pos)
{
  if (this->temp_link)
  {
    // Remove the temporary line
    clean_delete_graphics_item(this->temp_link);
    this->temp_link = nullptr;

    if (this->reroute_pending)
    {
      this->reroute_pending = false;

      // dropped on a node body? -> insert that node inline on the wire
      GraphicsNode *target = nullptr;

      for (QGraphicsItem *item : this->scene()->items(scene_pos))
        if (GraphicsNode *p_node = dynamic_cast<GraphicsNode *>(item))
        {
          if (p_node != from && p_node != this->reroute_in_node)
            target = p_node;
          break;
        }

      bool inserted = false;

      if (target)
      {
        const std::string data = from->get_data_type(port_index);
        int               in_port = find_port_for(target, PortType::IN, data);
        int               out_port = find_port_for(target, PortType::OUT, data);

        if (in_port >= 0 && out_port >= 0 && is_valid(this->reroute_in_node))
        {
          Logger::log()->trace(
              "GraphViewer::on_connection_dropped: insert {} inline on wire",
              target->get_id());

          // splice: from -> target -> original in-end; a wire already
          // feeding the chosen in-port is replaced
          if (!target->is_port_available(in_port))
            for (QGraphicsItem *item : this->scene()->items())
              if (GraphicsLink *p_link = dynamic_cast<GraphicsLink *>(item))
                if (p_link->get_node_in() == target &&
                    p_link->get_port_in_index() == in_port)
                {
                  this->delete_graphics_link(p_link, true);
                  break;
                }

          this->create_graphics_link(from, port_index, target, in_port);
          this->create_graphics_link(target,
                                     out_port,
                                     this->reroute_in_node,
                                     this->reroute_in_port);
          inserted = true;
        }
      }

      if (!inserted && is_valid(this->reroute_in_node))
      {
        // dropped on nothing usable: restore the original wire
        this->create_graphics_link(from,
                                   port_index,
                                   this->reroute_in_node,
                                   this->reroute_in_port);
      }

      this->reroute_in_node = nullptr;
      this->source_node = nullptr;
      return;
    }

    Logger::log()->trace("GraphViewer::on_connection_dropped connection_dropped {}:{}",
                         from->get_id(),
                         from->get_port_id(port_index));

    Q_EMIT this->connection_dropped(from->get_id(),
                                    from->get_port_id(port_index),
                                    scene_pos);
  }
}

void GraphViewer::on_connection_finished(GraphicsNode *from_node,
                                         int           port_from_index,
                                         GraphicsNode *to_node,
                                         int           port_to_index)
{
  if (this->temp_link)
  {
    PortType from_type = from_node->get_port_type(port_from_index);
    PortType to_type = to_node->get_port_type(port_to_index);

    // incompatible data types are rejected, whatever the hover filter says
    const bool data_compatible =
        from_node->get_data_type(port_from_index) == to_node->get_data_type(port_to_index);

    if (from_node != to_node && from_type != to_type && data_compatible)
    {
      // remove any existing connection linked to the node 'to' input
      if (!to_node->is_port_available(port_to_index))
      {
        Logger::log()->trace("GraphViewer::on_connection_finished: replace connection");

        // loop over all graphics
        GraphicsLink *p_link_to_delete = nullptr;

        for (QGraphicsItem *item : this->scene()->items())
          if (GraphicsLink *p_link = dynamic_cast<GraphicsLink *>(item))
            if (p_link != this->temp_link)
            {
              std::string link_node_id = p_link->get_node_in()->get_id();
              int         link_port_index = p_link->get_port_in_index();

              if (link_node_id == to_node->get_id() && link_port_index == port_to_index)
              {
                p_link_to_delete = p_link;
                break;
              }
            }

        // delete the link but prevent the graph update since it's
        // going to be updated after the new link will trigger an
        // update in the next step
        bool link_will_be_replaced = true;
        this->delete_graphics_link(p_link_to_delete, link_will_be_replaced);
      }

      // create new link
      if (from_node->is_port_available(port_from_index) &&
          to_node->is_port_available(port_to_index))
      {
        Logger::log()->trace("GraphViewer::on_connection_finished: new connection");

        // Finalize the connection
        QPointF port_from_pos = from_node->scenePos() + from_node->get_geometry()
                                                            .port_rects[port_from_index]
                                                            .center();
        QPointF port_to_pos = to_node->scenePos() +
                              to_node->get_geometry().port_rects[port_to_index].center();

        this->temp_link->set_endpoints(port_from_pos, port_to_pos);
        this->temp_link->set_pen_style(Qt::SolidLine);

        // from output to input
        {
          this->temp_link->set_endnodes(from_node,
                                        port_from_index,
                                        to_node,
                                        port_to_index);

          GraphicsNode *node_out = this->temp_link->get_node_out();
          GraphicsNode *node_in = this->temp_link->get_node_in();

          int port_out = this->temp_link->get_port_out_index();
          int port_in = this->temp_link->get_port_in_index();

          node_out->set_is_port_connected(port_out, this->temp_link);
          node_in->set_is_port_connected(port_in, this->temp_link);

          Logger::log()->trace("GraphViewer::on_connection_finished, {}:{} -> {}:{}",
                               node_out->get_id(),
                               node_out->get_port_id(port_out),
                               node_in->get_id(),
                               node_in->get_port_id(port_in));

          Q_EMIT this->connection_finished(node_out->get_id(),
                                           node_out->get_port_id(port_out),
                                           node_in->get_id(),
                                           node_in->get_port_id(port_in));
        }

        // Keep the link as a permanent connection
        this->temp_link = nullptr;
      }
    }
    else
    {
      // tried to connect but nothing happens (same node from and to,
      // same port types, incompatible data types...)
      clean_delete_graphics_item(temp_link);
      this->temp_link = nullptr;

      // a ctrl-dragged wire dropped on an unusable port is restored
      if (this->reroute_pending && is_valid(this->reroute_in_node))
        this->create_graphics_link(from_node,
                                   port_from_index,
                                   this->reroute_in_node,
                                   this->reroute_in_port);
      this->reroute_pending = false;
    }

    this->temp_link = nullptr;
    this->reroute_pending = false;
  }

  this->source_node = nullptr;
}

void GraphViewer::on_connection_started(GraphicsNode *from_node, int port_index)
{
  this->source_node = from_node;

  QColor color = get_color_from_data_type(from_node->get_data_type(port_index));
  this->temp_link = new GraphicsLink(color, this->current_link_type);

  QPointF port_pos = from_node->scenePos() +
                     from_node->get_geometry().port_rects[port_index].center();

  this->temp_link->set_endpoints(port_pos, port_pos);
  this->scene()->addItem(this->temp_link);

  Q_EMIT this->connection_started(from_node->get_id(),
                                  from_node->get_port_id(port_index));
}

void GraphViewer::on_node_alt_drag(GraphicsNode *node)
{
  // collect the wires touching this node
  std::vector<GraphicsLink *> in_links;
  std::vector<GraphicsLink *> out_links;

  for (QGraphicsItem *item : this->scene()->items())
    if (GraphicsLink *p_link = dynamic_cast<GraphicsLink *>(item))
    {
      if (p_link->get_node_in() == node)
        in_links.push_back(p_link);
      else if (p_link->get_node_out() == node)
        out_links.push_back(p_link);
    }

  if (in_links.empty() || out_links.empty())
    return;

  // pair each in-wire with an out-wire of the same data type: the
  // neighbours get reconnected directly, bypassing the dragged node
  struct Bypass
  {
    GraphicsNode *a;
    int           pa;
    GraphicsNode *b;
    int           pb;
  };

  std::vector<Bypass>         bypasses;
  std::vector<GraphicsLink *> links_to_delete;

  for (GraphicsLink *p_in : in_links)
  {
    GraphicsNode     *a = p_in->get_node_out();
    int               pa = p_in->get_port_out_index();
    const std::string data = a->get_data_type(pa);

    for (GraphicsLink *p_out : out_links)
    {
      if (std::find(links_to_delete.begin(), links_to_delete.end(), p_out) !=
          links_to_delete.end())
        continue;

      GraphicsNode *b = p_out->get_node_in();
      int           pb = p_out->get_port_in_index();

      if (b != a && b->get_data_type(pb) == data)
      {
        bypasses.push_back({a, pa, b, pb});
        links_to_delete.push_back(p_in);
        links_to_delete.push_back(p_out);
        break;
      }
    }
  }

  if (bypasses.empty())
    return;

  Logger::log()->trace("GraphViewer::on_node_alt_drag: pulling {} out of its chain",
                       node->get_id());

  for (GraphicsLink *p_link : links_to_delete)
    this->delete_graphics_link(p_link);

  for (const Bypass &bp : bypasses)
    this->create_graphics_link(bp.a, bp.pa, bp.b, bp.pb);
}

void GraphViewer::on_node_dropped_on_link(GraphicsNode *node)
{
  // clear the drag highlight regardless of the outcome
  this->set_splice_highlight(nullptr);

  if (!node || !this->scene())
    return;

  GraphicsLink *target = this->find_splice_target(node);
  if (!target)
    return;

  GraphicsNode *out_node = target->get_node_out();
  GraphicsNode *in_node = target->get_node_in();
  if (!is_valid(out_node) || !is_valid(in_node))
    return;

  const std::string data = out_node->get_data_type(target->get_port_out_index());
  int node_in = find_port_for(node, PortType::IN, data);
  int node_out = find_port_for(node, PortType::OUT, data);
  if (node_in < 0 || node_out < 0)
    return; // node can't carry this data type through: leave the wire intact

  Logger::log()->trace("GraphViewer::on_node_dropped_on_link: splice {} into wire",
                       node->get_id());

  const int out_port = target->get_port_out_index();
  const int in_port = target->get_port_in_index();

  // replace the wire with out -> node -> in
  this->delete_graphics_link(target, true);
  this->create_graphics_link(out_node, out_port, node, node_in);
  this->create_graphics_link(node, node_out, in_node, in_port);

  Q_EMIT this->selection_has_changed();
}

// the link a dragged node would be spliced into: overlaps the node, is not
// already attached to it, and the node has compatible free in/out ports for
// that wire's data type. Returns nullptr if no valid splice exists.
GraphicsLink *GraphViewer::find_splice_target(GraphicsNode *node)
{
  if (!node || !this->scene())
    return nullptr;

  // A node that is already wired into the graph is being *moved*, not
  // inserted: dragging it across an unrelated wire must not rebuild the
  // graph behind the user's back. Only a free-floating node splices.
  for (QGraphicsItem *item : this->scene()->items())
  {
    GraphicsLink *p_link = dynamic_cast<GraphicsLink *>(item);
    if (!p_link || !is_valid(p_link))
      continue;
    if (p_link->get_node_out() == node || p_link->get_node_in() == node)
      return nullptr;
  }

  GraphicsLink *target = nullptr;
  double        best = std::numeric_limits<double>::max();
  const QPointF node_center = node->sceneBoundingRect().center();

  for (QGraphicsItem *item : this->scene()->items())
  {
    GraphicsLink *p_link = dynamic_cast<GraphicsLink *>(item);
    if (!p_link || !is_valid(p_link))
      continue;
    if (!node->collidesWithItem(p_link))
      continue;

    GraphicsNode *out_node = p_link->get_node_out();
    if (!is_valid(out_node) || !is_valid(p_link->get_node_in()))
      continue;

    // require the node to actually be spliceable onto this wire
    const std::string data = out_node->get_data_type(p_link->get_port_out_index());
    if (find_port_for(node, PortType::IN, data) < 0 ||
        find_port_for(node, PortType::OUT, data) < 0)
      continue;

    const QPointF mid = p_link->path().pointAtPercent(0.5);
    const double  d = QLineF(mid, node_center).length();
    if (d < best)
    {
      best = d;
      target = p_link;
    }
  }

  return target;
}

void GraphViewer::set_splice_highlight(GraphicsLink *link)
{
  if (this->splice_highlight == link)
    return;

  if (is_valid(this->splice_highlight))
    this->splice_highlight->set_splice_candidate(false);

  this->splice_highlight = link;

  if (is_valid(this->splice_highlight))
    this->splice_highlight->set_splice_candidate(true);
}

void GraphViewer::on_node_drag_moved(GraphicsNode *node)
{
  this->set_splice_highlight(this->find_splice_target(node));
}

void GraphViewer::on_node_reload_request(const std::string &node_id)
{
  Logger::log()->trace("GraphViewer::on_node_reload_request {}", node_id);
  Q_EMIT this->node_reload_request(node_id);
}

void GraphViewer::on_node_settings_request(const std::string &node_id)
{
  Logger::log()->trace("GraphViewer::on_node_settings_request {}", node_id);
  Q_EMIT this->node_settings_request(node_id);
}

void GraphViewer::on_node_right_clicked(const std::string &node_id, QPointF scene_pos)
{
  Q_EMIT this->node_right_clicked(node_id, scene_pos);
}

void GraphViewer::on_update_finished()
{
  if (GN_STYLE->viewer.disable_during_update)
    this->set_enabled(true);

  this->setCursor(Qt::ArrowCursor);
}

void GraphViewer::on_update_started()
{
  this->setCursor(Qt::WaitCursor);

  if (GN_STYLE->viewer.disable_during_update)
    this->set_enabled(false);
}

void GraphViewer::remove_link(const std::string &node_out_id,
                              int                port_out,
                              const std::string &node_in_id,
                              int                port_in,
                              bool               link_will_be_replaced)
{
  std::vector<GraphicsLink *> links = this->get_links();
  GraphicsLink               *p_link_to_remove = nullptr;

  for (const auto p_link : links)
  {
    GraphicsNode *p_node_out = p_link->get_node_out();
    GraphicsNode *p_node_in = p_link->get_node_in();

    if (!p_node_out || !p_node_in)
      continue;

    std::string c_out_id = p_node_out->get_id();
    std::string c_in_id = p_node_in->get_id();
    int         c_port_out = p_link->get_port_out_index();
    int         c_port_in = p_link->get_port_in_index();

    if (node_out_id == c_out_id && node_in_id == c_in_id && port_out == c_port_out &&
        port_in == c_port_in)
    {
      p_link_to_remove = p_link;
    }
  }

  if (p_link_to_remove)
    delete_graphics_link(p_link_to_remove, link_will_be_replaced);
}

void GraphViewer::remove_node(const std::string &node_id)
{
  auto items = scene()->items();

  // in 2 steps, do not temper "items" while looping...
  std::vector<GraphicsNode *> to_remove = {};

  for (QGraphicsItem *item : items)
    if (GraphicsNode *p_node = dynamic_cast<GraphicsNode *>(item))
      if (p_node->get_id() == node_id)
        to_remove.push_back(p_node);

  for (const auto p_node : to_remove)
    this->delete_graphics_node(p_node);
}

void GraphViewer::resizeEvent(QResizeEvent *event)
{
  QGraphicsView::resizeEvent(event);

  for (size_t k = 0; k < this->static_items.size(); k++)
  {
    // Map the desired position in the view to the scene coordinates
    // and set the position relative to the view
    QPointF scene_pos = this->mapToScene(this->viewport()->rect().topLeft() +
                                         this->static_items_positions[k]);
    this->static_items[k]->setPos(scene_pos);
  }
}

void GraphViewer::save_screenshot(const std::string &fname)
{
  QPixmap pixMap = this->grab();
  pixMap.save(fname.c_str());
}

void GraphViewer::select_all()
{
  for (QGraphicsItem *item : this->scene()->items())
    if (!is_item_static(item))
      item->setSelected(true);

  Q_EMIT this->selection_has_changed();
}

void GraphViewer::set_enabled(bool state)
{
  this->setEnabled(state);
  this->setDragMode(QGraphicsView::NoDrag);
}

void GraphViewer::set_node_as_selected(const std::string &node_id)
{
  GraphicsNode *p_node = this->get_graphics_node_by_id(node_id);

  if (p_node)
    p_node->setSelected(true);

  Q_EMIT this->selection_has_changed();
}

void GraphViewer::set_node_inventory(
    const std::map<std::string, std::string> &new_node_inventory)
{
  this->node_inventory = new_node_inventory;
}

void GraphViewer::toggle_link_type()
{
  // clean two-way switch between the smooth Bezier wire (CUBIC) and the
  // orthogonal "mathematical" route (CIRCUIT), applied to every link and to
  // any link created afterwards
  this->current_link_type = (this->current_link_type == LinkType::CUBIC)
                                ? LinkType::CIRCUIT
                                : LinkType::CUBIC;

  for (QGraphicsItem *item : this->scene()->items())
    if (GraphicsLink *p_link = dynamic_cast<GraphicsLink *>(item))
    {
      p_link->set_link_type(this->current_link_type);
      p_link->update_path();
    }

  // reflect the current mode on the toolbar toggle (accent when orthogonal)
  if (this->link_type_icon)
    this->link_type_icon->set_active(this->current_link_type == LinkType::CIRCUIT);
}

void GraphViewer::unpin_nodes()
{
  for (QGraphicsItem *item : this->scene()->items())
    if (GraphicsNode *p_node = dynamic_cast<GraphicsNode *>(item))
      p_node->set_is_node_pinned(false);
}

qreal GraphViewer::current_zoom() const { return this->transform().m11(); }

void GraphViewer::set_zoom_clamped(qreal factor, QPointF anchor_scene_pos)
{
  // clamp the resulting zoom to sane limits so the graph can never be
  // scaled into a dot or blown up past legibility
  const qreal kMinZoom = 0.15;
  const qreal kMaxZoom = 3.0;

  const qreal zoom = this->current_zoom();
  qreal       target = zoom * factor;
  target = std::clamp(target, kMinZoom, kMaxZoom);
  factor = target / zoom;

  if (qFuzzyCompare(factor, 1.0))
    return;

  // keep the given scene point pinned under the cursor: capture its screen
  // position, scale, then scroll so it lands back where it was
  const QPoint anchor_view = this->mapFromScene(anchor_scene_pos);
  this->scale(factor, factor);
  const QPoint moved_view = this->mapFromScene(anchor_scene_pos);
  const QPoint delta = moved_view - anchor_view;

  this->horizontalScrollBar()->setValue(this->horizontalScrollBar()->value() +
                                        delta.x());
  this->verticalScrollBar()->setValue(this->verticalScrollBar()->value() + delta.y());
}

void GraphViewer::wheelEvent(QWheelEvent *event)
{
  const qreal   step = 1.15;
  const qreal   factor = (event->angleDelta().y() > 0) ? step : 1.0 / step;
  const QPointF anchor = this->mapToScene(event->position().toPoint());

  this->set_zoom_clamped(factor, anchor);
  event->accept();
}

void GraphViewer::start_pan(QPoint pos)
{
  this->is_panning = true;
  this->pan_last_pos = pos;
  this->viewport()->setCursor(Qt::ClosedHandCursor);
}

void GraphViewer::do_pan(QPoint pos)
{
  const QPoint delta = pos - this->pan_last_pos;
  this->pan_last_pos = pos;
  this->horizontalScrollBar()->setValue(this->horizontalScrollBar()->value() -
                                        delta.x());
  this->verticalScrollBar()->setValue(this->verticalScrollBar()->value() - delta.y());
}

void GraphViewer::end_pan()
{
  this->is_panning = false;
  this->viewport()->setCursor(this->space_held ? Qt::OpenHandCursor : Qt::ArrowCursor);

  // the grid was suppressed for the duration of the gesture; bring it back
  this->resetCachedContent();
  this->viewport()->update();
}

void GraphViewer::animate_fit(const QRectF &target_rect)
{
  if (target_rect.isEmpty() || !this->viewport())
    return;

  // compute the final transform that fitInView would apply, then animate
  // the current transform towards it (220ms OutCubic, matching the panel)
  QTransform start_t = this->transform();
  QPointF    start_center = this->mapToScene(this->viewport()->rect().center());

  this->fitInView(target_rect, Qt::KeepAspectRatio);
  QTransform end_t = this->transform();
  QPointF    end_center = target_rect.center();

  // restore the starting view; the animation drives it to the target
  this->setTransform(start_t);
  this->centerOn(start_center);

  const qreal start_scale = start_t.m11();
  const qreal end_scale = end_t.m11();

  // reuse a single animation object so there is never a dangling pointer
  if (!this->fit_anim)
  {
    this->fit_anim = new QVariantAnimation(this);
    this->fit_anim->setStartValue(0.0);
    this->fit_anim->setEndValue(1.0);
    this->fit_anim->setDuration(220);
    this->fit_anim->setEasingCurve(QEasingCurve::OutCubic);
  }
  else
  {
    this->fit_anim->stop();
    this->fit_anim->disconnect();
  }

  this->connect(this->fit_anim,
                &QVariantAnimation::valueChanged,
                [this, start_scale, end_scale, start_center, end_center](
                    const QVariant &v)
                {
                  const qreal t = v.toReal();
                  const qreal s = start_scale + (end_scale - start_scale) * t;
                  QTransform  tr;
                  tr.scale(s, s);
                  this->setTransform(tr);
                  const QPointF c = start_center + (end_center - start_center) * t;
                  this->centerOn(c);
                });

  // the grid is suppressed while the fit animates; restore it at the end
  this->connect(this->fit_anim,
                &QVariantAnimation::finished,
                [this]()
                {
                  this->resetCachedContent();
                  this->viewport()->update();
                });

  this->fit_anim->start();
}

void GraphViewer::zoom_to_content()
{
  QRectF bbox = this->get_bounding_box();
  if (bbox.isEmpty())
    return;

  // a fixed screen-space margin keeps content comfortably framed without
  // zooming out proportionally to the graph's spread
  const float margin = 60.f;
  bbox.adjust(-margin, -margin, margin, margin);

  this->animate_fit(bbox);
}

void GraphViewer::zoom_to_selection()
{
  QRectF bbox;
  for (QGraphicsItem *item : this->scene()->selectedItems())
    if (!this->is_item_static(item))
      bbox = bbox.united(item->sceneBoundingRect());

  // nothing selected -> behave like fit-content
  if (bbox.isEmpty())
  {
    this->zoom_to_content();
    return;
  }

  const float margin = 80.f;
  bbox.adjust(-margin, -margin, margin, margin);
  this->animate_fit(bbox);
}

} // namespace gngui
