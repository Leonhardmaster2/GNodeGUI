/* Copyright (c) 2024 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <chrono>
#include <functional>
#include <memory>

#include <QEvent>
#include <QGraphicsRectItem>
#include <QMouseEvent>
#include <QPointer>
#include <QWidget>

#include "nlohmann/json.hpp"

#include "gnodegui/graphics_link.hpp"
#include "gnodegui/graphics_node_geometry.hpp"
#include "gnodegui/logger.hpp"
#include "gnodegui/node_proxy.hpp"

namespace gngui
{

class GraphicsLink; // forward decl

class GraphicsNode : public QGraphicsRectItem
{
public:
  // error / warning state, drawn as a badge on the node; only the badge
  // and text encode state, never the node fill
  // NB. the enumerators are prefixed because <wingdi.h> defines ERROR as a
  // macro (and X11 defines None), so the bare names do not survive a
  // translation unit that pulls in the platform headers.
  enum class NodeBadge
  {
    BADGE_NONE,
    BADGE_WARNING,
    BADGE_ERROR,
  };

  GraphicsNode(QPointer<NodeProxy> p_proxy, QGraphicsItem *parent = nullptr);
  ~GraphicsNode();

  // --- Serializzation

  void           json_from(const nlohmann::json &json);
  nlohmann::json json_to() const;

  // --- Getters

  std::string                 get_caption() const;
  std::string                 get_category() const;
  std::vector<std::string>    get_category_splitted(char delimiter = '/') const;
  std::string                 get_data_type(int port_index) const;
  const GraphicsNodeGeometry &get_geometry() const;
  std::string                 get_id() const;
  std::string                 get_main_category() const;
  int                         get_nports() const;
  std::string                 get_port_caption(int port_index) const;
  std::string                 get_port_id(int port_index) const;
  int                         get_port_index(const std::string &id) const;
  PortType                    get_port_type(int port_index) const;
  const NodeProxy            *get_proxy_ref() const;
  bool                        is_hovered() const { return this->is_node_hovered; }
  bool                        is_port_available(int port_index);

  // --- Setters

  void set_is_node_pinned(bool new_state);
  void set_is_port_connected(int port_index, GraphicsLink *p_link);
  void set_badge(NodeBadge badge);
  void set_p_proxy(QPointer<NodeProxy> new_p_proxy);

  // --- Per-node display options.
  // Hiding a port removes its row entirely; hiding the labels repacks the
  // ports into two compact columns and shrinks the node. A port that carries
  // a link cannot be hidden - set_port_visible(false) is a no-op for it, so
  // callers can offer the toggle unconditionally and let it refuse.
  bool is_port_connected(int port_index) const;
  bool is_port_visible(int port_index) const;
  void set_port_visible(int port_index, bool state);
  void set_all_ports_visible(bool state);
  bool get_show_port_labels() const { return this->show_port_labels; }
  void set_show_port_labels(bool state);
  bool get_is_widget_visible() const { return this->is_widget_visible; }

  // the embedded body widget, so the host app can drive it from a menu
  QWidget *get_widget() const;

  void set_widget(QWidget *new_widget, QSize widget_size = QSize());
  void set_widget_visibility(bool is_visible);

  // --- UI

  void update_geometry();

  // --- Alignment snapping (snap edges/centres to nearby nodes while
  //     dragging). The active guide segments are shared so the viewer can
  //     draw them; only one node is ever dragged at a time.
  struct SnapGuide
  {
    QLineF line;      // scene-space guide segment
    bool   is_center; // centre alignment reads slightly brighter
  };
  static const std::vector<SnapGuide> &active_snap_guides();
  static void                          clear_snap_guides();

  // --- Build feedback
  bool is_computing() const { return this->is_node_computing; }

  // last build duration in milliseconds, negative when the node has not been
  // built yet in this session
  double get_compute_ms() const { return this->compute_ms; }

  // Phase of the indeterminate progress sweep, 0..1. Driven by the viewer so
  // that one timer animates every building node in step, instead of each
  // node owning its own (GraphicsNode is not a QObject).
  static void  set_compute_phase(float phase);
  static float get_compute_phase();

  // --- "slots" equivalent
  void on_compute_finished();
  void on_compute_started();

  // --- Callbacks - "signals" equivalent
  std::function<void(GraphicsNode *from, int port_index, QPointF scene_pos)>
      connection_dropped;
  std::function<
      void(GraphicsNode *from, int port_from_index, GraphicsNode *to, int port_to_index)>
                                                                connection_finished;
  std::function<void(GraphicsNode *from, int port_index)>       connection_started;
  std::function<void(GraphicsNode *node)>                       alt_drag_started;
  // fired continuously while a single node is dragged, so the viewer can
  // highlight the link it would be spliced into
  std::function<void(GraphicsNode *node)>                       node_drag_moved;
  // fired when a node drag ends, so the viewer can splice the node into a
  // link it was dropped on
  std::function<void(GraphicsNode *node)>                       node_drag_finished;
  std::function<void(const std::string &id)>                    selected;
  std::function<void(const std::string &id)>                    deselected;
  std::function<void(const std::string &id, QPointF scene_pos)> right_clicked;

protected:
  // --- Qt methods override

  void     hoverEnterEvent(QGraphicsSceneHoverEvent *event) override;
  void     hoverLeaveEvent(QGraphicsSceneHoverEvent *event) override;
  void     hoverMoveEvent(QGraphicsSceneHoverEvent *event) override;
  QVariant itemChange(GraphicsItemChange change, const QVariant &value) override;
  void     mouseMoveEvent(QGraphicsSceneMouseEvent *event) override;
  void     mousePressEvent(QGraphicsSceneMouseEvent *event) override;
  void     mouseReleaseEvent(QGraphicsSceneMouseEvent *event) override;
  bool     sceneEventFilter(QGraphicsItem *watched, QEvent *event) override;

  virtual void paint(QPainter                       *painter,
                     const QStyleOptionGraphicsItem *option,
                     QWidget                        *widget) override;

private:
  QSizeF get_widget_size() const;

  // --- Hover state

  int     get_hovered_port_index() const;
  QPointF snapped_position(const QPointF &proposed); // alignment snapping
  bool    update_is_port_hovered(QPointF scene_pos);
  void    update_links();
  void redraw_links(); // repaint (not reroute) connected links on hover/select
  void reset_is_port_hovered();

  // --- Members

  QPointer<NodeProxy>         p_proxy;
  GraphicsNodeGeometry        geometry;
  std::string                 current_comment;
  QSizeF                      current_widget_size;
  bool                        is_node_dragged = false;
  // group drag: this pressed node is the anchor, the others follow rigidly
  // by their captured offsets so snapping moves the whole selection
  std::vector<std::pair<GraphicsNode *, QPointF>> group_followers;
  bool                        is_node_hovered = false;
  bool                        is_node_pinned = false;
  std::vector<bool>           is_port_hovered;
  std::vector<GraphicsLink *> connected_link_ref; // owned by GraphViewer
  bool                        is_node_computing = false;
  std::chrono::steady_clock::time_point compute_start;
  double                      compute_ms = -1.0;
  NodeBadge                   badge = NodeBadge::BADGE_NONE;
  bool                        is_widget_visible = true;
  // per-port visibility, sized lazily to the proxy's port count
  std::vector<bool>           port_visible;
  bool                        show_port_labels = true;
  bool                        has_connection_started = false;
  int                         port_index_from;
  std::string                 data_type_connecting = "";
  QGraphicsProxyWidget       *proxy_widget = nullptr; // owned by this
};

// --- helper

bool is_valid(GraphicsNode *node);
bool is_valid(GraphicsLink *link);

} // namespace gngui
