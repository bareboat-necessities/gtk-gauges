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
  if (std::isnan(ticks)) return time;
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

std::string local_label(TimePoint now, long double offset, bool include_day, bool precise = false) {
  const long double epoch = std::chrono::duration<long double>(now.time_since_epoch()).count();
  const long double seconds = std::floor(epoch + offset);
  // Dates supported by GDateTime, with one day of headroom for zone offsets.
  if (seconds < -62135510400.0L || seconds >= 253402214400.0L) return "—";
  auto* local = g_date_time_new_from_unix_local(static_cast<gint64>(seconds));
  if (!local) return "—";
  auto* formatted = g_date_time_format(local, precise ? "%b %d %H:%M:%S" : include_day ? "%b %d %H:%M" : "%H:%M");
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

TimeSeriesChart::TimeSeriesChart(Options options) : MarineGauge(chart_width, chart_height), options_(std::move(options)) {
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

std::optional<double> TimeSeriesChart::trace_value(const Sample& sample) const {
  const auto value = plot_value(sample);
  if (value && options_.scale == Scale::bearing_degrees && (*value < 0 || *value >= 360.0))
    return normalize_bearing(*value);
  return value;
}

void TimeSeriesChart::rebuild_history_index() {
  history_index_.clear();
  for (std::size_t i = 0; i < samples_.size(); ++i)
    history_index_.append(i, plot_value(samples_[i]));
}

void TimeSeriesChart::build_forecast_index(Forecast& forecast) {
  forecast.index.clear();
  forecast.signal_starts.clear();
  bool in_run = false;
  for (std::size_t i = 0; i < forecast.samples.size(); ++i) {
    const auto value = plot_value(forecast.samples[i]);
    forecast.index.append(i, value);
    if (value && !in_run) forecast.signal_starts.push_back(forecast.samples[i].time);
    in_run = value.has_value();
  }
  forecast.has_content = !forecast.signal_starts.empty() || !forecast.events.empty();
}

void TimeSeriesChart::invalidate_display_projection() {
  rebuild_history_index();
  for (auto& issue : forecasts_) build_forecast_index(*issue);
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
  value = drawing::finite(prepare_value(drawing::finite(value)));
  if (status == DataQuality::valid || status == DataQuality::estimated) {
    if (!value) status = supplied ? DataQuality::invalid : DataQuality::unavailable;
  }
  auto plotted = value;
  if (status == DataQuality::unavailable || status == DataQuality::invalid || status == DataQuality::stale)
    plotted.reset();
  Sample sample{time, value, plotted, {}, status};
  if (options_.scale == Scale::continuous_degrees) unwrap(sample, anchor);
  if (options_.scale == Scale::bearing_degrees && plotted) sample.plotted = normalize_bearing(*plotted);
  return sample;
}

void TimeSeriesChart::unwrap(Sample& sample, const Sample* anchor) const {
  if (!sample.plotted) return;
  sample.plotted = normalize_relative(*sample.raw);
  if (anchor && anchor->plotted) {
    const auto previous = normalize_relative(*anchor->raw);
    sample.plotted = *anchor->plotted + *normalize_relative(*sample.plotted - *previous);
  }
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
    return backfill(time, reading);
  }
  const bool replace = !samples_.empty() && time == samples_.back().time;
  const auto preceding = samples_.size() - static_cast<std::size_t>(replace);
  const auto* anchor = preceding == 0
      ? (retention_anchor_ && retention_anchor_->time < time ? &*retention_anchor_ : nullptr)
      : &samples_[preceding - 1];
  auto sample = make_sample(time, reading.value, anchor, reading.quality);
  sample.received = reading.timestamp;
  if (replace) {
    history_index_.replace_last(samples_.size(), [&](std::size_t i) {
      return plot_value(i == preceding ? sample : samples_[i]);
    });
    samples_.back() = sample;
  } else {
    const auto projected = plot_value(sample);
    const auto i = samples_.size();
    samples_.push_back(sample);
    try {
      history_index_.append(i, projected);
    } catch (...) {
      samples_.pop_back();
      throw;
    }
  }
  domain_ = domain;
  trim();
  data_changed();
  return true;
}

bool TimeSeriesChart::backfill(TimePoint time, Reading<double> reading) {
  if (retention_anchor_ && time <= retention_anchor_->time) return false;
  const auto position = std::lower_bound(samples_.begin(), samples_.end(), time,
      [](const Sample& sample, TimePoint instant) { return sample.time < instant; });
  const auto* anchor = position != samples_.begin() ? &*std::prev(position)
      : (retention_anchor_ ? &*retention_anchor_ : nullptr);
  auto sample = make_sample(time, reading.value, anchor, reading.quality);
  sample.received = reading.timestamp;

  const auto insertion = static_cast<std::size_t>(position - samples_.begin());
  const bool replace = position->time == time;
  detail::TraceIndex index;
  for (std::size_t i = 0; i < insertion; ++i) index.append(i, plot_value(samples_[i]));
  index.append(insertion, plot_value(sample));

  // Only the uninterrupted angular run after the edit can change. Stage its
  // new values and the index before committing the insertion or replacement.
  const auto start = insertion + static_cast<std::size_t>(replace);
  const auto offset = static_cast<std::size_t>(!replace);
  std::vector<double> tail;
  auto i = start;
  if (options_.scale == Scale::continuous_degrees) {
    auto previous = sample;
    for (; i < samples_.size() && samples_[i].plotted; ++i) {
      auto next = samples_[i];
      unwrap(next, &previous);
      index.append(i + offset, plot_value(next));
      tail.push_back(*next.plotted);
      previous = next;
    }
  }
  for (; i < samples_.size(); ++i) index.append(i + offset, plot_value(samples_[i]));

  if (replace) *position = sample;
  else samples_.insert(position, sample);
  for (std::size_t j = 0; j < tail.size(); ++j) samples_[insertion + 1 + j].plotted = tail[j];
  history_index_.swap(index);
  trim();
  data_changed();
  return true;
}

bool TimeSeriesChart::append_observations(std::span<const Observation> observations) {
  if (!accepts_domain(Domain::absolute)) return false;
  if (observations.empty()) return true;
  const auto earlier = [](const Observation& a, const Observation& b) { return a.time < b.time; };
  std::vector<Observation> sorted;
  if (!std::is_sorted(observations.begin(), observations.end(), earlier)) {
    sorted.assign(observations.begin(), observations.end());
    std::stable_sort(sorted.begin(), sorted.end(), earlier);
    observations = sorted;
  }

  const auto instant = [](const Observation& entry) { return TimePoint(entry.time.time_since_epoch()); };
  // An evicted yaw sample fixes the number of turns at the retention boundary.
  // Data predating that anchor cannot be merged without the evicted history.
  if (retention_anchor_) {
    const auto first = std::upper_bound(observations.begin(), observations.end(), retention_anchor_->time,
        [&](TimePoint time, const Observation& entry) { return time < instant(entry); });
    observations = observations.subspan(static_cast<std::size_t>(first - observations.begin()));
    if (observations.empty()) return true;
  }

  const auto reference = samples_.empty() ? instant(observations.back())
      : std::max(samples_.back().time, instant(observations.back()));
  const auto retention = retention_.value_or(window_).count();
  const bool continuous = options_.scale == Scale::continuous_degrees;
  const bool seed_turns = continuous && samples_.empty();
  if (!seed_turns && elapsed(reference, instant(observations.back())) > retention) return true;
  auto anchor = retention_anchor_;
  std::deque<Sample> merged;
  auto old = samples_.begin();
  auto input = observations.begin();
  bool changed = false;
  while (old != samples_.end() || input != observations.end()) {
    Sample sample;
    if (old != samples_.end() && (input == observations.end() || old->time < instant(*input))) {
      sample = *old++;
      if (continuous && changed) unwrap(sample, merged.empty() ? (anchor ? &*anchor : nullptr) : &merged.back());
    } else {
      const auto time = instant(*input);
      while (std::next(input) != observations.end() && instant(*std::next(input)) == time) ++input;
      const auto& reading = (input++)->reading;
      if (!seed_turns && elapsed(reference, time) > retention) continue;
      if (old != samples_.end() && old->time == time) ++old;
      sample = make_sample(time, reading.value, merged.empty() ? (anchor ? &*anchor : nullptr) : &merged.back(),
                           reading.quality);
      sample.received = reading.timestamp;
      changed = true;
    }
    if (elapsed(reference, sample.time) > retention) {
      if (continuous) anchor = sample;
      continue;
    }
    merged.push_back(sample);
    if (merged.size() > capacity_) {
      if (continuous) anchor = merged.front();
      merged.pop_front();
    }
  }

  // Stage the index separately so rejected data or projection/allocation errors
  // cannot leave a partially rebuilt live chart.
  detail::TraceIndex index;
  for (std::size_t i = 0; i < merged.size(); ++i) index.append(i, plot_value(merged[i]));
  samples_.swap(merged);
  history_index_.swap(index);
  retention_anchor_ = anchor;
  domain_ = Domain::absolute;
  data_changed();
  return true;
}

const TimeSeriesChart::Sample* TimeSeriesChart::anchor_at(TimePoint time) const {
  const auto end = std::upper_bound(samples_.begin(), samples_.end(), time,
      [](TimePoint point, const Sample& sample) { return point < sample.time; });
  if (end != samples_.begin()) return &*std::prev(end);
  return retention_anchor_ && retention_anchor_->time <= time ? &*retention_anchor_ : nullptr;
}

bool TimeSeriesChart::set_forecast(TimePoint now, Seconds horizon,
                                   const std::vector<TimedValue>& values) {
  if (!accepts_domain(Domain::monotonic) || !valid_duration(horizon) || values.size() > max_samples)
    return false;
  Forecast forecast{now, now, std::nullopt, {}, {}, {}, {}};
  const auto retained = std::count_if(values.begin(), values.end(),
      [&](const TimedValue& value) { return elapsed(value.time, now) <= horizon.count(); });
  if (static_cast<std::size_t>(retained) > forecast_retention_.sample_budget) return false;
  forecast.samples.reserve(retained);
  const Sample* anchor = anchor_at(now);
  std::optional<TimePoint> previous;
  for (const auto& value : values) {
    if (value.time < now || (previous && value.time <= *previous)) return false;
    previous = value.time;
    if (elapsed(value.time, now) > horizon.count()) continue;
    forecast.samples.push_back(make_sample(value.time, value.value, anchor));
    anchor = &forecast.samples.back();
  }
  store_forecast(Domain::monotonic, std::move(forecast));
  future_window_ = horizon;
  data_changed();
  return true;
}

bool TimeSeriesChart::set_predictions(ForecastIssue issue, const std::vector<Prediction>& values,
                                      const std::vector<ForecastEvent>& events) {
  if (!accepts_domain(Domain::absolute) || issue.generated_at >= issue.expires_at ||
      values.size() > forecast_retention_.sample_budget ||
      events.size() > forecast_retention_.sample_budget - values.size()) return false;
  const TimePoint generation(issue.generated_at.time_since_epoch());
  const TimePoint available(std::max(issue.generated_at, issue.available_at.value_or(issue.generated_at)).time_since_epoch());
  Forecast forecast{generation, available, TimePoint(issue.expires_at.time_since_epoch()), {}, {}, {}, {}};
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
        event.valid_at > values.back().valid_at || !std::isfinite(event.value) ||
        !drawing::finite(prepare_value(event.value)) ||
        *event_text(event.kind) == '\0') return false;
  }
  forecast.events = events;
  std::stable_sort(forecast.events.begin(), forecast.events.end(),
      [](const ForecastEvent& a, const ForecastEvent& b) { return a.valid_at < b.valid_at; });
  const auto horizon = forecast.samples.empty() ? Seconds::zero()
      : Seconds(elapsed(forecast.samples.back().time, generation));
  store_forecast(Domain::absolute, std::move(forecast));
  if (future_window_ == Seconds::zero()) future_window_ = horizon;
  data_changed();
  return true;
}

void TimeSeriesChart::store_forecast(Domain domain, Forecast forecast) {
  const auto now = display_now(domain);
  const auto identity = std::pair{forecast.generated, forecast.available};
  build_forecast_index(forecast);
  auto replacement = std::make_unique<Forecast>(std::move(forecast));
  // Reserve before mutation so allocation failure cannot leave stale activation indexes.
  // Locate by generation only after reserve, which may invalidate iterators.
  forecasts_.reserve(std::max(forecasts_.size() + 1, forecast_retention_.max_issues + 1));
  activations_.reserve(forecasts_.capacity());
  const auto key = [](const auto& value) { return std::pair{value->generated, value->available}; };
  const auto issue = std::lower_bound(forecasts_.begin(), forecasts_.end(), identity,
      [&](const auto& value, const auto& sought) { return key(value) < sought; });
  if (issue != forecasts_.end() && key(*issue) == identity) *issue = std::move(replacement);
  else forecasts_.insert(issue, std::move(replacement));
  domain_ = domain;
  prune_forecasts(now);
}

void TimeSeriesChart::prune_forecasts(TimePoint now) {
  const Forecast* current = nullptr;
  for (const auto& issue : forecasts_) {
    if (issue->available > now) continue;
    current = issue.get();
    if (!forecast_watermark_ || issue->available > *forecast_watermark_) forecast_watermark_ = issue->available;
  }
  if (forecast_watermark_) {
    std::erase_if(forecasts_, [&](const auto& issue) {
      return issue.get() != current && issue->available <= now &&
          elapsed(*forecast_watermark_, issue->available) > forecast_retention_.duration.count();
    });
  }
  const auto entries = [](const auto& issue) { return issue->samples.size() + issue->events.size(); };
  forecast_entries_ = 0;
  for (const auto& issue : forecasts_) forecast_entries_ += entries(issue);
  std::size_t remove = 0;
  while (forecasts_.size() - remove > forecast_retention_.max_issues ||
         forecast_entries_ > forecast_retention_.sample_budget) {
    forecast_entries_ -= entries(forecasts_[remove++]);
  }
  forecasts_.erase(forecasts_.begin(), forecasts_.begin() + remove);

  activations_.clear();
  for (std::size_t i = 0; i < forecasts_.size(); ++i)
    activations_.push_back({forecasts_[i]->available, i});
  std::sort(activations_.begin(), activations_.end(), [](const Activation& a, const Activation& b) {
    return a.time != b.time ? a.time < b.time : a.index > b.index;
  });
  // Keep only transitions to a newer generation or to its later revision.
  auto last = activations_.begin();
  for (const auto& activation : activations_) {
    if (last == activations_.begin() || activation.index > std::prev(last)->index)
      *last++ = activation;
  }
  activations_.erase(last, activations_.end());
}

bool TimeSeriesChart::set_forecast_retention(ForecastRetention retention) {
  if (!valid_duration(retention.duration) || retention.max_issues == 0 || retention.max_issues > 512 ||
      retention.sample_budget == 0 || retention.sample_budget > max_samples) return false;
  const auto now = display_now();
  forecast_retention_ = retention;
  prune_forecasts(now);
  data_changed();
  return true;
}

void TimeSeriesChart::clear_forecast() {
  forecasts_.clear();
  activations_.clear();
  forecast_watermark_.reset();
  forecast_entries_ = 0;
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
  retention_anchor_.reset();
  history_index_.clear();
  cursor_.reset();
  manual_set_ = false;
  reset_view();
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
  manual_set_ = false;
  reset_view();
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
  if (!accepts_domain(domain) || (clock_mode_ == ClockMode::manual && manual_set_ && now < *cursor_))
    return false;
  if (clock_mode_ == ClockMode::manual && manual_set_ && cursor_ == now) return true;
  domain_ = domain;
  clock_mode_ = ClockMode::manual;
  manual_set_ = true;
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
  reset_view();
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

TimePoint TimeSeriesChart::display_now(Domain domain) const {
  if (clock_mode_ != ClockMode::live) {
    const auto cursor = cursor_.value_or(TimePoint{});
    return replay_running_
        ? shifted(cursor, std::max(0.0, elapsed(monotonic_now(), replay_origin_)) * replay_rate_)
        : cursor;
  }
  if (domain == Domain::absolute) {
    const auto now = sources_.absolute ? sources_.absolute()
        : std::chrono::time_point_cast<WallTime::duration>(std::chrono::system_clock::now());
    return TimePoint(now.time_since_epoch());
  }
  return monotonic_now();
}

std::vector<TimeSeriesChart::Activation>::const_iterator TimeSeriesChart::next_activation(TimePoint now) const {
  return std::upper_bound(activations_.begin(), activations_.end(), now,
      [](TimePoint time, const Activation& activation) { return time < activation.time; });
}

const TimeSeriesChart::Forecast* TimeSeriesChart::forecast_at(TimePoint now) const {
  const auto next = next_activation(now);
  return next == activations_.begin() ? nullptr : forecasts_[std::prev(next)->index].get();
}

bool TimeSeriesChart::forecast_active(const Forecast* forecast, TimePoint now) const {
  return forecast && forecast->has_content && now >= forecast->available &&
      (!forecast->expires || now < *forecast->expires) && now <= forecast->samples.back().time;
}

bool TimeSeriesChart::has_active_forecast() const {
  const auto now = display_now();
  return forecast_active(forecast_at(now), now);
}

void TimeSeriesChart::set_absolute_label_refresh(AbsoluteLabelRefresh policy) {
  if (policy != AbsoluteLabelRefresh::with_data && policy != AbsoluteLabelRefresh::always &&
      policy != AbsoluteLabelRefresh::on_redraw) return;
  label_refresh_ = policy;
  data_changed();
}

void TimeSeriesChart::plan_clock_redraw(TimePoint now, TimePoint ui_now, View view, const Sample* latest,
                                       bool history_trace_visible, const Forecast* issue, bool forecast_trace_visible,
                                       std::optional<TimePoint> next_visible_forecast) const {
  if (!get_mapped()) return;
  const bool following = following_clock();
  if (!following && return_at_) set_content_deadline(*return_at_);
  if (clock_mode_ == ClockMode::manual || (clock_mode_ == ClockMode::replay && !replay_running_) ||
      now == TimePoint::max()) return;

  const long double rate = replay_running_ ? replay_rate_ : 1.0;
  const bool forecast_layout = future_window_ > Seconds::zero();
  const bool active = forecast_layout && forecast_active(issue, now);
  const auto upcoming = next_activation(now);
  const auto schedule_after = [&](long double seconds) {
    const auto next = shifted(ui_now, std::max(seconds / rate, 0.001L));
    if (next > ui_now) set_content_deadline(next);
  };
  const auto boundary = [&](TimePoint time) {
    if (time > now) schedule_after(elapsed(time, now));
  };

  if (forecast_layout && upcoming != activations_.end()) boundary(upcoming->time);
  if (active) {
    if (issue->expires) boundary(*issue->expires);
    if (issue->samples.back().time != TimePoint::max())
      boundary(issue->samples.back().time + TimePoint::duration{1});
    if (following && !forecast_trace_visible && next_visible_forecast)
      boundary(shifted(*next_visible_forecast, -view.last));
  }
  const auto future = std::upper_bound(samples_.begin(), samples_.end(), now,
      [](TimePoint time, const Sample& sample) { return time < sample.time; });
  if (future != samples_.end() && (following || view.last >= 0)) boundary(future->time);
  if (following && latest) {
    const auto last = shifted(latest->time, -view.first);
    if (last < TimePoint::max()) boundary(last + TimePoint::duration{1});
  }

  if ((history_trace_visible && following) || forecast_trace_visible) {
    // An upper bound of 25 Hz in real time, with slower redraws for wide windows.
    const auto pixels = static_cast<long double>(std::max(1, get_width())) * get_scale_factor();
    schedule_after(std::max(0.04L * rate, view.span() / pixels));
  }
  if (domain_ == Domain::absolute && forecast_layout &&
      (label_refresh_ == AbsoluteLabelRefresh::always ||
       (label_refresh_ == AbsoluteLabelRefresh::with_data && (history_trace_visible || forecast_trace_visible))) &&
      following) {
    const auto epoch = std::chrono::duration<long double>(now.time_since_epoch()).count();
    for (const auto offset : {view.first, view.last}) {
      const long double within_minute = std::fmod(epoch + offset, 60.0L);
      schedule_after(within_minute < 0 ? -within_minute : 60.0L - within_minute);
    }
  }
}

TimePoint TimeSeriesChart::shift_time(TimePoint time, long double seconds) const { return shifted(time, seconds); }

std::optional<double> TimeSeriesChart::interpolate(const Sample& a, const Sample& b, double fraction) const {
  const auto first = trace_value(a);
  const auto last = trace_value(b);
  if (!first || !last) return std::nullopt;
  if (options_.scale == Scale::bearing_degrees && std::abs(*last - *first) > 180.0)
    return normalize_bearing(*first + *normalize_relative(*last - *first) * fraction);
  return std::lerp(*first, *last, fraction);
}

std::optional<TimeSeriesChart::Inspection> TimeSeriesChart::inspect_at(TimePoint time) const {
  return domain_ == Domain::monotonic ? inspect(time, display_now()) : std::nullopt;
}

std::optional<TimeSeriesChart::Inspection> TimeSeriesChart::inspect_at(WallTime time) const {
  return domain_ == Domain::absolute ? inspect(TimePoint(time.time_since_epoch()), display_now()) : std::nullopt;
}

std::optional<TimeSeriesChart::Inspection> TimeSeriesChart::inspect(TimePoint time, TimePoint now) const {
  const auto timestamp = [&](TimePoint time) -> Timestamp {
    if (domain_ == Domain::absolute) return WallTime(time.time_since_epoch());
    return time;
  };
  if (time <= now) {
    auto end = std::upper_bound(samples_.begin(), samples_.end(), now,
        [](TimePoint point, const Sample& sample) { return point < sample.time; });
    auto next = std::lower_bound(samples_.begin(), end, time,
        [](const Sample& sample, TimePoint point) { return sample.time < point; });
    if (next == end) return std::nullopt;
    if (next->time != time) {
      if (next == samples_.begin() || !plot_value(*next) || !plot_value(*std::prev(next))) return std::nullopt;
      if (elapsed(time, std::prev(next)->time) <= elapsed(next->time, time)) --next;
    }
    const auto value = trace_value(*next);
    if (!value) return std::nullopt;
    return Inspection{timestamp(next->time), *value, false, false, next->quality, next->received};
  }
  const auto* issue = forecast_at(now);
  if (!forecast_active(issue, now)) return std::nullopt;
  const auto next = std::lower_bound(issue->samples.begin(), issue->samples.end(), time,
      [](const Sample& sample, TimePoint point) { return sample.time < point; });
  if (next == issue->samples.end()) return std::nullopt;
  const bool interpolated = next->time != time;
  if (interpolated && next == issue->samples.begin()) return std::nullopt;
  const auto value = interpolated ? interpolate(*std::prev(next), *next,
      elapsed(time, std::prev(next)->time) / elapsed(next->time, std::prev(next)->time)) : trace_value(*next);
  if (!value) return std::nullopt;
  return Inspection{timestamp(time), *value, true, interpolated, DataQuality::estimated, {},
                    timestamp(issue->generated), timestamp(issue->available)};
}

std::optional<double> TimeSeriesChart::latest_plotted_value() const {
  return samples_.empty() ? std::nullopt : samples_.back().plotted;
}

void TimeSeriesChart::trim() {
  if (samples_.empty()) return;
  const auto reference = samples_.back().time;
  while (!samples_.empty() && (samples_.size() > capacity_ ||
         elapsed(reference, samples_.front().time) > retention_.value_or(window_).count())) {
    if (options_.scale == Scale::continuous_degrees) retention_anchor_ = samples_.front();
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
  const auto ui_now = ReadingClock::now();
  const auto now = display_now();
  const auto view = viewport(now);
  const auto* forecast = forecast_at(now);
  const bool active = forecast_active(forecast, now);
  const auto& unit = options_.unit;
  const int precision = options_.decimals;
  const auto history_limit = std::min(0.0L, view.last);
  const auto history_end = std::partition_point(samples_.begin(), samples_.end(),
      [&](const Sample& sample) { return elapsed(sample.time, now) <= history_limit; });
  const auto history_begin = std::partition_point(samples_.begin(), history_end,
      [&](const Sample& sample) { return elapsed(sample.time, now) < view.first; });
  const auto* latest = history_begin != history_end ? &*std::prev(history_end) : nullptr;
  const auto latest_value = latest ? trace_value(*latest) : std::nullopt;
  auto status = latest ? latest->quality : DataQuality::unavailable;
  if (latest && clock_mode_ == ClockMode::live && following_clock())
    status = quality(Reading<double>{latest->raw, latest->received, latest->quality});
  if (latest && latest->plotted && !latest_value) status = DataQuality::invalid;
  auto readout = latest_value ? number(*latest_value, precision) + unit : quality_text(status);
  if (latest_value) readout += status_suffix(status);
  if (latest_value && fixed_range_ && (*latest_value < fixed_range_->first || *latest_value > fixed_range_->second))
    readout += " LIMIT";

  label(cr, s, !forecasts_.empty() && !options_.forecast_title.empty() ? options_.forecast_title : options_.title,
        {16, 22}, 14, s.text, Align::left, true, 245);
  label(cr, s, readout, {404, 22}, 17, status == DataQuality::valid ? accent : quality_color(s, status),
        Align::right, true, 131);

  const bool forecast_layout = future_window_ > Seconds::zero();
  const bool show_future = forecast_layout && view.last > 0;
  const auto offset_x = [&](long double offset) {
    const auto fraction = std::clamp((offset - view.first) / view.span(), 0.0L, 1.0L);
    return std::lerp(left, right, static_cast<double>(fraction));
  };
  const double now_x = offset_x(0.0L);
  const auto to_x = [&](TimePoint time) { return offset_x(elapsed(time, now)); };
  if (show_future) {
    color(cr, s.forecast, s.forecast_opacity);
    cr->rectangle(now_x, top, right - now_x, bottom - top);
    cr->fill();
  }

  auto forecast_begin = std::vector<Sample>::const_iterator{};
  auto forecast_end = std::vector<Sample>::const_iterator{};
  auto events_begin = std::vector<ForecastEvent>::const_iterator{};
  auto events_end = std::vector<ForecastEvent>::const_iterator{};
  const auto event_time = [](const ForecastEvent& event) { return TimePoint(event.valid_at.time_since_epoch()); };
  const auto event_value = [&](const ForecastEvent& event) {
    const auto time = event_time(event);
    const Sample* anchor = nullptr;
    if (options_.scale == Scale::continuous_degrees) {
      const auto next = std::lower_bound(forecast->samples.begin(), forecast->samples.end(), time,
          [](const Sample& sample, TimePoint time) { return sample.time < time; });
      if (next != forecast->samples.end() && next->time == time && next->plotted)
        anchor = &*next;
      else if (next != forecast->samples.begin() && std::prev(next)->plotted)
        anchor = &*std::prev(next);
      else if (next != forecast->samples.end() && next->plotted)
        anchor = &*next;
    }
    return trace_value(make_sample(time, event.value, anchor));
  };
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
    bool has_values = false;
    index.visit(static_cast<std::size_t>(begin - samples.begin()), static_cast<std::size_t>(end - samples.begin()),
        [&](const auto& block, std::size_t) {
          if (block.valid) {
            include(block.minimum);
            include(block.maximum);
            has_values = true;
          }
          return true;
        }, [&](std::size_t i) {
          const auto value = plot_value(samples[i]);
          include(value);
          has_values |= value.has_value();
        });
    return has_values;
  };
  const bool history_trace_visible = fit(samples_, history_index_, history_begin, history_end);
  bool forecast_trace_visible = false;
  std::optional<TimePoint> next_visible_forecast;
  if (active && show_future) {
    const auto leading = std::max(0.0L, view.first);
    forecast_begin = std::partition_point(forecast->samples.begin(), forecast->samples.end(),
        [&](const Sample& sample) { return elapsed(sample.time, now) < leading; });
    forecast_end = std::partition_point(forecast_begin, forecast->samples.end(),
        [&](const Sample& sample) { return elapsed(sample.time, now) <= view.last; });
    const auto clip_segment = [&](const Sample& before, const Sample& after,
                                  long double offset, double x) -> std::optional<detail::TracePoint> {
      const double duration = elapsed(after.time, before.time);
      if (duration <= 0) return std::nullopt;
      const auto fraction = static_cast<double>((offset - elapsed(before.time, now)) / duration);
      if (fraction <= 0 || fraction >= 1) return std::nullopt;
      const auto value = interpolate(before, after, fraction);
      include(value);
      return value ? std::optional{detail::TracePoint{x, *value}} : std::nullopt;
    };
    if (forecast_begin != forecast->samples.begin() && forecast_begin != forecast->samples.end())
      forecast_entry = clip_segment(*std::prev(forecast_begin), *forecast_begin, leading, offset_x(leading));
    if (forecast_end != forecast->samples.begin() && forecast_end != forecast->samples.end())
      forecast_exit = clip_segment(*std::prev(forecast_end), *forecast_end, view.last, right);
    forecast_trace_visible = fit(forecast->samples, forecast->index, forecast_begin, forecast_end) ||
        forecast_entry.has_value() || forecast_exit.has_value();
    events_begin = std::partition_point(forecast->events.begin(), forecast->events.end(),
        [&](const ForecastEvent& event) { return elapsed(event_time(event), now) < leading; });
    events_end = std::partition_point(events_begin, forecast->events.end(),
        [&](const ForecastEvent& event) { return elapsed(event_time(event), now) <= view.last; });
    if (!has_points)
      for (auto event = events_begin; event != events_end; ++event) include(event_value(*event));
    forecast_trace_visible = forecast_trace_visible || std::any_of(events_begin, events_end,
        [&](const ForecastEvent& event) { return event_value(event).has_value(); });
    if (!forecast_trace_visible && get_mapped()) {
      const auto next = std::partition_point(forecast->signal_starts.begin(), forecast->signal_starts.end(),
          [&](TimePoint time) { return elapsed(time, now) <= view.last; });
      if (next != forecast->signal_starts.end()) next_visible_forecast = *next;
      if (events_end != forecast->events.end() &&
          (!next_visible_forecast || event_time(*events_end) < *next_visible_forecast))
        next_visible_forecast = event_time(*events_end);
    }
  }
  plan_clock_redraw(now, ui_now, view, latest, history_trace_visible, forecast, forecast_trace_visible,
                    next_visible_forecast);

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
  const bool dates = view.span() >= 86400.0L;
  const auto time_label = [&](long double offset) {
    if (local) return local_label(now, offset, dates);
    if (offset == 0.0L) return std::string("NOW");
    return (offset < 0 ? "−" : "+") + relative_label(static_cast<double>(std::abs(offset)));
  };
  label(cr, s, time_label(view.first), {left, 178}, 10, s.muted, Align::left);
  if (forecast_layout) {
    if (view.first <= 0 && view.last >= 0) {
      line(cr, {now_x, top}, {now_x, bottom}, 1.3, s.tick);
      label(cr, s, "NOW", {std::clamp(now_x, left + 10, right - 10), 168}, 9, s.text);
    }
    label(cr, s, time_label(view.last), {right, 178}, 10, s.muted, Align::right);
    const char* legend = "NO FORECAST";
    if (active) legend = "MEASURED / FORECAST (DASHED)";
    else if (!forecast && next_activation(now) != activations_.end()) legend = "FORECAST NOT YET VALID";
    else if (forecast && forecast->has_content) legend = "FORECAST EXPIRED";
    label(cr, s, reference_.empty() ? legend : reference_ + " · " + legend,
          {std::midpoint(left, right), 192}, 9, s.muted, Align::center, false, right - left);
  } else {
    label(cr, s, time_label(std::midpoint(view.first, view.last)), {std::midpoint(left, right), 178}, 10, s.muted);
    label(cr, s, time_label(view.last), {right, 178}, 10, s.muted, Align::right);
    label(cr, s, reference_, {std::midpoint(left, right), 192}, 9, s.muted);
  }

  if (!has_points) {
    set_accessible_readout(readout, status);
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
    detail::decimate_trace(pixel_scale, bearings, [&](const auto& consume, const auto& fits_bearing_run) {
      const auto project = [&](std::size_t i) {
        const auto& sample = samples[i];
        const auto value = trace_value(sample);
        consume(value ? std::optional{detail::TracePoint{to_x(sample.time), *value}} : std::nullopt);
      };
      index.visit_decimated(static_cast<std::size_t>(begin - samples.begin()),
          static_cast<std::size_t>(end - samples.begin()),
          [&](std::size_t first, std::size_t last, double low, double high) {
            if (bearings && (low < 0 || high >= 360.0 || high - low > 180.0)) return false;
            const auto first_x = to_x(samples[first].time);
            return std::floor(first_x * pixel_scale) == std::floor(to_x(samples[last].time) * pixel_scale) &&
                (!bearings || fits_bearing_run(first_x, low, high));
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
  if (latest_value && has_indicator(status)) dot(cr, {to_x(latest->time), to_y(*latest_value)}, 2.8, accent);
  if (active && show_future) {
    constexpr double dashes[]{5.0, 3.0};
    cairo_set_dash(cr->cobj(), dashes, 2, 0);
    draw_trace(forecast->samples, forecast->index, forecast_begin, forecast_end, s.forecast, forecast_entry, forecast_exit);
    cairo_set_dash(cr->cobj(), nullptr, 0, 0);
    double last_peak = now_x - 52;
    double last_trough = now_x - 52;
    for (auto event = events_begin; event != events_end; ++event) {
      const auto value = event_value(*event);
      if (!value) continue;
      const double x = to_x(event_time(*event)), y = to_y(*value);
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
  std::string accessible = readout;
  if (cursor_fraction_ && (!return_at_ || !following_clock())) {
    const auto requested = shifted(now, view.first + *cursor_fraction_ * view.span());
    const auto item = inspect(requested, now);
    const auto x = offset_x(view.first + *cursor_fraction_ * view.span());
    line(cr, {x, top}, {x, bottom}, 1.0, s.muted);
    if (item) {
      const auto stamp = std::visit([](auto time) { return TimePoint(time.time_since_epoch()); }, item->time);
      const std::string when = domain_ == Domain::absolute
          ? local_label(stamp, 0, true, true) : time_label(elapsed(stamp, now));
      const char* provenance = item->predicted
          ? (item->interpolated ? "FORECAST INTERPOLATED" : "FORECAST")
          : (item->quality == DataQuality::estimated ? "ESTIMATED" : "MEASURED");
      const auto text = std::string(provenance) + " · " + when + " · " + number(item->value, precision) + unit;
      dot(cr, {to_x(stamp), to_y(item->value)}, 3, item->predicted ? s.forecast : accent);
      rounded_rect(cr, left + 4, top + 3, right - left - 8, 18, 4);
      color(cr, s.panel, 0.94);
      cr->fill();
      label(cr, s, text, {std::midpoint(left, right), top + 12}, 10, s.text, Align::center, true, right - left - 14);
      accessible = text;
      status = DataQuality::valid;
    }
  }
  set_accessible_readout(accessible, status);
  cr->restore();
}

} // namespace gtk_gauges
