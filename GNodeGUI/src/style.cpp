/* Copyright (c) 2024 Otto Link. Distributed under the terms of the GNU General
 * Public License. The full license is in the file LICENSE, distributed with
 * this software. */

#include "gnodegui/style.hpp"

#include <vector>

namespace gngui
{

// Initialize the static member
std::shared_ptr<Style> Style::instance = nullptr;

std::shared_ptr<Style> &Style::get_style()
{
  if (!instance)
    instance = std::make_shared<Style>();
  return instance;
}

QColor get_color_from_category(const std::string &category)
{
  auto &color_map = GN_STYLE->node.color_category;

  if (color_map.contains(category))
    return color_map.at(category);

  // unknown categories cycle through the group accent list in order of
  // first appearance
  static const std::vector<QColor> cycle = {QColor("#cfa143"),
                                            QColor("#3aa899"),
                                            QColor("#7d9cc0"),
                                            QColor("#c06478"),
                                            QColor("#a08bb8"),
                                            QColor("#9a9a9a")};

  static size_t cycle_index = 0;

  QColor color = cycle[cycle_index % cycle.size()];
  cycle_index++;

  color_map[category] = color;
  return color;
}

QColor get_color_from_data_type(const std::string &data_type)
{
  if (GN_STYLE->node.color_port_data.contains(data_type))
    return GN_STYLE->node.color_port_data.at(data_type);
  else
    return GN_STYLE->node.color_port_data_default;
}

} // namespace gngui
