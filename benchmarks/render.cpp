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
#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <ctime>
#include <string>
#include <vector>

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

void trace_preparation(int count, int pattern) {
  std::vector<std::optional<detail::TracePoint>> points;
  points.reserve(count);
#if GTK_GAUGES_DEADLINE_REFRESH
  detail::TraceIndex index;
#endif
  for (int i = 0; i < count; ++i) {
    const double x = 333.0 * i / count;
    const double value = std::sin(i * 0.02) + (i % 101 == 0 ? 4 : 0);
    const bool missing = pattern == 2 && i % 43 == 0;
    points.push_back(missing ? std::nullopt : std::optional{detail::TracePoint{x, value}});
#if GTK_GAUGES_DEADLINE_REFRESH
    index.append(i, missing ? std::nullopt : std::optional{value});
#endif
  }
  double checksum = 0;
  const auto name = "prepare " + std::to_string(count) + (pattern == 2 ? " gaps" : "");
  benchmark(name.c_str(), 90, [&](int) {
    const auto emit = [&](std::optional<detail::TracePoint> point) { if (point) checksum += point->value + point->x; };
#if GTK_GAUGES_DEADLINE_REFRESH
    detail::decimate_trace(1, false, [&](const auto& consume) {
      index.visit_decimated(0, points.size(), [&](std::size_t a, std::size_t b) {
        return points[a] && points[b] && std::floor(points[a]->x) == std::floor(points[b]->x);
      }, [&](std::size_t i) { consume(points[i]); });
    }, emit);
#else
    detail::decimate_trace(points.begin(), points.end(), 1, false, [](auto point) { return point; }, emit);
#endif
  });
  if (!std::isfinite(checksum) || checksum == 0.0) std::abort();
}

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

int main(int argc, char** argv) {
  auto app = Gtk::Application::create("org.gtk_gauges.benchmark");
  if (!app->register_application()) return 1;
  if (argc > 1 && std::string(argv[1]) == "--mapped") {
    for (const int count : {10, 25, 50, 100}) mapped_dashboard(count);
    return 0;
  }
  const auto* scale_env = g_getenv("GDK_SCALE");
  Frame frame(scale_env && std::string(scale_env) == "2" ? 2 : 1);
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
