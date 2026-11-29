# Benchmark and stress workloads

Use a native Release build with GTK4, gtkmm, Cairo, CMake, pkg-config, Xvfb, xauth and time. The same commands work on 64-bit Raspberry Pi OS or Debian. Record the board, OS, compiler, GTK version, renderer, screen resolution, RAM, CPU governor, clock speed and temperature. Run both builds in the same session and use an available CPU for both when pinning. Repeat runs to account for scheduling and cache variance.

| Argument | Workload and metrics |
| --- | --- |
| No flag or PNG filename | Original rendering suite, including 50/100/200 Hz INS, scalar and heave histories, zoom and pan, forecast replacement, yaw ingestion, resize and theme changes. Reports CPU, mean, median, p95 and maximum operation latency in microseconds. |
| `--production` | Mixed 10/25/50/100-instrument snapshots with 200 Hz heave, 25 Hz navigation and 1 Hz environment. Includes 1k to 250k point scalar and bearing preparation, range queries, irregular headings, dense crossings, gaps, issue replacement, replay frames and forecast RSS. |
| `--forecast` | Runs forecast CPU, frame and RSS measurements in isolation from the larger rendering workloads. |
| `--mapped` | Mapped 10/25/50/100-dial dashboard workloads. Reports delivered paints and scheduler wakes, active CPU over 1.1 seconds, and drain/idle CPU over 650 ms. |
| `--imports [trial]` | Backfill 100, 1,000 and 10,000 observations into a 250,000-sample history. Also imports 100,000 records into a chart seeded with 150,000. Measures individual, sorted batch and unsorted batch paths, with setup excluded. The trial number rotates strategy order. |
| `--idle` | No history and one expired forecast, running replay at 120× so the baseline's idle wakeups can be counted over 2.2 seconds. Reports CPU, wakes and pending deadlines. |
| `--stress [seconds] [speed]` | Two simultaneous mixed dashboards and independent schedulers. Runs for the configured number of simulated seconds (120 by default) at the given acceleration (1× by default). Delivers all input timestamps through catch-up batches. Exercises forecast retention, backfill, replay, resize, theme changes, hide/remap and widget replacement. Reports cumulative input samples, issues, actual window paints, wakes, time and process RSS. |

The three frame-latency statistics time snapshot preparation and Cairo rasterization, not display presentation. RSS includes GTK, Cairo, libc allocations and the framebuffer. The forecast workload records RSS after initial construction and again after eight issues of 31,250 samples. A 250,000-sample index holds about 7,813 block summaries and 489 group summaries. On a build with 40-byte summaries, this adds about 19 KiB of group payload beyond the baseline's 305 KiB of block payload, excluding allocator overhead. The forecast index also keeps one timestamp per uninterrupted visible run to skip gaps when planning the next wakeup.

```sh
git worktree add --detach /tmp/gtk-gauges-baseline efaffd0a9cda9f2a31f199e07170499e485ace3c
cmake -S /tmp/gtk-gauges-baseline -B /tmp/gtk-gauges-baseline-build -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/gtk-gauges-baseline-build --target gtk_gauges --parallel 2
c++ -std=c++20 -O3 -DNDEBUG -DGTK_GAUGES_BASELINE=1 $(pkg-config --cflags gtkmm-4.0) \
  -I/tmp/gtk-gauges-baseline/src benchmarks/render.cpp \
  /tmp/gtk-gauges-baseline-build/libgtk_gauges.a $(pkg-config --libs gtkmm-4.0) \
  -o /tmp/gtk-gauges-baseline-benchmark
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DGTK_GAUGES_BUILD_BENCHMARK=ON
cmake --build build --target gtk_gauges_benchmark --parallel 2
export GTK_A11Y=none GSK_RENDERER=cairo GDK_DISABLE=gl
xvfb-run -a -s "-screen 0 1920x1200x24" sh -c '
  baseline=/tmp/gtk-gauges-baseline-benchmark
  current=./build/gtk_gauges_benchmark
  for scale in 1 2; do
    export GDK_SCALE=$scale
    for trial in 1 2 3; do
      if [ $((trial % 2)) -eq 0 ]; then order="current baseline"; else order="baseline current"; fi
      for variant in $order; do
        if [ "$variant" = baseline ]; then binary=$baseline; else binary=$current; fi
        echo "scale=$scale trial=$trial variant=$variant order=$order"
        /usr/bin/time -v "$binary" --production
        "$binary" --forecast
        "$binary" --idle
        if [ "$scale" -eq 1 ]; then "$binary" --imports "$trial"; fi
      done
    done
  done
  export GDK_SCALE=1
  ./build/gtk_gauges_benchmark --stress 180 1
  ./build/gtk_gauges_benchmark --stress 1200 30
'
```

For a multi-hour soak set the simulated seconds to 7,200 or more. Observe RSS after chart and forecast retention reach their configured limits. A successful ARM64 CI job verifies the build and tests for that architecture. Use the native benchmark on a Raspberry Pi for board-specific performance numbers.
