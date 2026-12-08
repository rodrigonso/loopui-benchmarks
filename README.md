# LoopUI Benchmarks

Reproducible cross-framework benchmarks for [LoopUI](https://github.com/rodrigonso/loopui).

## Suites

### [`gui-bench/`](gui-bench/) — Windows Head-to-Head vs. Rust GUI Frameworks

Implements the exact analytics dashboard (`app`: 30 / 300 / 1,000 / 3,000 unvirtualized rows) and
virtual list (`list`: 10,000 / 1,000,000 rows) spec from
[`zortax/gui-bench`](https://github.com/zortax/gui-bench) in LoopUI v0.5.1 and benchmarks it
head-to-head on Windows against unmodified Release builds (`opt-level=3`, `lto="fat"`,
`codegen-units=1`, `panic="abort"`, `strip="symbols"`) of **`zgui`**, **`iced`**, **`egui`** and
**`gpui-kit`**, plus upstream's stronger editions **`iced-tuned`**, **`gpui-kit-tuned`** and
**`gpui-kit-fast`**.

Every binary is measured externally with zero instrumentation using real Win32 `SendInput`,
free-threaded 120 Hz Windows Graphics Capture with pixel-verified layout checks and ROIs, and
`QueryProcessCycleTime`. Each probe takes 20 samples, the full matrix runs 3 times, and every value
is the median of the 3 passes. Resize is timed to the first fully painted frame at the new size.

- Full tables: [gui-bench/results/results.md](gui-bench/results/results.md)
- Raw per-cell data (median of passes, with min/max): [gui-bench/results/raw.jsonl](gui-bench/results/raw.jsonl)
- Individual passes: [gui-bench/results/run1](gui-bench/results/run1), [run2](gui-bench/results/run2), [run3](gui-bench/results/run3)

![Scaling & 120 Hz Scroll](gui-bench/results/chart-scaling.png)
![Dense UI Interactions @ 3,000 Rows](gui-bench/results/chart-interactions.png)
![Footprint, Startup & 1M-Row Virtual List](gui-bench/results/chart-footprint.png)

## Reproducing

See [gui-bench/README.md](gui-bench/README.md#prerequisites) for the prerequisites. In short:
Windows 11 22H2 or later, Visual Studio with C++, LLVM, Rust through rustup, and
[`loopui`](https://github.com/rodrigonso/loopui) v0.5.1 cloned and built beside this repo (or pass
`-LoopUIRoot PATH` / install the `loopui` CLI on `PATH`). The upstream apps come from
[`zortax/gui-bench`](https://github.com/zortax/gui-bench), pinned to commit `09e4a1f`:

```powershell
# Builds LoopUI + fat-LTO stripped Rust apps and editions + win_bench.exe, runs all 48 cells
# 3 times (about 1.5 hours per pass), and regenerates the median-of-passes tables
.\gui-bench\run.ps1

# Regenerate the 3 retina PNG charts from gui-bench/results/raw.jsonl
.\gui-bench\charts.ps1
```

## License

Apache-2.0. See [LICENSE](LICENSE). Parts are derived from [`zortax/gui-bench`](https://github.com/zortax/gui-bench); see [NOTICE](NOTICE).
