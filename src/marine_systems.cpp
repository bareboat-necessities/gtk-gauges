#include "marine_gauges.hpp"
#include "marine_drawing.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

namespace gtk_gauges {
namespace {

using namespace drawing;

std::string watts(std::optional<double> reading) {
  return reading ? number(*reading) + " W" : "— W";
}

void power_node(const Context& cr, const MarineTheme& style, Point at, const std::string& title,
                const std::string& reading, const Gdk::RGBA& accent,
                const std::string& detail = {}) {
  rounded_rect(cr, at.x - 42.0, at.y - 31.0, 84.0, 62.0, 6.0);
  color(cr, accent, 0.14);
  cr->fill_preserve();
  color(cr, accent, 0.75);
  cr->set_line_width(1.1);
  cr->stroke();

  label(cr, style, title, {at.x, at.y - 16.0}, 11.5, accent, Align::center, true);
  label(cr, style, reading, {at.x, at.y + (detail.empty() ? 6.0 : 0.0)},
        15.0, style.text, Align::center, true, 73.0);
  if (!detail.empty()) {
    label(cr, style, detail, {at.x, at.y + 17.0}, 11.0, style.muted, Align::center, false, 73.0);
  }
}

void feed_link(const Context& cr, const MarineTheme& style, Point from, Point to,
               std::optional<double> reading, const Gdk::RGBA& accent) {
  const bool flowing = reading && *reading != 0.0;
  line(cr, from, to, 2.8, flowing ? accent : style.border);
  if (!flowing) return;

  const double direction = *reading > 0.0 ? 1.0 : -1.0;
  const double length = std::hypot(to.x - from.x, to.y - from.y);
  const Point unit{direction * (to.x - from.x) / length, direction * (to.y - from.y) / length};
  const Point tip{(from.x + to.x) / 2.0 + 4.0 * unit.x, (from.y + to.y) / 2.0 + 4.0 * unit.y};
  const Point tail{tip.x - 5.0 * unit.x, tip.y - 5.0 * unit.y};
  line(cr, {tail.x - 3.0 * unit.y, tail.y + 3.0 * unit.x}, tip, 2.2, accent);
  line(cr, {tail.x + 3.0 * unit.y, tail.y - 3.0 * unit.x}, tip, 2.2, accent);
}

} // namespace

TankLevelsGauge::TankLevelsGauge() : MarineGauge(320.0, 250.0) {}

void TankLevelsGauge::set_tanks(std::vector<TankLevel> tanks) {
  for (auto& tank : tanks) tank.percent = drawing::percent(tank.percent);
  tanks_ = std::move(tanks);
  const auto rows = (tanks_.size() + 3) / 4;
  set_design_height(std::max(250.0, 48.0 + 100.0 * rows));
  queue_draw();
}

void TankLevelsGauge::draw(const Context& cr) const {
  const auto& style = theme();
  label(cr, style, "TANK LEVELS", {16, 24}, 14, style.text, Align::left, true);
  if (tanks_.empty()) {
    label(cr, style, "No tanks configured", {160, 130}, 16, style.muted);
    return;
  }

  const auto columns = std::min<std::size_t>(tanks_.size(), 4);
  const auto rows = (tanks_.size() + columns - 1) / columns;
  const double cell_width = 288.0 / columns;
  const double bar_width = std::min(55.0, cell_width - 12.0);
  const double row_height = (design_height() - 48.0) / rows;
  const double bar_height = row_height - 38.0;

  for (std::size_t i = 0; i < tanks_.size(); ++i) {
    const auto& tank = tanks_[i];
    const double x = 16.0 + (i % columns + 0.5) * cell_width;
    const double y = 49.0 + (i / columns) * row_height;
    label(cr, style, tank.name, {x, y + 5.0}, 12.5, style.text,
          Align::center, false, cell_width - 6.0);

    const double top = y + 15.0;
    const double left = x - bar_width / 2.0;
    rounded_rect(cr, left, top, bar_width, bar_height, 7.0);
    color(cr, style.face);
    cr->fill_preserve();
    cr->save();
    cr->clip();
    if (tank.percent && *tank.percent > 0.0) {
      const double fill_height = bar_height * *tank.percent / 100.0;
      color(cr, tank.color);
      cr->rectangle(left, top + bar_height - fill_height, bar_width, fill_height);
      cr->fill();
    }
    cr->restore();
    rounded_rect(cr, left, top, bar_width, bar_height, 7.0);
    color(cr, style.border);
    cr->set_line_width(1.0);
    cr->stroke();

    const auto level = tank.percent ? number(*tank.percent, 1) + "%" : "—";
    label(cr, style, level, {x, top + bar_height + 10.0}, 13, style.muted);
  }
}

PowerFeedsGauge::PowerFeedsGauge() : MarineGauge(320.0, 250.0) {}

void PowerFeedsGauge::set_feeds(PowerFeeds feeds) {
  feeds.shore_w = drawing::finite(feeds.shore_w);
  feeds.ac_load_w = drawing::finite(feeds.ac_load_w);
  feeds.inverter_w = drawing::finite(feeds.inverter_w);
  feeds.battery_w = drawing::finite(feeds.battery_w);
  feeds.solar_w = drawing::finite(feeds.solar_w);
  feeds.dc_load_w = drawing::finite(feeds.dc_load_w);
  feeds.battery_percent = drawing::percent(feeds.battery_percent);
  feeds_ = feeds;
  queue_draw();
}

void PowerFeedsGauge::draw(const Context& cr) const {
  const auto& style = theme();
  const auto& f = feeds_;
  label(cr, style, "ELECTRICAL", {16, 24}, 14, style.text, Align::left, true);

  constexpr double left = 58.0, middle = 160.0, right = 262.0;
  constexpr double ac = 80.0, bus = 147.0, dc = 204.0;
  const auto charge = f.battery_percent;

  line(cr, {left, bus}, {right, bus}, 2.8, style.tick, 0.60);
  feed_link(cr, style, {left + 42.0, ac}, {middle - 42.0, ac}, f.shore_w, style.blue);
  feed_link(cr, style, {middle + 42.0, ac}, {right - 42.0, ac}, f.ac_load_w, style.blue);
  feed_link(cr, style, {middle, bus}, {middle, ac + 31.0}, f.inverter_w, style.blue);
  feed_link(cr, style, {left, dc - 31.0}, {left, bus}, f.battery_w, style.blue);
  feed_link(cr, style, {right, dc - 31.0}, {right, bus}, f.solar_w, style.blue);
  feed_link(cr, style, {middle, bus}, {middle, dc - 31.0}, f.dc_load_w, style.blue);
  dot(cr, {middle, bus}, 3.2, style.tick);

  power_node(cr, style, {left, ac}, "Shore", watts(f.shore_w), style.red);
  power_node(cr, style, {middle, ac}, "Inverter", watts(f.inverter_w), style.blue);
  power_node(cr, style, {right, ac}, "AC load", watts(f.ac_load_w), style.green);
  power_node(cr, style, {left, dc}, "Battery", charge ? number(*charge, 1) + "%" : "— %",
             style.blue, watts(f.battery_w));
  power_node(cr, style, {middle, dc}, "DC load", watts(f.dc_load_w), style.green);
  power_node(cr, style, {right, dc}, "Solar PV", watts(f.solar_w), style.amber);
}

} // namespace gtk_gauges
