#include "gtk_gauges.hpp"

#include <gtk/gtk.h>
#include <gtkmm/application.h>

#include <chrono>
#include <cmath>
#include <cstdlib>
#include <cstdio>
#include <ctime>
#include <string>

using namespace gtk_gauges;
using namespace std::chrono_literals;

class Frame {
public:
  Frame() : surface_(cairo_image_surface_create(CAIRO_FORMAT_ARGB32, 1440, 900)),
            cr_(cairo_create(surface_)) {}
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
  for (int i = 0; i < 10; ++i) work(i);
  const auto wall = std::chrono::steady_clock::now();
  const auto cpu = std::clock();
  for (int i = 0; i < repetitions; ++i) work(i);
  std::printf("%-21s %8.1f us CPU/op %8.1f us wall/op\n", name,
      (std::clock() - cpu) * 1e6 / CLOCKS_PER_SEC / repetitions,
      std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - wall).count() / repetitions);
}

int main(int argc, char** argv) {
  auto app = Gtk::Application::create("org.gtk_gauges.benchmark");
  if (!app->register_application()) return 1;
  Frame frame;
  WindAngleGauge angle;
  WindSpeedGauge speed;
  CompassGauge compass;
  ArtificialHorizonGauge horizon;
  WaveDirectionGauge wave;
  RateOfTurnGauge turn;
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
  heave.set_window(90s);
  heave.set_sample_capacity(18000);
  for (int i = 0; i < 18000; ++i)
    heave.append_sample(now - 90s + i * 5ms, std::sin(i / 20.0));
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
  benchmark("circular instrument", 400, [&](int i) {
    speed.set_speed_kn(13.0 + i % 100 / 10.0);
    frame.draw(speed, 260, 260);
  });
  benchmark("dashboard", 110, [&](int i) { compass.set_heading_deg(i); dashboard(); });
  for (const int rate : {50, 100, 200}) {
    MotionChart live(MotionChart::Motion::heave);
    live.set_window(90s);
    auto time = now;
    const auto step = 1000ms / rate;
    for (int i = 0; i < 90 * rate; ++i, time += step)
      live.append_sample(time, std::sin(i * 0.1));
    benchmark(("INS " + std::to_string(rate) + " Hz").c_str(), 120, [&](int i) {
      for (int j = 0; j < rate / 25; ++j, time += step)
        live.append_sample(time, std::sin((i * rate / 25 + j) * 0.1));
      frame.draw(live, 420, 200);
    });
  }
  benchmark("long history", 120, [&](int) { frame.draw(heave, 420, 200); });
  benchmark("tide/current forecast", 175, [&](int) { frame.draw(tide, 420, 200); frame.draw(current, 420, 200); });
  benchmark("resize", 250, [&](int i) { frame.draw(speed, 200 + i % 80, 210 + i % 90); });
  CircularGauge::Theme theme;
  benchmark("theme change", 250, [&](int i) {
    theme.style.face = Gdk::RGBA(i % 2 ? "#172029" : "#111419");
    speed.apply_theme(theme);
    frame.draw(speed, 260, 260);
  });
}
