#include "gtk_gauges.hpp"

#include <gtk/gtk.h>
#include <gtkmm/application.h>
#include <gtkmm/grid.h>
#include <gtkmm/window.h>

#include "chart_decimation.hpp"
#if __has_include("refresh_scheduler.hpp")
#define GTK_GAUGES_DEADLINE_REFRESH 1
#else
#define GTK_GAUGES_DEADLINE_REFRESH 0
#endif

#include <algorithm>
#include <array>
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <random>
#include <string_view>
#include <string>
#include <vector>
#if defined(__linux__)
#include <unistd.h>
#endif

using namespace gtk_gauges;
using namespace std::chrono_literals;

class Frame {
public:
  explicit Frame(int scale)
      : surface_(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1440 * scale, 900 * scale)),
        cr_(cairo_create(surface_)) {
    cairo_surface_set_device_scale(surface_, scale, scale);
  }
  ~Frame() { cairo_destroy(cr_); cairo_surface_destroy(surface_); }

  void draw(Gtk::Widget& widget, int w, int h, int x = 0, int y = 0) {
    auto* raw = widget.gobj();
    if (gtk_widget_get_width(raw) != w || gtk_widget_get_height(raw) != h)
      gtk_widget_allocate(raw, w, h, -1, nullptr);
    auto* snapshot = gtk_snapshot_new();
    GTK_WIDGET_GET_CLASS(raw)->snapshot(raw, snapshot);
    if (auto* node = gtk_snapshot_free_to_node(snapshot)) {
      cairo_save(cr_);
      cairo_translate(cr_, x, y);
      gsk_render_node_draw(node, cr_);
      cairo_restore(cr_);
      gsk_render_node_unref(node);
    }
  }

  void png(const std::string& path) {
    if (cairo_surface_write_to_png(surface_, path.c_str()) != CAIRO_STATUS_SUCCESS) std::abort();
  }
private:
  cairo_surface_t* surface_;
  cairo_t* cr_;
};

template<class Work>
void benchmark(const char* name, int repetitions, Work work) {
  for (int i = 0; i < 5; ++i) work(i);
  std::vector<double> latency;
  latency.reserve(repetitions);
  const auto wall = ReadingClock::now();
  const auto cpu = std::clock();
  for (int i = 0; i < repetitions; ++i) {
    const auto start = ReadingClock::now();
    work(i);
    latency.push_back(std::chrono::duration<double, std::micro>(ReadingClock::now() - start).count());
  }
  const double cpu_per_op = (std::clock() - cpu) * 1e6 / CLOCKS_PER_SEC / repetitions;
  const auto wall_per_op = std::chrono::duration<double, std::micro>(ReadingClock::now() - wall).count() / repetitions;
  std::sort(latency.begin(), latency.end());
  std::printf("%-28s %10.2f %10.2f %10.2f %10.2f %10.2f\n", name, cpu_per_op, wall_per_op,
      latency[latency.size() / 2], latency[static_cast<std::size_t>(std::ceil(latency.size() * 0.95)) - 1], latency.back());
}

void chart_history(Frame& frame, int count, int pattern) {
  const auto origin = TimeSeriesChart::TimePoint{} + 1h;
  TimeSeriesChart chart({"HISTORY", " m"});
  chart.set_sample_capacity(250000);
  chart.set_window(30min);
  auto time = origin;
  for (int i = 0; i < count; ++i) {
    const auto value = pattern == 2 && i % 43 == 0 ? std::optional<double>{} :
        std::optional{std::sin(i * 0.02) + (i % 101 == 0 ? 4.0 : 0.0)};
    time += pattern == 0 ? 5ms : (1 + i % 9) * 1ms;
    chart.append_sample(time, value);
  }
  chart.advance_display_time(time);
  const auto title = "history " + std::to_string(count) + (pattern == 1 ? " irregular" : pattern == 2 ? " gaps" : "");
  benchmark(title.c_str(), 24, [&](int) { frame.draw(chart, 420, 200); });
#if GTK_GAUGES_DEADLINE_REFRESH
  if (pattern == 0 && count == 250000) {
    chart.set_return_to_live_after(0s);
    benchmark("zoom/pan 250000", 24, [&](int i) {
      chart.reset_view();
      chart.zoom_view(4.0, 0.25 + (i % 8) * 0.08);
      chart.pan_view(-0.15);
      frame.draw(chart, 420, 200);
    });
  }
#endif
}

void trace_preparation(int count, int pattern, int scale = 1, bool profile_range = false) {
  std::vector<std::optional<detail::TracePoint>> points;
  points.reserve(count);
#if GTK_GAUGES_DEADLINE_REFRESH
  detail::TraceIndex index;
#endif
  for (int i = 0; i < count; ++i) {
    const double x = 333.0 * i / count + (pattern == 5 ? (i % 3) * 0.1 / count : 0.0);
    const double value = pattern == 3 ? 180.0 + 35.0 * std::sin(i * 0.007) :
        pattern == 4 ? (i % 2 ? 359.0 : 1.0) :
        pattern == 5 ? std::fmod(350 + 20 * std::sin(i * 0.015), 360.0) :
        std::sin(i * 0.02) + (i % 101 == 0 ? 4 : 0);
    const bool missing = pattern == 2 && i % 43 == 0;
    points.push_back(missing ? std::nullopt : std::optional{detail::TracePoint{x, value}});
#if GTK_GAUGES_DEADLINE_REFRESH
    index.append(i, missing ? std::nullopt : std::optional{value});
#endif
  }
  double checksum = 0;
  static constexpr const char* patterns[]{"", " irregular", " gaps", " bearing", " crossings", " current"};
  const auto name = "prepare " + std::to_string(count) + patterns[pattern];
  const bool bearings = pattern >= 3;
  benchmark(name.c_str(), 90, [&](int) {
    const auto emit = [&](std::optional<detail::TracePoint> point) { if (point) checksum += point->value + point->x; };
#if GTK_GAUGES_DEADLINE_REFRESH
#if defined(GTK_GAUGES_BASELINE)
    detail::decimate_trace(scale, bearings, [&](const auto& consume) {
      index.visit_decimated(0, points.size(), [&](std::size_t a, std::size_t b) {
        return !bearings && points[a] && points[b] &&
            std::floor(points[a]->x * scale) == std::floor(points[b]->x * scale);
      }, [&](std::size_t i) { consume(points[i]); });
    }, emit);
#else
    detail::decimate_trace(scale, bearings, [&](const auto& consume, const auto& fits) {
      index.visit_decimated(0, points.size(), [&](std::size_t a, std::size_t b, double low, double high) {
        if (bearings && high - low > 180.0) return false;
        return std::floor(points[a]->x * scale) == std::floor(points[b]->x * scale) &&
            (!bearings || fits(points[a]->x, low, high));
      }, [&](std::size_t i) { consume(points[i]); });
    }, emit);
#endif
#else
    detail::decimate_trace(points.begin(), points.end(), scale, bearings, [](auto point) { return point; }, emit);
#endif
  });
  if (profile_range && pattern == 0) {
    benchmark(("autorange " + std::to_string(count)).c_str(), 200, [&](int i) {
      double low = 0, high = 0;
      const auto include = [&](double value) { low = std::min(low, value); high = std::max(high, value); };
      index.visit(i, points.size() - i, [&](const auto& block, std::size_t) {
        if (block.valid) { include(block.minimum); include(block.maximum); }
        return true;
      }, [&](std::size_t k) { if (points[k]) include(points[k]->value); });
      checksum += high - low;
    });
  }
  if (!std::isfinite(checksum) || checksum == 0.0) std::abort();
}

struct InstrumentGroup {
  CircularGauge dial;
  CompassGauge compass;
  EnvironmentalGauge pressure{EnvironmentalMetric::pressure};
  MotionChart heave{MotionChart::Motion::heave};
  EnvironmentalChart tide{EnvironmentalMetric::tide_elevation};

  InstrumentGroup() {
    heave.set_sample_capacity(2400);
    heave.set_window(30s);
    tide.set_interaction_enabled(true);
  }

  std::array<GaugeWidget*, 5> widgets() { return {&dial, &compass, &pressure, &heave, &tide}; }

  int feed(int tick, TimeSeriesChart::TimePoint now) {
    heave.append_sample(now, tick % 89 == 0 ? std::nullopt : std::optional{std::sin(tick * 0.03)});
    if (tick % 8 == 0) {
      dial.set_value(tick % 100);
      compass.set_heading_deg(tick % 360);
    }
    if (tick % 200 == 0) pressure.set_reading(1013.0 + std::sin(tick * 0.002));
    return 1 + 2 * (tick % 8 == 0) + (tick % 200 == 0);
  }
};

class MappedDial : public CircularGauge {
public:
  mutable std::size_t frames = 0;
  mutable double last_painted = -1.0;
private:
  std::string readout_text(DataQuality quality) const override {
    ++frames;
    last_painted = raw_value().value_or(-1.0);
    return CircularGauge::readout_text(quality);
  }
};

void mapped_dashboard(int count) {
  Gtk::Window window;
  Gtk::Grid grid;
  std::vector<std::unique_ptr<MappedDial>> gauges;
  gauges.reserve(count);
#if GTK_GAUGES_DEADLINE_REFRESH
  auto scheduler = std::make_shared<RefreshScheduler>();
#endif
  for (int i = 0; i < count; ++i) {
    auto gauge = std::make_unique<MappedDial>();
    gauge->set_content_width(86);
    gauge->set_content_height(86);
    gauge->set_refresh_interval(i % 3 == 0 ? 40ms : i % 3 == 1 ? 90ms : 250ms);
#if GTK_GAUGES_DEADLINE_REFRESH
    gauge->set_refresh_scheduler(scheduler);
#endif
    grid.attach(*gauge, i % 10, i / 10);
    gauges.push_back(std::move(gauge));
  }
  window.set_child(grid);
  window.present();
  int deliveries = 0;
  auto next_update = ReadingClock::now();
  auto next_poll = next_update;
  const auto pump = [&](ReadingClock::time_point until, bool feed) {
    // The timeout stands in for a transport delivering batches to the GTK thread.
    // Quantization/catch-up preserves all simulated sensor sample times.
    struct Run {
      decltype(gauges)& gauges_;
      ReadingClock::time_point& next_update;
      ReadingClock::time_point& next_poll;
      ReadingClock::time_point until;
      int& deliveries;
      bool feed;
      bool finished = false;
    } run{gauges, next_update, next_poll, until, deliveries, feed};
    const auto wait_ms = std::chrono::ceil<std::chrono::milliseconds>(until - ReadingClock::now()).count();
    const guint interval = feed ? 5 :
#if GTK_GAUGES_DEADLINE_REFRESH
        static_cast<guint>(std::max<std::int64_t>(1, wait_ms));
#else
        std::min<guint>(40, static_cast<guint>(std::max<std::int64_t>(1, wait_ms)));
#endif
    g_timeout_add(interval, [](gpointer data) -> gboolean {
      auto& run = *static_cast<Run*>(data);
      const auto now = ReadingClock::now();
      if (now >= run.until) {
        run.finished = true;
        return G_SOURCE_REMOVE;
      }
      while (run.feed && run.next_update <= now) {
        for (std::size_t i = 0; i < run.gauges_.size(); ++i) {
          const int period = i % 3 == 0 ? 1 : i % 3 == 1 ? 8 : 200;
          if (run.deliveries % period == 0) run.gauges_[i]->set_value(run.deliveries % 100);
        }
        ++run.deliveries;
        run.next_update += 5ms;
      }
#if !GTK_GAUGES_DEADLINE_REFRESH
      if (now >= run.next_poll) {
        for (auto& gauge : run.gauges_) gauge->refresh(now);
        run.next_poll = now + 40ms;
      }
#endif
      return G_SOURCE_CONTINUE;
    }, &run);
    while (!run.finished) g_main_context_iteration(nullptr, true);
  };
  pump(ReadingClock::now() + 150ms, false);
  next_update = ReadingClock::now();
  const auto initial = std::clock();
  pump(next_update + 1100ms, true);
  const double busy_ms = 1000.0 * (std::clock() - initial) / CLOCKS_PER_SEC;
  const auto idle_start = std::clock();
  pump(ReadingClock::now() + 650ms, false);
  const double idle_ms = 1000.0 * (std::clock() - idle_start) / CLOCKS_PER_SEC;
  std::size_t frames = 0;
  for (const auto& gauge : gauges) frames += gauge->frames;
  std::printf("mapped %3d widgets: active %.2f ms CPU, drain/idle %.2f ms CPU, %zu paints, %d batches",
              count, busy_ms, idle_ms, frames, deliveries);
#if GTK_GAUGES_DEADLINE_REFRESH
  std::printf(", %zu scheduler wakes, %zu pending", scheduler->wakeup_count(), scheduler->pending_count());
#endif
  std::puts("");
}

void angular_history(Frame& frame) {
  MotionChart yaw(MotionChart::Motion::yaw);
  yaw.set_window(500s);
  yaw.set_sample_capacity(50000);
  const auto now = TimeSeriesChart::TimePoint{} + 1h;
  for (int i = 0; i < 50000; ++i)
    yaw.append_sample(now - 500s + i * 10ms, std::fmod(i * 0.25, 360.0));
  yaw.advance_display_time(now);
  benchmark("continuous yaw 50000", 32, [&](int) { frame.draw(yaw, 420, 200); });
  benchmark("resize chart 50000", 32, [&](int i) { frame.draw(yaw, 340 + i * 4, 180 + i); });
}

using Chart = TimeSeriesChart;
using Stamp = Chart::WallTime;
using Sample = std::pair<Stamp, Reading<double>>;

void import_profile(int trial) {
  if (trial < 1) std::abort();
  std::printf("import trial %d\n", trial);
  const auto origin = Stamp{} + 120h;
  const auto run = [&](int retained, int incoming, bool delayed, bool bulk, bool shuffled) {
    Chart chart({"YAW", "°", 5, 2, Chart::Scale::continuous_degrees});
    chart.set_window(24h);
    chart.set_sample_capacity(250000);
    chart.advance_display_time(origin + 1h);
    const auto time = [&](int index) { return origin + index * 2ms; };
    for (int i = 0; i < retained; ++i) chart.append_observation(time(i), i % 360);
    std::vector<Sample> values;
    for (int i = 0; i < incoming; ++i) {
      const auto at = delayed ? time(retained - incoming + i) + 1ms : time(retained + i);
      values.emplace_back(at, Reading<double>{double(i % 360), {}, DataQuality::valid});
    }
    if (shuffled) {
      std::mt19937 seed(1629);
      std::shuffle(values.begin(), values.end(), seed);
    }
#if !defined(GTK_GAUGES_BASELINE)
    std::vector<Chart::Observation> input;
    if (bulk) for (const auto& [at, reading] : values) input.push_back({at, reading});
#endif
    const auto start = ReadingClock::now();
    const auto cpu = std::clock();
#if !defined(GTK_GAUGES_BASELINE)
    if (bulk) {
      if (!chart.append_observations(input)) std::abort();
    } else
#endif
    {
      for (const auto& [at, reading] : values)
        if (!chart.append_observation_reading(at, reading)) std::abort();
    }
    const auto wall = std::chrono::duration<double, std::milli>(ReadingClock::now() - start).count();
    if (chart.sample_count() != static_cast<std::size_t>(std::min(250000, retained + incoming))) std::abort();
    std::printf("import %d + %d %s %s: %.3f ms CPU, %.3f ms wall\n", retained, incoming,
        delayed ? "delayed" : "ordered", bulk ? (shuffled ? "batch-unsorted" : "batch-sorted") : "individual",
        1000.0 * (std::clock() - cpu) / CLOCKS_PER_SEC, wall);
    std::fflush(stdout);
  };
  for (const int count : {100, 1000, 10000, 100000}) {
    const bool delayed = count < 100000;
    const int retained = delayed ? 250000 : 150000;
#if defined(GTK_GAUGES_BASELINE)
    run(retained, count, delayed, false, false);
#else
    for (int position = 0; position < 3; ++position) {
      const int strategy = ((trial - 1) % 3 + position) % 3;
      run(retained, count, delayed, strategy != 0, strategy == 2);
    }
#endif
  }
}

void pump_until(ReadingClock::time_point until) {
  bool elapsed = false;
  const auto delay = std::chrono::ceil<std::chrono::milliseconds>(until - ReadingClock::now()).count();
  g_timeout_add(static_cast<guint>(std::max<std::int64_t>(1, delay)), [](gpointer data) -> gboolean {
    *static_cast<bool*>(data) = true;
    return G_SOURCE_REMOVE;
  }, &elapsed);
  while (!elapsed) g_main_context_iteration(nullptr, true);
}

void expired_idle_profile() {
  const auto now = Stamp{} + 100h;
  Gtk::Window window;
  Chart chart({"TIDE", " m"});
  auto scheduler = std::make_shared<RefreshScheduler>();
  chart.set_refresh_scheduler(scheduler);
  chart.set_window(2h);
  chart.set_future_window(22h);
  chart.set_clock_mode(Chart::ClockMode::replay);
  chart.seek(now);
  chart.set_predictions({now - 2h, now - 1h}, {{now + 8h, 2}});
  chart.resume_replay(120);
  window.set_child(chart);
  window.present();
  pump_until(ReadingClock::now() + 200ms);
  const auto wakes = scheduler->wakeup_count();
  const auto cpu = std::clock();
  pump_until(ReadingClock::now() + 2200ms);
  std::printf("expired idle 2.2 s: %.3f ms CPU, %zu wakes, %zu pending\n",
      1000.0 * (std::clock() - cpu) / CLOCKS_PER_SEC, scheduler->wakeup_count() - wakes, scheduler->pending_count());
}

void mixed_dashboard(Frame& frame, int instruments) {
  std::vector<std::unique_ptr<InstrumentGroup>> groups;
  const auto origin = Chart::TimePoint{} + 100h;
  const auto utc = Stamp{} + 120h;
  for (int i = 0; i < instruments / 5; ++i) {
    auto group = std::make_unique<InstrumentGroup>();
    for (int j = 0; j < 2400; ++j) group->heave.append_sample(origin - 12s + j * 5ms, std::sin(j * 0.02));
    group->heave.advance_display_time(origin);
    group->tide.advance_display_time(utc);
    group->tide.append_observation(utc - 1min, 1);
    group->tide.set_predictions({utc, utc + 3h}, {{utc, 1}, {utc + 4h, 2}, {utc + 22h, 0.5}});
    groups.push_back(std::move(group));
  }
  int tick = 0;
  benchmark(("mixed dashboard " + std::to_string(instruments)).c_str(), 32, [&](int) {
    for (int j = 0; j < 8; ++j, ++tick)
      for (auto& group : groups) group->feed(tick, origin + tick * 5ms);
    int index = 0;
    for (auto& group : groups) {
      group->heave.advance_display_time(origin + (tick - 1) * 5ms);
      for (auto* widget : group->widgets()) {
        frame.draw(*widget, 140, 88, (index % 10) * 140, (index / 10) * 88);
        ++index;
      }
    }
  });
}

void ingestion_profile() {
  InstrumentGroup group;
  auto now = Chart::TimePoint{} + 100h;
  std::size_t measurements = 0;
  const auto cpu = std::clock();
  for (int tick = 0; tick < 400000; ++tick, now += 5ms)
    measurements += group.feed(tick, now);
  std::printf("mixed ingestion: %.3f us CPU per measurement (%zu measurements)\n",
              1e6 * (std::clock() - cpu) / CLOCKS_PER_SEC / measurements, measurements);
}

void direction_profile(Frame& frame, int count, bool noisy) {
  EnvironmentalChart direction(EnvironmentalMetric::current_direction);
  direction.set_sample_capacity(250000);
  direction.set_window(30min);
  direction.set_future_window(0s);
  const auto origin = Chart::TimePoint{} + 100h;
  auto time = origin;
  for (int i = 0; i < count; ++i) {
    time += (i % 11 + 1) * 1ms;
    const double angle = noisy ? (i % 2 ? 359.0 : 1.0) : 72.0 + 40 * std::sin(i * 0.004) + (i % 7);
    direction.append_sample(time, angle);
  }
  direction.advance_display_time(time);
  const auto name = std::string(noisy ? "bearing crossings " : "bearing frame ") + std::to_string(count);
  benchmark(name.c_str(), noisy ? 5 : 20, [&](int) { frame.draw(direction, 420, 200); });
}

int resident_kib() {
#if defined(__linux__)
  std::ifstream stat("/proc/self/statm");
  int pages = 0, resident = 0;
  if (stat >> pages >> resident) return resident * (sysconf(_SC_PAGESIZE) / 1024);
#endif
  return -1;
}

void forecast_profile(Frame& frame) {
  EnvironmentalChart current(EnvironmentalMetric::current_direction);
  const auto now = Stamp{} + 120h;
  current.set_clock_mode(Chart::ClockMode::replay);
  current.seek(now);
  std::vector<Chart::Prediction> points(31250);
  const auto initial_rss = resident_kib();
  for (int issue = 0; issue < 8; ++issue) {
    const auto start = now + issue * 1h;
    for (std::size_t i = 0; i < points.size(); ++i)
      points[i] = {start + i * 2s, 170.0 + 50 * std::sin(i * 0.035)};
    if (!current.set_predictions({start, start + 3h}, points)) std::abort();
  }
  const auto loaded_rss = resident_kib();
  benchmark("forecast replacement only", 16, [&](int i) {
    points.back().value = i;
    if (!current.set_predictions({now + 7h, now + 10h}, points)) std::abort();
  });
  benchmark("forecast replay", 32, [&](int i) {
    current.seek(now + 7h + (i % 8) * 1min + 10min);
    frame.draw(current, 420, 200);
  });
  std::printf("forecast RSS: %d KiB before, %d KiB after eight submissions", initial_rss, loaded_rss);
#if !defined(GTK_GAUGES_BASELINE)
  std::printf(", %zu retained samples", current.forecast_sample_count());
#endif
  std::puts("");
}

#if !defined(GTK_GAUGES_BASELINE)
class StressDashboard {
public:
  explicit StressDashboard(bool explicit_context)
      : scheduler_(explicit_context ? std::make_shared<RefreshScheduler>(g_main_context_default())
                                    : std::make_shared<RefreshScheduler>()) {
    int position = 0;
    for (auto& group : groups_) {
      group.tide.set_forecast_retention({48h, 12, 24000});
      group.tide.set_sample_capacity(1200);
      group.tide.set_history_retention(24h);
      group.tide.set_clock_mode(Chart::ClockMode::replay);
      group.heave.set_clock_mode(Chart::ClockMode::manual);
      for (auto* widget : group.widgets()) {
        widget->set_content_width(150);
        widget->set_content_height(95);
        widget->set_refresh_interval(40ms);
        widget->set_refresh_scheduler(scheduler_);
        grid_.attach(*widget, position % 5, position / 5);
        ++position;
      }
    }
    window_.set_child(grid_);
    window_.set_default_size(800, 280);
    window_.present();
    frame_clock_ = gtk_widget_get_frame_clock(GTK_WIDGET(window_.gobj()));
    if (!frame_clock_) std::abort();
    g_object_ref(frame_clock_);
    frame_connection_ = g_signal_connect(frame_clock_, "after-paint", G_CALLBACK(frame_painted), &frames);
  }

  ~StressDashboard() {
    g_signal_handler_disconnect(frame_clock_, frame_connection_);
    g_object_unref(frame_clock_);
  }

  void feed(int tick, TimeSeriesChart::TimePoint now) {
    const auto utc = Stamp{} + 200h + tick * 300ms;
    for (auto& group : groups_) {
      measurements += group.feed(tick, now);
      group.heave.advance_display_time(now);
      if (tick % 40 == 0) {
        if (!group.tide.append_observation(utc, std::sin(tick * 0.04))) std::abort();
        ++measurements;
      }
      if (tick % 8 == 0) group.tide.seek(utc - 4s);
    }
    if (tick % 200 != 0) return;

    GaugeTheme theme;
    theme.face = Gdk::RGBA(tick % 400 == 0 ? "#142139" : "#202f23");
    window_.set_default_size(tick % 400 == 0 ? 830 : 800, 300);
    groups_[1].heave.set_visible(tick % 400 == 0);
    auto probe = std::make_unique<CircularGauge>();
    probe->set_content_width(100);
    probe->set_content_height(75);
    probe->set_refresh_scheduler(scheduler_);
    probe->set_refresh_interval(80ms);
    if (probe_) {
      probe_->set_value(tick % 100);
      grid_.remove(*probe_);
    }
    grid_.attach(*probe, 0, 2);
    probe_ = std::move(probe);

    for (auto& group : groups_) {
      const auto generated = utc - 15s;
      std::vector<Chart::Prediction> predictions;
      for (int i = 0; i < 1440; ++i)
        predictions.push_back({generated + i * 1min, std::sin((tick + i) * 0.03)});
      if (!group.tide.set_predictions({generated, utc + 30min}, predictions)) std::abort();
      ++issues;
      using Observation = Chart::Observation;
      const std::array observations{
          Observation{utc - 22s, {0.3, now, DataQuality::estimated}},
          Observation{utc - 26s, {0.1, now, DataQuality::valid}},
          Observation{utc - 22s, {0.4, now, DataQuality::estimated}}};
      if (!group.tide.append_observations(observations)) std::abort();
      measurements += observations.size();
      group.tide.zoom_view(2.0);
      group.tide.pan_view(-0.1);
      group.dial.apply_theme(theme);
      group.compass.apply_theme(theme);
      group.pressure.apply_theme(theme);
      group.heave.apply_theme(theme);
      group.tide.apply_theme(theme);
      if (group.heave.sample_count() > 2400 || group.tide.sample_count() > 1200 ||
          group.tide.forecast_issue_count() > 12 || group.tide.forecast_sample_count() > 24000) std::abort();
    }
  }

  std::size_t wakes() const { return scheduler_->wakeup_count(); }
  std::size_t retained_forecasts() const {
    return groups_[0].tide.forecast_sample_count() + groups_[1].tide.forecast_sample_count();
  }

  std::size_t measurements = 0, issues = 0, frames = 0;

private:
  static void frame_painted(GdkFrameClock*, gpointer count) {
    ++*static_cast<std::size_t*>(count);
  }

  std::shared_ptr<RefreshScheduler> scheduler_;
  Gtk::Window window_;
  Gtk::Grid grid_;
  std::array<InstrumentGroup, 2> groups_;
  std::unique_ptr<CircularGauge> probe_;
  GdkFrameClock* frame_clock_ = nullptr;
  gulong frame_connection_ = 0;
};

void stress_run(int seconds, int speed) {
  if (seconds < 1 || seconds > 86400 || speed < 1 || speed > 200) std::abort();
  struct Run {
    std::array<StressDashboard, 2> dashboards;
    ReadingClock::time_point start;
    int target_ticks;
    int speed;
    int tick = 0;
    int next_log = 0;
    bool finished = false;
  } run{{StressDashboard(false), StressDashboard(true)}, ReadingClock::now(), seconds * 200, speed};
  // The timeout represents an input transport. Catch-up delivers every
  // simulated sample, while the GTK loop stays free to dispatch frame events.
  const auto cpu = std::clock();
  g_timeout_add(5, [](gpointer data) -> gboolean {
    auto& run = *static_cast<Run*>(data);
    const auto elapsed = std::chrono::duration<double>(ReadingClock::now() - run.start).count();
    const auto due = std::min(static_cast<double>(run.target_ticks), elapsed * 200 * run.speed);
    const auto end = std::min(run.tick + 200, static_cast<int>(due));
    for (; run.tick < end; ++run.tick)
      for (auto& dashboard : run.dashboards) dashboard.feed(run.tick, run.start + run.tick * 5ms);
    if (run.tick >= run.next_log || run.tick == run.target_ticks) {
      std::printf("stress tick %d, wall %.2f s, RSS %d KiB, retained forecast samples %zu\n",
          run.tick, elapsed, resident_kib(),
          run.dashboards[0].retained_forecasts() + run.dashboards[1].retained_forecasts());
      std::fflush(stdout);
      run.next_log = run.tick + std::max(1000, run.target_ticks / 12);
    }
    run.finished = run.tick == run.target_ticks;
    return run.finished ? G_SOURCE_REMOVE : G_SOURCE_CONTINUE;
  }, &run);
  while (!run.finished) g_main_context_iteration(nullptr, true);
  pump_until(ReadingClock::now() + 200ms);
  const auto& a = run.dashboards[0];
  const auto& b = run.dashboards[1];
  std::printf("stress %.2f s wall, %.2f s CPU, %zu measurements, %zu forecast issues, %zu window paints, %zu wakes\n",
      std::chrono::duration<double>(ReadingClock::now() - run.start).count(),
      static_cast<double>(std::clock() - cpu) / CLOCKS_PER_SEC,
      a.measurements + b.measurements, a.issues + b.issues, a.frames + b.frames, a.wakes() + b.wakes());
}
#endif

int main(int argc, char** argv) {
  auto app = Gtk::Application::create("org.gtk_gauges.benchmark");
  if (!app->register_application()) return 1;
  if (argc > 1 && std::string(argv[1]) == "--mapped") {
    for (const int count : {10, 25, 50, 100}) mapped_dashboard(count);
    return 0;
  }
  const auto mode = argc > 1 ? std::string_view(argv[1]) : std::string_view{};
#if !defined(GTK_GAUGES_BASELINE)
  if (mode == "--stress") {
    stress_run(argc > 2 ? std::stoi(argv[2]) : 120, argc > 3 ? std::stoi(argv[3]) : 1);
    return 0;
  }
#endif
  if (mode == "--imports") { import_profile(argc > 2 ? std::stoi(argv[2]) : 1); return 0; }
  if (mode == "--idle") { expired_idle_profile(); return 0; }
  const auto* scale_env = g_getenv("GDK_SCALE");
  const auto scale = scale_env && std::string_view(scale_env) == "2" ? 2 : 1;
  Frame frame(scale);
  if (mode == "--forecast") {
    std::puts("workload                         CPU us    mean us     p50 us     p95 us     max us");
    forecast_profile(frame);
    return 0;
  }
  if (mode == "--production") {
    std::puts("workload                         CPU us    mean us     p50 us     p95 us     max us");
    for (const int count : {10, 25, 50, 100}) mixed_dashboard(frame, count);
    ingestion_profile();
    for (const int count : {1000, 10000, 50000, 100000, 250000}) {
      trace_preparation(count, 0, scale, true);
      trace_preparation(count, 3, scale);
      direction_profile(frame, count, false);
    }
    trace_preparation(250000, 2, scale);
    trace_preparation(250000, 4, scale);
    trace_preparation(250000, 5, scale);
    direction_profile(frame, 250000, true);
    forecast_profile(frame);
    return 0;
  }
  if (argc > 1 && std::string(argv[1]) == "--chart-extra") {
    std::puts("workload                         CPU us    mean us     p50 us     p95 us     max us");
    angular_history(frame);
    return 0;
  }
  WindAngleGauge angle;
  WindSpeedGauge speed;
  CompassGauge compass;
  ArtificialHorizonGauge horizon;
  WaveDirectionGauge wave;
  RateOfTurnGauge turn;
  PowerFeedsGauge feeds;
  EnvironmentalGauge pressure(EnvironmentalMetric::pressure);
  MotionChart heave(MotionChart::Motion::heave);
  EnvironmentalChart tide(EnvironmentalMetric::tide_elevation);
  EnvironmentalChart current(EnvironmentalMetric::current_direction);
  const auto now = TimeSeriesChart::TimePoint{} + 100h;
  angle.set_angle_deg(-33);
  angle.set_speed_kn(16.4);
  speed.set_speed_kn(16.4);
  compass.set_heading_deg(317);
  horizon.set_attitude({20, -7, 0.6});
  wave.set_direction_deg(292, 90);
  turn.set_rate_deg_per_min(-23);
  pressure.set_reading(1013.4);
  feeds.set_feeds({std::nullopt, 450, 100, 180, 84, -170, 125});
  heave.set_window(90s);
  heave.set_sample_capacity(18000);
  for (int i = 0; i < 18000; ++i)
    heave.append_sample(now - 90s + i * 5ms, std::sin(i / 20.0));
  heave.advance_display_time(now);
  tide.set_window(2h);
  current.set_window(2h);
  std::vector<TimeSeriesChart::TimedValue> tides, currents;
  for (int i = -120; i <= 720; ++i) {
    const auto time = now + i * 1min;
    const double phase = i / 60.0;
    if (i <= 0) {
      tide.append_sample(time, std::sin(phase));
      current.append_sample(time, 15 * std::sin(phase));
    }
    if (i >= 0) {
      tides.push_back({time, std::sin(phase)});
      currents.push_back({time, 15 * std::sin(phase)});
    }
  }
  tide.set_forecast(now, 12h, tides);
  current.set_forecast(now, 12h, currents);
  tide.advance_display_time(now);
  current.advance_display_time(now);
  const auto dashboard = [&] {
    frame.draw(angle, 260, 260, 0, 0);
    frame.draw(speed, 260, 260, 260, 0);
    frame.draw(compass, 320, 250, 520, 0);
    frame.draw(horizon, 320, 270, 840, 0);
    frame.draw(wave, 270, 260, 1160, 0);
    frame.draw(turn, 320, 265, 0, 272);
    frame.draw(pressure, 260, 160, 330, 272);
    frame.draw(heave, 420, 200, 600, 272);
    frame.draw(tide, 420, 200, 0, 550);
    frame.draw(current, 420, 200, 430, 550);
  };
  dashboard();
  if (argc > 1) frame.png(argv[1]);
  std::puts("workload                         CPU us    mean us     p50 us     p95 us     max us");
  if (g_getenv("GTK_GAUGES_BENCHMARK_PNG_ONLY")) return 0;
  benchmark("circular instrument", 400, [&](int i) {
    speed.set_speed_kn(13.0 + i % 100 / 10.0);
    frame.draw(speed, 260, 260);
  });
  benchmark("wind angle", 160, [&](int i) { angle.set_angle_deg(i); frame.draw(angle, 260, 260); });
  benchmark("compass", 160, [&](int i) { compass.set_heading_deg(i); frame.draw(compass, 320, 250); });
  benchmark("artificial horizon", 160, [&](int i) { horizon.set_attitude({static_cast<double>(i % 25), -7, 0.6}); frame.draw(horizon, 320, 270); });
  benchmark("rate of turn", 140, [&](int i) { turn.set_rate_deg_per_min(i - 50); frame.draw(turn, 320, 265); });
  benchmark("environment", 140, [&](int i) { pressure.set_reading(1000 + i); frame.draw(pressure, 240, 150); });
  benchmark("power feeds", 140, [&](int) { frame.draw(feeds, 420, 265); });
  benchmark("dashboard", 80, [&](int i) { compass.set_heading_deg(i); dashboard(); });
  for (const int rate : {50, 100, 200}) {
    MotionChart live(MotionChart::Motion::heave);
    live.set_window(90s);
    live.set_sample_capacity(18000);
    auto time = now;
    const auto step = 1000ms / rate;
    for (int i = 0; i < 90 * rate; ++i, time += step)
      live.append_sample(time, std::sin(i * 0.1));
    benchmark(("INS " + std::to_string(rate) + " Hz").c_str(), 120, [&](int i) {
      for (int j = 0; j < rate / 25; ++j, time += step)
        live.append_sample(time, std::sin((i * rate / 25 + j) * 0.1));
      live.advance_display_time(time - step);
      frame.draw(live, 420, 200);
    });
  }
  benchmark("long history", 80, [&](int) { frame.draw(heave, 420, 200); });
  benchmark("tide/current forecast", 175, [&](int) { frame.draw(tide, 420, 200); frame.draw(current, 420, 200); });
  TimeSeriesChart large_forecast({"CURRENT", "°", 1, 0, TimeSeriesChart::Scale::bearing_degrees});
  large_forecast.set_window(2h);
  std::vector<TimeSeriesChart::TimedValue> bearing_forecast;
  for (int i = 0; i < 16000; ++i)
    bearing_forecast.push_back({now + i * 5s, 355 + 10 * std::sin(i / 900.0)});
  large_forecast.advance_display_time(now);
  benchmark("forecast replacement", 17, [&](int i) {
    bearing_forecast.back().value = i;
    large_forecast.set_forecast(now, 22h, bearing_forecast);
    frame.draw(large_forecast, 420, 200);
  });
  for (const int count : {1000, 10000, 50000, 100000, 250000}) {
    chart_history(frame, count, 0);
    trace_preparation(count, 0);
  }
  chart_history(frame, 250000, 1);
  chart_history(frame, 250000, 2);
  trace_preparation(250000, 2);
  MotionChart ingestion(MotionChart::Motion::yaw);
  ingestion.set_sample_capacity(250000);
  ingestion.set_window(30min);
  auto sample_time = now;
  benchmark("ingest yaw", 80000, [&](int i) {
    sample_time += 5ms;
    ingestion.append_sample(sample_time, i % 360);
  });
  benchmark("resize", 250, [&](int i) { frame.draw(speed, 200 + i % 80, 210 + i % 90); });
  CircularGauge::Theme theme;
  benchmark("theme change", 250, [&](int i) {
    theme.style.face = Gdk::RGBA(i % 2 ? "#172029" : "#111419");
    speed.apply_theme(theme);
    frame.draw(speed, 260, 260);
  });
}
