# Rendering benchmark

`gtk_gauges_benchmark` snapshots allocated GTK widgets and draws each GSK node into a Cairo image. It reports CPU and elapsed time per operation and can write a deterministic dashboard PNG. The workload covers a changing circular instrument, a ten-widget dashboard, 50/100/200 Hz INS ingestion with one paint per 25 Hz display interval, an 18,000-sample chart, tide and current forecasts, continuous resize, and repeated theme changes.

Run the same test binary source against both versions in Release mode. For example, from a current checkout with development packages installed:

```sh
git worktree add --detach /tmp/gtk-gauges-baseline feba42697e7eed5c84fb75935d5daf59a4c8be89
cmake -S /tmp/gtk-gauges-baseline -B /tmp/gtk-gauges-baseline-build -DCMAKE_BUILD_TYPE=Release
cmake --build /tmp/gtk-gauges-baseline-build --target gtk_gauges --parallel
c++ -std=c++20 -O3 -DNDEBUG $(pkg-config --cflags gtkmm-4.0) \
  -I/tmp/gtk-gauges-baseline/src benchmarks/render.cpp \
  /tmp/gtk-gauges-baseline-build/libgtk_gauges.a $(pkg-config --libs gtkmm-4.0) \
  -o /tmp/gtk-gauges-baseline-benchmark
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release -DGTK_GAUGES_BUILD_BENCHMARK=ON
cmake --build build --target gtk_gauges_benchmark
```

Run both programs on the same machine, display backend and resolution. Use `GSK_RENDERER=cairo` and `GTK_A11Y=none` for a controlled headless comparison and run at least three paired trials. Use GNU `time -v` to measure peak process RSS. The wall time here is snapshot-to-Cairo rasterization latency. GTK compositor scheduling, physical display latency, and sensor I/O are outside this benchmark.
