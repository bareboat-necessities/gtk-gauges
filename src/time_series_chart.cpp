#include "time_series_chart.hpp"
#include "marine_drawing.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <limits>
#include <utility>

namespace gtk_gauges {
namespace {

using namespace drawing;

double elapsed(TimeSeriesChart::TimePoint later, TimeSeriesChart::TimePoint earlier) {
  using Seconds = TimeSeriesChart::Seconds;
  return (Seconds(later.time_since_epoch()) - Seconds(earlier.time_since_epoch())).count();
}

} // namespace

TimeSeriesChart::TimeSeriesChart(Options options) : MarineGauge(420, 200), options_(std::move(options)) {
  if (!std::isfinite(options_.minimum_half_range) || options_.minimum_half_range <= 0.0) {
    options_.minimum_half_range = 0.1;
  }
  options_.decimals = std::clamp(options_.decimals, 0, 6);
}

bool TimeSeriesChart::append_sample(TimePoint time, std::optional<double> value) {
  if (!samples_.empty() && time < samples_.back().time) return false;
  const bool replace = !samples_.empty() && time == samples_.back().time;
  value = drawing::finite(value);
  auto plotted = value;
  if (options_.scale == Scale::continuous_degrees && value) {
    const double wrapped = std::remainder(*value, 360.0);
    plotted = wrapped;
    if (!samples_.empty()) {
      const auto& anchor = replace && samples_.size() > 1
          ? samples_[samples_.size() - 2] : samples_.back();
      if (anchor.raw) {
        const double delta = std::remainder(wrapped - std::remainder(*anchor.raw, 360.0), 360.0);
        plotted = *anchor.plotted + delta;
      }
    }
  }

  const Sample sample{time, value, plotted};
  if (replace) samples_.back() = sample;
  else samples_.push_back(sample);
  trim();
  queue_draw();
  return true;
}

void TimeSeriesChart::set_window(Seconds duration) {
  if (!std::isfinite(duration.count()) || duration <= Seconds::zero()) return;
  window_ = duration;
  trim();
  queue_draw();
}

void TimeSeriesChart::set_sample_capacity(std::size_t capacity) {
  capacity_ = std::max<std::size_t>(capacity, 2);
  trim();
  queue_draw();
}

void TimeSeriesChart::clear() {
  samples_.clear();
  queue_draw();
}

void TimeSeriesChart::trim() {
  while (samples_.size() > 1 &&
         (samples_.size() > capacity_ ||
          elapsed(samples_.back().time, samples_.front().time) > window_.count())) {
    samples_.pop_front();
  }
}

void TimeSeriesChart::draw(const Context& cr) const {
  const auto& s = theme();
  const bool centered = options_.scale == Scale::symmetric_zero;
  const auto& accent = options_.accent == Accent::green ? s.green :
                       options_.accent == Accent::amber ? s.amber : s.blue;
  const auto& unit = options_.unit;
  const int precision = options_.decimals;
  const bool latest = !samples_.empty() && samples_.back().plotted.has_value();
  label(cr, s, options_.title, {16, 22}, 14, s.text, Align::left, true, 245);
  label(cr, s, latest ? number(*samples_.back().plotted, precision) + unit : "—",
        {404, 22}, 17, accent, Align::right, true, 131);

  constexpr double left = 65, right = 398, top = 43, bottom = 161;
  rounded_rect(cr, left, top, right - left, bottom - top, 4);
  color(cr, s.face, 0.42);
  cr->fill();
  double low = 0.0;
  double high = 0.0;
  bool has_points = false;
  for (const auto& sample : samples_) {
    if (!sample.plotted) continue;
    if (!has_points && !centered) low = high = *sample.plotted;
    low = std::min(low, *sample.plotted);
    high = std::max(high, *sample.plotted);
    has_points = true;
  }
  double center = centered ? 0.0 : std::midpoint(low, high);
  const double extent = std::max({std::abs(low - center), std::abs(high - center),
                                  options_.minimum_half_range});
  const double max_center = std::numeric_limits<double>::max() - extent;
  center = std::clamp(center, -max_center, max_center);
  const auto to_y = [&](double value) {
    const double direction = options_.increasing_downward ? 1.0 : -1.0;
    return std::midpoint(top, bottom) + direction * ((value - center) / extent) * (bottom - top) * 0.44;
  };

  for (int i = 0; i <= 4; ++i) {
    const double x = left + i * (right - left) / 4.0;
    line(cr, {x, top}, {x, bottom}, 1, s.border);
  }
  for (const double value : {center + extent, center, center - extent}) {
    const double y = to_y(value);
    line(cr, {left, y}, {right, y}, value == 0.0 ? 1.4 : 1.0, value == 0.0 ? s.tick : s.border);
    label(cr, s, number(value, precision) + unit, {left - 7, y}, 10, s.muted, Align::right, false, 51);
  }
  const auto age_label = [](double seconds) -> std::string {
    if (seconds >= 86400.0) return "−" + number(seconds / 86400.0, 1) + " d";
    if (seconds >= 3600.0) return "−" + number(seconds / 3600.0, 1) + " h";
    if (seconds >= 60.0) return "−" + number(seconds / 60.0, 1) + " min";
    return "−" + number(seconds, seconds < 1.0 ? 2 : seconds < 10.0 ? 1 : 0) + " s";
  };
  label(cr, s, age_label(window_.count()), {left, 178}, 10, s.muted, Align::left);
  label(cr, s, age_label(window_.count() * 0.5), {std::midpoint(left, right), 178}, 10, s.muted);
  label(cr, s, "NOW", {right, 178}, 10, s.muted, Align::right);

  if (!has_points) {
    label(cr, s, "NO DATA", {std::midpoint(left, right), std::midpoint(top, bottom)},
          12, s.muted, Align::center, true);
    return;
  }

  const auto newest = samples_.back().time;
  cr->save();
  cr->rectangle(left - 3, top, right - left + 6, bottom - top);
  cr->clip();
  color(cr, accent);
  cr->set_line_width(1.7);
  cr->set_line_cap(Cairo::Context::LineCap::ROUND);
  cr->set_line_join(Cairo::Context::LineJoin::ROUND);

  std::size_t run = 0;
  Point last{};
  const auto finish_run = [&] {
    cr->stroke();
    if (run == 1) dot(cr, last, 2.1, accent);
    run = 0;
  };
  for (const auto& sample : samples_) {
    if (!sample.plotted) {
      finish_run();
      continue;
    }
    last = {right - (right - left) * elapsed(newest, sample.time) / window_.count(),
            to_y(*sample.plotted)};
    if (run == 0) cr->move_to(last.x, last.y);
    else cr->line_to(last.x, last.y);
    ++run;
  }
  finish_run();
  if (latest) dot(cr, last, 2.8, accent);
  cr->restore();
}

} // namespace gtk_gauges
