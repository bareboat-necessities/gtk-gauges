#pragma once

#include "marine_gauges.hpp"
#include "trace_index.hpp"

#include <chrono>
#include <cstddef>
#include <deque>
#include <functional>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <utility>
#include <vector>
#include <variant>
#include <gtkmm/eventcontroller.h>

namespace gtk_gauges {

class TimeSeriesChart : public MarineGauge {
public:
  using TimePoint = ReadingClock::time_point;
  using WallTime = std::chrono::time_point<std::chrono::system_clock, TimePoint::duration>;
  using Seconds = std::chrono::duration<double>;
  enum class Scale { automatic, symmetric_zero, continuous_degrees, bearing_degrees };
  enum class ClockMode { live, manual, replay };
  struct ClockSources {
    std::function<TimePoint()> monotonic;
    std::function<WallTime()> absolute;
  };
  enum class AbsoluteLabelRefresh { with_data, always, on_redraw };
  void set_absolute_label_refresh(AbsoluteLabelRefresh policy);
  enum class Accent { blue, green, amber };

  struct Options {
    std::string title;
    std::string unit;
    double minimum_half_range = 0.1;
    int decimals = 2;
    Scale scale = Scale::automatic;
    Accent accent = Accent::blue;
    bool increasing_downward = false;
    std::string forecast_title = {};
  };

  explicit TimeSeriesChart(Options options);
  ~TimeSeriesChart() override;

  using Timestamp = std::variant<TimePoint, WallTime>;
  struct Inspection {
    Timestamp time;
    double value;
    bool predicted;
    bool interpolated;
    DataQuality quality = DataQuality::valid;
    std::optional<ReadingClock::time_point> received_at = {};
    std::optional<Timestamp> forecast_generated_at = {};
    std::optional<Timestamp> forecast_available_at = {};
  };

  void set_interaction_enabled(bool enabled);
  void set_return_to_live_after(Seconds delay);
  bool zoom_view(double factor, double anchor_fraction = 0.5);
  bool pan_view(double fraction);
  void reset_view();
  bool following_clock() const;
  std::optional<Inspection> inspect_at(TimePoint time) const;
  std::optional<Inspection> inspect_at(WallTime time) const;

  // Monotonic samples are ordered. UTC observations may be backfilled within
  // retention. Matching timestamps replace readings; missing values break the trace.
  virtual bool append_sample(TimePoint time, std::optional<double> value);
  bool append_observation(WallTime time, std::optional<double> value);
  bool append_observation_reading(WallTime time, Reading<double> value);
  struct Observation {
    WallTime time;
    Reading<double> reading;
  };
  // Last occurrence of a timestamp wins. Entries outside retention are discarded.
  bool append_observations(std::span<const Observation> observations);
  void set_window(Seconds duration);
  void set_future_window(Seconds duration);
  // Retention defaults to the configured history window. A longer retention
  // enables inspection and replay outside that window.
  void set_history_retention(Seconds duration);
  void set_sample_capacity(std::size_t capacity);
  bool set_vertical_range(double low, double high);
  void clear_vertical_range();
  void clear();

  void set_clock_mode(ClockMode mode);
  ClockMode clock_mode() const { return clock_mode_; }
  void set_clock_sources(ClockSources sources);
  std::optional<TimePoint> monotonic_display_time() const;
  std::optional<WallTime> absolute_display_time() const;

  // Selects manual mode; subsequent calls in that mode must be nondecreasing.
  bool advance_display_time(TimePoint now);
  bool advance_display_time(WallTime now);
  bool seek(TimePoint time);
  bool seek(WallTime time);
  bool resume_replay(double rate = 1.0);
  void pause_replay();
  bool replay_running() const { return replay_running_; }

  struct TimedValue {
    TimePoint time;
    std::optional<double> value;
  };

  // Compatibility overload for charts on a monotonic timeline.
  bool set_forecast(TimePoint now, Seconds horizon, const std::vector<TimedValue>& values);

  struct Prediction {
    WallTime valid_at;
    std::optional<double> value;
  };
  struct ForecastIssue {
    WallTime generated_at;
    WallTime expires_at;
    std::optional<WallTime> available_at = {};
  };
  enum class EventKind { high_tide, low_tide, current_maximum, current_minimum, slack_water };
  struct ForecastEvent {
    WallTime valid_at;
    double value;
    EventKind kind;
  };
  bool set_predictions(ForecastIssue issue, const std::vector<Prediction>& values,
                       const std::vector<ForecastEvent>& events = {});
  struct ForecastRetention {
    Seconds duration = std::chrono::days(7);
    std::size_t max_issues = 32;
    std::size_t sample_budget = 250000; // Predictions and event annotations combined.
  };
  bool set_forecast_retention(ForecastRetention retention);
  std::size_t forecast_issue_count() const { return forecasts_.size(); }
  std::size_t forecast_sample_count() const { return forecast_entries_; }
  void clear_forecast();
  bool has_active_forecast() const;
  std::size_t sample_count() const { return samples_.size(); }
  std::optional<double> latest_plotted_value() const;

protected:
  virtual std::optional<double> prepare_value(std::optional<double> value) const;
  virtual std::optional<double> display_value(std::optional<double> value) const;
  void invalidate_display_projection();
  void set_display_units(std::string unit);
  void set_axis_reference(std::string reference);

private:
  enum class Domain { unset, monotonic, absolute };
  struct Sample {
    TimePoint time;
    std::optional<double> raw;
    std::optional<double> plotted;
    ReadingClock::time_point received{};
    DataQuality quality = DataQuality::unavailable;
  };
  struct Forecast {
    TimePoint generated;
    TimePoint available;
    std::optional<TimePoint> expires;
    std::vector<Sample> samples;
    std::vector<ForecastEvent> events;
    detail::TraceIndex index;
    std::vector<TimePoint> signal_starts;
    bool has_content = false;
  };

  std::optional<double> plot_value(const Sample& sample) const;
  std::optional<double> trace_value(const Sample& sample) const;
  void rebuild_history_index();
  void build_forecast_index(Forecast& forecast);
  bool accepts_domain(Domain domain) const;
  bool append(Domain domain, TimePoint time, Reading<double> reading);
  bool backfill(TimePoint time, Reading<double> reading);
  bool advance(Domain domain, TimePoint now);
  bool seek(Domain domain, TimePoint time);
  TimePoint monotonic_now() const;
  void store_forecast(Domain domain, Forecast forecast);
  void prune_forecasts(TimePoint now);
  struct Activation {
    TimePoint time;
    std::size_t index;
  };
  std::vector<Activation>::const_iterator next_activation(TimePoint now) const;
  const Forecast* forecast_at(TimePoint now) const;
  bool forecast_active(const Forecast* forecast, TimePoint now) const;
  static constexpr double chart_width = 420, chart_height = 200;
  static constexpr double left = 65, right = 398, top = 43, bottom = 161;
  struct View {
    long double first;
    long double last;
    long double span() const { return last - first; }
  };
  View viewport(TimePoint now) const;
  void plan_clock_redraw(TimePoint now, TimePoint ui_now, View view, const Sample* latest,
                         bool history_trace_visible, const Forecast* issue, bool forecast_trace_visible,
                         std::optional<TimePoint> next_visible_forecast) const;
  TimePoint clamp_view_start(TimePoint first, TimePoint now) const;
  TimePoint shift_time(TimePoint time, long double seconds) const;
  void touch_view();
  std::optional<Inspection> inspect(TimePoint time, TimePoint now) const;
  std::optional<double> interpolate(const Sample& a, const Sample& b, double fraction) const;
  std::optional<double> pointer_fraction(double x, double y) const;
  void move_cursor(std::optional<double> fraction);
  void detach_controllers();
  Sample make_sample(TimePoint time, std::optional<double> value, const Sample* anchor,
                     DataQuality quality = DataQuality::valid) const;
  void unwrap(Sample& sample, const Sample* anchor) const;
  const Sample* anchor_at(TimePoint time) const;
  TimePoint display_now() const { return display_now(domain_); }
  TimePoint display_now(Domain domain) const;
  void trim();
  void draw(const Context& cr) const override;
  void draw_static(const Context& cr) const override;

  Options options_;
  Seconds window_{20.0};
  Seconds future_window_{};
  std::optional<Seconds> retention_;
  std::size_t capacity_ = 12000;
  std::deque<Sample> samples_;
  std::optional<Sample> retention_anchor_;
  detail::TraceIndex history_index_;
  ForecastRetention forecast_retention_;
  std::vector<std::unique_ptr<Forecast>> forecasts_;
  std::vector<Activation> activations_;
  std::optional<TimePoint> forecast_watermark_;
  std::size_t forecast_entries_ = 0;
  std::optional<TimePoint> cursor_;
  TimePoint replay_origin_{};
  double replay_rate_ = 1.0;
  bool manual_set_ = false;
  bool replay_running_ = false;
  ClockMode clock_mode_ = ClockMode::live;
  ClockSources sources_;
  AbsoluteLabelRefresh label_refresh_ = AbsoluteLabelRefresh::with_data;
  std::optional<std::pair<double, double>> fixed_range_;
  std::string reference_;
  Domain domain_ = Domain::unset;
  std::optional<TimePoint> view_start_;
  double view_scale_ = 1.0;
  Seconds return_delay_{30.0};
  std::optional<TimePoint> return_at_;
  std::optional<double> cursor_fraction_;
  std::vector<Glib::RefPtr<Gtk::EventController>> controllers_;
  std::vector<sigc::connection> controller_connections_;
  double drag_offset_ = 0.0;
  double pinch_scale_ = 1.0;
};

} // namespace gtk_gauges
