/* Copyright (c) 2024 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */
#include <algorithm>

#include <QFontMetrics>

#include "gnodegui/graphics_node_geometry.hpp"
#include "gnodegui/logger.hpp"
#include "gnodegui/style.hpp"

namespace gngui
{

GraphicsNodeGeometry::GraphicsNodeGeometry(NodeProxy         *p_node_proxy,
                                           QSizeF             widget_size,
                                           const PortDisplay &port_display)
    : p_node_proxy(p_node_proxy), display(port_display)
{
  if (!p_node_proxy)
  {
    Logger::log()->error(
        "GraphicsNodeGeometry::GraphicsNodeGeometry: p_node_proxy is nullptr");
    return;
  }

  // base increment
  QFont        font;
  QFontMetrics fm(font);

  // in dependency order: widths -> caption -> header -> ports -> widget -> body
  this->compute_base_metrics(fm);
  this->compute_node_width(widget_size);
  this->compute_caption(fm);
  this->compute_comment_height(fm, this->p_node_proxy->get_comment());
  this->compute_full_dimensions(widget_size);
  this->compute_header();
  this->compute_ports();
  this->compute_widget_position();
  this->compute_body(widget_size);
}

//

void GraphicsNodeGeometry::compute_base_metrics(QFontMetrics &fm)
{
  this->line_height = GN_STYLE->node.vertical_stretching * fm.height();
  this->margin = 2.f * GN_STYLE->node.port_radius;
  this->header_gap = GN_STYLE->node.header_height_scale * fm.height();
}

void GraphicsNodeGeometry::compute_body(const QSizeF & /*widget_size*/)
{
  // the body starts at the top of the item; the caption lives inside the
  // header strip (caption strip), the comment hangs below the body
  float body_top = 0.f;
  float body_bottom = this->ports_end_y + GN_STYLE->node.padding;

  if (this->has_widget)
    body_bottom = std::max(body_bottom, this->widget_bottom_y);

  // the build progress strip claims its own band at the foot of the body, so
  // the node visibly grows while it is computing and shrinks back afterwards
  if (this->display.computing)
  {
    const float pad = GN_STYLE->node.padding;
    const float bar_h = GN_STYLE->node.compute_bar_height;

    body_bottom += GN_STYLE->node.compute_bar_gap;

    this->compute_bar_rect = QRectF(this->margin + pad,
                                    body_bottom,
                                    this->node_width - 2.f * pad,
                                    bar_h);

    body_bottom += bar_h + GN_STYLE->node.compute_bar_gap;
  }

  this->body_rect =
      QRectF(this->margin, body_top, this->node_width, body_bottom - body_top);

  this->full_height = int(body_bottom + this->comment_height);

  this->comment_rect = QRectF(this->margin,
                              body_bottom,
                              this->node_width,
                              this->comment_height);
}

void GraphicsNodeGeometry::compute_caption(const QFontMetrics &fm)
{
  const QString caption = QString::fromStdString(this->p_node_proxy->get_caption());

  this->caption_size = fm.size(Qt::TextSingleLine, caption);

  // long captions elide instead of growing the node forever; leave room
  // for the accent index mark and its padding on the strip's left
  const float strip_reserved = GN_STYLE->node.caption_index_size +
                               4.f * GN_STYLE->node.padding + 4.f;
  const int max_text_width = int(GN_STYLE->node.max_width - strip_reserved);

  this->caption_display = (this->caption_size.width() > max_text_width)
                              ? fm.elidedText(caption, Qt::ElideRight, max_text_width)
                              : caption;
}

void GraphicsNodeGeometry::compute_comment_height(const QFontMetrics &fm,
                                                  const std::string  &comment)
{
  // compute wrapped comment text height and store it
  if (comment.empty())
  {
    this->comment_height = 0.f;
    return;
  }

  const int max_width = int(this->node_width - 2.f * GN_STYLE->node.padding);

  QRect rect = fm.boundingRect(0,
                               0,
                               max_width,
                               10000,
                               Qt::TextWordWrap,
                               QString::fromStdString(comment));

  this->comment_height = rect.height();
}

void GraphicsNodeGeometry::compute_full_dimensions(const QSizeF &widget_size)
{
  // node width: at least the style width, at most max_width; wide widgets
  // can still push beyond it. reserve room for the caption strip's accent
  // index mark so the title is never cramped against it.
  const float strip_reserved = GN_STYLE->node.caption_index_size +
                               4.f * GN_STYLE->node.padding + 4.f;
  float min_width_caption =
      std::min(float(this->caption_size.width()) + strip_reserved,
               GN_STYLE->node.max_width);

  this->node_width = std::max(std::max(GN_STYLE->node.width, min_width_caption),
                              float(widget_size.width() +
                                    2.f * GN_STYLE->node.padding_widget_width));

  this->full_width = int(this->node_width + 2.f * this->margin);
}

void GraphicsNodeGeometry::compute_header()
{
  // one beveled caption strip (mirrors the properties-panel Section header):
  // a small accent index mark on the left, then the title.
  const float strip_h = GN_STYLE->node.caption_strip_height;
  const float pad = GN_STYLE->node.padding;
  const float idx = GN_STYLE->node.caption_index_size;

  this->header_rect = QRectF(this->margin, 0.f, this->node_width, strip_h);

  // accent index mark: a small square, vertically centred in the strip
  this->caption_index_rect = QRectF(this->margin + pad + 2.f,
                                    0.5f * (strip_h - idx),
                                    idx,
                                    idx);

  // title text sits after the index mark, filling the rest of the strip
  const float text_x = this->caption_index_rect.right() + pad + 2.f;
  this->caption_rect = QRectF(text_x,
                              0.f,
                              this->margin + this->node_width - pad - text_x,
                              strip_h);
}

void GraphicsNodeGeometry::compute_node_width(const QSizeF &widget_size)
{
  float min_from_widget = widget_size.width() + 2.f * GN_STYLE->node.padding_widget_width;
  this->node_width = std::max(GN_STYLE->node.width, (float)min_from_widget);

  this->has_widget = widget_size.height() > 0;
  this->widget_height = float(widget_size.height());
  this->widget_bottom_y = 0.f; // recomputed in compute_widget_position
}

bool GraphicsNodeGeometry::is_port_visible(int port_index) const
{
  if (port_index < 0 || port_index >= (int)this->display.visible.size())
    return true; // no per-port state recorded yet: everything shows
  return this->display.visible[port_index];
}

void GraphicsNodeGeometry::compute_ports()
{
  const float top = this->header_rect.bottom() + GN_STYLE->node.padding;
  const float diameter = 2.f * GN_STYLE->node.port_radius;
  const float label_x = this->margin + 2.f * GN_STYLE->node.padding;
  const float label_w = this->node_width - 4.f * GN_STYLE->node.padding;
  const float hit = GN_STYLE->node.port_hit_margin;
  const bool  labels = this->display.show_labels;

  // With labels on, every port owns a full text row, so ins and outs stack in
  // one sequence (ins first, then outs). With labels off there is nothing to
  // read, so the two sides pack independently into a compact two-column
  // layout and the node gets markedly shorter.
  const float row = labels ? this->line_height
                           : diameter + GN_STYLE->node.port_compact_gap;

  float y_seq = top; // labelled layout: one shared column of rows
  float y_in = top;  // compact layout: left column
  float y_out = top; // compact layout: right column

  for (int i = 0; i < this->p_node_proxy->get_nports(); i++)
  {
    // Hidden ports still occupy a slot in every vector: link endpoints and
    // hover tests address ports by index, so the vectors must stay aligned
    // with the proxy's port list. A null rect means "nothing to draw or hit".
    if (!this->is_port_visible(i))
    {
      this->port_label_rects.emplace_back();
      this->port_rects.emplace_back();
      this->port_hit_rects.emplace_back();
      continue;
    }

    const bool is_in = this->p_node_proxy->get_port_type(i) == PortType::IN;

    float y = labels ? y_seq : (is_in ? y_in : y_out);

    this->port_label_rects.emplace_back(
        labels ? QRectF(label_x, y, label_w, this->line_height) : QRectF());

    const float cy = y + 0.5f * row - GN_STYLE->node.port_radius;
    const float cx = is_in ? this->margin - GN_STYLE->node.port_radius
                           : this->margin + this->node_width -
                                 GN_STYLE->node.port_radius;

    this->port_rects.emplace_back(QRectF(cx, cy, diameter, diameter));
    this->port_hit_rects.emplace_back(
        QRectF(cx - hit, cy - hit, diameter + 2.f * hit, diameter + 2.f * hit));

    if (labels)
      y_seq += row;
    else if (is_in)
      y_in += row;
    else
      y_out += row;
  }

  // never collapse the body completely: a node with every port hidden still
  // needs a sliver between the caption strip and whatever sits below
  this->ports_end_y = std::max({y_seq, y_in, y_out, top});
}

void GraphicsNodeGeometry::compute_widget_position()
{
  this->widget_pos = QPointF(this->margin + GN_STYLE->node.padding_widget_width,
                             this->ports_end_y + GN_STYLE->node.padding_widget_height);

  if (this->has_widget)
    this->widget_bottom_y = this->widget_pos.y() + this->widget_height +
                            GN_STYLE->node.padding_widget_height;
}

} // namespace gngui
