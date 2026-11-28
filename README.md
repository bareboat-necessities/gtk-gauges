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
* Wind and marine demos with live sample readings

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
```

The Windows archive is built with MSYS2 UCRT64. Use `run.bat` for the wind demo and `run.bat marine` for the marine demo.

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

