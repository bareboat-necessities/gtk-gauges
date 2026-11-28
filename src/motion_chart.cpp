#include "ins_gauges.hpp"
#include "marine_drawing.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>

namespace gtk_gauges {
namespace {

using namespace drawing;

double elapsed(MotionChart::TimePoint later, MotionChart::TimePoint earlier) {
  using Seconds = MotionChart::Seconds;
  return (Seconds(later.time_since_epoch()) - Seconds(earlier.time_since_epoch())).count();
}

} // namespace

MotionChart::MotionChart(Motion motion) : MarineGauge(420, 200), motion_(motion) {}

bool MotionChart::append_sample(TimePoint time, std::optional<double> value) {
  if (!samples_.empty() && time < samples_.back().time) return false;
  const bool replace = !samples_.empty() && time == samples_.back().time;
  value = drawing::finite(value);
  auto plotted = value;
  if (motion_ == Motion::yaw && value) {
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

void MotionChart::set_window(Seconds duration) {
  if (!std::isfinite(duration.count()) || duration <= Seconds::zero()) return;
  window_ = duration;
  trim();
  queue_draw();
}

void MotionChart::set_sample_capacity(std::size_t capacity) {
  capacity_ = std::max<std::size_t>(capacity, 2);
  trim();
  queue_draw();
}

void MotionChart::clear() {
  samples_.clear();
  queue_draw();
}

void MotionChart::trim() {
  while (samples_.size() > 1 &&
         (samples_.size() > capacity_ ||
          elapsed(samples_.back().time, samples_.front().time) > window_.count())) {
    samples_.pop_front();
  }
}

void MotionChart::draw(const Context& cr) const {
  const auto& s = theme();
  const bool yaw = motion_ == Motion::yaw;
  const char* title = "";
  const Gdk::RGBA* accent = &s.blue;
  switch (motion_) {
    case Motion::heave: title = "HEAVE"; break;
    case Motion::yaw: title = "YAW · CONTINUOUS"; accent = &s.amber; break;
    case Motion::sway: title = "SWAY"; accent = &s.green; break;
    case Motion::surge: title = "SURGE"; break;
  }
  const char* unit = yaw ? "°" : " m";
  const int precision = yaw ? 1 : 2;
  const bool latest = !samples_.empty() && samples_.back().plotted.has_value();
  label(cr, s, title, {16, 22}, 14, s.text, Align::left, true);
  label(cr, s, latest ? number(*samples_.back().plotted, precision) + unit : "—",
        {404, 22}, 17, *accent, Align::right, true, 131);

  constexpr double left = 65, right = 398, top = 43, bottom = 161;
  rounded_rect(cr, left, top, right - left, bottom - top, 4);
  color(cr, s.face, 0.42);
  cr->fill();
  double low = 0.0;
  double high = 0.0;
  bool has_points = false;
  for (const auto& sample : samples_) {
    if (!sample.plotted) continue;
    if (!has_points && yaw) low = high = *sample.plotted;
    low = std::min(low, *sample.plotted);
    high = std::max(high, *sample.plotted);
    has_points = true;
  }
  const double center = yaw ? std::midpoint(low, high) : 0.0;
  const double extent = std::max({std::abs(low - center), std::abs(high - center), yaw ? 5.0 : 0.1});
  const auto to_y = [&](double value) {
    return std::midpoint(top, bottom) - (value - center) / extent * (bottom - top) * 0.44;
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
  const auto seconds_label = [&](double seconds) {
    return "−" + number(seconds, seconds < 10.0 ? 1 : 0) + " s";
  };
  label(cr, s, seconds_label(window_.count()), {left, 178}, 10, s.muted, Align::left);
  label(cr, s, seconds_label(window_.count() * 0.5), {std::midpoint(left, right), 178}, 10, s.muted);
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
  color(cr, *accent);
  cr->set_line_width(1.7);
  cr->set_line_cap(Cairo::Context::LineCap::ROUND);
  cr->set_line_join(Cairo::Context::LineJoin::ROUND);

  std::size_t run = 0;
  Point last{};
  const auto finish_run = [&] {
    cr->stroke();
    if (run == 1) dot(cr, last, 2.1, *accent);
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
  if (latest) dot(cr, last, 2.8, *accent);
  cr->restore();
}

} // namespace gtk_gauges
