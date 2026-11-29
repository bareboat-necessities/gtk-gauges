#include "marine_gauges.hpp"
#include "marine_drawing.hpp"

#include <cmath>

namespace gtk_gauges {

EngineGauge::EngineGauge(Instrument instrument) : instrument_(instrument) {
  set_content_width(160);
  set_content_height(125);
  switch (instrument_) {
    case Instrument::rpm:
      set_range(0.0, 6000.0);
      set_title("ENGINE RPM");
      break;
    case Instrument::oil_pressure:
      set_range(0.0, 120.0);
      set_title("OIL PRESSURE");
      break;
    case Instrument::temperature:
      set_range(0.0, 120.0);
      set_title("ENGINE TEMP");
      break;
  }
  auto dial = style_;
  dial.start_deg = -222.0;
  dial.end_deg = 42.0;
  dial.major_ticks = instrument_ == Instrument::oil_pressure ? 5 : 7;
  dial.minor_ticks = 3;
  dial.ring_width_frac = 0.02;
  dial.label_radius_frac = 0.76;
  dial.value_radius_frac = 0.48;
  dial.title_radius_frac = 0.68;
  dial.needle_radius_frac = 0.68;
  dial.hub_radius_frac = 0.057;
  dial.show_unclamped_readout = true;
  set_scale_style(dial);
  apply_theme(MarineTheme{});
}

void EngineGauge::set_reading(std::optional<double> reading) {
  CircularGauge::set_reading(Reading<double>::measured(reading));
}

bool EngineGauge::accepts_value(double reading) const {
  return std::isfinite(reading) &&
         (instrument_ == Instrument::temperature ? reading >= -273.15 : reading >= 0);
}

void EngineGauge::apply_theme(const MarineTheme& theme) {
  auto palette = theme;
  palette.needle = instrument_ == Instrument::temperature ? theme.amber : theme.blue;
  CircularGauge::apply_theme(palette);
}

std::string EngineGauge::format_major_label(int major_index, double major_value) const {
  if (major_index >= 0 && static_cast<std::size_t>(major_index) < major_labels_override_.size()) {
    return major_labels_override_[major_index];
  }
  if (instrument_ == Instrument::rpm && std::abs(major_value) >= 1000.0 &&
      std::fmod(major_value, 1000.0) == 0.0) {
    return drawing::number(major_value / 1000.0) + "k";
  }
  return drawing::number(major_value);
}

std::string EngineGauge::format_value_readout(double value) const {
  switch (instrument_) {
    case Instrument::rpm: return drawing::number(value) + " rpm";
    case Instrument::oil_pressure: return drawing::number(value, 1) + " psi";
    case Instrument::temperature: return drawing::number(value, 1) + " °C";
  }
  return drawing::number(value);
}

} // namespace gtk_gauges
