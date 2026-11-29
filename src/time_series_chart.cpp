#include "time_series_chart.hpp"
#include "chart_decimation.hpp"
#include "marine_drawing.hpp"

#include <glib.h>

#include <algorithm>
#include <cmath>
#include <iterator>
#include <limits>
#include <numeric>
#include <utility>

namespace gtk_gauges {
namespace {

using namespace std::chrono_literals;

using namespace drawing;
using TimePoint = TimeSeriesChart::TimePoint;
using Seconds = TimeSeriesChart::Seconds;

constexpr double left = 65, right = 398, top = 43, bottom = 161;
constexpr double max_double = std::numeric_limits<double>::max();
constexpr std::size_t max_samples = 250000;

bool valid_duration(Seconds duration) {
  return duration > Seconds::zero() && std::isfinite(duration.count());
}

double elapsed(TimePoint later, TimePoint earlier) {
  using PreciseSeconds = std::chrono::duration<long double>;
  return static_cast<double>((PreciseSeconds(later.time_since_epoch()) -
                              PreciseSeconds(earlier.time_since_epoch())).count());
}

TimePoint shifted(TimePoint time, long double seconds) {
  using ClockDuration = TimePoint::duration;
  using Ticks = std::chrono::duration<long double, ClockDuration::period>;
  const auto ticks = Ticks(time.time_since_epoch()).count() +
      Ticks(std::chrono::duration<long double>(seconds)).count();
  if (ticks >= static_cast<long double>(ClockDuration::max().count())) return TimePoint::max();
  if (ticks <= static_cast<long double>(ClockDuration::min().count())) return TimePoint::min();
  return TimePoint(ClockDuration(static_cast<ClockDuration::rep>(ticks)));
}

std::string relative_label(double seconds) {
  if (seconds >= 86400.0) return number(seconds / 86400.0, 1) + " d";
  if (seconds >= 3600.0) return number(seconds / 3600.0, 1) + " h";
  if (seconds >= 60.0) return number(seconds / 60.0, 1) + " min";
  return number(seconds, seconds < 1.0 ? 2 : seconds < 10.0 ? 1 : 0) + " s";
}

std::string local_label(TimePoint now, double offset, bool include_day) {
  const long double epoch = std::chrono::duration<long double>(now.time_since_epoch()).count();
  const long double seconds = std::floor(epoch + offset);
  // Dates supported by GDateTime, with one day of headroom for zone offsets.
  if (seconds < -62135510400.0L || seconds >= 253402214400.0L) return "—";
  auto* local = g_date_time_new_from_unix_local(static_cast<gint64>(seconds));
  if (!local) return "—";
  auto* formatted = g_date_time_format(local, include_day ? "%b %d %H:%M" : "%H:%M");
  std::string text = formatted ? formatted : "—";
  g_free(formatted);
  g_date_time_unref(local);
  return text;
}

const char* event_text(TimeSeriesChart::EventKind kind) {
  using Kind = TimeSeriesChart::EventKind;
  switch (kind) {
    case Kind::high_tide: return "HIGH";
    case Kind::low_tide: return "LOW";
    case Kind::current_maximum: return "MAX";
    case Kind::current_minimum: return "MIN";
    case Kind::slack_water: return "SLACK";
  }
  return "";
}

} // namespace

TimeSeriesChart::TimeSeriesChart(Options options) : MarineGauge(420, 200), options_(std::move(options)) {
  if (!std::isfinite(options_.minimum_half_range) || options_.minimum_half_range <= 0.0)
    options_.minimum_half_range = 0.1;
  options_.decimals = std::clamp(options_.decimals, 0, 6);
  enable_static_layer();
  set_accessible_name(options_.title);
}

std::optional<double> TimeSeriesChart::prepare_value(std::optional<double> value) const {
  return drawing::finite(value);
}

std::optional<double> TimeSeriesChart::display_value(std::optional<double> value) const { return value; }

std::optional<double> TimeSeriesChart::plot_value(const Sample& sample) const {
  return sample.plotted ? drawing::finite(display_value(sample.plotted)) : std::nullopt;
}

void TimeSeriesChart::rebuild_history_index() {
  history_index_.clear();
  for (std::size_t i = 0; i < samples_.size(); ++i)
    history_index_.append(i, plot_value(samples_[i]));
}

void TimeSeriesChart::build_forecast_index(Forecast& forecast) {
  forecast.index.clear();
  for (std::size_t i = 0; i < forecast.samples.size(); ++i)
    forecast.index.append(i, plot_value(forecast.samples[i]));
}

void TimeSeriesChart::invalidate_display_projection() {
  rebuild_history_index();
  if (forecast_) build_forecast_index(*forecast_);
  if (previous_forecast_) build_forecast_index(*previous_forecast_);
  queue_draw();
}

void TimeSeriesChart::set_display_units(std::string unit) {
  options_.unit = std::move(unit);
  invalidate_display_projection();
}

void TimeSeriesChart::set_axis_reference(std::string reference) {
  reference_ = std::move(reference);
  queue_draw();
}

bool TimeSeriesChart::accepts_domain(Domain domain) const {
  return domain_ == Domain::unset || domain_ == domain;
}

TimeSeriesChart::Sample TimeSeriesChart::make_sample(
    TimePoint time, std::optional<double> value, const Sample* anchor, DataQuality status) const {
  status = checked_quality(status);
  const bool supplied = value.has_value();
  value = prepare_value(value);
  if (status == DataQuality::valid || status == DataQuality::estimated) {
    if (!value) status = supplied ? DataQuality::invalid : DataQuality::unavailable;
  }
  auto plotted = value;
  if (status == DataQuality::unavailable || status == DataQuality::invalid || status == DataQuality::stale)
    plotted.reset();
  if (options_.scale == Scale::continuous_degrees && plotted) {
    plotted = normalize_relative(*plotted);
    if (anchor && anchor->plotted && anchor->raw) {
      const auto previous = normalize_relative(*anchor->raw);
      plotted = *anchor->plotted + *normalize_relative(*plotted - *previous);
    }
  } else if (options_.scale == Scale::bearing_degrees && plotted) {
    plotted = normalize_bearing(*plotted);
  }
  return {time, value, plotted, {}, status};
}

bool TimeSeriesChart::append_sample(TimePoint time, std::optional<double> value) {
  return append(Domain::monotonic, time, Reading<double>::measured(value));
}

bool TimeSeriesChart::append_observation(WallTime time, std::optional<double> value) {
  return append_observation_reading(time, Reading<double>::measured(value));
}

bool TimeSeriesChart::append_observation_reading(WallTime time, Reading<double> value) {
  return append(Domain::absolute, TimePoint(time.time_since_epoch()), value);
}

bool TimeSeriesChart::append(Domain domain, TimePoint time, Reading<double> reading) {
  if (!accepts_domain(domain)) return false;
  if (!samples_.empty() && time < samples_.back().time) {
    if (domain != Domain::absolute || elapsed(samples_.back().time, time) > retention_.value_or(window_).count() ||
        (samples_.size() == capacity_ && time < samples_.front().time)) return false;
    const auto position = std::lower_bound(samples_.begin(), samples_.end(), time,
        [](const Sample& sample, TimePoint instant) { return sample.time < instant; });
    const auto* anchor = position == samples_.begin() ? nullptr : &*std::prev(position);
    auto sample = make_sample(time, reading.value, anchor, reading.quality);
    sample.received = reading.timestamp;
    auto inserted = position;
    if (position->time == time) *position = sample;
    else inserted = samples_.insert(position, sample);
    if (options_.scale == Scale::continuous_degrees) {
      for (auto next = std::next(inserted); next != samples_.end() && next->plotted; ++next)
        next->plotted = make_sample(next->time, next->raw, &*std::prev(next), next->quality).plotted;
    }
    rebuild_history_index();
    trim();
    data_changed();
    return true;
  }
  const bool replace = !samples_.empty() && time == samples_.back().time;
  const auto preceding = samples_.size() - static_cast<std::size_t>(replace);
  const auto* anchor = preceding == 0 ? nullptr : &samples_[preceding - 1];
  auto sample = make_sample(time, reading.value, anchor, reading.quality);
  sample.received = reading.timestamp;
  if (replace) {
    samples_.back() = sample;
    history_index_.replace_last(samples_.size(), [this](std::size_t i) { return plot_value(samples_[i]); });
  } else {
    history_index_.append(samples_.size(), plot_value(sample));
    samples_.push_back(sample);
  }
  domain_ = domain;
  trim();
  data_changed();
  return true;
}

const TimeSeriesChart::Sample* TimeSeriesChart::anchor_at(TimePoint time) const {
  const auto end = std::upper_bound(samples_.begin(), samples_.end(), time,
      [](TimePoint point, const Sample& sample) { return point < sample.time; });
  return end == samples_.begin() ? nullptr : &*std::prev(end);
}

bool TimeSeriesChart::set_forecast(TimePoint now, Seconds horizon,
                                   const std::vector<TimedValue>& values) {
  if (!accepts_domain(Domain::monotonic) || !valid_duration(horizon) || values.size() > max_samples)
    return false;
  Forecast forecast{now, std::nullopt, {}, {}, {}};
  forecast.samples.reserve(values.size());
  const Sample* anchor = anchor_at(now);
  std::optional<TimePoint> previous;
  for (const auto& value : values) {
    if (value.time < now || (previous && value.time <= *previous)) return false;
    previous = value.time;
    if (elapsed(value.time, now) > horizon.count()) continue;
    forecast.samples.push_back(make_sample(value.time, value.value, anchor));
    anchor = &forecast.samples.back();
  }
  future_window_ = horizon;
  previous_forecast_.reset();
  build_forecast_index(forecast);
  forecast_ = std::move(forecast);
  domain_ = Domain::monotonic;
  data_changed();
  return true;
}

bool TimeSeriesChart::set_predictions(ForecastIssue issue, const std::vector<Prediction>& values,
                                      const std::vector<ForecastEvent>& events) {
  if (!accepts_domain(Domain::absolute) || issue.generated_at >= issue.expires_at ||
      values.size() > max_samples || events.size() > max_samples) return false;
  const TimePoint generation(issue.generated_at.time_since_epoch());
  if (forecast_ && generation < forecast_->generated) return false;
  Forecast forecast{generation, TimePoint(issue.expires_at.time_since_epoch()), {}, {}, {}};
  forecast.samples.reserve(values.size());
  const auto* anchor = anchor_at(generation);
  for (const auto& value : values) {
    const TimePoint time(value.valid_at.time_since_epoch());
    if (time < generation || (!forecast.samples.empty() && time <= forecast.samples.back().time))
      return false;
    forecast.samples.push_back(make_sample(time, value.value, anchor));
    anchor = &forecast.samples.back();
  }
  for (const auto& event : events) {
    if (values.empty() || event.valid_at < values.front().valid_at ||
        event.valid_at > values.back().valid_at || !prepare_value(event.value) ||
        *event_text(event.kind) == '\0') return false;
  }
  forecast.events = events;
  std::stable_sort(forecast.events.begin(), forecast.events.end(),
      [](const ForecastEvent& a, const ForecastEvent& b) { return a.valid_at < b.valid_at; });
  if (future_window_ == Seconds::zero() && !forecast.samples.empty())
    future_window_ = Seconds(std::max(0.0, elapsed(forecast.samples.back().time, generation)));
  const auto now = display_now();
  if (forecast_ && generation > forecast_->generated && forecast_at(now) == &*forecast_)
    previous_forecast_ = std::move(forecast_);
  build_forecast_index(forecast);
  forecast_ = std::move(forecast);
  domain_ = Domain::absolute;
  data_changed();
  return true;
}

void TimeSeriesChart::clear_forecast() {
  forecast_.reset();
  previous_forecast_.reset();
  data_changed();
}

void TimeSeriesChart::set_window(Seconds duration) {
  if (!valid_duration(duration)) return;
  window_ = duration;
  trim();
  queue_draw();
}

void TimeSeriesChart::set_future_window(Seconds duration) {
  if (duration != Seconds::zero() && !valid_duration(duration)) return;
  future_window_ = duration;
  queue_draw();
}

void TimeSeriesChart::set_history_retention(Seconds duration) {
  if (duration != Seconds::zero() && !valid_duration(duration)) return;
  retention_ = duration == Seconds::zero() ? std::optional<Seconds>{} : duration;
  trim();
  data_changed();
}

void TimeSeriesChart::set_sample_capacity(std::size_t capacity) {
  capacity_ = std::clamp<std::size_t>(capacity, 2, max_samples);
  trim();
  data_changed();
}

bool TimeSeriesChart::set_vertical_range(double low, double high) {
  if (!valid_range(low, high) || options_.scale == Scale::bearing_degrees) return false;
  fixed_range_ = {low, high};
  queue_draw();
  return true;
}

void TimeSeriesChart::clear_vertical_range() {
  fixed_range_.reset();
  queue_draw();
}

void TimeSeriesChart::clear() {
  samples_.clear();
  history_index_.clear();
  cursor_.reset();
  replay_running_ = false;
  domain_ = Domain::unset;
  clear_forecast();
}

TimePoint TimeSeriesChart::monotonic_now() const {
  return sources_.monotonic ? sources_.monotonic() : ReadingClock::now();
}

void TimeSeriesChart::set_clock_sources(ClockSources sources) {
  if (replay_running_) cursor_ = display_now();
  sources_ = std::move(sources);
  if (replay_running_) replay_origin_ = monotonic_now();
  data_changed();
}

void TimeSeriesChart::set_clock_mode(ClockMode mode) {
  if (mode != ClockMode::live && mode != ClockMode::manual && mode != ClockMode::replay) return;
  if (mode == clock_mode_) return;
  cursor_ = mode == ClockMode::live || domain_ == Domain::unset
      ? std::optional<TimePoint>{} : display_now();
  replay_running_ = false;
  clock_mode_ = mode;
  data_changed();
}

std::optional<TimePoint> TimeSeriesChart::monotonic_display_time() const {
  return domain_ == Domain::monotonic ? std::optional{display_now()} : std::nullopt;
}

std::optional<TimeSeriesChart::WallTime> TimeSeriesChart::absolute_display_time() const {
  return domain_ == Domain::absolute ? std::optional{WallTime(display_now().time_since_epoch())} : std::nullopt;
}

bool TimeSeriesChart::advance_display_time(TimePoint now) { return advance(Domain::monotonic, now); }

bool TimeSeriesChart::advance_display_time(WallTime now) {
  return advance(Domain::absolute, TimePoint(now.time_since_epoch()));
}

bool TimeSeriesChart::advance(Domain domain, TimePoint now) {
  if (!accepts_domain(domain) || (clock_mode_ == ClockMode::manual && cursor_ && now < *cursor_))
    return false;
  if (clock_mode_ == ClockMode::manual && domain_ == domain && cursor_ == now) return true;
  domain_ = domain;
  clock_mode_ = ClockMode::manual;
  cursor_ = now;
  replay_running_ = false;
  data_changed();
  return true;
}

bool TimeSeriesChart::seek(TimePoint time) { return seek(Domain::monotonic, time); }

bool TimeSeriesChart::seek(WallTime time) {
  return seek(Domain::absolute, TimePoint(time.time_since_epoch()));
}

bool TimeSeriesChart::seek(Domain domain, TimePoint time) {
  if (clock_mode_ != ClockMode::replay || !accepts_domain(domain)) return false;
  domain_ = domain;
  cursor_ = time;
  if (replay_running_) replay_origin_ = monotonic_now();
  data_changed();
  return true;
}

bool TimeSeriesChart::resume_replay(double rate) {
  if (clock_mode_ != ClockMode::replay || domain_ == Domain::unset ||
      !std::isfinite(rate) || rate <= 0.0 || rate > 1000.0) return false;
  cursor_ = display_now();
  replay_origin_ = monotonic_now();
  replay_rate_ = rate;
  replay_running_ = true;
  data_changed();
  return true;
}

void TimeSeriesChart::pause_replay() {
  if (!replay_running_) return;
  cursor_ = display_now();
  replay_running_ = false;
  data_changed();
}

TimePoint TimeSeriesChart::display_now() const {
  if (clock_mode_ != ClockMode::live) {
    const auto cursor = cursor_.value_or(TimePoint{});
    return replay_running_
        ? shifted(cursor, std::max(0.0, elapsed(monotonic_now(), replay_origin_)) * replay_rate_)
        : cursor;
  }
  if (domain_ == Domain::absolute) {
    const auto now = sources_.absolute ? sources_.absolute()
        : std::chrono::time_point_cast<WallTime::duration>(std::chrono::system_clock::now());
    return TimePoint(now.time_since_epoch());
  }
  return monotonic_now();
}

const TimeSeriesChart::Forecast* TimeSeriesChart::forecast_at(TimePoint now) const {
  if (!forecast_) return nullptr;
  if (now >= forecast_->generated || !previous_forecast_) return &*forecast_;
  return &*previous_forecast_;
}

bool TimeSeriesChart::forecast_active(const Forecast* forecast, TimePoint now) const {
  return forecast && !forecast->samples.empty() && now >= forecast->generated &&
      (!forecast->expires || now < *forecast->expires) && now <= forecast->samples.back().time;
}

bool TimeSeriesChart::has_active_forecast() const {
  const auto now = display_now();
  return forecast_active(forecast_at(now), now);
}

void TimeSeriesChart::plan_clock_redraw(TimePoint now) const {
  if (clock_mode_ == ClockMode::manual || (clock_mode_ == ClockMode::replay && !replay_running_)) return;
  const auto rate = replay_running_ ? replay_rate_ : 1.0;
  bool moving = !samples_.empty() && elapsed(now, samples_.back().time) <= window_.count();
  moving = moving || (forecast_ && future_window_ > Seconds::zero());
  if (!moving) return;

  // Chart motion is limited to a pixel-scale cadence and to 25 Hz at most.
  // Absolute charts recheck wall time at least once a second while displaying an issue.
  const double span = std::max(window_.count(), future_window_.count());
  double delay = std::clamp(span / (rate * std::max(1, get_width()) * get_scale_factor()), 0.04, 1.0);
  const auto boundary = [&](TimePoint time) {
    if (time > now) delay = std::min(delay, elapsed(time, now) / rate);
  };
  if (forecast_) boundary(forecast_->generated);
  if (const auto* issue = forecast_at(now)) {
    if (issue->expires) boundary(*issue->expires);
    if (!issue->samples.empty() && issue->samples.back().time != TimePoint::max())
      boundary(issue->samples.back().time + TimePoint::duration{1});
  }
  set_content_deadline(shifted(ReadingClock::now(), std::max(delay, 0.001)));
}

std::optional<double> TimeSeriesChart::latest_plotted_value() const {
  return samples_.empty() ? std::nullopt : samples_.back().plotted;
}

void TimeSeriesChart::trim() {
  if (samples_.empty()) return;
  const auto reference = samples_.back().time;
  while (!samples_.empty() && (samples_.size() > capacity_ ||
         elapsed(reference, samples_.front().time) > retention_.value_or(window_).count())) {
    samples_.pop_front();
    history_index_.pop_front();
  }
}

void TimeSeriesChart::draw_static(const Context& cr) const {
  const auto& s = theme();
  rounded_rect(cr, left, top, right - left, bottom - top, 4);
  color(cr, s.face, 0.42);
  cr->fill();
  for (int i = 0; i <= 4; ++i) {
    const double x = left + i * (right - left) / 4.0;
    line(cr, {x, top}, {x, bottom}, 1, s.border);
  }
}

void TimeSeriesChart::draw(const Context& cr) const {
  const auto& s = theme();
  const auto& accent = options_.accent == Accent::green ? s.green :
                       options_.accent == Accent::amber ? s.amber : s.blue;
  const bool bearings = options_.scale == Scale::bearing_degrees;
  const bool centered = options_.scale == Scale::symmetric_zero;
  const auto now = display_now();
  plan_clock_redraw(now);
  const auto* forecast = forecast_at(now);
  const bool active = forecast_active(forecast, now);
  const auto& unit = options_.unit;
  const int precision = options_.decimals;
  const auto history_end = std::upper_bound(samples_.begin(), samples_.end(), now,
      [](TimePoint time, const Sample& sample) { return time < sample.time; });
  const auto history_begin = std::partition_point(samples_.begin(), history_end,
      [&](const Sample& sample) { return elapsed(now, sample.time) > window_.count(); });
  const auto* latest = history_begin != history_end ? &*std::prev(history_end) : nullptr;
  const auto latest_value = latest ? plot_value(*latest) : std::nullopt;
  auto status = latest ? quality(Reading<double>{latest->raw, latest->received, latest->quality})
                       : DataQuality::unavailable;
  if (latest && latest->plotted && !latest_value) status = DataQuality::invalid;
  auto readout = latest_value ? number(*latest_value, precision) + unit : quality_text(status);
  if (latest_value) readout += status_suffix(status);
  if (latest_value && fixed_range_ && (*latest_value < fixed_range_->first || *latest_value > fixed_range_->second))
    readout += " LIMIT";
  set_accessible_readout(readout, status);
  label(cr, s, forecast && !options_.forecast_title.empty() ? options_.forecast_title : options_.title,
        {16, 22}, 14, s.text, Align::left, true, 245);
  label(cr, s, readout, {404, 22}, 17, status == DataQuality::valid ? accent : quality_color(s, status),
        Align::right, true, 131);

  const double horizon = future_window_.count();
  const bool forecast_layout = horizon > 0;
  const double time_scale = std::max(window_.count(), horizon);
  const double past = window_.count() / time_scale;
  const double now_x = std::lerp(left, right, past / (past + horizon / time_scale));
  const auto to_x = [&](TimePoint time) {
    if (time <= now) return std::lerp(now_x, left, std::clamp(elapsed(now, time) / window_.count(), 0.0, 1.0));
    return std::lerp(now_x, right, std::clamp(elapsed(time, now) / horizon, 0.0, 1.0));
  };
  if (forecast_layout) {
    color(cr, s.forecast, s.forecast_opacity);
    cr->rectangle(now_x, top, right - now_x, bottom - top);
    cr->fill();
  }

  auto forecast_begin = std::vector<Sample>::const_iterator{};
  auto forecast_end = std::vector<Sample>::const_iterator{};
  std::optional<detail::TracePoint> forecast_entry, forecast_exit;
  double low = 0.0, high = 0.0;
  bool has_points = false;
  const auto include = [&](std::optional<double> value) {
    if (!value) return;
    if (!has_points && !centered) low = high = *value;
    low = std::min(low, *value);
    high = std::max(high, *value);
    has_points = true;
  };
  const auto fit = [&](const auto& samples, const detail::TraceIndex& index, auto begin, auto end) {
    index.visit(static_cast<std::size_t>(begin - samples.begin()), static_cast<std::size_t>(end - samples.begin()),
        [&](const auto& block, std::size_t) {
          if (block.valid) {
            include(block.minimum);
            include(block.maximum);
          }
          return true;
        }, [&](std::size_t i) { include(plot_value(samples[i])); });
  };
  fit(samples_, history_index_, history_begin, history_end);
  if (active && forecast_layout) {
    forecast_begin = std::lower_bound(forecast->samples.begin(), forecast->samples.end(), now,
        [](const Sample& sample, TimePoint time) { return sample.time < time; });
    forecast_end = std::partition_point(forecast_begin, forecast->samples.end(),
        [&](const Sample& sample) { return elapsed(sample.time, now) <= horizon; });
    const auto clip_segment = [&](const Sample& before, const Sample& after,
                                  double seconds_from_now, double x) -> std::optional<detail::TracePoint> {
      const auto a = plot_value(before);
      const auto b = plot_value(after);
      const double duration = elapsed(after.time, before.time);
      if (!a || !b || duration <= 0) return std::nullopt;
      const double fraction = (seconds_from_now - elapsed(before.time, now)) / duration;
      if (fraction <= 0 || fraction >= 1) return std::nullopt;
      double value = std::lerp(*a, *b, fraction);
      if (bearings && std::abs(*b - *a) > 180.0) {
        const double turn = *normalize_relative(*b - *a);
        value = *normalize_bearing(*a + turn * fraction);
      }
      include(value);
      return detail::TracePoint{x, value};
    };
    // Clip the connecting lines here so decimation and axis fitting use only
    // the visible values. Forecast storage retains its original timestamps.
    if (forecast_begin != forecast->samples.begin() && forecast_begin != forecast->samples.end())
      forecast_entry = clip_segment(*std::prev(forecast_begin), *forecast_begin, 0, now_x);
    if (forecast_end != forecast->samples.begin() && forecast_end != forecast->samples.end())
      forecast_exit = clip_segment(*std::prev(forecast_end), *forecast_end, horizon, right);
    fit(forecast->samples, forecast->index, forecast_begin, forecast_end);
  }

  if (bearings) {
    low = 0;
    high = 360;
  } else if (fixed_range_) {
    low = fixed_range_->first;
    high = fixed_range_->second;
  } else {
    const double center = centered ? 0.0 : std::midpoint(low, high);
    const double extent = std::max({options_.minimum_half_range, center - low, high - center});
    low = center < -max_double + extent ? -max_double : center - extent;
    high = center > max_double - extent ? max_double : center + extent;
    if (low == high) {
      low = low == -max_double ? low : std::nextafter(low, -max_double);
      high = high == max_double ? high : std::nextafter(high, max_double);
    }
  }
  const auto to_y = [&](double value) {
    const double fraction = scale_fraction(value, low, high);
    return std::lerp(top + 7, bottom - 7, options_.increasing_downward ? fraction : 1 - fraction);
  };
  for (const double value : {high, std::midpoint(low, high), low}) {
    const double y = to_y(value);
    line(cr, {left, y}, {right, y}, value == 0.0 ? 1.4 : 1.0, value == 0.0 ? s.tick : s.border);
    label(cr, s, number(value, precision) + unit, {left - 7, y}, 10, s.muted, Align::right, false, 51);
  }

  const bool local = domain_ == Domain::absolute && forecast_layout;
  const bool dates = horizon >= 86400.0 - window_.count();
  label(cr, s, local ? local_label(now, -window_.count(), dates) : "−" + relative_label(window_.count()),
        {left, 178}, 10, s.muted, Align::left);
  if (forecast_layout) {
    line(cr, {now_x, top}, {now_x, bottom}, 1.3, s.tick);
    label(cr, s, "NOW", {std::clamp(now_x, left + 10, right - 10), 168}, 9, s.text);
    label(cr, s, local ? local_label(now, horizon, dates) : "+" + relative_label(horizon),
          {right, 178}, 10, s.muted, Align::right);
    const char* legend = "NO FORECAST";
    if (active) legend = "MEASURED / FORECAST (DASHED)";
    else if (forecast && now < forecast->generated) legend = "FORECAST NOT YET VALID";
    else if (forecast && !forecast->samples.empty()) legend = "FORECAST EXPIRED";
    label(cr, s, reference_.empty() ? legend : reference_ + " · " + legend,
          {std::midpoint(left, right), 192}, 9, s.muted, Align::center, false, right - left);
  } else {
    label(cr, s, "−" + relative_label(window_.count() * 0.5), {std::midpoint(left, right), 178}, 10, s.muted);
    label(cr, s, "NOW", {right, 178}, 10, s.muted, Align::right);
    label(cr, s, reference_, {std::midpoint(left, right), 192}, 9, s.muted);
  }

  if (!has_points) {
    label(cr, s, "NO DATA", {std::midpoint(left, right), std::midpoint(top, bottom)}, 12,
          s.muted, Align::center, true);
    return;
  }

  cr->save();
  cr->rectangle(left - 3, top, right - left + 6, bottom - top);
  cr->clip();
  cr->set_line_width(1.7);
  cr->set_line_cap(Cairo::Context::LineCap::ROUND);
  cr->set_line_join(Cairo::Context::LineJoin::ROUND);
  double sx = 1.0, sy = 0.0;
  cr->user_to_device_distance(sx, sy);
  const double pixel_scale = std::hypot(sx, sy) * get_scale_factor();

  const auto draw_trace = [&](const auto& samples, const detail::TraceIndex& index,
                              auto begin, auto end, const Gdk::RGBA& ink,
                              std::optional<detail::TracePoint> entry = {},
                              std::optional<detail::TracePoint> exit = {}) {
    color(cr, ink);
    std::size_t run = 0;
    detail::TracePoint last{};
    const auto finish_run = [&] {
      if (run == 0) return;
      cr->stroke();
      if (run == 1) dot(cr, {last.x, to_y(last.value)}, 2.1, ink);
      run = 0;
    };
    detail::decimate_trace(pixel_scale, bearings, [&](const auto& consume) {
      const auto project = [&](std::size_t i) {
        const auto& sample = samples[i];
        const auto value = plot_value(sample);
        consume(value ? std::optional{detail::TracePoint{to_x(sample.time), *value}} : std::nullopt);
      };
      index.visit_decimated(static_cast<std::size_t>(begin - samples.begin()),
          static_cast<std::size_t>(end - samples.begin()),
          [&](std::size_t first, std::size_t last) {
            // Bearings have additional, stateful half-turn splits. Replay these
            // samples in order so north crossings never acquire a false edge.
            return !bearings && std::floor(to_x(samples[first].time) * pixel_scale) ==
                                std::floor(to_x(samples[last].time) * pixel_scale);
          }, project);
    }, [&](std::optional<detail::TracePoint> point) {
          if (!point) {
            finish_run();
            return;
          }
          if (run == 0) {
            cr->move_to(point->x, to_y(point->value));
          } else {
            if (bearings && std::abs(point->value - last.value) > 180.0) {
              const double delta = *normalize_relative(point->value - last.value);
              const double edge = delta > 0.0 ? 360.0 : 0.0;
              const double x = std::lerp(last.x, point->x, (edge - last.value) / delta);
              cr->line_to(x, to_y(edge));
              cr->stroke();
              cr->move_to(x, to_y(360.0 - edge));
            }
            cr->line_to(point->x, to_y(point->value));
          }
          last = *point;
          ++run;
        }, entry, exit);
    finish_run();
  };

  draw_trace(samples_, history_index_, history_begin, history_end, accent);
  if (latest_value) dot(cr, {to_x(latest->time), to_y(*latest_value)}, 2.8, accent);
  if (active && forecast_layout) {
    constexpr double dashes[]{5.0, 3.0};
    cairo_set_dash(cr->cobj(), dashes, 2, 0);
    draw_trace(forecast->samples, forecast->index, forecast_begin, forecast_end, s.forecast, forecast_entry, forecast_exit);
    cairo_set_dash(cr->cobj(), nullptr, 0, 0);
    double last_peak = now_x - 52;
    double last_trough = now_x - 52;
    const auto events = std::lower_bound(forecast->events.begin(), forecast->events.end(), now,
        [](const ForecastEvent& event, TimePoint time) { return TimePoint(event.valid_at.time_since_epoch()) < time; });
    for (auto event = events; event != forecast->events.end(); ++event) {
      const TimePoint time(event->valid_at.time_since_epoch());
      if (elapsed(time, now) > horizon) break;
      const auto value = display_value(prepare_value(event->value));
      if (!value) continue;
      const double x = to_x(time), y = to_y(*value);
      dot(cr, {x, y}, 2.7, s.amber);
      const bool peak = event->kind == EventKind::high_tide || event->kind == EventKind::current_maximum;
      double& last_label = peak ? last_peak : last_trough;
      if (x - last_label >= 52) {
        label(cr, s, event_text(event->kind), {std::clamp(x, left + 24, right - 24),
              y < top + 17 ? y + 10 : y - 9}, 9, s.text, Align::center, true, 45);
        last_label = x;
      }
    }
  }
  cr->restore();
}

} // namespace gtk_gauges
