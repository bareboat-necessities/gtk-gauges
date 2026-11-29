#include "wind_instrument.hpp"
#include "marine_drawing.hpp"

#include <gtkmm/snapshot.h>
#include <gtk/gtk.h>

#include <array>
#include <utility>

namespace gtk_gauges {
namespace {

bool valid_speed(double knots) { return std::isfinite(knots) && knots >= 0; }

} // namespace

WindAngleGauge::WindAngleGauge() {
  set_title("APP WIND");
  set_unit("AWA");
  set_range(-180.0, 180.0);
  apply_geometry_overrides_();
}

void WindAngleGauge::apply_theme(const CircularGauge::Theme& theme) {
  CircularGauge::apply_theme(theme);
  apply_geometry_overrides_();
}

void WindAngleGauge::apply_geometry_overrides_() {
  auto dial = style_;
  // Bow at zero, starboard at +90°, port at −90°, stern at ±180°.
  dial.start_deg = -270;
  dial.end_deg = 90;
  dial.major_ticks = 13;
  dial.minor_ticks = 2;
  dial.value_radius_frac = 0.48;
  dial.value_precision = 0;
  set_scale_style(dial);
}

void WindAngleGauge::set_angle_deg(double degrees) {
  set_angle_reading(Reading<double>::measured(degrees));
}

void WindAngleGauge::set_angle_reading(Reading<double> degrees) {
  degrees = finite_reading(degrees);
  if (degrees.value) degrees.value = normalize_relative(*degrees.value);
  set_reading(degrees);
}

void WindAngleGauge::set_speed_kn(double knots) {
  set_speed_reading(Reading<double>::measured(knots));
}

void WindAngleGauge::set_speed_reading(Reading<double> knots) {
  if (replace_reading(speed_kn_, validate_reading(knots, valid_speed))) data_changed();
}

double WindAngleGauge::value_to_angle_rad(double value) const {
  // The two zone endpoints at the stern must retain their distinct positions.
  return deg_to_rad(-90.0 + std::clamp(value, -180.0, 180.0));
}

std::string WindAngleGauge::format_major_label(int index, double value) const {
  if (index == 0) return {};
  return drawing::number(std::abs(value) == 180.0 ? 180.0 : value);
}

DataQuality WindAngleGauge::readout_quality() const { return quality(speed_kn_); }

std::string WindAngleGauge::readout_text(DataQuality status) const {
  return speed_kn_.value ? drawing::number(*speed_kn_.value, 1) + " kn" : quality_text(status);
}

WindSpeedGauge::WindSpeedGauge() {
  set_title("WIND SPD");
  set_unit("kn");
  set_range(0.0, 40.0);
  apply_geometry_overrides_();
}

void WindSpeedGauge::apply_theme(const CircularGauge::Theme& theme) {
  CircularGauge::apply_theme(theme);
  apply_geometry_overrides_();
}

bool WindSpeedGauge::accepts_value(double value) const { return valid_speed(value); }

void WindSpeedGauge::apply_geometry_overrides_() {
  auto dial = style_;
  dial.start_deg = -225;
  dial.end_deg = 45;
  dial.major_ticks = 9;
  dial.minor_ticks = 4;
  dial.value_precision = 1;
  dial.value_radius_frac = 0.48;
  set_scale_style(dial);
}

WindInstrumentPanel::WindInstrumentPanel() : Gtk::Box(Gtk::Orientation::VERTICAL) {
  set_spacing(12);
  auto* row = Gtk::make_managed<Gtk::Box>(Gtk::Orientation::HORIZONTAL);
  row->set_spacing(12);
  row->set_margin_start(16);
  row->set_margin_end(16);
  row->set_margin_top(16);
  angle_.set_hexpand(true);
  angle_.set_vexpand(true);
  speed_.set_hexpand(true);
  speed_.set_vexpand(true);
  row->append(angle_);
  row->append(speed_);
  readout_.set_margin_top(6);
  readout_.set_margin_bottom(18);
  append(*row);
  append(readout_);
  apply_theme(SailTheme{});
}

void WindInstrumentPanel::snapshot_vfunc(const Glib::RefPtr<Gtk::Snapshot>& snapshot) {
  graphene_rect_t bounds;
  graphene_rect_init(&bounds, 0, 0, get_width(), get_height());
  gtk_snapshot_append_color(snapshot->gobj(), theme_.panel_bg.gobj(), &bounds);
  Gtk::Box::snapshot_vfunc(snapshot);
}

void WindInstrumentPanel::apply_theme(const SailTheme& theme) {
  theme_ = theme;
  angle_.apply_theme(theme.gauge);
  speed_.apply_theme(theme.gauge);
  angle_.set_zones({
      {-60, -20, theme.accent_red}, {-20, 20, theme.accent_no_go}, {20, 60, theme.accent_green},
      {160, 180, theme.accent_no_go}, {-180, -160, theme.accent_no_go}
  });
  GaugeTheme palette;
  palette.text = theme.gauge.style.text;
  readout_.apply(palette);
  queue_draw();
}

void WindInstrumentPanel::apply_theme(const GaugeTheme& theme) {
  SailTheme sail;
  sail.panel_bg = theme.panel;
  sail.accent_red = theme.port;
  sail.accent_green = theme.starboard;
  sail.accent_no_go = theme.amber;
  sail.gauge.style.text = theme.text;
  apply_theme(sail);
  angle_.apply_theme(theme);
  speed_.apply_theme(theme);
  readout_.apply(theme);
}

void WindInstrumentPanel::set_wind(double awa, double aws) {
  set_wind_readings(Reading<double>::measured(awa), Reading<double>::measured(aws));
}

void WindInstrumentPanel::set_wind_readings(Reading<double> angle, Reading<double> speed) {
  angle_.set_angle_reading(angle);
  angle_.set_speed_reading(speed);
  speed_.set_reading(speed);
  readout_.update();
}

void WindInstrumentPanel::set_stale_timeout(ReadingClock::duration timeout) {
  angle_.set_stale_timeout(timeout);
  speed_.set_stale_timeout(timeout);
  readout_.set_stale_timeout(timeout);
}

void WindInstrumentPanel::set_refresh_scheduler(std::shared_ptr<RefreshScheduler> scheduler) {
  for (GaugeWidget* gauge : std::array<GaugeWidget*, 3>{&angle_, &speed_, &readout_})
    gauge->set_refresh_scheduler(scheduler);
}

void WindInstrumentPanel::set_refresh_intervals(ReadingClock::duration angle, ReadingClock::duration speed) {
  angle_.set_refresh_interval(angle);
  speed_.set_refresh_interval(speed);
  readout_.set_refresh_interval(std::min(angle, speed));
}

void WindInstrumentPanel::refresh(ReadingClock::time_point now) {
  angle_.refresh(now);
  speed_.refresh(now);
  readout_.refresh(now);
}

WindInstrumentPanel::Readout::Readout(const WindAngleGauge& angle, const WindSpeedGauge& speed)
    : GaugeWidget(0, 18), angle_(angle), speed_(speed) {
  set_accessible_name("Apparent wind");
  set_draw_func(sigc::mem_fun(*this, &Readout::draw));
}

void WindInstrumentPanel::Readout::draw(const Context& cr, int width, int height) {
  const RenderScope frame(*this);
  const auto& direction = angle_.reading();
  const auto& speed = speed_.reading();
  const auto a = quality(direction);
  const auto s = quality(speed);
  const auto text = "AWA " + drawing::reading_text(direction, a, 0, "°") +
                    "   |   AWS " + drawing::reading_text(speed, s, 1, " kn");
  drawing::label(cr, appearance(), text, {width * 0.5, height * 0.5}, 13,
                 appearance().text, drawing::Align::center, false, std::max(0, width - 8));
  set_accessible_readout(text, DataQuality::valid);
}

} // namespace gtk_gauges
