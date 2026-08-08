/* Copyright (c) 2024 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <functional>
#include <set>

#include <QGraphicsItem>
#include <QGraphicsView>
#include <QJsonObject>
#include <QVariantAnimation>

#include "nlohmann/json.hpp"

#include "gnodegui/graphics_link.hpp"
#include "gnodegui/graphics_node.hpp"
#include "gnodegui/node_proxy.hpp"

namespace gngui
{

class GraphViewer : public QGraphicsView
{
  Q_OBJECT

public:
  explicit GraphViewer(std::string id = "graph", QWidget *parent = nullptr);

  // --- Serializzation

  void           json_from(nlohmann::json json, bool clear_existing_content = true);
  nlohmann::json json_to() const;

  // --- Add

  void        add_item(QGraphicsItem *item, QPointF scene_pos = QPointF(0.f, 0.f));
  void        add_link(const std::string &id_out,
                       const std::string &port_id_out,
                       const std::string &to_in,
                       const std::string &port_id_in);
  std::string add_node(NodeProxy         *p_node_proxy,
                       QPointF            scene_pos,
                       const std::string &node_id = "");
  void add_static_item(QGraphicsItem *item, QPoint window_pos, float z_value = 0.f);

  // --- Remove

  void clear();
  void remove_link(const std::string &node_out_id,
                   int                port_out,
                   const std::string &node_in_id,
                   int                port_in,
                   bool               link_will_be_replaced = false);
  void remove_node(const std::string &node_id);

  // --- Editing

  void                     deselect_all();
  std::vector<std::string> get_selected_node_ids(
      std::vector<QPointF> *p_scene_pos_list = nullptr);
  void select_all();
  void set_node_as_selected(const std::string &node_id);
  void unpin_nodes();

  // --- UI

  void add_toolbar(QPoint window_pos);
  bool execute_new_node_context_menu();
  void toggle_link_type();
  void zoom_to_content();
  void zoom_to_selection();
  void animate_fit(const QRectF &target_rect);

  // --- Getters

  QRectF                      get_bounding_box() const;
  QPointF                     get_center() const;
  GraphicsNode               *get_graphics_node_by_id(const std::string &node_id);
  std::string                 get_id() const;
  std::vector<GraphicsLink *> get_links() const;
  QPointF                     get_mouse_scene_pos() const;

  // --- Setters

  void set_enabled(bool state);
  void set_id(const std::string &new_id) { this->id = new_id; }
  void set_node_inventory(const std::map<std::string, std::string> &new_node_inventory);

  // --- Export

  // useful for debugging graph actual state, after export: to convert, command line: dot
  // export.dot -Tsvg > output.svg
  void export_to_graphviz(const std::string &fname = "export.dot");
  void save_screenshot(const std::string &fname = "screenshot.png");

public Q_SLOTS:

  // --- Qt slots

  void on_compute_finished(const std::string &node_id);
  void on_compute_started(const std::string &node_id);
  void on_node_reload_request(const std::string &node_id);
  void on_node_settings_request(const std::string &node_id);
  void on_node_right_clicked(const std::string &node_id, QPointF scene_pos);
  void on_update_finished();
  void on_update_started();

Q_SIGNALS:

  // --- Link signals

  void connection_deleted(const std::string &id_out,
                          const std::string &port_id_out,
                          const std::string &to_in,
                          const std::string &port_id_in,
                          bool               link_will_be_replaced);
  void connection_dropped(const std::string &node_id,
                          const std::string &port_id,
                          QPointF            scene_pos);
  void connection_finished(const std::string &id_out,
                           const std::string &port_id_out,
                           const std::string &to_in,
                           const std::string &port_id_in);
  void connection_started(const std::string &id_from, const std::string &port_id_from);

  // --- Graph signals

  void graph_automatic_node_layout_request();
  void graph_clear_request();
  void graph_import_request();
  void graph_load_request();
  void graph_new_request();
  void graph_reload_request();
  void graph_save_as_request();
  void graph_save_request();
  void graph_settings_request();

  // --- Node signals

  void new_graphics_node_request(const std::string &node_id, QPointF scene_pos);
  void new_node_request(const std::string &type, QPointF scene_pos);
  void node_deleted(const std::string &node_id);
  void node_deselected(const std::string &node_id);
  void node_reload_request(const std::string &node_id);
  void node_selected(const std::string &node_id);
  void node_settings_request(const std::string &node_id);
  void node_right_clicked(const std::string &node_id, QPointF scene_pos);
  void node_type_dropped(const std::string &node_type, QPointF scene_pos);
  void nodes_copy_request(const std::vector<std::string> &id_list,
                          const std::vector<QPointF>     &scene_pos_list);
  void nodes_duplicate_request(const std::vector<std::string> &id_list,
                               const std::vector<QPointF>     &scene_pos_list);
  void nodes_paste_request();

  // --- Global signals

  void quit_request();
  void selection_has_changed();
  void viewport_request();
  void rubber_band_selection_started();
  void rubber_band_selection_finished();

protected:
  // --- Qt events

  void contextMenuEvent(QContextMenuEvent *event) override;
  void delete_selected_items();
  void drawBackground(QPainter *painter, const QRectF &rect) override;
  void drawForeground(QPainter *painter, const QRectF &rect) override;
  void keyPressEvent(QKeyEvent *event) override;
  void keyReleaseEvent(QKeyEvent *event) override;
  void mouseMoveEvent(QMouseEvent *event) override;
  void mousePressEvent(QMouseEvent *event) override;
  void mouseReleaseEvent(QMouseEvent *event) override;
  void resizeEvent(QResizeEvent *event) override;
  void wheelEvent(QWheelEvent *event) override;

  void dragEnterEvent(QDragEnterEvent *event) override;
  void dragMoveEvent(QDragMoveEvent *event) override;
  void dropEvent(QDropEvent *event) override;

private Q_SLOTS:
  void on_connection_dropped(GraphicsNode *from, int port_index, QPointF scene_pos);

  // reordered: 'from' is 'output' and 'to' is 'input'
  void on_connection_finished(GraphicsNode *from_node,
                              int           port_from_index,
                              GraphicsNode *to_node,
                              int           port_to_index);

  void on_connection_started(GraphicsNode *from_node, int port_index);

  // alt-drag a node out of its wire chain, reconnecting the neighbours
  void on_node_alt_drag(GraphicsNode *node);

  // drop a node onto a link to splice it inline on that wire
  void on_node_dropped_on_link(GraphicsNode *node);

  // live highlight of the link a dragged node would be spliced into
  void          on_node_drag_moved(GraphicsNode *node);
  GraphicsLink *find_splice_target(GraphicsNode *node);
  void          set_splice_highlight(GraphicsLink *link);

private:
  GraphicsLink *create_graphics_link(GraphicsNode *from,
                                     int           port_from_index,
                                     GraphicsNode *to,
                                     int           port_to_index);

  void delete_graphics_link(GraphicsLink *, bool link_will_be_replaced = false);
  void delete_graphics_node(GraphicsNode *p_node);
  bool is_item_static(QGraphicsItem *item) const;

  // --- Members

  std::string id;

  std::vector<QGraphicsItem *> static_items; // owned by this
  std::vector<QPoint>          static_items_positions;

  // toolbar link-type toggle, kept so its active state can track the mode
  class AbstractIcon *link_type_icon = nullptr;

  // all nodes available store as a map of (node type, node category)
  std::map<std::string, std::string> node_inventory;

  GraphicsLink *temp_link = nullptr;   // Temporary link
  GraphicsNode *source_node = nullptr; // Source node for the connection
  GraphicsLink *splice_highlight = nullptr; // link lit up during a node drag
  LinkType      current_link_type = LinkType::CUBIC;

  // ctrl-drag a wire: the original in-endpoint is restored or spliced
  // through the node the wire is dropped onto
  bool          reroute_pending = false;
  GraphicsNode *reroute_in_node = nullptr;
  int           reroute_in_port = -1;
  int           reroute_out_port = -1;

  // --- Navigation

  // manual panning (middle-drag, or space + left-drag): remembers the last
  // cursor position so the view can be scrolled by the delta
  bool   is_panning = false;
  QPoint pan_last_pos;
  bool   space_held = false;

  // additive rubber-band selection: nodes selected before the band started
  // are kept when Shift is down
  std::vector<QGraphicsItem *> preband_selection;

  // a band gesture is in flight. Tracked separately from preband_selection,
  // which is only filled for Shift-drags: hosts pause their selection
  // handling between the started/finished signals, so a gesture that emits
  // "started" must always emit "finished", Shift or not.
  bool rubber_band_active = false;

  // smooth zoom-to-rect animation (fit content / zoom to selection)
  QVariantAnimation *fit_anim = nullptr;

  // One timer drives the indeterminate build bars of every computing node.
  // GraphicsNode is not a QObject, so it cannot own a timer itself, and a
  // timer per node would be wasteful anyway.
  class QTimer                  *compute_timer = nullptr;
  std::set<class GraphicsNode *> computing_nodes;

  void update_compute_animation();

  void  set_zoom_clamped(qreal factor, QPointF anchor_scene_pos);
  qreal current_zoom() const;
  void  start_pan(QPoint pos);
  void  do_pan(QPoint pos);
  void  end_pan();
};

} // namespace gngui
