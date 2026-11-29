#include "gtk_gauges.hpp"
#include "test_support.hpp"

#include <gtkmm/application.h>
#include <gtkmm/box.h>
#include <gtkmm/window.h>

#include <thread>

using namespace gtk_gauges;
using namespace std::chrono_literals;

namespace {

class Probe : public CircularGauge {
public:
  mutable std::optional<double> painted;
  mutable DataQuality status = DataQuality::unavailable;
  mutable unsigned frames = 0;
  int cache_side() const { return static_width(); }
  int cache_pixels() const { return static_surface() ? static_surface()->get_width() : 0; }
  bool try_large_cache() { return static_cast<bool>(build_static(1025, 1025)); }
private:
  std::string readout_text(DataQuality quality) const override {
    ++frames;
    painted = raw_value();
    status = quality;
    return CircularGauge::readout_text(quality);
  }
};

template<class Predicate>
void dispatch_until(Predicate ready) {
  bool timed_out = false;
  const auto timer = g_timeout_add(2000, [](gpointer data) -> gboolean {
    *static_cast<bool*>(data) = true;
    return G_SOURCE_REMOVE;
  }, &timed_out);
  while (!ready() && !timed_out) g_main_context_iteration(nullptr, true);
  if (!timed_out) g_source_remove(timer);
  CHECK(ready());
}

void deliver_final_measurement() {
  Gtk::Window window;
  Probe gauge;
  window.set_child(gauge);
  gauge.set_value(10);
  window.present();
  dispatch_until([&] { return gauge.painted == 10; });
  gauge.set_refresh_interval(240ms);
  gauge.set_value(20);
  gauge.set_value(30);
  dispatch_until([&] { return gauge.painted == 30; });
}

#ifndef GTK_GAUGES_BASELINE_PROBE
void coordinate_dashboard() {
  Gtk::Window window;
  Gtk::Box box;
  auto scheduler = std::make_shared<RefreshScheduler>();
  auto independent = std::make_shared<RefreshScheduler>();
  auto first = std::make_unique<Probe>();
  Probe second;
  for (auto* gauge : {first.get(), &second}) {
    gauge->set_refresh_scheduler(scheduler);
    box.append(*gauge);
  }
  window.set_child(box);
  window.present();
  dispatch_until([&] { return first->frames && second.frames; });
  CHECK(scheduler->pending_count() == 0);
  first->set_refresh_interval(600ms);
  second.set_refresh_interval(160ms);
  first->set_value(100);
  second.set_value(25);
  CHECK(scheduler->pending_count() == 2);
  dispatch_until([&] { return second.painted == 25; });
  CHECK(first->painted != 100 && independent->wakeup_count() == 0);

  first->hide();
  CHECK(scheduler->pending_count() == 0);
  first->set_value(70);
  CHECK(scheduler->pending_count() == 0);
  first->show();
  dispatch_until([&] { return first->painted == 70; });
  first->set_value(80);
  CHECK(scheduler->pending_count() == 1);
  first.reset();
  CHECK(scheduler->pending_count() == 0);

  second.set_refresh_scheduler(independent);
  second.set_refresh_interval(0ms);
  second.set_stale_timeout(160ms);
  second.set_value(9);
  dispatch_until([&] { return second.painted == 9 && second.status == DataQuality::valid; });
  CHECK(independent->pending_count() == 1);
  dispatch_until([&] { return second.status == DataQuality::stale; });
  CHECK(independent->pending_count() == 0 && scheduler->pending_count() == 0);
  second.set_refresh_scheduler({});
  CHECK(independent.use_count() == 1);
}

void settle_face() {
  Gtk::Window window;
  auto gauge = std::make_unique<Probe>();
  CHECK(!gauge->try_large_cache());
  auto scheduler = std::make_shared<RefreshScheduler>();
  gauge->set_refresh_scheduler(scheduler);
  window.set_child(*gauge);
  window.set_default_size(260, 260);
  window.present();
  dispatch_until([&] { return gauge->cache_side() == 260; });
  if (g_getenv("GTK_GAUGES_EXPECT_HIDPI")) CHECK(gauge->get_scale_factor() >= 2);
  CHECK(gauge->cache_pixels() == 260 * gauge->get_scale_factor());
  window.set_default_size(274, 274);
  dispatch_until([&] { return gauge->get_width() == 274 && scheduler->pending_count() == 1; });
  CHECK(gauge->cache_side() == 260);
  window.set_default_size(280, 280);
  dispatch_until([&] { return gauge->get_width() == 280 && gauge->cache_side() == 280; });
  CHECK(gauge->cache_pixels() == 280 * gauge->get_scale_factor());
  CHECK(scheduler->pending_count() == 0);
  window.set_default_size(290, 290);
  dispatch_until([&] { return gauge->get_width() == 290 && scheduler->pending_count() == 1; });
  GaugeTheme theme;
  theme.face = Gdk::RGBA("#123456");
  gauge->apply_theme(theme);
  dispatch_until([&] { return gauge->cache_side() == 290; });
  CHECK(scheduler->pending_count() == 0);
  window.set_default_size(298, 298);
  dispatch_until([&] { return gauge->get_width() == 298 && scheduler->pending_count() == 1; });
  gauge.reset();
  CHECK(scheduler->pending_count() == 0);
}

void independent_contexts() {
  struct ContextUnref {
    void operator()(GMainContext* context) const { g_main_context_unref(context); }
  };
  std::unique_ptr<GMainContext, ContextUnref> first_context(g_main_context_new());
  std::unique_ptr<GMainContext, ContextUnref> second_context(g_main_context_new());
  auto first = std::make_shared<RefreshScheduler>(first_context.get());
  auto second = std::make_shared<RefreshScheduler>(second_context.get());
  Gtk::Window first_window, second_window;
  auto a = std::make_unique<Probe>();
  Probe b;
  first_window.set_child(*a);
  second_window.set_child(b);
  a->set_refresh_scheduler(first);
  b.set_refresh_scheduler(second);
  first_window.present();
  second_window.present();
  dispatch_until([&] { return a->frames && b.frames; });

  a->set_stale_timeout(150ms);
  b.set_stale_timeout(150ms);
  a->set_value(22);
  b.set_value(44);
  dispatch_until([&] { return a->painted == 22 && b.painted == 44; });
  CHECK(first->pending_count() == 1 && second->pending_count() == 1);
  std::this_thread::sleep_for(170ms);
  while (g_main_context_iteration(nullptr, false)) {}
  CHECK(first->wakeup_count() == 0 && second->wakeup_count() == 0);
  CHECK(g_main_context_iteration(first_context.get(), false));
  CHECK(first->wakeup_count() == 1 && second->wakeup_count() == 0);
  dispatch_until([&] { return a->status == DataQuality::stale; });
  CHECK(b.status == DataQuality::valid && second->pending_count() == 1);

  b.set_refresh_scheduler({});
  second.reset();
  CHECK(!g_main_context_pending(second_context.get()));
  a->set_value(99);
  dispatch_until([&] { return a->painted == 99; });
  CHECK(first->pending_count() == 1);
  auto* retained = first_context.get();
  first_context.reset(); // The scheduler owns the remaining reference.
  a.reset();
  CHECK(first->pending_count() == 0 && !g_main_context_pending(retained));
  first.reset();
}

void chart_idle_deadlines() {
  using Chart = TimeSeriesChart;
  Gtk::Window window;
  Chart chart({"FORECAST", " m"});
  auto scheduler = std::make_shared<RefreshScheduler>();
  chart.set_refresh_scheduler(scheduler);
  chart.set_window(1h);
  chart.set_future_window(8h);
  auto origin = ReadingClock::now();
  const auto now = Chart::WallTime{} + 100000h;
  chart.set_clock_sources({{}, [&] { return now + 59s + (ReadingClock::now() - origin); }});
  window.set_child(chart);
  window.present();
  dispatch_until([&] { return chart.get_width() > 0; });
  CHECK(scheduler->pending_count() == 0);
  origin = ReadingClock::now();
  CHECK(chart.set_predictions({now + 60s, now + 61s + 400ms, now + 60s + 500ms}, {{now + 3h, 5}}));
  dispatch_until([&] { return scheduler->pending_count() == 1; });
  CHECK(scheduler->wakeup_count() == 0);
  chart.hide();
  CHECK(scheduler->pending_count() == 0);
  chart.show();
  dispatch_until([&] { return scheduler->pending_count() == 1; });
  dispatch_until([&] { return chart.has_active_forecast() && scheduler->wakeup_count() >= 1; });
  dispatch_until([&] { return !chart.has_active_forecast() && scheduler->pending_count() == 0; });
  const auto wakes = scheduler->wakeup_count();
  CHECK(wakes == 2);

  const auto label_origin = ReadingClock::now();
  chart.set_clock_sources({{}, [&] { return now + 119s + 650ms + (ReadingClock::now() - label_origin); }});
  chart.set_absolute_label_refresh(Chart::AbsoluteLabelRefresh::always);
  dispatch_until([&] { return scheduler->pending_count() == 1; });
  dispatch_until([&] { return scheduler->wakeup_count() == wakes + 1; });
  chart.set_absolute_label_refresh(Chart::AbsoluteLabelRefresh::on_redraw);
  dispatch_until([&] { return scheduler->pending_count() == 0; });
  CHECK(scheduler->wakeup_count() == wakes + 1);

  chart.set_clock_mode(Chart::ClockMode::replay);
  CHECK(chart.seek(now + 61s));
  CHECK(chart.has_active_forecast());
  CHECK(scheduler->pending_count() == 0);
  chart.set_return_to_live_after(50ms);
  CHECK(chart.zoom_view(2.0));
  dispatch_until([&] { return scheduler->wakeup_count() == wakes + 2 && chart.following_clock(); });
  CHECK(scheduler->pending_count() == 0);
  CHECK(chart.advance_display_time(now + 61s));
  CHECK(chart.has_active_forecast() && scheduler->pending_count() == 0);
}

void schedule_across_prediction_gaps() {
  using Chart = TimeSeriesChart;
  Gtk::Window window;
  Chart chart({"TIDE", " m"});
  auto scheduler = std::make_shared<RefreshScheduler>();
  chart.set_refresh_scheduler(scheduler);
  chart.set_window(1s);
  chart.set_future_window(2s);
  chart.set_absolute_label_refresh(Chart::AbsoluteLabelRefresh::on_redraw);
  const auto t = Chart::WallTime{} + 100000h;
  window.set_child(chart);
  window.present();
  dispatch_until([&] { return chart.get_width() > 0; });
  const auto origin = ReadingClock::now();
  chart.set_clock_sources({{}, [&] { return t + (ReadingClock::now() - origin); }});
  CHECK(chart.set_predictions({t - 1h, t + 1h},
      {{t - 1h, 1}, {t + 400ms, std::nullopt}, {t + 2800ms, 2}, {t + 5s, 3}}));
  dispatch_until([&] { return scheduler->pending_count() == 1; });
  std::this_thread::sleep_for(150ms);
  while (g_main_context_iteration(nullptr, false)) {}
  CHECK(chart.has_active_forecast() && scheduler->wakeup_count() == 0);
  dispatch_until([&] { return scheduler->wakeup_count() == 1; });
  CHECK(ReadingClock::now() - origin >= 750ms);
}

void expire_forecast_without_updates() {
  using Chart = TimeSeriesChart;
  Gtk::Window window;
  Chart chart({"TIDE", " m"});
  auto scheduler = std::make_shared<RefreshScheduler>();
  chart.set_refresh_scheduler(scheduler);
  chart.set_window(1h);
  chart.set_future_window(12h);
  const auto now = std::chrono::time_point_cast<Chart::WallTime::duration>(std::chrono::system_clock::now());
  CHECK(chart.append_observation(now - 5min, 4));
  CHECK(chart.set_predictions({now + 180ms, now + 480ms}, {{now + 180ms, 5}, {now + 2h, 6}}));
  CHECK(!chart.has_active_forecast());
  window.set_child(chart);
  window.present();
  dispatch_until([&] { return scheduler->wakeup_count() >= 1 && chart.has_active_forecast(); });
  dispatch_until([&] { return scheduler->wakeup_count() >= 2 && !chart.has_active_forecast(); });
  CHECK(chart.sample_count() == 1);

  chart.advance_display_time(now);
  chart.set_return_to_live_after(80ms);
  CHECK(chart.zoom_view(2.0) && !chart.following_clock());
  dispatch_until([&] { return chart.following_clock() && scheduler->wakeup_count() >= 3; });
}
#endif

} // namespace

int main() {
  auto app = Gtk::Application::create("org.gtk_gauges.scheduling");
  CHECK(app->register_application());
  deliver_final_measurement();
#ifndef GTK_GAUGES_BASELINE_PROBE
  coordinate_dashboard();
  independent_contexts();
  chart_idle_deadlines();
  schedule_across_prediction_gaps();
  settle_face();
  expire_forecast_without_updates();
#endif
}
