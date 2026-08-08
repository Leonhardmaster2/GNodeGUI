/* Copyright (c) 2024 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#pragma once
#include <vector>

#include <QRectF>
#include <QSizeF>
#include <QString>

#include "gnodegui/node_proxy.hpp"

namespace gngui
{

/**
 * The `GraphicsNodeGeometry` class provides the geometry specifications for
 * node layout, such as caption positioning, widget placement, and dimensions
 * for key elements like ports and settings. It allows customization of node
 * dimensions and facilitates the layout process for graphical nodes.
 */
class GraphicsNodeGeometry
{
public:
  // Per-node display options that change the layout, not just the paint:
  // hidden ports take no row, and with the labels off the ports need no row
  // of their own at all, so they pack into two compact columns and the node
  // gets shorter.
  struct PortDisplay
  {
    std::vector<bool> visible;     // per port index; empty means "all visible"
    bool              show_labels = true;
    bool              computing = false; // reserves the progress-bar strip
  };

  GraphicsNodeGeometry() = default;
  GraphicsNodeGeometry(NodeProxy         *p_node_proxy,
                       QSizeF             widget_size = QSizeF(0.f, 0.f),
                       const PortDisplay &port_display = PortDisplay());

  bool is_port_visible(int port_index) const;

  QSizeF  caption_size;
  QRectF  caption_rect;      // text area inside the caption strip
  QRectF  caption_index_rect; // small accent index mark on the strip's left
  QPointF widget_pos;
  QRectF  body_rect;
  QRectF  header_rect;       // the beveled caption strip
  QRectF  comment_rect;
  QRectF  compute_bar_rect; // null unless the node is building
  QString caption_display; // elided caption, ready to draw
  int     full_width;
  int     full_height;

  std::vector<QRectF> port_label_rects;
  std::vector<QRectF> port_rects;      // drawn port squares
  std::vector<QRectF> port_hit_rects;  // enlarged invisible hover targets

private:
  void compute_base_metrics(QFontMetrics &fm);

  void compute_body(const QSizeF &widget_size);
  void compute_caption(const QFontMetrics &fm);
  void compute_comment_height(const QFontMetrics &fm, const std::string &comment);
  void compute_full_dimensions(const QSizeF &widget_size);
  void compute_header();
  void compute_node_width(const QSizeF &widget_size);
  void compute_ports();
  void compute_widget_position();

  NodeProxy *p_node_proxy; // Pointer to the associated node proxy

  float line_height;
  float margin;
  float header_gap;
  float node_width;
  float comment_height;

  bool  has_widget = false;
  float widget_height = 0.f;
  float widget_bottom_y = 0.f;

  PortDisplay display;

  float ports_end_y;
};

} // namespace gngui
