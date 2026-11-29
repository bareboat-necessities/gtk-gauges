#include "time_series_chart.hpp"
#include "marine_drawing.hpp"

#include <algorithm>
#include <cmath>
#include <numeric>
#include <limits>
#include <iterator>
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

std::optional<double> TimeSeriesChart::prepare_value(std::optional<double> value) const {
  return drawing::finite(value);
}

TimeSeriesChart::Sample TimeSeriesChart::make_sample(
    TimePoint time, std::optional<double> value, const Sample* anchor) const {
  value = prepare_value(value);
  auto plotted = value;
  if (options_.scale == Scale::continuous_degrees && value) {
    const double wrapped = std::remainder(*value, 360.0);
    plotted = wrapped;
    if (anchor && anchor->raw) {
      const double delta = std::remainder(wrapped - std::remainder(*anchor->raw, 360.0), 360.0);
      plotted = *anchor->plotted + delta;
    }
  }
  if (options_.scale == Scale::bearing_degrees && value) {
    double wrapped = std::fmod(*value, 360.0);
    if (wrapped < 0.0) wrapped += 360.0;
    plotted = wrapped == 360.0 ? 0.0 : wrapped;
  }
  return {time, value, plotted};
}

bool TimeSeriesChart::append_sample(TimePoint time, std::optional<double> value) {
  if (!samples_.empty() && time < samples_.back().time) return false;
  const bool replace = !samples_.empty() && time == samples_.back().time;
  const auto* anchor = samples_.empty() ? nullptr
      : &samples_[replace && samples_.size() > 1 ? samples_.size() - 2 : samples_.size() - 1];
  const auto sample = make_sample(time, value, anchor);
  if (replace) samples_.back() = sample;
  else samples_.push_back(sample);
  trim();
  queue_draw();
  return true;
}

bool TimeSeriesChart::set_forecast(TimePoint now, Seconds horizon,
                                   const std::vector<TimedValue>& values) {
  if (!std::isfinite(horizon.count()) || horizon <= Seconds::zero()) return false;

  Forecast forecast{now, horizon, {}};
  const auto after_now = std::upper_bound(samples_.begin(), samples_.end(), now,
      [](TimePoint time, const Sample& sample) { return time < sample.time; });
  const Sample* anchor = after_now == samples_.begin() ? nullptr : &*std::prev(after_now);
  std::optional<TimePoint> previous;
  for (const auto& value : values) {
    if (value.time < now || (previous && value.time <= *previous)) return false;
    previous = value.time;
    if (elapsed(value.time, now) > horizon.count()) continue;
    forecast.samples.push_back(make_sample(value.time, value.value, anchor));
    anchor = &forecast.samples.back();
  }
  forecast_ = std::move(forecast);
  queue_draw();
  return true;
}

void TimeSeriesChart::clear_forecast() {
  forecast_.reset();
  queue_draw();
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
  clear_forecast();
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
  const bool bearings = options_.scale == Scale::bearing_degrees;
  const bool centered = options_.scale == Scale::symmetric_zero;
  const auto& accent = options_.accent == Accent::green ? s.green :
                       options_.accent == Accent::amber ? s.amber : s.blue;
  const auto& unit = options_.unit;
  const int precision = options_.decimals;
  const auto now = forecast_ ? forecast_->now : samples_.empty() ? TimePoint{} : samples_.back().time;
  const auto history_end = std::upper_bound(samples_.begin(), samples_.end(), now,
      [](TimePoint time, const Sample& sample) { return time < sample.time; });
  const auto history_begin = std::partition_point(samples_.begin(), history_end,
      [&](const Sample& sample) { return elapsed(now, sample.time) > window_.count(); });
  const bool latest = history_begin != history_end && std::prev(history_end)->plotted.has_value();
  const auto& title = forecast_ && !options_.forecast_title.empty() ? options_.forecast_title : options_.title;
  label(cr, s, title, {16, 22}, 14, s.text, Align::left, true, 245);
  label(cr, s, latest ? number(*std::prev(history_end)->plotted, precision) + unit : "—",
        {404, 22}, 17, accent, Align::right, true, 131);

  constexpr double left = 65, right = 398, top = 43, bottom = 161;
  const double horizon = forecast_ ? forecast_->horizon.count() : 0.0;
  const double time_scale = std::max(window_.count(), horizon);
  const double past_fraction = (window_.count() / time_scale) /
      (window_.count() / time_scale + horizon / time_scale);
  const double now_x = std::lerp(left, right, past_fraction);
  const auto to_x = [&](TimePoint time) {
    if (time <= now) return std::lerp(now_x, left, elapsed(now, time) / window_.count());
    return std::lerp(now_x, right, elapsed(time, now) / horizon);
  };
  rounded_rect(cr, left, top, right - left, bottom - top, 4);
  color(cr, s.face, 0.42);
  cr->fill();
  if (forecast_) {
    color(cr, s.blue, 0.08);
    cr->rectangle(now_x, top, right - now_x, bottom - top);
    cr->fill();
  }

  double low = 0.0;
  double high = 0.0;
  bool has_points = false;
  const auto include = [&](const Sample& sample) {
    if (!sample.plotted) return;
    if (!has_points && !centered) low = high = *sample.plotted;
    low = std::min(low, *sample.plotted);
    high = std::max(high, *sample.plotted);
    has_points = true;
  };
  std::for_each(history_begin, history_end, include);
  if (forecast_) std::for_each(forecast_->samples.begin(), forecast_->samples.end(), include);
  double center = bearings ? 180.0 : centered ? 0.0 : std::midpoint(low, high);
  const double extent = bearings ? 180.0 : std::max({std::abs(low - center), std::abs(high - center),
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
  const auto time_label = [](double seconds) -> std::string {
    if (seconds >= 86400.0) return number(seconds / 86400.0, 1) + " d";
    if (seconds >= 3600.0) return number(seconds / 3600.0, 1) + " h";
    if (seconds >= 60.0) return number(seconds / 60.0, 1) + " min";
    return number(seconds, seconds < 1.0 ? 2 : seconds < 10.0 ? 1 : 0) + " s";
  };
  label(cr, s, "−" + time_label(window_.count()), {left, 178}, 10, s.muted, Align::left);
  if (forecast_) {
    line(cr, {now_x, top}, {now_x, bottom}, 1.3, s.tick);
    const double label_x = std::clamp(now_x, left + 10, right - 10);
    label(cr, s, "NOW", {label_x, 168}, 9, s.text);
    label(cr, s, "+" + time_label(horizon), {right, 178}, 10, s.muted, Align::right);
    label(cr, s, "MEASURED  /  FORECAST (DASHED)", {std::midpoint(left, right), 192}, 9, s.muted);
  } else {
    label(cr, s, "−" + time_label(window_.count() * 0.5), {std::midpoint(left, right), 178}, 10, s.muted);
    label(cr, s, "NOW", {right, 178}, 10, s.muted, Align::right);
  }

  if (!has_points) {
    label(cr, s, "NO DATA", {std::midpoint(left, right), std::midpoint(top, bottom)},
          12, s.muted, Align::center, true);
    return;
  }

  cr->save();
  cr->rectangle(left - 3, top, right - left + 6, bottom - top);
  cr->clip();
  color(cr, accent);
  cr->set_line_width(1.7);
  cr->set_line_cap(Cairo::Context::LineCap::ROUND);
  cr->set_line_join(Cairo::Context::LineJoin::ROUND);

  const auto draw_trace = [&](auto begin, auto end) {
    std::size_t run = 0;
    Point last{};
    double previous_value = 0.0;
    const auto finish_run = [&] {
      cr->stroke();
      if (run == 1) dot(cr, last, 2.1, accent);
      run = 0;
    };
    for (; begin != end; ++begin) {
      if (!begin->plotted) {
        finish_run();
        continue;
      }
      const double value = *begin->plotted;
      const Point next{to_x(begin->time), to_y(value)};
      if (run == 0) {
        cr->move_to(next.x, next.y);
      } else {
        if (bearings && std::abs(value - previous_value) > 180.0) {
          // Draw to one edge at north, then resume from the opposite edge.
          const double delta = std::remainder(value - previous_value, 360.0);
          const double edge = delta > 0.0 ? 360.0 : 0.0;
          const double x = std::lerp(last.x, next.x, (edge - previous_value) / delta);
          cr->line_to(x, to_y(edge));
          cr->stroke();
          cr->move_to(x, to_y(360.0 - edge));
        }
        cr->line_to(next.x, next.y);
      }
      last = next;
      previous_value = value;
      ++run;
    }
    finish_run();
  };
  draw_trace(history_begin, history_end);
  if (latest) {
    const auto& sample = *std::prev(history_end);
    dot(cr, {to_x(sample.time), to_y(*sample.plotted)}, 2.8, accent);
  }
  if (forecast_) {
    cr->set_dash(std::vector<double>{5.0, 3.0}, 0.0);
    draw_trace(forecast_->samples.begin(), forecast_->samples.end());
    if (std::none_of(forecast_->samples.begin(), forecast_->samples.end(),
                     [](const Sample& sample) { return sample.plotted.has_value(); })) {
      label(cr, s, "NO FORECAST", {std::midpoint(now_x, right), std::midpoint(top, bottom)},
            11, s.muted, Align::center, true);
    }
  }
  cr->restore();
}

} // namespace gtk_gauges
