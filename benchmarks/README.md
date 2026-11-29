# Rendering benchmark

The existing `gtk_gauges_benchmark` measures an allocated widget snapshot and GSK node rasterization to a Cairo image. It reports CPU and elapsed time per operation as well as median, p95 and maximum operation latency in microseconds. `--mapped` measures delivery and GTK draw callbacks from real mapped dashboards of 10, 25, 50 and 100 dials. Its input batches carry a mix of 200 Hz, 25 Hz and 1 Hz channels and 40, 90 and 250 ms refresh intervals. It reports CPU over a 1.1-second active run and a 650 ms drain/idle interval. The baseline uses its documented host refresh loop. The deadline scheduler receives the same simulated measurements and reports dispatch counts and pending deadlines. Offscreen dashboard snapshots cover a mixed set of ten instruments, including INS and forecasts.

The offscreen workloads include individual dials, 50/100/200 Hz INS ingestion with one paint per 25 Hz display interval, five history sizes between 1,000 and 250,000, irregular and gapped histories, and the cost of trace preparation without Cairo. They also cover forecast replacement, bearing wrapping, theme changes, resize and zoom/pan on the new branch. Use `--chart-extra` on each executable for the 50,000-sample continuous yaw and chart resize pair. Manual display time makes recorded synthetic timestamps reproducible across versions. The history and prediction traces preserve their original data across both builds.

Use a native Release build on each test machine. The same commands apply on 64-bit Raspberry Pi OS/Debian with `libgtkmm-4.0-dev cmake ninja-build pkg-config xvfb xauth time` installed. Keep the compositor/backend, GTK and Cairo versions, screen resolution, font configuration and CPU governor consistent between builds. Example paired run on a single available CPU:

```sh
git worktree add --detach /tmp/gtk-gauges-baseline 5292ec7bae108b3f97f934848180d5880e5cf1ef
cmake -S /tmp/gtk-gauges-baseline -B /tmp/gtk-gauges-baseline-build -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/gtk-gauges-baseline-build --target gtk_gauges --parallel
c++ -std=c++20 -O3 -DNDEBUG $(pkg-config --cflags gtkmm-4.0) \
  -I/tmp/gtk-gauges-baseline/src benchmarks/render.cpp \
  /tmp/gtk-gauges-baseline-build/libgtk_gauges.a $(pkg-config --libs gtkmm-4.0) \
  -o /tmp/gtk-gauges-baseline-benchmark
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DGTK_GAUGES_BUILD_BENCHMARK=ON
cmake --build build --target gtk_gauges_benchmark --parallel
export GTK_A11Y=none GSK_RENDERER=cairo GDK_DISABLE=gl
xvfb-run -a -s "-screen 0 1920x1200x24" sh -c '
  for scale in 1 2; do
    export GDK_SCALE=$scale
    for trial in 1 2 3; do
      /usr/bin/time -v /tmp/gtk-gauges-baseline-benchmark "baseline-$scale.png"
      /usr/bin/time -v ./build/gtk_gauges_benchmark "current-$scale.png"
    done
    /tmp/gtk-gauges-baseline-benchmark --mapped
    ./build/gtk_gauges_benchmark --mapped
  done
'
```

Pair trials in the same X server session. Use `taskset -c N` with the same allowed CPU for both executables if the host can dedicate one. Peak RSS covers the whole process, including GTK, Cairo and framebuffer allocations. Mapped paints count draw callbacks. Physical display latency, compositor frame times, hardware I/O, heap allocation counts and process-external GPU memory are outside these measurements.
