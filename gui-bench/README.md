# Windows Head-to-Head: LoopUI vs `zortax/gui-bench`

An apples-to-apples Windows benchmark implementing the exact dashboard and virtual-list spec from
[`zortax/gui-bench`](https://github.com/zortax/gui-bench) (`apps/shared/dashboard.rs`) in LoopUI
(C++ / Win32 / D3D11) and comparing it head-to-head against the unmodified upstream Rust benchmark
apps built and run on the same Windows machine:

| Framework | Build |
|---|---|
| LoopUI | v0.5.1, default Release (full LTO) |
| `zgui`, `iced`, `egui`, `gpui-kit` | upstream apps |
| `iced-tuned` | upstream `tuned` feature: rows and cards wrapped in `lazy` |
| `gpui-kit-tuned` | upstream `tuned` feature: stable views embedded as `cached` views |
| `gpui-kit-fast` | upstream GPUI Fast edition |

Every Rust app is built with `opt-level=3`, `lto="fat"`, `codegen-units=1`, `panic="abort"` and
`strip="symbols"`.

Results: [results/results.md](results/results.md). Aggregated per-cell JSONL (median of passes,
with each probe's min/max across passes): [results/raw.jsonl](results/raw.jsonl). Individual
passes: `results/run1`–`run3`.

## Prerequisites

- Windows 11 22H2 or later, ideally with a 120 Hz display. The harness asks Windows Graphics
  Capture for every refresh, which older Windows versions cap at 60 Hz.
- Visual Studio 2022 or later with the **Desktop development with C++** workload and a Windows SDK.
- LLVM at `C:\Program Files\LLVM`. The harness builds `win_bench.exe` with its `clang-cl`.
- Rust through [rustup](https://rustup.rs). The upstream apps pin their toolchain in
  `rust-toolchain.toml`, and rustup installs it on the first build.
- Git and Microsoft Edge. Edge renders the PNG charts.
- [`loopui`](https://github.com/rodrigonso/loopui) cloned beside this repo at the benchmarked
  release, with its CLI built:

  ```powershell
  git clone --branch v0.5.1 https://github.com/rodrigonso/loopui.git
  cd loopui
  .\tools\build.ps1 -Configuration Debug
  ```

`run.ps1` clones [`zortax/gui-bench`](https://github.com/zortax/gui-bench) at the pinned commit
`09e4a1f` into `upstream/` on its first run.

## Running

```powershell
# Clones zortax/gui-bench into upstream/, builds every app and edition + win_bench.exe, runs the
# full matrix 3 times with 20 samples per probe, and writes the median of the passes
.\gui-bench\run.ps1

# Re-run without rebuilding
.\gui-bench\run.ps1 -NoBuild

# Quick subset
.\gui-bench\run.ps1 -NoBuild -Frameworks loopui,zgui -AppRows 300,3000 -ListRows 1000000 -Samples 4 -Runs 1

# Regenerate the 3 retina PNG charts from results/raw.jsonl
.\gui-bench\charts.ps1
```

A full run takes about 1.5 hours per pass and drives the real mouse and keyboard, so leave the
machine alone while it runs.

## Methodology

Because `zortax/fakeland` is a Linux/Wayland-only compositor and LoopUI targets Windows (Win32 +
D3D11) and macOS (AppKit + Metal), this suite reproduces `fakeland`'s external-measurement design
natively on Windows (`runner/win_bench.cpp`):

- **Zero app instrumentation:** Every binary runs unmodified via `--scenario app|list --rows N`.
  (`iced` has a single `#[cfg(target_os = "linux")]` guard added to `application_id` so it compiles
  on Windows; no other upstream app code is modified.)
- **External 120 Hz frame capture:** Free-threaded Windows Graphics Capture
  (`Direct3D11CaptureFramePool::CreateFreeThreaded`) with
  `IGraphicsCaptureSession5::MinUpdateInterval = 0` so WGC delivers every DWM refresh (120 Hz)
  instead of capping at 60 Hz.
- **Pixel-verified layout & responses:** Every cell validates the exact `APP_CHECKS` (9 points) or
  `LIST_CHECKS` (4 points) from `zortax/gui-bench/runner/src/dashboard.rs`, injects real Win32 input
  (`SendInput`) with randomized sub-refresh phase offsets, and measures until the first captured
  frame whose target ROI pixels actually change.
- **Resize to a fully painted frame:** For each of 10 steps from 640×480 to 1200×800, the harness
  first lets the app settle at that size to capture a reference, then times the step until a
  captured frame matches that reference across the whole window, including the newly exposed
  edges. A frame that has the new size but unpainted edges doesn't count. The time to that first
  new-size frame is reported separately as `resize_first`.
- **Split asymmetric probes:** Asymmetric probes (`key_search_hide` vs `key_search_restore`,
  `page_messages` vs `page_overview`) are reported separately.
- **Dual timing metrics:** Each interaction reports both:
  1. **WGC end-to-end p50 ms** (`frame_ts - input_ts`, which includes ~4.2 ms average DWM refresh
     wait at 120 Hz — fair across all frameworks on the same display).
  2. **Process CPU ms** (`QueryProcessCycleTime` converted at the measured TSC rate, bracketed from
     input injection to changed-frame arrival — unquantized CPU cost free of refresh-rate rounding).
- **Repeated passes:** Each probe takes 20 samples, the whole matrix runs 3 times, and every
  reported value is the median of the 3 passes. Treat results whose min/max ranges across passes
  overlap as ties.

## Layout

- `loopui_app/` — LoopUI implementation of `apps/shared/dashboard.rs` (`app` and `list` scenarios)
  using LoopUI's built-in components (`TextInput`, `Toggle`, `Checkbox`, `SegmentedButton`,
  `Button`, `DropdownMenu`, `Spinner`, `ListView`).
- `runner/win_bench.cpp` — Standalone Win32 + D3D11 + WGC external benchmark harness.
- `upstream/` — Shallow clone of `zortax/gui-bench` at the pinned commit (gitignored).
- `run.ps1` — Builds every app and edition, and runs the matrix for each pass.
- `aggregate.ps1` — Combines the passes into the median-of-passes `results/raw.jsonl`.
- `summarize.ps1` / `charts.ps1` — Markdown report and PNG charts.
