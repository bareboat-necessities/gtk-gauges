# gtk-gauges

LVGL-inspired marine instruments for C++20, GTK4 and gtkmm-4.0. The library renders with Cairo and accepts measurements and forecasts supplied by the host application.

## Build and install

Dependencies are CMake 3.20+, a C++20 compiler, pkg-config, and GTK4 with gtkmm-4.0. Package names include `libgtkmm-4.0-dev` on Debian/Ubuntu, `gtkmm4.0-devel` on Fedora, and `gtkmm-4.0` on Arch.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
./build/wind_demo
./build/marine_demo
./build/ins_demo
./build/environment_demo
cmake --install build --prefix "$PWD/sdk"
```

The Windows package uses MSYS2 UCRT64. Run `run.bat`, `run.bat marine`, `run.bat ins`, or `run.bat environment`. Release archives include the installed SDK.

```cmake
find_package(gtk_gauges CONFIG REQUIRED)
target_link_libraries(my_app PRIVATE gtk_gauges::gtk_gauges)
```

Set `CMAKE_PREFIX_PATH` to the SDK path. The same target is available through `add_subdirectory(gtk-gauges)`. Set `GTK_GAUGES_BUILD_DEMOS=OFF` and `BUILD_TESTING=OFF` for a library-only build. See [the external consumer](examples/consumer) for a complete GTK application using the installed package.

## Public instruments

| Class | Measurement and display |
| --- | --- |
| `CircularGauge` | Generic arc scale with configurable sweep, ticks, labels, zones, needle and numeric display. |
| `WindAngleGauge`, `WindSpeedGauge`, `WindInstrumentPanel` | Independent apparent wind angle and speed, with a combined panel. Default speed scale 0–40 kn. |
| `CompassGauge` | Rotating compass card, fixed lubber mark, true or magnetic heading. |
| `RudderGauge`, `HeelGauge` | Signed degrees. The default scale is ±45° and adjustable with `set_limit_deg()`. |
| `TankLevelsGauge` | Independent named 0–100% levels with caller-selected colors. |
| `EngineGauge` | RPM (0–6000 rpm), oil pressure (0–120 psi), or engine temperature (0–120 °C). Each operating scale and its zones are configurable. |
| `ClockGauge` | Analog and 24-hour digital time with an optional date label. |
| `PowerFeedsGauge` | Shore, solar, inverter, AC/DC loads, battery charge, and signed power flow. |
| `ArtificialHorizonGauge` | Roll, pitch and an independent heave indicator. `HorizonScale` sets roll scale, pitch projection and ladder spacing, and heave range. |
| `WaveDirectionGauge`, `RateOfTurnGauge` | Relative wave direction and optional 0–100% confidence. Signed rate of turn with a configurable scale (default ±60 °/min). |
| `MotionChart` | Heave, continuous yaw, sway and surge presets. |
| `EnvironmentalGauge`, `EnvironmentalChart` | Air temperature, pressure, humidity, wind speed, illuminance, solar irradiance, depth, sea temperature, tide elevation, current speed and current set. |
| `CurrentGauge` | Independently available speed and set, with true/magnetic reference. |
| `MoonPhaseGauge`, `SolarEventsGauge` | Lunation phase, local sunrise and sunset, polar day/night. |
| `TimeSeriesChart` | Shared history and forecast engine for additional scalar and angular channels. |

`GaugeWidget` supplies render scheduling, freshness, accessibility, and bounded device-scale-aware caching. `MarineGauge` adds logical panel dimensions and aspect-preserving scaling. `CircularGauge` provides reusable arc geometry and an independent numeric display and needle position. Static and dynamic drawing share formatting, clipping, colors, and geometry helpers. Unicode text requiring shaping uses Pango.

## Theme, range, and measurement quality

```cpp
#include <gtk_gauges.hpp>

using namespace std::chrono_literals;
namespace gauges = gtk_gauges;

// Inside a GTK window constructor or callback.
gauges::CompassGauge compass;
gauges::GaugeTheme night;
night.panel = Gdk::RGBA("#18202a");
night.font_scale = 1.1;
compass.apply_theme(night);
compass.set_stale_timeout(2s);
compass.set_heading_reading({274.0, gauges::ReadingClock::now(), gauges::DataQuality::estimated},
                             gauges::HeadingReference::magnetic_north);
```

Apply the same `GaugeTheme` to multiple gauges or derive independent palettes. It controls faces, borders, fonts, port/starboard, quality and forecast colors. `set_scale_style()`, horizon and rate limits, zones and chart options control instrument configuration. Applying `GaugeTheme` leaves scale and calibration unchanged. Keep calibration and unit conversion of incoming sensor data in the host.

Numeric and optional setters remain available. `std::nullopt` shows unavailable data and zero is a valid measurement wherever its physics allow. Rich setters use `Reading<T>` with a monotonic freshness timestamp (typically reception or acquisition in the same steady-clock domain) and a quality of `valid`, `estimated`, `stale`, `unavailable`, or `invalid`. Stale readings show a labeled last value where appropriate and hide their directional/position indicators. Forecast times use the system clock independently of freshness. Circular gauges retain the raw value, expose `displayed_value()` and `over_range()`, and clamp only the needle position. The legacy display policy also allows clamped numeric readouts. Out-of-range finite readings have a visible limit marker.

## Refresh scheduling

Standalone setters work without a polling callback. A zero refresh interval uses GTK frame coalescing. A positive interval limits data-driven draw requests and schedules the trailing update even if ingestion stops. Staleness transitions, chart clocks, forecast validity and cache settlement also generate redraw deadlines. Unmapped gauges suspend their deadlines and paint current state when remapped. Configuration, input and GTK layout changes can request their own frames.

Share a `RefreshScheduler` when a window has several gauges. Each attached gauge retains the scheduler. A scheduler uses one GLib source, attached by default to GTK's default main context, and arms it for the earliest deadline. Pending deadlines from multiple gauges can be served in one dispatch. A scheduler with an empty queue does no periodic work. Pass an empty pointer to detach a gauge and resume standalone scheduling. `WindInstrumentPanel` forwards its scheduler and interval settings to its three child instruments. Independent windows can use independent schedulers. To use a different context, pass a `GMainContext*` to the constructor. The scheduler keeps a reference for its lifetime. A null context uses the default context.

```cpp
auto dashboard_refresh = std::make_shared<gtk_gauges::RefreshScheduler>();
heave.set_refresh_scheduler(dashboard_refresh);
compass.set_refresh_scheduler(dashboard_refresh);
heave.set_refresh_interval(40ms);
compass.set_refresh_interval(100ms);
// Append every INS sample. The 200 Hz input stream and 25 Hz paint requests are separate.
```

`refresh(now)` remains available for a one-frame freshness override and for older hosts. Remove refresh-only polling when migrating to deadlines. Use `RenderScope` at the start of a custom drawing handler derived directly from `GaugeWidget` so the widget can collect freshness and other deadlines from the frame. `CircularGauge` and `MarineGauge` already do this.

## Marine conventions

| Channel | Reference, unit, and sign |
| --- | --- |
| Heading and absolute bearings | Degrees clockwise from true or magnetic north as explicitly selected by the host. Bearings wrap to [0°, 360°). |
| Apparent wind | Wind comes **from** the indicated relative angle. Bow 0°, port negative, starboard positive, stern +180°. Both ±180° and equivalent turns point aft. Speed uses knots and is nonnegative. Amber marks bow and stern caution sectors. |
| Wave direction | Waves come **from** the indicated relative bearing, clockwise from the bow. 90° is starboard, 270° is port. |
| Current set | Water flows **toward** the indicated bearing. Supply the same true or magnetic north reference for measured and predicted set. |
| Rudder, heel, roll and pitch | Negative rudder/heel is port and positive is starboard. Positive roll lowers starboard. Positive pitch raises the bow. Roll wraps to (−180°, +180°], and physical pitch lies within ±90°. |
| Yaw and rate of turn | Clockwise positive. Yaw is in degrees and the motion chart unwraps adjacent samples within each uninterrupted run. Rate of turn uses degrees per minute, positive turning to starboard. |
| Heave, surge, sway | Displacements in metres, positive up, forward and starboard respectively. |
| Depth and tide | Depth is positive downward from the declared transducer, keel or waterline, in metres. Tide elevation is signed upward from the supplied vertical datum (for example MLLW). Reference setters label the values. The application supplies the appropriate offsets. |
| Electrical power | Positive shore means importing. Positive solar means generating and positive load means consumption. Positive battery power means discharging and negative means charging. Positive inverter flow means DC-to-AC and negative means AC-to-DC. |
| Civil time and moon | Clock and solar setters take seconds since midnight in the selected civil time zone and a host-formatted date. Absolute chart timestamps denote UTC instants; the coast charts format axis ticks in the process's local time zone. Moon phase is [0, 1) since new moon; waxing light is drawn on the right. |

The horizon keeps its linear pitch projection by default at 2.3 design pixels per degree. Bow-up moves the horizon down, and starboard-down rotates the world counterclockwise against the fixed craft reticle. With the horizon outside the dial, the valid side fills the face, any visible pitch marks remain, and the pitch readout indicates a limit. The roll scale and heave indicator have separate limit markers.

`set_display_unit()` controls environmental presentation. Inputs use the metric's native unit (°C, hPa, percent, kn, lx, W/m², m, or degrees). Supported alternatives are °F, kPa, inHg, m/s, km/h and ft. The chart keeps its original samples and transforms display values at render time. A unit change clears a fixed scale so it can be set again in the new displayed units.

## Chart clocks and history

Each chart binds to the steady time domain through `append_sample()` and `set_forecast()`, or to UTC instants through `append_observation()` and `set_predictions()`. Mixing domains returns false. `clear()` releases the domain and data. The display clock, observation timestamp, and steady measurement freshness timestamp have separate roles.

| Mode | Display time and control |
| --- | --- |
| Live (default) | Reads the chart's steady or system clock. Observations can arrive later than their timestamps. The viewport advances as relevant data ages and forecasts activate or expire. |
| Manual | `advance_display_time()` selects manual mode and sets the cursor. Subsequent manual calls allow equal or later timestamps. Input does not move the cursor. |
| Replay | Select `ClockMode::replay`, then `seek()` in either direction. `resume_replay(rate)` advances from a steady-time anchor. `pause_replay()` holds the cursor. Seeking beyond retention shows whatever intersects the selected window, or **NO DATA** when the window is empty. |

Choose manual time or inject `ClockSources` for fixtures and controlled hosts. With the default clocks, steady chart times use `ReadingClock::now()` and absolute chart times use `system_clock`. A live UTC chart reads the current wall clock on each frame. A host that replaces or jumps an injected clock can call `set_clock_sources()` to request reevaluation. A time-zone or DST change affects local display labels. During replay, elapsed steady time drives the cursor even for UTC data. A manual or paused replay frame is independent of wall-clock corrections. Return to steady/UTC live operation with `set_clock_mode(ClockMode::live)`.

Mapped charts schedule the next forecast activation or expiry, the entry or exit of relevant samples, and pixel-scale movement while a trace is visible. They share the widget freshness and return-to-live deadlines. Expired forecasts and empty charts generate no periodic redraws by default. For a following absolute forecast axis, `set_absolute_label_refresh()` accepts `with_data` (the default), `always` (the next changed minute label even with an empty chart), or `on_redraw` (update labels when another event draws a frame). A fixed panned view keeps its axis positions. Unmapped widgets and manual or paused replay clocks suspend chart-clock redraws. Return-to-live can still reset an inspected viewport when its UI deadline elapses.

History retention defaults to the configured history window and can be set independently with `set_history_retention()`. Duration is measured back from the newest retained observation. Capacity defaults to 12,000 and is limited to 250,000 samples. Cursor movements do not evict observations. Same-timestamp readings replace existing ones. Steady samples arrive in order. UTC observations may be inserted or replaced out of order within the retention period and cap. Missing or invalid values break a line. Continuous yaw unwraps between adjacent valid samples and chooses the positive direction for a 180° tie. Bearings use a fixed 0–360° axis and split at north.

For an absolute-time import, build a vector of `TimeSeriesChart::Observation` and pass it to `append_observations()`. Each entry has its original UTC timestamp and a `Reading<double>` with value, steady reception time and quality. Sorted input is read directly. Unsorted input is stably sorted, and the last supplied reading for each timestamp replaces all prior readings at that time. Missing and invalid readings can replace existing readings and leave a gap. One merge applies the duration and sample cap and rebuilds the index once. Continuous yaw carries forward the last evicted sample as an unwrap anchor, and data at or before that anchor cannot revise the evicted turns. On an initial yaw import the older portion can seed turns before it is evicted. Once history exists, incoming records outside the final retention window cannot change retained turns. An empty batch on an accepting chart is a no-op. A domain rejection leaves the chart unchanged.

```cpp
using Chart = gtk_gauges::TimeSeriesChart;
std::vector<Chart::Observation> records;
records.push_back({observed_at, {observed_elevation, received_at, gtk_gauges::DataQuality::estimated}});
tide.append_observations(records);
```

`set_vertical_range()` fixes the axis in display units. Environmental unit changes rebuild affected summaries and clear the fixed range. A subclass of `TimeSeriesChart` with stateful `display_value()` should call `invalidate_display_projection()` after changing its projection.

## Coastal forecasts

```cpp
using Chart = gtk_gauges::TimeSeriesChart;
using namespace std::chrono_literals;
gtk_gauges::EnvironmentalChart tide(gtk_gauges::EnvironmentalMetric::tide_elevation);
tide.set_tide_datum("MLLW");
tide.set_window(2h);
tide.set_future_window(22h);
tide.append_observation(observed_at, observed_elevation);
tide.set_predictions({forecast_generated_at, forecast_expiry, forecast_published_at},
                     supplied_predictions, supplied_events);
```

At a given display instant the chart selects the greatest generation timestamp whose effective availability is at or before the cursor. Effective availability is the later of generation and the optional publication or reception time. Omitting availability treats generation as publication. Pass the best timestamp that represents when the forecast could first be used, especially for replays of delayed feeds. A new publication of the same generation supersedes its previous revision from publication onward. Resubmitting the same generation and effective availability replaces that stored revision. Out-of-order arrivals use these same ordering rules. Selection is a binary search of the retained availability transitions.

The chosen issue expires at the exclusive `expires_at` cutoff or when the cursor passes its last prediction timestamp. An expired, empty, or wholly missing newer issue still supersedes older ones. Valid event annotations remain available when prediction samples are missing. Forecast validity timestamps control where predictions appear and can extend beyond expiry. Prediction timestamps must be strictly increasing and at or after generation. Event timestamps must fall within coverage and carry a valid kind and finite value. The monotonic `set_forecast()` overload uses its issue time for availability and coverage for expiry.

`set_forecast_retention()` sets a duration, issue count and aggregate entry budget. Defaults are seven days, 32 revisions and 250,000 total predictions plus events per chart. The issue limit can grow to 512 and the entry budget can be lowered. On ingestion or policy change the chart advances a retention watermark to the latest effective availability that has been reached at that operation's display time. It drops superseded eligible entries older than the duration behind that watermark while retaining the currently selected issue and future issues for this step. Count or entry pressure then evicts oldest generation first, and oldest publication first within a generation. An issue larger than the configured budget is rejected. This policy keeps a far-future issue from advancing the retention date, with a firm memory bound even during replay or prolonged inactivity. Seeking alone leaves the retained history untouched. `clear_forecast()` clears all issues. Count and sample-budget occupancy are available through `forecast_issue_count()` and `forecast_sample_count()`.

The chart can show a forecast before any observations and continues to accept delayed observations. It shades the future, clips predictions at the present and visible window edges, and uses shortest-path interpolation for wrapped bearings. Missing predictions break the line. Before activation and after expiry, the legend identifies the issue's condition. Tide and current presets use two hours of observations and a 22-hour prediction window. The **Water** showcase loads estimated observations as a batch, keeps future issues scheduled, and offers a tide replay toggle.

## Inspection, zoom and pan

Call `set_interaction_enabled(true)` to enable pointer, touch and keyboard interaction. Hover or tap inside the trace to inspect. Drag or scroll horizontally to pan, and use a vertical scroll or pinch to zoom. The arrow keys move the cursor, + and − zoom, and Home, Escape or a double tap reset the viewport. INS charts retain two minutes so a zoomed or panned view can show individual motion peaks.

`inspect_at()` reports a value in display units. Observations include the original timestamp, reception timestamp and quality. Between connected observations it reports the nearest original sample, with ties going to the earlier sample. The overlay and accessibility description label estimated readings and measured values separately. Future results carry the issue's generation and effective availability timestamps, `predicted = true`, and `DataQuality::estimated`. The overlay identifies exact forecasts and interpolated forecasts. Interpolation requires two valid adjacent predictions and uses the shortest arc for bearings. Missing, invalid, or explicitly stale observations remain gaps. Historical values retain their supplied quality even when their reception is old. Only the current live readout uses the live freshness timeout. `zoom_view()`, `pan_view()` and `reset_view()` are also available to host controls. The viewport clamps to retained or currently relevant time. It returns to the configured clock window after 30 seconds by default. Use `set_return_to_live_after()` to change the delay or set zero for a persistent view. Resetting the viewport keeps the selected clock mode. A historical viewport does not pause ingestion or the display clock.

## Rendering and cache behavior

Chart samples and predictions retain their original timestamps and values. The index keeps projections of extrema and their positions in 32-sample blocks and 512-sample groups. Axis fitting visits group summaries plus partial edges. A continuous full group or block inside one device pixel column can supply the original first, minimum, maximum and last points. Bearing aggregation also checks that the range fits in a half turn, including the existing column's range when sharing a column. Otherwise it scans the samples and preserves each north crossing. Gaps, sparse boundaries and rapidly changing bearings can require sample-level work.

For `V` visible samples, range fitting is O(log N + V/512 + 512) including boundary blocks and viewport lookup. Trace preparation visits O(log N + V/512 + B + K), where `B` counts 32-sample blocks visited when a group cannot be collapsed and `K` counts individual visits and emitted representatives. Both counts depend on visible sampling density and breaks. Uninterrupted histories with many samples per pixel benefit most. Index storage is O(N/32) plus O(N/512), and append/eviction remains amortized O(1). Sorted imports merge, unwrap and rebuild in O(N + M) time for `N` retained and `M` incoming observations. Unsorted imports also pay stable-sort costs. See [benchmark methodology](benchmarks/README.md).

Circular faces can reuse a nearby-sized image for short resize bursts. A one-shot redraw rebuilds the final-sized face after 90 ms of quiet. Device scale, theme and scale configuration invalidate caches. Other static panel layers rebuild immediately when allocation or device scale changes. A cache holds at most 4 MiB per gauge. Beyond that limit the widget draws directly. Reusable letterboxing, radial ticks, text and scale mapping are available in the installed drawing and measurement headers.

## GTK threading and ownership

Create, update, render, and destroy widgets and schedulers on the GTK UI thread. A custom GLib main context determines where the scheduler source dispatches. The application must iterate that context on the GTK UI thread alongside the context GTK uses for its own events. Owning or acquiring a context does not transfer GTK's widget ownership. A worker may populate a queue of plain readings. A `Glib::Dispatcher` owned by the window can notify the GTK thread to drain that queue. Protect the queue with a mutex and release it before updating widgets.

```cpp
// GTK thread: connect once. The worker only touches the queue and dispatcher.
delivery = dispatcher.connect([&] {
  std::vector<Sample> batch;
  {
    std::scoped_lock lock(queue_mutex);
    batch.swap(pending);
  }
  for (const auto& sample : batch)
    heave.append_sample(sample.time, sample.metres);
});
// Shutdown on GTK thread: stop and join the producer, then disconnect delivery
// before destroying the dispatcher and the widgets it updates.
```

Sensor acquisition, networking, decoding, forecasts and estimation live in host applications. Widgets cancel their deadlines when unmapped or destroyed. Their scheduler retains no ownership of the widgets. Accessible text updates when its rendered value changes.

## Compatibility

- The canonical namespace is `gtk_gauges`. Existing global aliases for `CircularGauge`, the wind widgets, and `SailTheme` are retained. Include the GTK headers your code uses directly. Rebuild C++ consumers against the new headers and library.
- `MarineTheme` is an alias of `GaugeTheme`. Existing `SailTheme` and `CircularGauge::Theme` remain adapters. For independent scale and appearance changes, use `set_scale_style()` and `apply_theme(const GaugeTheme&)`. Subclasses whose scale rendering depends on additional state should call `invalidate_face()` when it changes.
- A new circular instrument starts unavailable until the first reading. AWA now wraps. Invalid tank percentages, humidity, confidence and negative wind speeds no longer appear as valid endpoint values. Adapter methods preserve existing unit and sign conventions.
- Replays and tests that previously relied on the newest sample acting as the display time should call `advance_display_time()` or select replay and seek explicitly. A deliberate backward manual timestamp can be set by leaving manual mode and selecting it again, or by using replay.
- The project uses semantic versions. During 0.x, patch releases preserve supported source APIs and incompatible changes require a new minor version and release notes. Rebuild against the installed static library and matching headers when moving between versions. The installed CMake package exports `gtk_gauges::gtk_gauges`, propagates gtkmm and C++20, and supports same-minor version requests.
- The existing two-field forecast and four-field inspection aggregate initializers still work. Structured bindings must account for the new fields. Later publications and out-of-order forecasts follow the documented issue policy.

## Tests and benchmark

```sh
GTK_A11Y=none xvfb-run -a -s "-screen 0 1920x1200x24" ctest --test-dir build --output-on-failure
cmake -S . -B asan -G Ninja -DCMAKE_BUILD_TYPE=Debug -DGTK_GAUGES_SANITIZE=ON
cmake --build asan --parallel 2
GTK_A11Y=none GDK_DISABLE=gl ASAN_OPTIONS=detect_leaks=1:halt_on_error=1 \
  LSAN_OPTIONS=suppressions="$PWD/tests/lsan.supp" UBSAN_OPTIONS=halt_on_error=1 \
  xvfb-run -a -s "-screen 0 1920x1200x24" ctest --test-dir asan --output-on-failure
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DGTK_GAUGES_BUILD_BENCHMARK=ON
cmake --build build --target gtk_gauges_benchmark
GTK_A11Y=none GSK_RENDERER=cairo xvfb-run -a /usr/bin/time -v \
  ./build/gtk_gauges_benchmark dashboard.png
```

See [benchmark methodology](benchmarks/README.md) for the measured workloads and the baseline procedure.
