/* Copyright (c) 2024 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */

/**
 * @file style.hpp
 * @author Otto Link (otto.link.bv@gmail.com)
 * @brief
 * @copyright Copyright (c) 2024 Otto Link. Distributed under the terms of the
 * GNU General Public License. See the file LICENSE for the full license.
 */
#pragma once
#include <map>

#include <QColor>
#include <QPoint>

#define GN_STYLE gngui::Style::get_style()

namespace gngui
{

class Style
{
public:
  Style() = default;

  static std::shared_ptr<Style> &get_style();

  // Tokens sourced from design-spec/reference-tokens.md (Hesiod industrial
  // design language). All grays are neutral (R = G = B), radii stay <= 2,
  // selection is ALWAYS the #e08a2e border and never a fill, fills that
  // mean something are always an accent colour, and only text encodes state.

  struct Viewer
  {
    QColor color_bg = QColor("#2b2b2b");            // window/page surface
    QColor color_toolbar = QColor("#c9c9c9");       // icon ink
    QColor color_toolbar_bg = QColor("#262626");    // bar surface
    QColor color_toolbar_border = QColor("#1a1a1a"); // bar hairline

    // subtle canvas grid, like the pad grids in the properties panel
    bool   add_grid = true;
    float  grid_step = 26.f;          // scene units between minor dots
    int    grid_major_every = 4;      // every Nth dot is a brighter major
    QColor color_grid = QColor("#3a3a3a");
    float  grid_minor_alpha = 0.35f;
    float  grid_major_alpha = 0.75f;

    bool   add_toolbar = true;
    QPoint toolbar_window_pos = QPoint(10, 40);
    float  toolbar_width = 32.f;
    bool   add_viewport_icon = true;
    bool   add_new_icon = true;
    bool   add_import_icon = true;
    bool   add_load_save_icons = true;
    bool   add_group = true;

    bool disable_during_update = true;
  } viewer;

  struct Node
  {
    float width = 132.f;
    float max_width = 232.f; // captions elide beyond this width
    float padding = 6.f;
    float padding_widget_width = 4.f;
    float padding_widget_height = 6.f;
    float rounding_radius = 2.f; // square corners, radius <= 2
    float port_radius = 5.f;     // square ports, 10x10
    float port_radius_not_selectable = 4.f;
    float port_hit_margin = 4.f;   // invisible hover-target growth all around
    float port_compact_gap = 5.f;  // row gap when the port labels are hidden
    float vertical_stretching = 1.3f;
    float header_height_scale = 1.4f;
    float caption_strip_height = 34.f; // one beveled caption strip (Section-style)
    float caption_index_size = 8.f;    // small accent index mark in the strip

    bool reload_button = true;
    bool settings_button = true;

    // --- Alignment snapping.
    // In a large graph almost every position lines up with *something*, so the
    // candidate set is deliberately narrow: a node only snaps to neighbours
    // that are on screen and close by. Widen snap_search_radius for stickier
    // snapping, or set snap_enabled = false to turn it off entirely (Alt
    // always disables it for the duration of a drag).
    bool  snap_enabled = true;
    bool  snap_viewport_only = true;  // ignore nodes scrolled off-screen
    float snap_search_radius = 260.f; // max gap to a candidate node
    float snap_threshold = 6.f;       // edge/centre alignment catch distance
    float snap_pin_threshold = 8.f;   // "straighten the wire" catch distance

    // surfaces
    QColor color_bg = QColor("#2e2e2e");            // node body (raised off canvas)
    QColor color_caption_strip = QColor("#333333"); // caption strip (Section header)
    QColor color_bg_light = QColor("#383838");      // raised strip hover
    QColor color_bevel_top = QColor("#3d3d3d");     // 1px light top bevel
    QColor color_bevel_bottom = QColor("#232323");  // 1px dark bottom bevel
    QColor color_border = QColor("#1a1a1a");
    QColor color_border_hovered = QColor("#5a5a5a");

    // ink
    QColor color_caption = QColor("#d0d0d0");    // node titles
    QColor color_port_label = QColor("#9a9a9a"); // secondary ink
    QColor color_comment = QColor("#9a9a9a");    // secondary ink
    QColor color_icon = QColor("#c9c9c9");

    // state: border only, never a fill
    QColor color_selected = QColor("#e08a2e");
    QColor color_pinned = QColor("#e08a2e");

    QColor color_port_hovered = QColor("#e0e0e0");
    QColor color_port_selected = QColor("#e08a2e");

    float pen_width = 1.f;
    float pen_width_hovered = 1.5f;
    float pen_width_selected = 1.5f;

    // port fills are the data-type accent, always
    QColor color_port_data_default = QColor("#9a9a9a");
    QColor color_port_not_selectable = QColor("#606060");

    // --- Compute feedback.
    // While a node builds, a thin indeterminate bar runs across the bottom of
    // the body (the node grows by exactly its height + gap, and shrinks back
    // when the build finishes). The last build duration then sits small and
    // right-aligned in the caption strip.
    float  compute_bar_height = 4.f;
    float  compute_bar_gap = 5.f;
    float  compute_bar_sweep = 0.35f; // lit fraction of the track
    QColor color_compute_track = QColor("#1f1f1f");
    QColor color_compute_bar = QColor("#e08a2e"); // chrome accent
    bool   show_compute_time = true;
    QColor color_compute_time = QColor("#808080");

    // error / warning badge
    QColor color_badge_error = QColor("#d03030");
    QColor color_badge_warning = QColor("#cfa143");
    QColor color_badge_ink = QColor("#1f1f1f");

    std::map<std::string, QColor> color_port_data = {{"float", QColor("#7d9cc0")},
                                                     {"image", QColor("#3aa899")},
                                                     {"int", QColor("#cfa143")},
                                                     {"mask", QColor("#a08bb8")}};

    // explicit overrides; unknown categories cycle through the accent list
    // (see get_color_from_category)
    std::map<std::string, QColor> color_category = {};
  } node;

  struct Link
  {
    float  pen_width = 2.f;          // raised base contrast
    float  pen_width_active = 2.6f;  // an endpoint node is selected / hovered
    float  pen_width_hovered = 3.f;
    float  pen_width_selected = 2.6f;
    float  port_tip_radius = 2.5f;
    float  curvature = 0.5f;   // cubic tension
    float  min_tension = 24.f; // minimum horizontal control offset
    QColor color_default = QColor("#9a9a9a");
    QColor color_selected = QColor("#e08a2e"); // border colour, never a fill
  } link;

  struct Group
  {
    float default_width = 256.f;
    float default_height = 256.f;
    float pen_width = 1.f;
    float pen_width_hovered = 1.5f;
    float pen_width_selected = 1.5f;
    float rounding_radius = 2.f;
    float header_height = 34.f; // beveled section-style header strip

    QColor color = QColor("#9a9a9a");
    QColor color_body = QColor("#2b2b2b");   // section body, drawn low-opacity
    float  body_alpha = 0.55f;               // nodes inside stay readable
    QColor color_header = QColor("#333333");  // beveled header strip
    float  header_alpha = 0.92f;
    float  background_fill_alpha = 0.06f;
    QColor color_selected = QColor("#e08a2e");

    bool bold_caption = true;

    std::map<std::string, QColor> color_map = {{"Erosion", QColor("#cfa143")},
                                               {"Downcutting", QColor("#3aa899")},
                                               {"Scale", QColor("#7d9cc0")},
                                               {"Flow", QColor("#c06478")},
                                               {"Selective", QColor("#a08bb8")},
                                               {"Other", QColor("#9a9a9a")},
                                               {"Chrome", QColor("#e08a2e")}};
  } group;

  struct Comment
  {
    float rounding_radius = 2.f;
    float width = 256.f;

    // a solid panel so the comment reads as an object, not floating text
    QColor color_text = QColor("#9a9a9a");
    QColor color_bg = QColor("#262626");
    QColor color_border = QColor("#1a1a1a");
    QColor color_bevel_top = QColor("#3d3d3d");
  } comment;

private:
  // Disable copy constructor
  Style(const Style &) = delete;

  // Disable assignment operator
  Style &operator=(const Style &) = delete;

  // Static member to hold the singleton instance
  static std::shared_ptr<Style> instance;
};

QColor get_color_from_category(const std::string &category);
QColor get_color_from_data_type(const std::string &data_type);

} // namespace gngui
