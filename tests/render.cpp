#include "gtk_gauges.hpp"
#include "test_support.hpp"

#include <gtk/gtk.h>
#include <gtkmm/application.h>
#include <gtkmm/window.h>

#include <array>
#include <chrono>
#include <cstdint>
#include <limits>
#include <optional>
#include <vector>

using namespace gtk_gauges;
using namespace std::chrono_literals;

namespace {

using Number = Reading<double>;
constexpr auto infinity = std::numeric_limits<double>::infinity();
constexpr auto nan = std::numeric_limits<double>::quiet_NaN();
constexpr auto maximum = std::numeric_limits<double>::max();

class Snapshot {
public:
  Snapshot(Gtk::Widget& widget, int width, int height,
           int canvas_width = 0, int canvas_height = 0)
      : image_(cairo_image_surface_create(CAIRO_FORMAT_ARGB32,
            canvas_width ? canvas_width : width, canvas_height ? canvas_height : height)),
        cr_(cairo_create(image_)) {
    auto* raw = widget.gobj();
    gtk_widget_allocate(raw, width, height, -1, nullptr);
    auto* snapshot = gtk_snapshot_new();
    GTK_WIDGET_GET_CLASS(raw)->snapshot(raw, snapshot);
    if (auto* node = gtk_snapshot_free_to_node(snapshot)) {
      gsk_render_node_draw(node, cr_);
      gsk_render_node_unref(node);
    }
    CHECK(cairo_status(cr_) == CAIRO_STATUS_SUCCESS);
    cairo_surface_flush(image_);
  }

  ~Snapshot() { cairo_destroy(cr_); cairo_surface_destroy(image_); }
  Snapshot(const Snapshot&) = delete;
  Snapshot& operator=(const Snapshot&) = delete;

  std::uint32_t pixel(int x, int y) const {
    const auto* row = cairo_image_surface_get_data(image_) + y * cairo_image_surface_get_stride(image_);
    return reinterpret_cast<const std::uint32_t*>(row)[x];
  }

  std::uint64_t hash() const {
    std::uint64_t hash = 14695981039346656037ULL;
    for (int y = 0; y < cairo_image_surface_get_height(image_); ++y) {
      for (int x = 0; x < cairo_image_surface_get_width(image_); ++x) {
        hash ^= pixel(x, y);
        hash *= 1099511628211ULL;
      }
    }
    return hash;
  }

private:
  cairo_surface_t* image_;
  cairo_t* cr_;
};

void circular() {
  CircularGauge gauge;
  CHECK(!gauge.has_value());
  gauge.set_value(150);
  CHECK(gauge.value() == 100 && gauge.raw_value() == 150 && gauge.over_range());
  CHECK(gauge.displayed_value() == 100);
  gauge.set_range(-200, 200);
  CHECK(gauge.value() == 150 && !gauge.over_range());
  gauge.set_range(50, 50);
  gauge.set_range(infinity, infinity);
  gauge.set_range(5, -5);
  CHECK(gauge.value() == 150 && !gauge.over_range());
  gauge.set_range(-maximum, maximum);
  gauge.set_value(maximum);
  CHECK(gauge.value() == maximum && Snapshot(gauge, 260, 260).pixel(130, 130));
  auto style = static_cast<const CircularGauge&>(gauge).style();
  style.show_unclamped_readout = true;
  style.start_deg = nan;
  style.label_radius_frac = -10;
  style.title_radius_frac = maximum;
  style.major_ticks = std::numeric_limits<int>::max();
  style.minor_ticks = std::numeric_limits<int>::max();
  style.value_precision = infinity;
  style.hub_radius_frac = -maximum;
  gauge.set_scale_style(style);
  gauge.set_range(0, 100);
  CHECK(gauge.value() == 100 && gauge.displayed_value() == maximum);
  gauge.set_title("Båthållning • 航海");
  gauge.set_unit(std::string(1, static_cast<char>(0xff)));
  gauge.set_zones({{20, 19}, {nan, 20}, {-100, 10}, {10, 30, Gdk::RGBA("#ff0000"), infinity}});
  CHECK(gauge.zones().size() == 1);
  Snapshot(gauge, 1, 1);
  const auto now = ReadingClock::now();
  gauge.set_stale_timeout(1s);
  gauge.set_reading({15, now, DataQuality::valid});
  gauge.refresh(now);
  const auto valid = Snapshot(gauge, 260, 260).hash();
  gauge.refresh(now + 2s);
  const auto stale = Snapshot(gauge, 260, 260).hash();
  gauge.set_value(nan);
  CHECK(!gauge.has_value() && gauge.reading().quality == DataQuality::invalid);
  const auto invalid = Snapshot(gauge, 260, 260).hash();
  gauge.clear_value();
  const auto missing = Snapshot(gauge, 260, 260).hash();
  CHECK(valid != stale && stale != invalid && invalid != missing && missing != valid);

  WindAngleGauge direction;
  WindSpeedGauge speed;
  direction.set_angle_deg(721);
  CHECK(direction.value() == 1);
  direction.set_angle_deg(-180);
  CHECK(direction.value() == 180);
  direction.set_angle_deg(-181);
  CHECK(direction.value() == 179);
  direction.set_angle_deg(-infinity);
  direction.set_speed_kn(25);
  CHECK(!direction.has_value() && direction.speed_reading().value == 25);
  const auto speed_only = Snapshot(direction, 260, 260).hash();
  direction.set_angle_deg(90);
  direction.set_speed_kn(-2);
  CHECK(direction.has_value() && direction.speed_reading().quality == DataQuality::invalid);
  CHECK(Snapshot(direction, 260, 260).hash() != speed_only);
  speed.set_speed_kn(-1);
  CHECK(speed.reading().quality == DataQuality::invalid);
  speed.set_speed_kn(50);
  CHECK(speed.over_range() && speed.value() == 40);
}

void charts() {
  const auto start = TimeSeriesChart::TimePoint{} + 4h;
  MotionChart yaw(MotionChart::Motion::yaw);
  CHECK(yaw.append_sample(start, 170) && yaw.append_sample(start, -170));
  CHECK(yaw.latest_plotted_value() == -170 && yaw.sample_count() == 1);
  CHECK(!yaw.append_sample(start - 1ns, 20));
  CHECK(yaw.append_sample(start + 1s, 170) && yaw.latest_plotted_value() == -190);
  CHECK(yaw.append_sample(start + 1s, 0) && yaw.latest_plotted_value() == 0);
  CHECK(yaw.append_sample(start + 2s, std::nullopt) && !yaw.latest_plotted_value());
  CHECK(yaw.append_sample(start + 3s, 359) && yaw.latest_plotted_value() == -1);
  CHECK(yaw.append_sample(start + 4s, 0) && yaw.latest_plotted_value() == 0);
  yaw.set_sample_capacity(2);
  CHECK(yaw.sample_count() == 2);
  yaw.set_window(500ms);
  CHECK(yaw.sample_count() == 1);
  CHECK(yaw.advance_display_time(start + 7s) && yaw.sample_count() == 1);
  CHECK(!yaw.advance_display_time(start + 6s));
  CHECK(!yaw.set_vertical_range(5, 5) && yaw.set_vertical_range(-maximum, maximum));
  CHECK(yaw.append_sample(start + 7s, maximum));

  MotionChart evicted(MotionChart::Motion::yaw);
  evicted.set_window(100ms);
  for (const int i : {0, 90, 180, 270, 350})
    CHECK(evicted.append_sample(start + i * 10ms, i));
  CHECK(evicted.sample_count() == 1 && evicted.latest_plotted_value() == 350);
  CHECK(evicted.append_sample(start + 3500ms, 355));
  CHECK(evicted.latest_plotted_value() == 355);

  const auto now = TimeSeriesChart::WallTime{} + 400000h;
  EnvironmentalChart tide(EnvironmentalMetric::tide_elevation);
  CHECK(tide.append_observation(now - 5min, 1.5));
  CHECK(tide.advance_display_time(now));
  CHECK(tide.set_predictions({now, now + 2h}, {{now, 1.4}, {now + 3h, 0.15}, {now + 6h, 1.52}},
      {{now + 3h, 0.15, TimeSeriesChart::EventKind::low_tide}}));
  CHECK(tide.has_active_forecast());
  const auto before = Snapshot(tide, 420, 200).hash();
  CHECK(tide.append_observation(now + 1h, 0.8));
  CHECK(tide.advance_display_time(now + 1h) && tide.has_active_forecast());
  CHECK(tide.latest_plotted_value() == 0.8);
  CHECK(Snapshot(tide, 420, 200).hash() != before);
  CHECK(!tide.set_predictions({now, now + 2h}, {{now + 1h, 1}, {now + 1h, 1}}));
  CHECK(tide.has_active_forecast());
  CHECK(tide.advance_display_time(now + 2h) && !tide.has_active_forecast());
  CHECK(tide.latest_plotted_value() == 0.8);
  CHECK(tide.set_predictions({now + 3h, now + 4h}, {{now + 3h, 1}, {now + 6h, 1}}));
  CHECK(!tide.has_active_forecast() && tide.advance_display_time(now + 3h) && tide.has_active_forecast());
  CHECK(!tide.append_sample(start, 1));
  tide.clear();
  CHECK(tide.append_sample(start, 2));
  CHECK(tide.set_forecast(start, 6h, {{start + 1h, 1}, {start + 3h, 2}}));
  CHECK(tide.advance_display_time(start + 2h));
  CHECK(tide.append_sample(start + 2h, 1.9) && tide.has_active_forecast());
  CHECK(tide.advance_display_time(start + 4h) && !tide.has_active_forecast());

  TimeSeriesChart extreme({"EXTREME", " m"});
  CHECK(extreme.append_sample(TimeSeriesChart::TimePoint::min(), -maximum));
  extreme.set_window(TimeSeriesChart::Seconds(maximum));
  CHECK(extreme.append_sample(TimeSeriesChart::TimePoint::max(), maximum));
  Snapshot(extreme, 420, 200);
  EnvironmentalChart current(EnvironmentalMetric::current_direction);
  CHECK(current.append_observation(now, 359));
  CHECK(current.append_observation(now + 1ns, 1));
  CHECK(!current.set_vertical_range(-10, 10));
  Snapshot(current, 420, 200);
}

void chart_clocks_and_inspection() {
  using Chart = TimeSeriesChart;
  using Mode = Chart::ClockMode;
  auto steady = Chart::TimePoint{} + 10h;
  auto wall = Chart::WallTime{} + 100000h;
  const auto issued = wall;
  Chart chart({"TIDE", " m"});
  chart.set_clock_sources({[&] { return steady; }, [&] { return wall; }});
  chart.set_window(2h);
  chart.set_history_retention(6h);
  chart.set_future_window(22h);
  CHECK(chart.set_predictions({issued, issued + 2h}, {{issued, 4}, {issued + 6h, 10}}));
  CHECK(chart.has_active_forecast());
  CHECK(chart.append_observation(issued - 10min, 2));
  CHECK(chart.append_observation(issued - 20min, 1));
  CHECK(chart.append_observation(issued - 15min, std::nullopt));
  CHECK(chart.sample_count() == 3);
  CHECK(!chart.inspect_at(issued - 16min));
  CHECK(chart.inspect_at(issued - 20min)->value == 1);
  const auto before = Snapshot(chart, 420, 200).hash();
  wall += 15min;
  CHECK(chart.absolute_display_time() == wall);
  CHECK(Snapshot(chart, 420, 200).hash() != before);
  const auto predicted = chart.inspect_at(issued + 1h);
  CHECK(predicted && predicted->predicted && predicted->interpolated && predicted->value == 5);
  CHECK(chart.inspect_at(issued + 6h)->interpolated == false);
  CHECK(chart.set_predictions({issued + 1h, issued + 3h}, {{issued + 1h, 20}, {issued + 5h, 21}}));
  CHECK(chart.inspect_at(issued + 1h)->value == 5);
  wall = issued + 1h;
  CHECK(chart.inspect_at(issued + 5h)->value == 21);
  CHECK(!chart.set_predictions({issued, issued + 2h}, {{issued, 0}}));
  wall = issued + 3h;
  CHECK(!chart.has_active_forecast() && !chart.inspect_at(issued + 4h));
  wall = issued - 1min;
  CHECK(!chart.has_active_forecast());
  wall = issued + 1min;
  CHECK(chart.has_active_forecast());
  CHECK(!chart.append_sample(steady, 11));

  chart.set_clock_mode(Mode::manual);
  CHECK(chart.advance_display_time(issued - 10min));
  wall += 48h;
  CHECK(chart.absolute_display_time() == issued - 10min);
  CHECK(!chart.advance_display_time(issued - 11min));
  chart.set_clock_mode(Mode::replay);
  CHECK(chart.seek(issued - 20min));
  CHECK(chart.resume_replay(30));
  steady += 20s;
  CHECK(chart.absolute_display_time() == issued - 10min);
  chart.pause_replay();
  steady += 1h;
  CHECK(chart.absolute_display_time() == issued - 10min);
  CHECK(chart.seek(issued + 10h) && !chart.inspect_at(issued + 10h));
  CHECK(chart.seek(issued - 20min) && chart.inspect_at(issued - 20min));
  CHECK(chart.sample_count() == 3);
  CHECK(!chart.seek(steady));

  chart.set_interaction_enabled(true);
  const auto uninspected = Snapshot(chart, 420, 200).hash();
  auto* controllers = gtk_widget_observe_controllers(GTK_WIDGET(chart.gobj()));
  for (guint i = 0; i < g_list_model_get_n_items(controllers); ++i) {
    auto* controller = g_list_model_get_item(controllers, i);
    if (GTK_IS_EVENT_CONTROLLER_MOTION(controller)) {
      g_signal_emit_by_name(controller, "motion", 397.0, 100.0);
      CHECK(Snapshot(chart, 420, 200).hash() != uninspected);
      g_signal_emit_by_name(controller, "leave");
    }
    g_object_unref(controller);
  }
  g_object_unref(controllers);
  CHECK(chart.zoom_view(8) && !chart.following_clock());
  CHECK(chart.zoom_view(1000));
  CHECK(!chart.zoom_view(2) && !chart.zoom_view(nan));
  for (int i = 0; i < 200 && chart.pan_view(-1); ++i) {}
  CHECK(!chart.pan_view(-1));
  chart.reset_view();
  CHECK(chart.following_clock());
  chart.set_interaction_enabled(false);

  Chart monotonic({"INS", " m"});
  monotonic.set_clock_sources({[&] { return steady; }, {}});
  CHECK(monotonic.append_sample(steady - 1s, 3));
  CHECK(monotonic.monotonic_display_time() == steady);
  steady += 1s;
  CHECK(monotonic.monotonic_display_time() == steady);
  CHECK(monotonic.append_sample(steady, 3));
  const auto nearest = monotonic.inspect_at(steady - 1s);
  CHECK(nearest && !nearest->predicted && !nearest->interpolated);
  CHECK(std::get<Chart::TimePoint>(nearest->time) == steady - 2s);

  Chart bearing({"SET", "°", 1, 0, Chart::Scale::bearing_degrees});
  CHECK(bearing.advance_display_time(issued));
  CHECK(bearing.set_predictions({issued, issued + 3h}, {{issued, 359}, {issued + 2h, 1},
      {issued + 3h, std::nullopt}, {issued + 4h, 343}}));
  CHECK(bearing.inspect_at(issued + 1h)->value == 0);
  CHECK(!bearing.inspect_at(issued + 150min));
  CHECK(!bearing.inspect_at(issued + 3h));

  EnvironmentalChart tide(EnvironmentalMetric::tide_elevation);
  CHECK(tide.advance_display_time(issued));
  for (int i = 0; i < 100; ++i) CHECK(tide.append_observation(issued - 100s + i * 1s, i));
  CHECK(tide.inspect_at(issued - 1s)->value == 99);
  CHECK(tide.set_display_unit(EnvironmentalUnit::feet));
  CHECK(std::abs(tide.inspect_at(issued - 1s)->value - 99 / 0.3048) < 1e-10);
  Snapshot(tide, 420, 200);
}

void forecast_viewport() {
  const auto now = TimeSeriesChart::WallTime{} + 10000h;
  GaugeTheme test_palette;
  test_palette.forecast = Gdk::RGBA("#e200ac");
  const auto prepare = [&](TimeSeriesChart& chart) {
    chart.apply_theme(test_palette);
    chart.set_window(1h);
    chart.set_future_window(2h);
    CHECK(chart.advance_display_time(now));
  };
  TimeSeriesChart chart({"SPARSE FORECAST", " m"});
  prepare(chart);
  CHECK(chart.set_predictions({now - 1h, now + 4h}, {{now - 1h, 1}, {now + 3h, 1}}));
  const auto trace_pixels = [](const Snapshot& snapshot, int y_begin, int y_end) {
    int count = 0;
    for (int x = 185; x < 397; ++x) {
      for (int y = y_begin; y <= y_end; ++y) {
        const auto pixel = snapshot.pixel(x, y);
        const auto red = (pixel >> 16) & 0xff;
        const auto green = (pixel >> 8) & 0xff;
        const auto blue = pixel & 0xff;
        if (red >= 140 && blue >= 100 && green <= 60) ++count;
      }
    }
    return count;
  };
  CHECK(trace_pixels(Snapshot(chart, 420, 200), 95, 109) > 100);

  TimeSeriesChart gap({"MISSING PREDICTION", " m"});
  prepare(gap);
  CHECK(gap.set_predictions({now - 1h, now + 4h},
                             {{now - 1h, 1}, {now + 1h, std::nullopt}, {now + 3h, 1}}));
  CHECK(trace_pixels(Snapshot(gap, 420, 200), 95, 109) == 0);

  TimeSeriesChart bearing({"SPARSE SET", "°", 1, 0, TimeSeriesChart::Scale::bearing_degrees});
  prepare(bearing);
  CHECK(bearing.set_predictions({now - 1h, now + 4h}, {{now - 1h, 359}, {now + 3h, 1}}));
  const Snapshot north_crossing(bearing, 420, 200);
  CHECK(trace_pixels(north_crossing, 43, 59) > 20);
  CHECK(trace_pixels(north_crossing, 145, 161) > 20);
  CHECK(trace_pixels(north_crossing, 90, 112) == 0);
}

void check_horizon() {
  ArtificialHorizonGauge gauge;
  CHECK(!gauge.set_scale({.heave_limit_m = 0}));
  CHECK(!gauge.set_scale({.pitch_pixels_per_degree = infinity}));
  CHECK(gauge.set_scale({.heave_limit_m = 2}));
  const auto sky = [](std::uint32_t pixel) { return (pixel & 0xff) > 0x64; };
  gauge.set_attitude({0, 10, 1});
  const Snapshot bow_up(gauge, 320, 270);
  gauge.set_attitude({0, -10, -1});
  const Snapshot bow_down(gauge, 320, 270);
  CHECK(sky(bow_up.pixel(171, 145)) && !sky(bow_down.pixel(171, 145)));
  CHECK(bow_up.pixel(264, 146) != bow_down.pixel(264, 146));
  CHECK(bow_up.pixel(264, 177) != bow_down.pixel(264, 177));
  gauge.set_attitude({30, 0, 0});
  const Snapshot starboard(gauge, 320, 270);
  gauge.set_attitude({-30, 0, 0});
  const Snapshot port(gauge, 320, 270);
  CHECK(!sky(starboard.pixel(182, 134)) && sky(port.pixel(182, 134)));
  CHECK(sky(starboard.pixel(88, 134)) && !sky(port.pixel(88, 134)));
  gauge.set_attitude({180, 89, maximum});
  CHECK(Snapshot(gauge, 320, 270).hash() != port.hash());
  gauge.set_attitude({0, 91, nan});
  CHECK(Snapshot(gauge, 320, 270).hash() != port.hash());
}

void render_matrix() {
  const auto now = ReadingClock::now();
  CompassGauge compass;
  RudderGauge rudder;
  HeelGauge heel;
  ClockGauge clock;
  TankLevelsGauge tanks;
  PowerFeedsGauge feeds;
  EngineGauge rpm(EngineGauge::Instrument::rpm), oil(EngineGauge::Instrument::oil_pressure);
  EngineGauge temp(EngineGauge::Instrument::temperature);
  ArtificialHorizonGauge attitude;
  WaveDirectionGauge wave;
  RateOfTurnGauge turn;
  CurrentGauge current;
  MoonPhaseGauge moon;
  SolarEventsGauge sun;
  const std::array<GaugeWidget*, 15> gauges{
      &compass, &rudder, &heel, &clock, &tanks, &feeds, &rpm, &oil, &temp,
      &attitude, &wave, &turn, &current, &moon, &sun};
  GaugeTheme alternate;
  alternate.panel = Gdk::RGBA("#263343");
  alternate.face = Gdk::RGBA("#37182f");
  alternate.font_scale = 1.15;
  for (const auto& value : {Number{}, Number{0, now, DataQuality::valid}, Number{12, now, DataQuality::valid},
      Number{12, now, DataQuality::stale}, Number{15, now, DataQuality::estimated},
      Number{nan, now, DataQuality::valid}, Number{infinity, now, DataQuality::valid},
      Number{maximum, now, DataQuality::valid}, Number{-maximum, now, DataQuality::valid}}) {
    compass.set_heading_reading(value, HeadingReference::magnetic_north);
    rudder.set_angle_reading(value);
    heel.set_angle_reading(value);
    const auto time = !value.value ? std::optional<std::chrono::seconds>{} :
        std::isfinite(*value.value) && *value.value > -86400 && *value.value < 86400
        ? std::optional(std::chrono::seconds(static_cast<long long>(*value.value))) : std::optional(25h + 0s);
    clock.set_time_reading({time, now, value.quality}, "2026-10-15");
    tanks.set_tank_readings({{"Fresh • 水", value}, {"Fuel", {}}, {"Grey", Number::measured(100)}});
    feeds.set_feed_readings({value, value, value, value, value, value, value});
    for (auto* engine : {&rpm, &oil, &temp}) engine->set_reading(value);
    attitude.set_attitude_readings({value, value, value});
    wave.set_direction_readings(value, value);
    turn.set_rate_reading(value);
    current.set_current_readings(value, value);
    auto fraction = value;
    if (fraction.value) *fraction.value /= 30;
    moon.set_phase_reading(fraction);
    sun.set_event_readings({time, now, value.quality}, {20h, now, value.quality}, "2026-10-15");
    for (auto* gauge : gauges) {
      if (auto* marine = dynamic_cast<MarineGauge*>(gauge)) marine->apply_theme(alternate);
      Snapshot(*gauge, 1, 1);
      Snapshot(*gauge, 88, 52);
      Snapshot(*gauge, 320, 270);
      Snapshot(*gauge, 447, 143);
    }
  }

  for (int type = 0; type <= static_cast<int>(EnvironmentalMetric::current_direction); ++type) {
    const auto metric = static_cast<EnvironmentalMetric>(type);
    EnvironmentalGauge environment(metric);
    EnvironmentalChart history(metric);
    environment.apply_theme(alternate);
    history.apply_theme(alternate);
    auto time = TimeSeriesChart::TimePoint{} + 1h;
    for (auto reading : {std::optional<double>{}, std::optional{0.0}, std::optional{12.0},
                         std::optional{nan}, std::optional{infinity}, std::optional{maximum}}) {
      environment.set_reading(reading);
      history.append_sample(time, reading);
      time += 1s;
      Snapshot(environment, 200, 80);
      Snapshot(history, 360, 175);
    }
  }
}

void scope_and_stress() {
  Gtk::Window unrelated;
  Gtk::Label unrelated_label("Host widget");
  unrelated.set_child(unrelated_label);
  unrelated.set_default_size(160, 80);
  unrelated.present();
  while (g_main_context_iteration(nullptr, false)) {}
  const auto host_before = Snapshot(unrelated, 160, 80).hash();

  Gtk::Window first_window, second_window;
  WindInstrumentPanel first, second;
  first_window.set_child(first);
  second_window.set_child(second);
  GaugeTheme blue, green;
  blue.panel = Gdk::RGBA("#102033");
  green.panel = Gdk::RGBA("#153322");
  first.apply_theme(blue);
  second.apply_theme(green);
  first_window.present();
  second_window.present();
  while (g_main_context_iteration(nullptr, false)) {}
  CHECK(Snapshot(first, 560, 320).pixel(2, 2) == 0xff102033);
  CHECK(Snapshot(second, 560, 320).pixel(2, 2) == 0xff153322);
  for (int i = 0; i < 48; ++i) {
    WindInstrumentPanel disposable;
    disposable.apply_theme(i % 2 ? blue : green);
    disposable.set_wind(i, 25);
    Snapshot(disposable, 550 + i, 320);
    first.apply_theme(i % 2 ? blue : green);
    first.set_wind(i, 40);
    Snapshot(first, 560 + i, 320);
  }
  CHECK(Snapshot(second, 560, 320).pixel(2, 2) == 0xff153322);
  CHECK(Snapshot(unrelated, 160, 80).hash() == host_before);
  if (g_getenv("GTK_GAUGES_EXPECT_HIDPI")) CHECK(second.get_scale_factor() >= 2);

  MotionChart chart(MotionChart::Motion::heave);
  chart.set_sample_capacity(12000);
  chart.set_window(10min);
  chart.set_refresh_interval(40ms);
  auto time = TimeSeriesChart::TimePoint{} + 1h;
  for (int i = 0; i < 64000; ++i, time += 5ms) {
    CHECK(chart.append_sample(time, i % 13 == 0 ? std::nullopt : std::optional<double>(i % 19)));
    if (i % 8000 == 0) Snapshot(chart, 420, 200);
  }
  CHECK(chart.sample_count() == 12000);
}

} // namespace

int main() {
  auto app = Gtk::Application::create("org.gtk_gauges.tests");
  CHECK(app->register_application());
  circular();
  charts();
  chart_clocks_and_inspection();
  forecast_viewport();
  check_horizon();
  render_matrix();
  scope_and_stress();
}
