# Windows Head-to-Head: LoopUI vs `zortax/gui-bench`

Host: **AMD Ryzen 7 5800X3D 8-Core Processor**, **NVIDIA GeForce RTX 4080**, Microsoft Windows 11 Home (build 26300), 5120x2160 @ **120 Hz**, window **1600x1000** physical px (1280x800 logical @ 1.25x).

All apps run **unmodified** and are measured externally via real Win32 `SendInput` + free-threaded 120 Hz Windows Graphics Capture (`IGraphicsCaptureSession5::MinUpdateInterval = 0`) + `QueryProcessCycleTime`. `iced-tuned` and `gpui-kit-tuned` are upstream's `tuned` feature builds (`lazy` rows / cached views); `gpui-kit-fast` is upstream's GPUI Fast edition.
Latency cells show **WGC end-to-end p50 ms** (includes ~4.2 ms average DWM vblank wait at 120 Hz) and **(process CPU ms)** in parentheses (unquantized work per interaction).

Every value is the **median of 3 full passes**. **Resize** is the time to the first frame whose pixels match the fully painted window at the new size; **Resize 1st** is the time to the first captured frame at the new size, which may still show unpainted edges.

## 1. Baseline (`app`, 30 rows / 558 elements)

| Framework | Layout | Startup (ms) | Working Set (MB) | Private (MB) | Idle CPU (ms/s) | Idle FPS | Binary (MB) |
|---|---|---:|---:|---:|---:|---:|---:|
| loopui | 9/9 | 264 | 9.4 | 60.7 | 0.40 | 0.0 | 0.93 |
| zgui | 9/9 | 2,976 | 118.6 | 187.4 | 0.46 | 0.0 | 18.80 |
| iced | 9/9 | 676 | 158.9 | 202.9 | 0.99 | 0.0 | 7.51 |
| iced-tuned | 9/9 | 682 | 158.8 | 204.7 | 0.98 | 0.0 | 7.53 |
| egui | 9/9 | 560 | 157.0 | 371.7 | 1.01 | 0.0 | 9.96 |
| gpui-kit | 9/9 | 296 | 61.9 | 78.0 | 5.25 | 0.0 | 14.88 |
| gpui-kit-tuned | 9/9 | 294 | 62.3 | 78.4 | 5.28 | 0.0 | 14.88 |
| gpui-kit-fast | 9/9 | 292 | 68.1 | 82.7 | 0.64 | 0.0 | 17.08 |

## 2. Hover & Scroll Scaling (`app`: 30 / 300 / 1,000 / 3,000 rows)

| Framework | Hover Row @ 30 | Hover Row @ 300 (3.5k) | Hover Row @ 1k (11k) | Hover Row @ 3k (33k) | CPU Slope / 1k elems | Scroll 120 Hz (300 / 1k / 3k rows) |
|---|---|---|---|---|---:|---|
| loopui | 14.4 (0.5) | 16.0 (1.2) | 18.3 (3.2) | 22.2 (8.2) | 0.24 ms | 119fps (1% miss) / 119fps (1% miss) / 59fps (51% miss) |
| zgui | 15.8 (0.7) | 16.5 (0.7) | 15.4 (0.8) | 14.6 (0.9) | 0.01 ms | 119fps (1% miss) / 119fps (1% miss) / 119fps (1% miss) |
| iced | 16.0 (0.7) | 16.2 (0.8) | 14.2 (1.1) | 16.0 (1.9) | 0.04 ms | 119fps (1% miss) / 119fps (1% miss) / 119fps (1% miss) |
| iced-tuned | 16.6 (0.6) | 15.4 (0.8) | 15.1 (1.0) | 15.5 (1.9) | 0.04 ms | 119fps (1% miss) / 119fps (1% miss) / 119fps (1% miss) |
| egui | 17.0 (3.3) | 18.3 (10.7) | 25.2 (23.5) | 60.4 (55.8) | 1.61 ms | 119fps (1% miss) / 99fps (18% miss) / 33fps (73% miss) |
| gpui-kit | 19.0 (2.7) | 27.5 (11.8) | 61.2 (46.3) | 189.2 (178.8) | 5.39 ms | 85fps (29% miss) / 21fps (82% miss) / 5fps (96% miss) |
| gpui-kit-tuned | 19.3 (2.3) | 27.7 (11.4) | 61.3 (44.9) | 187.8 (176.6) | 5.34 ms | 86fps (28% miss) / 22fps (82% miss) / 5fps (96% miss) |
| gpui-kit-fast | 21.4 (1.5) | 21.3 (5.1) | 34.9 (16.5) | 88.1 (71.9) | 2.16 ms | 115fps (4% miss) / 57fps (53% miss) / 11fps (91% miss) |

## 3. All Interactions @ 300 rows (3,528 elements) — WGC p50 ms (CPU ms)

| Framework | Hover Nav | Hover Row | Compare | Filter | Sort | Menu | Search Hide | Search Restore | Page->Msgs | Page->Over | Resize | Resize 1st | Live 120 Hz | RAM (MB) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---:|
| loopui | 14.4 (1.1) | 16.0 (1.2) | 30.2 (4.1) | 19.2 (2.6) | 21.7 (3.3) | 15.4 (2.4) | 13.8 (0.8) | 14.8 (2.7) | 33.2 (4.6) | 33.9 (4.8) | 16.3 (1.3) | 13.3 | 120 fps (0.0% miss, 1.15 ms) | 12.6 |
| zgui | 13.9 (0.6) | 16.5 (0.7) | 40.2 (4.3) | 39.9 (5.1) | 17.1 (1.9) | 9.7 (0.9) | 20.1 (6.3) | 39.4 (44.5) | 52.0 (43.4) | 60.2 (46.3) | 23.1 (5.4) | 16.5 | 120 fps (0.0% miss, 0.50 ms) | 140.5 |
| iced | 13.8 (0.8) | 16.2 (0.8) | 16.0 (1.9) | 20.6 (4.5) | 24.3 (6.3) | 25.9 (8.0) | 16.5 (2.0) | 22.1 (6.6) | 50.6 (21.6) | 32.7 (9.8) | 23.9 (5.0) | 14.5 | 120 fps (0.0% miss, 1.58 ms) | 165.1 |
| iced-tuned | 14.0 (0.8) | 15.4 (0.8) | 15.6 (1.4) | 21.4 (4.6) | 23.3 (6.3) | 25.0 (8.3) | 17.3 (2.0) | 21.8 (6.8) | 45.8 (21.1) | 35.1 (9.6) | 24.8 (4.9) | 13.8 | 120 fps (0.0% miss, 1.07 ms) | 165.2 |
| egui | 19.2 (10.3) | 18.3 (10.7) | 26.3 (14.2) | 25.5 (12.0) | 26.3 (14.2) | 34.6 (14.4) | 18.4 (4.7) | 23.2 (19.3) | 52.2 (23.0) | 57.5 (25.4) | 28.5 (12.1) | 16.2 | 120 fps (0.0% miss, 3.52 ms) | 161.5 |
| gpui-kit | 28.7 (12.1) | 27.5 (11.8) | 33.6 (31.4) | 32.6 (29.7) | 31.6 (16.4) | 27.8 (14.9) | 20.4 (2.5) | 40.2 (25.6) | 44.9 (18.4) | 59.8 (26.2) | 29.2 (14.7) | 15.1 | 87 fps (27.8% miss, 11.76 ms) | 79.2 |
| gpui-kit-tuned | 19.5 (1.6) | 27.7 (11.4) | 30.7 (18.3) | 30.8 (17.1) | 31.8 (15.4) | 28.1 (14.8) | 21.7 (2.3) | 40.9 (25.0) | 44.6 (16.8) | 59.4 (26.4) | 28.4 (13.9) | 15.2 | 120 fps (0.0% miss, 1.43 ms) | 78.8 |
| gpui-kit-fast | 21.0 (1.3) | 21.3 (5.1) | 23.5 (9.7) | 22.7 (9.6) | 23.8 (8.5) | 23.3 (8.1) | 22.0 (3.8) | 30.4 (14.6) | 41.9 (15.5) | 49.6 (22.1) | 23.2 (9.5) | 14.9 | 120 fps (0.0% miss, 1.26 ms) | 83.1 |

## 4. All Interactions @ 3,000 rows (33,228 elements) — WGC p50 ms (CPU ms)

| Framework | Hover Nav | Hover Row | Compare | Filter | Sort | Menu | Search Hide | Search Restore | Page->Msgs | Page->Over | Resize | Resize 1st | Live 120 Hz | RAM (MB) |
|---|---|---|---|---|---|---|---|---|---|---|---|---|---|---:|
| loopui | 19.8 (7.7) | 22.2 (8.2) | 47.4 (24.3) | 30.4 (14.0) | 39.7 (23.7) | 13.5 (14.1) | 16.8 (1.6) | 26.2 (18.9) | 43.6 (26.9) | 53.9 (29.5) | 24.2 (8.6) | 13.2 | 60 fps (50.0% miss, 8.02 ms) | 42.2 |
| zgui | 14.7 (0.6) | 14.6 (0.9) | 38.8 (17.9) | 49.5 (40.5) | 31.5 (16.1) | 9.8 (1.0) | 76.9 (74.1) | 333.3 (507.5) | 287.7 (368.9) | 387.4 (525.8) | 48.5 (43.8) | 14.9 | 120 fps (0.0% miss, 0.52 ms) | 324.3 |
| iced | 16.2 (1.8) | 16.0 (1.9) | 25.6 (12.6) | 58.0 (43.8) | 72.5 (56.6) | 91.4 (75.5) | 27.8 (14.9) | 75.8 (60.9) | 230.5 (208.8) | 121.8 (98.6) | 30.6 (11.4) | 14.0 | 109 fps (8.8% miss, 9.11 ms) | 224.7 |
| iced-tuned | 16.6 (1.8) | 15.5 (1.9) | 19.2 (5.7) | 59.5 (45.6) | 73.4 (58.7) | 94.4 (79.9) | 27.8 (15.2) | 75.4 (60.5) | 237.4 (209.6) | 128.7 (103.5) | 32.3 (11.9) | 13.4 | 120 fps (0.0% miss, 4.41 ms) | 224.8 |
| egui | 64.6 (55.4) | 60.4 (55.8) | 71.6 (67.9) | 65.0 (60.8) | 72.3 (68.9) | 100.4 (94.6) | 50.1 (27.5) | 76.2 (74.3) | 64.3 (58.5) | 96.3 (93.1) | 55.1 (47.9) | 22.1 | 33 fps (72.2% miss, 28.55 ms) | 206.9 |
| gpui-kit | 188.3 (178.3) | 189.2 (178.8) | 340.6 (336.9) | 297.7 (293.6) | 189.9 (215.4) | 193.2 (209.5) | 24.2 (52.0) | 280.4 (267.4) | 294.9 (283.9) | 296.0 (279.5) | 190.8 (185.9) | 15.2 | 6 fps (95.4% miss, 173.46 ms) | 221.5 |
| gpui-kit-tuned | 18.9 (4.1) | 187.8 (176.6) | 196.6 (238.3) | 157.2 (208.0) | 189.8 (212.9) | 190.6 (207.4) | 22.8 (8.5) | 282.5 (267.2) | 152.2 (127.6) | 290.0 (273.3) | 189.1 (180.2) | 14.1 | 113 fps (5.6% miss, 4.29 ms) | 221.9 |
| gpui-kit-fast | 20.7 (3.8) | 88.1 (71.9) | 158.1 (132.9) | 92.7 (103.7) | 96.5 (83.3) | 90.3 (78.5) | 51.5 (36.0) | 255.6 (238.2) | 193.5 (169.7) | 289.4 (277.4) | 125.4 (113.1) | 14.7 | 111 fps (7.4% miss, 5.09 ms) | 218.2 |

## 5. Virtual List (`list`: 10,000 and 1,000,000 rows)

| Framework | Rows | Layout | Startup (ms) | Working Set (MB) | Hover Row | Sort | Scroll 120 Hz |
|---|---:|---|---:|---:|---|---|---|
| loopui | 10,000 | 4/4 | 259 | 8.7 | 14.1 (0.3) | 22.1 (1.2) | 120 fps (0.0% miss, 0.35 ms) |
| zgui | 10,000 | 4/4 | 2,971 | 114.2 | 13.9 (0.7) | 19.1 (5.3) | 119 fps (0.6% miss, 0.95 ms) |
| iced | 10,000 | 4/4 | 665 | 157.7 | 14.5 (0.6) | 21.1 (1.7) | 119 fps (0.6% miss, 0.82 ms) |
| iced-tuned | 10,000 | 4/4 | 659 | 157.4 | 15.0 (0.6) | 25.6 (1.8) | 119 fps (0.6% miss, 0.85 ms) |
| egui | 10,000 | 4/4 | 544 | 155.5 | 14.7 (2.1) | 37.9 (5.3) | 119 fps (1.1% miss, 0.85 ms) |
| gpui-kit | 10,000 | 4/4 | 296 | 57.2 | 21.4 (1.5) | 21.2 (3.2) | 119 fps (0.6% miss, 1.33 ms) |
| gpui-kit-tuned | 10,000 | 4/4 | 295 | 57.3 | 19.7 (1.4) | 20.8 (3.2) | 119 fps (0.6% miss, 1.32 ms) |
| gpui-kit-fast | 10,000 | 4/4 | 288 | 59.1 | 21.8 (1.0) | 20.4 (2.1) | 119 fps (0.6% miss, 0.84 ms) |
| loopui | 1,000,000 | 4/4 | 260 | 8.6 | 12.9 (0.3) | 48.3 (29.2) | 120 fps (0.0% miss, 0.36 ms) |
| zgui | 1,000,000 | 4/4 | 2,946 | 118.0 | 15.0 (0.7) | 48.8 (33.5) | 119 fps (0.6% miss, 3.65 ms) |
| iced | 1,000,000 | 4/4 | 664 | 161.4 | 14.3 (0.6) | 47.6 (30.0) | 119 fps (0.6% miss, 0.85 ms) |
| iced-tuned | 1,000,000 | 4/4 | 664 | 161.5 | 14.1 (0.6) | 47.7 (30.6) | 119 fps (0.6% miss, 0.84 ms) |
| egui | 1,000,000 | 4/4 | 552 | 159.1 | 14.5 (2.2) | 47.9 (33.5) | 118 fps (1.7% miss, 0.85 ms) |
| gpui-kit | 1,000,000 | 4/4 | 302 | 61.0 | 20.8 (1.4) | 48.5 (31.5) | 119 fps (0.6% miss, 1.39 ms) |
| gpui-kit-tuned | 1,000,000 | 4/4 | 288 | 60.9 | 20.4 (1.4) | 47.5 (31.1) | 119 fps (0.6% miss, 1.33 ms) |
| gpui-kit-fast | 1,000,000 | 4/4 | 300 | 62.6 | 21.4 (1.0) | 46.6 (29.8) | 119 fps (0.6% miss, 0.84 ms) |

