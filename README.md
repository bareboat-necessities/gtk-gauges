# gtk-gauges

A reusable C++20 library of LVGL-inspired marine instruments for GTK4 and gtkmm. The widgets render with Cairo and accept readings from the host application.

The **wind demo** includes:
- **AWA** (Apparent Wind Angle) gauge: **-180° .. +180°** (port negative, starboard positive)
- **AWS** (Apparent Wind Speed) gauge: **0 .. 40 kn**
- **Theming** (palette/typography/sizing) via a single theme struct

---

## Features

* **GTK4 / gtkmm-4.0**
* **Cairo-rendered** widget using `Gtk::DrawingArea`
* Reusable `CircularGauge`:

    * scale sweep, major/minor ticks
    * major labels + centered readout
    * needle + hub
    * **colored arc zones** (value ranges)
    * **themeable** (colors, font family, geometry)
* Wind, marine, INS, and environmental showcases with sample readings

## Marine instruments

| Widget | Inputs and behavior |
| --- | --- |
| `CompassGauge` | Heading in degrees clockwise from true or magnetic north. The compass card rotates beneath a fixed lubber mark. |
| `RudderGauge`, `HeelGauge` | Signed degrees. Port is negative and starboard is positive. The dial defaults to ±45° and `set_limit_deg()` changes its extent. The needle stops at the end of the scale while the readout shows the supplied angle. |
| `TankLevelsGauge` | A list of named, individually colored tank levels on a 0–100% scale. The grid adds rows as needed. |
| `EngineGauge` | Three independent dials. `Instrument::rpm` defaults to 0–6000 rpm, `Instrument::oil_pressure` to 0–120 psi, and `Instrument::temperature` to 0–120 °C. Set the range and any operating zones for your engine with `set_range()` and `set_zones()`. The readout keeps showing the supplied value beyond the needle's range. |
| `ClockGauge` | Analog and 24-hour digital time, with an optional date label. Supply seconds since midnight in the host application's chosen time zone. |
| `PowerFeedsGauge` | Shore, solar PV, inverter, AC and DC loads, and battery charge and power. Arrows follow the sign of each supplied watt reading. Positive means supply for shore and solar, consumption for loads, discharge for the battery, and DC-to-AC conversion for the inverter. |

Marine readings use `std::optional`. Pass `std::nullopt` for unavailable telemetry. The widgets show a dash for missing readings. Measured zero remains a numeric zero. Call widget setters from the GTK thread. Use `MarineTheme` to customize colors and typography.

---

## Requirements

* C++20 compiler (GCC/Clang)
* CMake ≥ 3.20
* GTK4 + gtkmm-4.0 development packages
* pkg-config

### Package hints

**Debian/Ubuntu:**

* `libgtkmm-4.0-dev`

**Fedora:**

* `gtkmm4.0-devel`

**Arch:**

* `gtkmm-4.0`

(Exact package names vary by distro.)

---

## Build & Run

```bash
mkdir -p build
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build -j
./build/wind_demo
./build/marine_demo
./build/ins_demo
./build/environment_demo
```

The Windows archive is built with MSYS2 UCRT64. Use `run.bat`, `run.bat marine`, `run.bat ins`, or `run.bat environment` to select a showcase.

## Marine INS instruments

| Widget | Inputs and behavior |
| --- | --- |
| `ArtificialHorizonGauge` | Roll in degrees (positive with starboard down), pitch in degrees (positive with bow up), and heave in metres (positive up). The heave indicator shows displacement on its own ±1 m scale and the numeric readout keeps the full value. |
| `WaveDirectionGauge` | Bearing waves come **from**, clockwise from the bow. Bow is 0°, starboard is 90°, stern is 180°, and port is 270°. Confidence is optional and uses 0–100%. |
| `RateOfTurnGauge` | Degrees per minute, positive toward starboard. The default needle range is ±60 °/min. Use `set_limit_deg_per_min()` to change it. |
| `MotionChart` | Four presets for heave, yaw, sway, and surge. Heave, sway, and surge are displacements in metres, positive up, starboard, and forward respectively. Yaw is clockwise in degrees and unwrapped within each uninterrupted run. |

Charts use caller-supplied `std::chrono::steady_clock::time_point` timestamps. The newest timestamp anchors the view. The default window is 20 seconds and each chart retains at most 12,000 samples. Use `set_window()` and `set_sample_capacity()` to adjust it. Append `std::nullopt` to mark a gap. A sample at the newest timestamp replaces that reading, and older inserts are rejected. Call `clear()` before starting a new stream or changing the yaw reference. Yaw unwrapping assumes successive valid samples are separated by less than 180° of rotation.

```cpp
#include <gtk_gauges.hpp>

gtk_gauges::ArtificialHorizonGauge horizon;
gtk_gauges::MotionChart heave(gtk_gauges::MotionChart::Motion::heave);

const auto received_at = std::chrono::steady_clock::now();
horizon.set_attitude({.roll_deg = -2.0, .pitch_deg = 1.7, .heave_m = 0.12});
heave.append_sample(received_at, 0.12);
```

## Environmental instruments

| Measurement | Units and display |
| --- | --- |
| Air temperature, air pressure, relative humidity | °C, hPa, and percent, with independent current readings and history charts. |
| Wind speed, illuminance, solar radiation | History in knots, lux, and W/m², respectively. |
| Depth | History in metres below the caller's depth reference. Increasing depth plots downward. |
| Sea water temperature | Current temperature in °C, with an optional history chart. |
| Tide elevation | Live elevation and a forecast with a short observation trail, in metres relative to a consistent tidal datum. |
| Current | Speed in knots and **set**, the direction water flows toward, clockwise from true or magnetic north. Forecasts show speed and set. Use a consistent north reference for measured and predicted bearings. |
| Moon phase | Fraction of a lunation since new moon, from 0 inclusive to 1 exclusive. The disc uses a fixed orientation with waxing light on the right. |
| Sunrise and sunset | Seconds since local midnight for a caller-selected civil date, with optional date label, polar day, or polar night. |

`EnvironmentalGauge` and `EnvironmentalChart` take an `EnvironmentalMetric` preset. Each chart owns its history. The default environmental window is one hour and the tide window is 24 hours. Use `set_window()` and `set_sample_capacity()` to adjust retention. The preset charts use the same timestamp and gap rules as the INS charts. The host supplies measurements, moon phase, and solar events.

```cpp
#include <gtk_gauges.hpp>

using gtk_gauges::EnvironmentalMetric;
gtk_gauges::EnvironmentalGauge pressure(EnvironmentalMetric::pressure);
gtk_gauges::EnvironmentalChart pressure_history(EnvironmentalMetric::pressure);
pressure.set_reading(1016.4);
pressure_history.append_sample(std::chrono::steady_clock::now(), 1016.4);
```

The Water showcase shows 2 hours of observations and 22 hours of predictions for tide elevation, current speed, and current set. The dashed trace starts at or after the **NOW** marker. Current set stays on a 0–360° scale. The trace wraps at north without a line through the middle of the chart.

Use `set_window()` for the observation span and `set_forecast(now, horizon, points)` to supply future values. Time points use the same steady-clock timeline as observations. Forecasts replace the previous set and remain separate from the live reading. Use an empty vector or missing values to show forecast gaps. The showcase uses a synthetic tide and current model. Applications supply predictions from their chosen source.

Use `TimeSeriesChart` directly for other signals. Its options set the title, units, precision, minimum axis span, scale, and the vertical axis direction.

## Use the library

For a source checkout, link to the CMake target from your application:

```cmake
set(GTK_GAUGES_BUILD_DEMOS OFF CACHE BOOL "Build gtk-gauges demos")
add_subdirectory(gtk-gauges)
target_link_libraries(my_app PRIVATE gtk_gauges::gtk_gauges)
```

For an installed build, run `cmake --install build --prefix /path/to/prefix`. Release archives include the installed package in `sdk/`. Point `CMAKE_PREFIX_PATH` at the install prefix or the extracted `sdk/` directory.

```cmake
find_package(gtk_gauges CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE gtk_gauges::gtk_gauges)
```

Create and update gauges in an existing GTK window or container:

```cpp
#include <gtk_gauges.hpp>

gtk_gauges::CompassGauge compass;
gtk_gauges::EngineGauge oil(gtk_gauges::EngineGauge::Instrument::oil_pressure);
gtk_gauges::TankLevelsGauge tanks;

compass.set_heading_deg(274.0, gtk_gauges::HeadingReference::magnetic_north);
oil.set_reading(54.0);
tanks.set_tanks({
  {"Fuel", 58.3, Gdk::RGBA("#60ca86")},
  {"Fresh water", std::nullopt},
});
```

---

## Wind demo customization

### 1) Adjust sailing zones (AWA)

Zones are configured in `WindInstrumentPanel::apply_theme()`:

```cpp
// Red no-go around the bow:
zones.push_back({-35.0,  35.0, theme_.accent_red,   0.90});

// Green close-hauled window:
zones.push_back({-60.0, -35.0, theme_.accent_green, 0.85});
zones.push_back({ 35.0,  60.0, theme_.accent_green, 0.85});
```

Suggested typical alternatives:

* no-go: ±40°
* green: 40..70° (wider “good” window)

### 2) Theme (LVGL-ish look)

A single theme struct controls the look:

```cpp
SailTheme t;
t.panel_bg = Gdk::RGBA("#0b0e12");

t.gauge.style.face   = Gdk::RGBA("#10151c");
t.gauge.style.ring   = Gdk::RGBA("#27313b");
t.gauge.style.tick   = Gdk::RGBA("#d7dee8");
t.gauge.style.text   = Gdk::RGBA("#eef4ff");
t.gauge.style.subtext= Gdk::RGBA("#9fb0c3");
t.gauge.style.needle = Gdk::RGBA("#ff453a");
t.gauge.style.hub    = Gdk::RGBA("#eef4ff");

t.gauge.style.font_family = "Sans";

// geometry knobs
t.gauge.style.ring_width_frac = 0.10;
t.gauge.style.tick_len_major_frac = 0.12;
t.gauge.style.tick_len_minor_frac = 0.07;
```

Apply it in `main.cpp`:

```cpp
panel_.apply_theme(t);
```

### 3) Feeding real data

The demo uses a timer to animate values. Replace in `DemoWindow::on_tick()`:

```cpp
panel_.set_wind(awa_deg, aws_kn);
```

---

## Notes / Design

* Rendering is done in `CircularGauge::on_draw_gauge()` using Cairo.
* Mapping from value → needle angle is customizable by overriding `value_to_angle_rad()`.
* Zones are drawn as arcs under ticks/labels for a clean instrument look.

---

## Roadmap (nice next steps)

* Needle smoothing (critically damped motion)
* More zone types (bands, gradients, markers)
* Optional “target” bug / second needle (e.g. TWA vs AWA)
* Better typography scaling + label collision avoidance
* Packaging (Meson option), CI builds, screenshots


---

## Contributing

PRs welcome:

* keep it small, readable, and idiomatic C++
* prefer simple structs over heavy abstraction
* avoid global state; keep theming explicit

