# Switch 2 native NRO build

The `switch2` target uses libounce and OunceVK from ounce-sdk 20261113. It keeps
DX11/DXVK and the existing SDL3 Switch backend. Guest memory uses an owned
4 GiB heap window with ordinary page-permission changes.
Switch 1 NVK and deko3d are separate targets and are not linked into this build.

On game startup, the Switch 2 build requests a 1.7 GHz CPU clock
(1,700,000,000 Hz) through libounce's `clkrst` service. The previous and reported
rates, or any service failure, are recorded in `dirt2.log`. The previous CPU rate
is restored on normal exit, including an early startup return. If the clock API
fails, the game continues. GPU and memory clocks are unchanged.

## Performance build

Build the host recompiler again and regenerate the C files after updating
the lifter. Use the same game executable, entries, hooks and `--include-dead`
as in the main README. After building the Switch 2 libraries, put LLVM Clang
on PATH (tested with Homebrew LLVM 23.1.4) and run

```sh
DIRT2_BUILD_JOBS=12 bash tools/scripts/build_switch2.sh performance
```

The NRO is `build/package/switch2/Dirt2.nro`. Keep the matching
`build/switch2/dirt2.elf` for symbolization. The build hashes its generated
inputs in `build/switch2-performance/manifest.json`. All generated C files
use Clang targeting Cortex-A78C, inline memory helpers and the aligned heap
base. Dynamic unaligned accesses keep their fallbacks and x86 ordering is
preserved. Packed add, subtract, multiply and divide use ARM64 vectors.
The runtime, shims and DXVK still use the SDK compiler.

The performance target defaults to the complete stock worker graph if the
process has at least six cores and the XML matches. It enables the COM cache
and synchronous fresh exposure. Explicit `env.txt` values take precedence.
Use `DIRT2_SWITCH_STOCK_8CORE_JOBS=0` or `DIRT2_COM_CACHE=0` for isolated
comparisons. The `game` target restores GCC and the ordinary runtime defaults.

For a comparison, check the clock readback and worker-map marker in
`dirt2.log`. Use `DIRT2_DX11_PERF=1` for five-second summaries with p50,
p95 and p99 intervals between Present returns. These intervals include CPU
work and waits. They do not measure display scanout or GPU occupancy.
Compare the same warmed race segment, camera, graphics and power mode.
Match profiler settings on both runs. Disable PC, stack and indirect
sampling for timing-only comparisons.

With `DIRT2_PROFILE_WAITS=1`, the Switch 2
wait code reports the four largest groups of successful, notified
single-object waits for `DIRT2_PROFILE_PC_TID` (default 264). The
`prof-wait` lines group by guest handle, guest return address and last
notifying guest thread. Thread 0 indicates a native caller without a guest
ID. The report is emitted on the first qualifying wait after ten seconds.
`after-notify` is part of the total and includes scheduling and mutex
reacquisition. A last notification does not prove which worker completed
the critical work. Polls, timeouts and multi-object waits are excluded.
When the waits flag is absent, enabling both PC and stack sampling also
enables these reports.

### December 26 hardware reference

The capture from build `634a1e62` used 1,689.6 MHz, process mask `0x3f`,
the stock 16-worker graph, PC and stack sampling on guest 260, and the COM
cache. The inferred race section from 70.053 to 185.494 seconds covered
2,825 frames over 23 windows at 24.47 FPS (40.86 ms/frame). The medians
of window p95 and p99 were 45.67 and 47.00 ms. No pooled percentiles
are available. A later window ending at 195.54 seconds reached 90.21 ms
p95. The previous log on the SD card contained a standalone probe. The
November races in STATUS.md provide historical context only.

Of 2,162 main-thread PC samples in the overlapping 10-second reports,
653 were in a condition wait and 310 in lock arbitration. At least 558
chains passed through `f_00BE6500` and WaitForSingleObject. The median
window had 1,991 COM misses/frame, 13.36 MiB/frame of shadow writes and
2.08 ms/frame of copying inside Unmap. GPU and command-stream wait
counters read zero throughout the selected race section.

The follow-up build `4e4fcaa8` separates handle and waitable locks,
caches live handles weakly on Switch 2, limits redundant semaphore
wakeups, increases the Switch 2 COM cache to 2,048 entries, reuses
immutable buffer sizes and streams large aligned full uploads with NEON.
NO_OVERWRITE retains its changed-byte path. Check these counters again
before drawing conclusions about the FPS effect.

On Quit the Switch 2 application now requests exit from the self controller
while graphics services are still active. The earlier run ended at
`ExitProcess(0)` with the SDK notification handler unavailable. The user
confirmed that Quit worked on build `4e4fcaa8` and its log ends with the
self-controller request.

### Uncapped frame-time comparison

The second capture used the same saved settings, clock readback and worker
graph. Complete reports in the same 70–185.5 s range cover 74.214–184.518 s
on `4e4fcaa8`. The 3,800 frames averaged 34.45 FPS (29.03 ms/frame).
Median window p95 and p99 were 32.51 and 35.49 ms. Fourteen of 22 windows
had p99 above 33.33 ms. The highest window p99 was 43.91 ms. These are
similar workloads with no guarantee of identical race position.

The present thread's median proxy hit rate rose from 88.1% to 97.0%.
Main-thread lock arbitration samples fell from 310/2,162 to 34/2,154.
The wait reports ending from 77.357 to 177.455 s recorded 3,711 waits
on handle 1654 (hex), caller 0115FB4F, notifier 264. Mean duration was
6.98 ms, of which 0.043 ms followed notification. This includes only the
waits in the reported groups. Do not interpret it as time per frame.

Build `a5cabab2` keeps the 60 FPS target without introducing a limiter.
It coalesces pending single-object wakeups, lazily invalidates dispatch
cache slots and uses SDK counter reads for nested bridge timers. The
profiler drains regular frame and wait reports on a background thread.
Startup and error logs remain synchronous. A full buffer or absent profiler
falls back to synchronous reporting. Use these settings for the next run
to avoid stopping the main thread for PC sampling.

```ini
DIRT2_PROFILE=1
DIRT2_DX11_PERF=1
DIRT2_PROFILE_PC=0
DIRT2_PROFILE_INDIRECT=0
DIRT2_PROFILE_STACK=0
DIRT2_PROFILE_PC_TID=260
DIRT2_PROFILE_WAITS=1
```

In each five-second interval `perf-hitch` records counts above the 60 FPS,
30 FPS and 50 ms thresholds, plus the longest Present-to-Present interval.
The remaining fields describe that one interval. The longest wait and
notifier cover successful notified single waits on the presenting thread
only. Zero can mean no matching sample. Present duration and wait totals
do not account for all CPU or display time. Changing sampling makes the
next comparison a joint code and instrumentation experiment.

### Frame drops and update waits

The next Switch 2 capture used `a5cabab2` and the settings above. The
saved graphics settings, CPU clock and worker graph matched `4e4fcaa8`.
The 22 complete five-second windows inside 70–185.5 s cover approximately
74–184.5 s on each build. These intervals are measured between Present
returns. They cannot establish actual display timing.

| Metric | `4e4fcaa8` | `a5cabab2` |
| --- | ---: | ---: |
| Frames | 3,800 | 3,898 |
| Frames / elapsed seconds | 34.45 | 35.32 |
| Mean interval | 29.03 ms | 28.31 ms |
| Median window p95 | 32.51 ms | 32.63 ms |
| Median window p99 | 35.49 ms | 34.13 ms |
| Highest window p99 | 43.91 ms | 39.95 ms |
| Windows with p99 over 33.33 ms | 14 | 14 |
| Frames over 33.33 ms | Unavailable | 199 |
| Frames over 50 ms | Unavailable | 0 |

Average FPS rose 2.5% while median five-second FPS went from 34.75 to
34.65. Median draws per frame fell from 676 to 633 and sampling changed.
The sessions do not isolate the effect of code changes. The first log
lacks per-frame threshold counts. Removing the 114–119 s window from
both samples (45.7 FPS on the newer run) leaves 34.44 vs 34.83 FPS.

The 60 FPS target allows 16.67 ms for each frame. Across the ten complete
CPU reports in this segment, median render and update CPU time per frame
on `a5cabab2` were approximately 20.6 and 20.7 ms respectively. Estimate
frames per CPU report from overlapping frame reports, assuming a uniform
rate within each five-second interval. Both threads exceed the budget
individually and run concurrently.

The longer racing workload on `a5cabab2` spans 74.15–309.95 s, averaging
34.22 FPS across 8,069 frames. All exceeded 16.67 ms, 630 exceeded
33.33 ms and 12 exceeded 50 ms. Those 12 occurred in the two reports
covering 189.5–199.6 s. The log does not identify a game event. The
132.4 ms peak included 105.6 ms of notified waits and 0.023 ms in
Present. Guest 264 signaled the longest single wait (93.3 ms) and the
longest wait in 45 of 47 windows' worst frames. A notification alone
cannot distinguish CPU work from blocking or scheduling delay.

Build `a0d6ac9b` keeps the uncapped race target and the same profile.
Switch 2 generated ARM64 code uses `RECOMP_STABLE_WINDOW` to reuse the
guest memory base across accesses. This requires the base to stay fixed
from guest startup through shutdown. Guest data still uses the existing
TSO and unaligned access paths. Eight selected routines in the linked
ELF were 7–11% smaller. This is a static measurement. The ARM64
differential suite passed 16,384 cases, and 4,096 comparisons of the
old and new update routine at `0108B850` matched.

With `DIRT2_PROFILE=1` and `DIRT2_DX11_PERF=1`, `perf-hitch-cpu` reports
CPU time for guest 260 (render) and guest 264 (update) for the same
worst interval as `perf-hitch`. Both threads can run simultaneously.
Compare their individual deltas with elapsed time and notified waits.
Missing or invalid counter boundaries yield -1. The measurements use
the guest IDs observed on this game build and do not control scheduling.

### Comparing the two captures with frame counts

The `a0d6ac9b` run stayed in the menu longer. Use 22 complete five-second
windows of sustained driving from each capture, starting at 74.15 s on
`a5cabab2` and 144.33 s on `a0d6ac9b`. This selects roughly 110 seconds
per run based on workload. There is no marker for exact race position.
Both used the same saved graphics and profiling settings and a CPU clock
of 1,689.6 MHz.

| Driving sample | `a5cabab2` | `a0d6ac9b` |
| --- | ---: | ---: |
| Frames / elapsed seconds | 35.32 | 34.80 |
| Median five-second FPS | 34.65 | 35.05 |
| Median window p95 | 32.63 ms | 31.81 ms |
| Median window p99 | 34.13 ms | 33.39 ms |
| Frames over 33.33 ms | 199 / 3,898 (5.11%) | 213 / 3,841 (5.55%) |
| Frames over 50 ms | 0 | 1 |
| Longest frame | 42.24 ms | 56.67 ms |
| Median draws per frame | 633 | 679 |

The older sample includes a 45.7 FPS window. The newer sample had higher
draw counts. These captures do not establish a performance regression or
a speedup. In the new run, 132 of 213 intervals above 33.33 ms fell in
three windows (184.45–194.48 s and 204.53–209.56 s). Guest 264 signaled
the longest notified wait in every window's worst frame. The 56.67 ms
interval included 35.11 ms of notified waits on guest 260 and 30.07 ms
of CPU time on guest 264. These overlap. The separate 623.93 ms stall
at 134–139 s included 597.74 ms of waits and only 62.57 ms of update
CPU time. Its cause is still open.

### Keeping guest registers local

The Switch 2 performance build `2d53c13c` keeps the same clocks, settings
and uncapped racing target. The `--switch2-source` build runs
`tools/scripts/switch_registers.py` on private copies of the generated
functions. Eligible functions keep GPRs and fixed-index XMM registers
local between direct calls. They save the registers before each call
and return, and reload after each call. The original guest context
remains visible to callees. Functions with exception landing pads,
indirect calls, tail calls or unknown context uses keep the original
code. Guest memory access helpers and ordering are unchanged.

The pass selected 16,341 functions in this build. Five of eight sampled
hot routines were 19–55% smaller in the linked ARM64 executable and three
were unchanged. Use a fresh hardware capture for the effect on frame
times. The host test `runtime_switch_registers` checks call boundaries,
early exits, stack alignment and fallback cases. Additional local ARM64
comparisons against the preceding build matched in 4,096 cases each for
`0108B850` and `01013D00`, including the latter's two direct callees.

### Driving comparison after register caching

The `2d53c13c` session entered racing earlier. Compare 22 consecutive
five-second driving windows starting at 74.07 s against the prior 22
starting at 144.33 s. The clock readback, environment and saved graphics
settings matched. The intervals measure time between Present returns.

| Driving sample | `a0d6ac9b` | `2d53c13c` |
| --- | ---: | ---: |
| Average FPS | 34.80 | 48.83 |
| Mean frame time | 28.73 ms | 20.48 ms |
| Median window p95 | 31.81 ms | 22.87 ms |
| Median window p99 | 33.39 ms | 24.09 ms |
| Frames over 33.33 ms | 213 / 3,841 (5.55%) | 23 / 5,383 (0.43%) |
| Windows with no frames over 33.33 ms | 7 | 18 |
| Frames over 50 ms | 1 | 4 |
| Longest frame | 56.67 ms | 77.32 ms |
| Median draws per frame | 679 | 641 |

Racing averaged 40.3% higher FPS in this comparison. Selecting only
windows with 600–750 draws per frame gives 34.54 FPS across 18 windows
and 48.02 FPS across 16. The workload still varies by track position.
The new sample would need to save another 3.81 ms per average frame to
reach 60 FPS. Only 26 intervals met the 16.67 ms budget.

The report spanning 139.24–144.25 s accounts for 20 of the 23 intervals
over 33.33 ms and all four above 50 ms. In its worst frame, guest 264
used 62.07 ms of CPU time. Guest 260 used 19.45 ms of CPU time and spent
54.30 ms in notified waits. Present took 0.018 ms. There is no event
marker. The separate 425.56 ms stall near 64–69 s preceded this driving
sample. Across the 22 windows' worst frames the median render and update
CPU times were 19.66 and 20.19 ms respectively. The two threads overlap.

### Extended register caching

Build `559211b4` extends the Switch 2 pass to shorter routines, indirect
calls with targets already evaluated by the lifter, selected tail exits
and MOVS. Calls publish guest registers after pushing the return address.
Normal calls reload registers on return. Tail exits leave the callee's
results intact. MOVS uses the current direction flag and includes the
implicit source, destination and count registers in the cached set.
Unrecognized context uses and exception landing pads remain excluded.

The pass selected 53,761 functions. Six of 16 sampled routines had 5–23%
fewer instructions in the final linked executable. The other ten were
unchanged. This is a static comparison. Race pacing and graphics settings
are unchanged. A new console run is needed to measure FPS.

An intermediate experiment changed results on 11 of 4,096 randomized
inputs to `00F62FD0` involving NaN payloads. The final pass keeps that
routine on the previous path. Its 14 dispatch branches and fallback
matched the baseline in all 4,096 cases after the exclusion. The
optimized draw helper `00FAEE50` also matched in 4,096 ARM64 comparisons
with instrumented direct and indirect callees. These regressions check
the selected paths and do not establish full gameplay equivalence.

### Driving comparison after extended register caching

The `559211b4` run used the same saved graphics, environment and CPU
clock as `2d53c13c`. Compare the first 22 complete reports of sustained
driving in each log. The timestamps differ because the sessions entered
the race at different times. These are intervals between Present returns.

| Driving sample | `2d53c13c` | `559211b4` |
| --- | ---: | ---: |
| Seconds since launch | 74.07–184.31 | 78.59–188.82 |
| Average FPS | 48.83 | 52.58 |
| Mean frame time | 20.48 ms | 19.02 ms |
| Median window p95 | 22.87 ms | 20.50 ms |
| Median window p99 | 24.09 ms | 21.23 ms |
| Frames over 33.33 ms | 23 / 5,383 | 0 / 5,796 |
| Frames over 50 ms | 4 | 0 |
| Longest frame | 77.32 ms | 24.44 ms |
| Median draws per frame | 641 | 689 |

Average FPS rose 7.7%. Selecting only reports with 600–750 draws per
frame gives 48.02 vs 52.58 FPS across 16 reports each. Track position
and events can still differ. Extending both samples to 25 reports gives
48.68 vs 52.57 FPS, 24 vs 3 intervals above 33.33 ms and 4 vs 1 above
50 ms. The latest three slow intervals occurred in the final ten seconds
of that extension, with a 57.20 ms peak. Both samples exclude transitions.

On the worst frame of each of the 22 windows, median guest 264 CPU time
fell from 20.19 to 12.07 ms. Guest 260 CPU time went from 19.66 to
20.20 ms and its notified waits fell from 6.00 to 0.24 ms. Guest 260
used approximately 97% of a core in the ten CPU reports ending between
80 and 181 s. Median shadow write volume was 13.43 MiB/frame, taking
2.13 ms of inclusive wall time. Average frame time was 2.35 ms above
the 60 FPS budget. Only 188 frames met the budget.

### Rendering bridge and large uploads

Performance build `abd437e6` reuses the same generated CPU archive.
Switch 2 caches recent Map/Unmap entries under the existing registry lock
and evicts them on resource retirement. The per-thread COM proxy cache
now has 4,096 entries with a faster hit path. Native Map measurements use
the SDK counter like the other bridge timers.

The performance preset enables `DIRT2_SWITCH_PARALLEL_UPLOAD=1`. For
full writes of at least 512 KiB, the calling thread and one optional
native helper claim disjoint 128 KiB chunks. The caller cancels late
wakeups or waits for the helper to finish before native Unmap. Partial
NO_OVERWRITE transfers keep the existing dirty-byte path. If thread
creation fails or the option is set to 0, the caller copies everything.
The helper makes no graphics calls. It does not change the guest worker
map, thread affinity, frame target or clocks.

Use the new `perf-upload` report to compare eligible bytes with bytes
copied by the helper. Compare write-copy time, render CPU time and frame
outliers on the next console run. A high helper share alone cannot
establish that the game ran faster.

### Two races after parallel uploads

The `abd437e6` capture contains the repeated first race and a heavier
rallycross event. The first two columns compare 22 complete five-second
windows of sustained driving. Use the third column as a new baseline.
Session time, draw counts and the reported race order identify the samples
approximately. They exclude loading and transitions. Frame times are
intervals between Present returns. FPS uses total frames divided by time.

| Driving sample | First, `559211b4` | First, `abd437e6` | Rallycross, `abd437e6` |
| --- | ---: | ---: | ---: |
| Seconds since launch | 78.59–188.82 | 73.62–183.84 | 268.94–479.56 |
| Average FPS | 52.58 | 54.01 | 37.27 |
| Mean frame time | 19.02 ms | 18.52 ms | 26.83 ms |
| Median window p95 | 20.50 ms | 19.83 ms | 29.51 ms |
| Median window p99 | 21.23 ms | 20.55 ms | 30.36 ms |
| Frames within 60 FPS budget | 188 | 490 | 0 |
| Frames over 33.33 ms | 0 / 5,796 | 16 / 5,953 | 25 / 7,850 |
| Frames over 50 ms | 0 | 0 | 0 |
| Longest frame | 24.44 ms | 46.69 ms | 41.72 ms |
| Median draws/frame | 689 | 683 | 1,410 |
| Median maps/frame | 1,057 | 1,025 | 2,127 |
| Median COM hit rate | 96.9% | 99.3% | 99.0% |
| Median write-copy time/frame | 2.13 ms | 1.71 ms | 1.75 ms |

First-race throughput increased 2.7%. All 16 long intervals in the
matched sample occurred at 148.79–153.80 s. The worst included 24.54 ms
of notified waits. Guest 264 signaled the longest wait (20.97 ms) and
used 35.06 ms of CPU during that frame. These times overlap. Extending
the first race to 208.86 s gives 54.07 FPS and 17 of 7,313 intervals
over 33.33 ms. The log cannot establish which game event occurred or
measure physics accuracy.

The upload helper copied a median 5.22 and 5.62 MiB/frame respectively
in the two new samples. The render thread (guest 260) still used roughly
95% of one core in both. On each window's worst frame, its median CPU time
rose from 19.28 ms in the repeated race to 28.08 ms in rallycross.
Median reported GPU and command stream waits were zero in both samples.
These counters do not measure GPU occupancy.

### Direct dispatch and resource binding

Candidate `f3618da2` keeps the same generated CPU archive, game timing,
parallel uploads, resolution and uncapped race target. On Switch 2, aligned
runtime thunks at 0xFFFC0000 and above use a 128 KiB table of atomic
function pointers. Registration no longer invalidates unrelated guest
calls. Generated code retains precedence. The D3D11 bridge selects
call-counting wrappers when constructing the guest vtable, after the
environment is loaded. It translates input arrays directly for constant
buffers, shader resources and samplers across all six shader stages.
No binding calls are skipped or reordered.

Repeat both races to measure the change. Compare the same driving windows,
check for missing textures or stale bindings, and track update waits
separately from rendering CPU time.

### Repeating both races after direct dispatch

The `f3618da2` capture used the same saved graphics, environment and CPU
clock as `abd437e6`. Compare 27 sustained five-second windows in the
first race and the first 26 in rallycross. The previous rallycross
sample was longer (42 windows at 37.27 FPS). These are intervals between
Present returns. Race boundaries are inferred from the play order and
rendering workload. Matched elapsed time need not mean equal track position.

| Driving sample | First, previous | First, latest | Rallycross, previous | Rallycross, latest |
| --- | ---: | ---: | ---: | ---: |
| Seconds since launch | 73.62–208.86 | 73.55–209.08 | 268.94–399.28 | 259.15–389.47 |
| Average FPS | 54.07 | 54.98 | 37.98 | 37.94 |
| Mean frame time | 18.49 ms | 18.19 ms | 26.33 ms | 26.35 ms |
| Median window p95 | 19.98 ms | 19.45 ms | 28.72 ms | 28.98 ms |
| Median window p99 | 20.65 ms | 19.99 ms | 29.50 ms | 29.94 ms |
| Frames within 60 FPS budget | 610 | 748 | 0 | 0 |
| Frames over 33.33 ms | 17 / 7,313 | 2 / 7,451 | 11 / 4,950 | 28 / 4,945 |
| Frames over 50 ms | 0 | 1 | 0 | 9 |
| Longest frame | 46.69 ms | 439.60 ms | 41.72 ms | 91.87 ms |
| Median draws/frame | 681 | 691 | 1,409 | 1,448 |
| Median COM lookups/frame | 16,617 | 17,045 | 31,195 | 33,429 |

The driver recalls a possible collision in the first race and a rewind
in rallycross. At 78.57–83.86 s the longest interval included 417.98 ms
of notified waits. At 289.22–294.23 s the log counted 20 intervals over
33.33 ms, eight over 50 ms. The longest included 52.52 ms of waits.
Guest 264 signaled the longest wait in both cases. The log lacks event
markers and cannot establish the cause of these stalls.

As a sensitivity check, removing the second window of the first race
from both runs gives 54.05 vs 55.02 FPS and 17 vs 1 intervals over
33.33 ms. Removing the seventh rallycross window from both runs gives
37.89 vs 38.15 FPS and 11 vs 8 intervals over 33.33 ms. One 59.49 ms
interval remains in the latest rallycross sample. The table above
includes all these events.

### Device context lookups and large uploads

Candidate `964528b5` caches the most recent COM method receiver separately
from the four-way argument cache on Switch 2. Both check the same proxy
generation on every hit. Map and Unmap timers share the tracing decision
and the shadow timer shares its start with the lock timer.

With parallel uploads enabled, full uploads of at least 2 MiB can use two
helpers plus the caller. Smaller parallel uploads still use one helper.
The caller cancels late wakeups and waits for all active copies before
native Unmap. Partial NO_OVERWRITE writes retain the dirty-byte path.
Set `DIRT2_SWITCH_UPLOAD_HELPERS=1` to compare against one helper, or
`DIRT2_SWITCH_PARALLEL_UPLOAD=0` for synchronous caller-only copies.

Compare write-copy time and frame pacing alongside the new `perf-render`
report. It gives repeated receiver hits, the second helper's contribution
(included in `perf-upload` helper bytes), and mean render/update CPU time
over valid paired frame boundaries. Both CPU times can overlap. With
single wait profiling targeting guest 260, `perf-update-wait` also reports
guest 264's non-polling WaitForSingleObject calls lasting at least 16 ms.
This does not cover I/O, multiple-object waits or all scheduling delays.

### Rallycross after receiver caching

The `964528b5` session contained only rallycross. The environment file,
graphics settings and CPU clock matched the preceding session. Compare
the first 21 complete five-second windows of sustained racing in each
log. The previous race was longer (37.94 FPS in 26 windows). Boundaries
are inferred from workload and play order. These are intervals between
Present returns. Equal elapsed time need not mean equal track position.

| Rallycross sample | `f3618da2` | `964528b5` |
| --- | ---: | ---: |
| Seconds since launch | 259.15–364.42 | 68.56–173.85 |
| Average FPS | 37.79 | 38.99 |
| Mean frame time | 26.46 ms | 25.65 ms |
| Median window p95 | 29.24 ms | 26.99 ms |
| Median window p99 | 30.02 ms | 27.82 ms |
| Frames over 33.33 ms | 25 / 3,978 | 2 / 4,105 |
| Frames over 50 ms | 8 | 1 |
| Longest frame | 91.87 ms | 248.81 ms |
| Median draws/frame | 1,446 | 1,428 |
| Median maps/frame | 2,306 | 2,151 |
| Median write-copy time/frame | 1.729 ms | 1.748 ms |

The driver reported no rewind or pause on the latest run. Removing the
seventh window (likely rewind in the older run) from both samples gives
38.04 vs 39.07 FPS and five vs two frames over 33.33 ms. The latest
248.81 ms stall is included in both comparisons. It had 225.47 ms of
notified waits, the longest signaled by guest 264. No long single-object
wait on guest 264 was logged during the race. A collision is possible but
unconfirmed. The only other long interval lasted 33.89 ms.

Across all 4,105 paired frames, render and update CPU time averaged
24.16 and 12.66 ms respectively. These overlap. The direct receiver
cache served about 16,586 calls/frame. The second helper copied an
average 2.96 MiB/frame without a measured reduction in overall copy time.
Draw and map counts were lower, so these captures cannot isolate the
effect of either change.

### Direct game function dispatch

Candidate `45701afc` retains receiver caching and returns to a single
helper for parallel uploads. Set `DIRT2_SWITCH_UPLOAD_HELPERS=2` to
retest the second helper on full uploads of at least 2 MiB.

Before guest threads start, Switch 2 indexes the 150,782 aligned game
entries in the 16 MiB guest range beginning at 0x00400000. The shared
index uses 8 MiB. The atomically updated thunk table now covers imports,
dynamic shims and COM calls (512 KiB total, previously 128 KiB).
On a direct hit with indirect profiling disabled, ARM64 dispatch ends
with a tail branch. Unaligned and missing targets keep normal lookup
and exception handling. Profiling still records the original guest
target and return address. The generated CPU archive, game timing,
graphics settings and uncapped race target are unchanged.

### Rallycross after direct dispatch

The first 21 consecutive five-second reports of sustained racing in each
capture cover about 105 seconds. Both include the early stall. The boundaries
are inferred from workload, so these samples can cover different track positions.

| Present interval metric | `964528b5` | `45701afc` |
|---|---:|---:|
| Frames | 4,105 | 3,955 |
| FPS | 38.99 | 37.56 |
| Mean interval | 25.65 ms | 26.62 ms |
| Median of five-second p95 values | 26.99 ms | 28.44 ms |
| Over 33.33 ms | 2 | 15 |
| Over 50 ms | 1 | 1 |
| Longest | 248.81 ms | 400.13 ms |

The complete latest sample has 22 reports, 4,134 frames, 37.48 FPS and
17 intervals over 33.33 ms, including two over 50 ms. In the first 21
reports, twelve of the longer intervals clustered around 30–35 and
50–55 seconds into the sample. The 400 ms frame included 370 ms of
notified waits. Guest 264 signaled the longest one. Its CPU time was
35 ms, and Present took only 0.02 ms. The trigger remains unknown.

Mean render CPU time rose from 24.16 to 24.63 ms, above the 16.67 ms
budget. The update thread averaged 12.74 ms and overlaps rendering.
Draws per frame rose from 1,375 to 1,459. In windows with 1,400–1,550
draws per frame the render averages were 25.20 and 25.23 ms.
These captures cannot isolate the cost of the dispatch change.

### Partial buffer updates

Test NRO `66c43713` keeps a CPU snapshot across consecutive NO_OVERWRITE
maps, updates it as changes are copied, and skips unchanged 64-byte
blocks on ARM64. A change of size or map mode invalidates the snapshot.
A separate mutex protects mapped shadows during uploads. The profiling
build records snapshot reuse and long file calls, critical section entries,
multi-object waits and sleeps on guest 264. A host test favored sparse
edits but slowed for a fully changed buffer. Hardware results are pending.

## GitHub Actions release

After preparing the libraries and generated sources as above, use Clang
on PATH and run the same release steps locally.

```sh
bash tools/scripts/build_switch2.sh release
python3 tools/ci/verify_switch_release.py switch2 build/package/switch2-release/DiRT2-switch2.zip
```

The `DiRT2-Switch2` artifact contains `switch/dirt2/Dirt2.nro`, displayed
as **Dirt 2** by **XITRIX**. It uses the optimized guest archive, the same
worker defaults as `performance`, one upload helper, and native Release
optimization. It ignores `env.txt` and the `profile` file. Profiling,
the DXVK HUD, the manual capture shortcut and startup diagnostics are
disabled. Keep using `performance` for hardware timing comparisons.
The two packages use separate local output directories.

## Windows environment

The local setup uses MSYS2 at `%USERPROFILE%/.dirt2-tools/msys64` and devkitPro at
`../devkitPro` beside this repository. The PowerShell wrapper accepts `-MsysRoot`
and `-DevkitProDirectory` for other installations. It sets environment variables
only for the build process; no system PATH changes are required.

Install the supplied ounce SDK into the devkitPro root. Required host tools are
MSYS2 CMake, Ninja, Meson, GCC, Git, Python, make, patch, pkgconf and the UCRT64
glslang package. The ARM compiler and NRO tools come from devkitPro's Switch kit.
Use MSYS2 CMake rather than native Windows CMake, as required by devkitPro.

From a PowerShell prompt in this repository:

```powershell
# Build third-party dependencies and native DXVK once.
./tools/scripts/switch2_windows.ps1 -Target libraries
# Build the standalone audio/DX11 graphics diagnostic (no game data needed).
./tools/scripts/switch2_windows.ps1 -Target probe
# Build the host lifter; later lift your own PC v1.1 executable.
./tools/scripts/switch2_windows.ps1 -Target host
./tools/scripts/switch2_windows.ps1 -Target lift -GameDirectory 'C:/Games/Dirt 2'
# Build and package the actual game once generated/sources.txt exists.
./tools/scripts/switch2_windows.ps1 -Target game
```

Linux/MSYS2 users can export DEVKITPRO and invoke
`bash tools/scripts/build_switch2.sh libraries`, followed by `probe` or `game`.
The `switch2` CMake preset consumes `$DEVKITPRO/libounce/cmake/Switch2.cmake`.
Outputs stay under `build/deps/switch2`, `build/dxvk/switch2` and `build/switch2`.
Native Windows GNU ar requires Windows paths inside its MRI input, unlike shell
arguments; the archive merger converts those paths under MSYS2.

## Files on the console

- Game assets: `sdmc:/switch/dirt2/Dirt 2`, including `dirt2_game.exe` v1.1.
- Settings and logs: **`sdmc:/switch/dirt2`**.
- Saves: `sdmc:/switch/dirt2/C/Users/Player/Documents/My Games/DiRT2/savegame`.
- Switch 2 NRO names: `Dirt2.nro` and `dirt2-switch2-gpu-test.nro`.

Packages are ZIPs under `build/package/switch2`. They contain neither game data
nor env.txt, saves or existing user settings. Copy the NRO into `/switch/dirt2`
and launch through the working HEN/HBMenu title-takeover session.

The diagnostic logs to `sdmc:/switch/dirt2/dirt2.log`, retaining the previous log
as `dirt2.prev.log`. It checks native C11/thread support, audio, DX11 RGBA8 and
RGBA16F clear/copy/readback, presentation and teardown. A passing graphics test
shows a blue frame briefly and returns to HBMenu. OunceVK owns GPU teardown;
Switch 1 NVK shutdown and transfer-memory wrappers are excluded.

## Validation boundaries

Compilation does not establish that OunceVK implements every Vulkan feature
needed by DXVK 3.1.1. Run the diagnostic before testing the game. The guest-memory heap allocation and page-permission path also need
validation on hardware; compilation alone does not qualify them.
Menus, one complete race, clean shutdown and measured performance remain device
milestones. Initial Windows validation built the host recompiler and the standalone DX11
probe. The supplied executable matches the CI-pinned SHA-256 and lifted to 160,840 functions and 5,401,170
instructions, with 99.89% code coverage. The game build consumes that generated
code; its assets are copied separately and are never included in the NRO ZIP.

## Guest memory and startup tracing

The first game startup trace ended inside `svcMapProcessCodeMemory` (SVC 0x77).
The staged native title's `main.npdm` forbids that call, as well as the other
cross-process mapping calls used by the original Switch backend. The Switch 2
build instead allocates one 64 KiB-aligned, owned 4 GiB heap slice, sets it inaccessible,
and enables RW access for committed guest ranges with `svcSetMemoryPermission`
(SVC 0x02, allowed by the captured policy). The low 64 KiB remain inaccessible.
Switch 1 keeps its existing backend. No title policy or HEN binary is patched.

This bring-up implementation holds 4 GiB of the preallocated heap even when
the guest has committed less. `committed_bytes()` counts ranges made accessible,
not the complete physical allocation. Heap exhaustion or a permission failure
is logged and stops startup. Reducing that footprint is a later optimization.
Boundary/guard and failed-acquisition ownership checks run on the host; the new
backend still requires a device run. Menus and gameplay have not been qualified.

Startup checkpoints are flushed to `sdmc:/switch/dirt2/startup-stage.log`;
the previous trace becomes `startup-stage.prev.log`. They include heap capacity,
allocation/protection results, image validation and the first four commits.

The supplied SDK uses a premanaged mimalloc arena. Requests aligned above 64 KiB
bypass that arena; a 2 MiB-aligned 4 GiB allocation failed on hardware even with
8.5 GiB reported free. The backend uses 64 KiB alignment to retain arena
eligibility. This threshold was verified against the shipped allocator object;
it is independent of the 2 MiB granularity used to group guest commits.


### Switch 2 first gameplay and performance baseline (2026-11-13)

The user confirms menus and races now run with the 64 KiB-aligned heap backend,
about 50 FPS in menus and 20 FPS in races with noticeable input lag in handheld
mode. The captured trace confirms the 4 GiB allocation and all recorded page
permission calls succeeded. The game log reached ExitProcess(0) after 528.8 s.
This is initial gameplay bring-up, not completion of a full-race or teardown
qualification.

Evidence: performance-20261113-180036 in the CivSwitch port run directory.
The captured settings are 1280x720, MSAA off, vsync 0, medium graphics detail,
workerMap4Core, shadows/particles/mirrors/AO enabled. Present averages include
17.7-19.6 FPS intervals; scene boundaries were not recorded, so do not assign
the entire log to one race. The driver selected MAILBOX presentation and one
shader compiler thread. These observations alone do not distinguish guest CPU,
driver, GPU, or shader compilation as the sustained performance bottleneck.

Existing low-frequency counters were enabled through /switch/dirt2/env.txt:
DIRT2_PROFILE=1 and DIRT2_DX11_PERF=1; indirect and native instruction sampling
are disabled for this first pass. Readback verified. No binary, graphics setting,
clock, affinity, game asset or save changes were made for this profiling pass.
CPU accounting reports registered guest threads every 10 s; DXVK reports frame
means, waits, draw/map/copy and compiler counters every 5 s. Native driver/audio
CPU is excluded, wait counters overlap, and queue idle is not GPU occupancy.

Next device run: same scene/settings, 30 s menu, 2 min race, restart the same race
and drive another minute, then quit normally and open FTP. Compare compilation
activity and warm-race CPU/wait samples before selecting an optimization. The
read-only capture_performance.py and analyze_performance.py utilities and config
backup record reside in the port run directory. Analyzer checks passed for
weighted FPS, contained time-window filters, wait/compiler parsing and CPU data.
No Switch 2 performance improvement has yet been measured.


### Switch 2 measured CPU limit (2026-11-13)

The first profiling run is captured at performance-20261113-180838 in the
CivSwitch port run directory. Same handheld 720p medium/no-MSAA settings. In
the late 210-270 s window, fully contained DXVK reports average 20.646 FPS;
median five-second mean frame time is 49.415 ms. Guest worker264, entry01161370,
uses median94.4% of one core. Main260 uses58.7%, worker34034.8%, worker32017.5%.
All queried guest affinities are preferred-1, mask3F, result0: six cores allowed.
Present median0.029ms/frame, native Map0.482ms/frame, GPU/CS waits both0.
Compiler activity is mostly idle in that late window. Queue-idle is not shader
occupancy, but the saturated worker plus low waits strongly supports a guest
CPU critical path, not sustained shader compilation or a resolution-only limit.
No input-to-display latency measurement was made; input lag is user feedback.

Targeted PC/LR sampling is enabled for tid264 on next launch (20Hz). The existing
profiler gates kernel access on advertised0x32/0x33 syscalls, resumes before
allocation/logging, and falls back to cooperative indirect wall contexts if the
loader hints are absent. The capture guard regression passes failed-pause/read/
resume cases. The baseline environment is preserved on device under
env.txt.backup-20261113-181024 and locally; readback verified. Same executable,
graphics, clocks, affinity and saves. Next: drive same race60-90s, quit/openFTP,
resolve samples against exact ELFfb0c7638fb312da749e8ffd70795a65cea78341a, then
select a CPU/codegen optimization. Existing Switch1 compact job-map experiment
previously stalled race loading and must not be enabled as an unverified fix.
No performance gain has been claimed or measured.


## Profile-directed CPU build

`./tools/scripts/switch2_windows.ps1 -Target cpu-hot-inline` builds an opt-in
GCC variant for12 translation units selected from Switch2 race PC samples.
It forces inlining of the existing guest-memory access helpers while retaining
acquire/release ordering and unaligned-access fences. No physics or job-map
changes are included. `-Target game` returns to the normal generated source build.
The working baseline and separate variant archive are under
`build/switch2-cpu-hot-inline`; the package records and verifies the archive hash.
Static helper-call removal is confirmed; hardware performance and correctness
must be compared in the same race/settings. Do not infer an FPS gain from code
size or static instruction counts. See HANDOVER.md for the exact profile/build.


## Brightness compatibility test

The original game uses a multi-frame exposure readback ring. If brightness pumps
severely at low frame rates, the existing compatibility experiment can be enabled
in sdmc:/switch/dirt2/env.txt with DIRT2_DX11_FRESH_EXPOSURE=1. Start with
DIRT2_DX11_ASYNC_EXPOSURE=0 to consume the newest queued exposure pixel. This
can add a GPU wait. DIRT2_LOG_EXPOSURE=1 and DIRT2_EXPOSURE_TRACE_SECONDS=600
record original/actual copy ages and native Map time in exposure.csv. General
resource mapping and exposure values are not changed. The bounded asynchronous
mode is a separate performance comparison after brightness is qualified. The
Switch2 configuration was enabled after capturing the severe-oscillation video;
its on-device result remains pending.


`./tools/scripts/switch2_windows.ps1 -Target cpu-hot-clang` builds the second
profile-directed candidate with Clang for the same12 generated chunks. The
native libraries/runtime stay on the SDK GCC toolchain. Install MSYS2 package
mingw-w64-ucrt-x86_64-clang in the private environment first. The archive/package
hashes and exact compiler commands are retained in build/switch2-cpu-hot-clang.
The optional GCC/Clang AArch64 regression uses tests/runtime/build_arm_codegen.sh
plus test_arm_codegen.py (Unicorn/pyelftools). See HANDOVER.md for test scope.

Strict fresh exposure was confirmed to fix brightness on Switch2; keep
DIRT2_DX11_FRESH_EXPOSURE=1 and DIRT2_DX11_ASYNC_EXPOSURE=0. Recorded race
Map cost is about0.008ms, so it is not the sustained CPU performance limit.
Remove DIRT2_LOG_EXPOSURE after diagnosis: its presence enables tracing even
when the value is0. Current comparison keeps only low-frequency CPU/DXVK logs.


## Original parallel job-graph test

DIRT2_SWITCH_STOCK_8CORE_JOBS=1 opts into the game's complete shipped8-core
worker map on Switch2. It redirects workerMap4Core.xml through VFS to the
unmodified workerMap8Core.xml after exact hash verification, and requires at
least six process-allowed host cores (queried with GetInfo CoreMask).
Startup-thread affinity can be one core and is logged separately. All16 original workers and dependencies remain;
Horizon schedules them without affinity changes. DIRT2_SWITCH_PARALLEL_JOBS=0
keeps the older compact-map experiment off. Set STOCK_8CORE_JOBS to0 to return
to the normal map. No asset or saved-settings files are patched. This candidate
requires race-loading, correctness and performance tests; original-graph validity
does not establish that it improves frame time on this six-core runtime.


The first stock-graph test was refused because the initial implementation checked
the startup thread's affinity instead of process permissions. This guard is now
corrected; validate the "original8-core worker graph enabled" startup marker
before comparing performance. A configured environment flag alone is not proof
that the graph was installed.


The corrected stock-worker guard has now activated on hardware: process mask3F,
startup thread mask1,38/39tracked guests versus31previously. Work spreads across
the new workers, but sampled race FPS remains near20; no controlled improvement
has been demonstrated. Keep activation/correctness distinct from performance.


## Main/render optimization candidate (2026-11-14)

`tools/scripts/switch2_windows.ps1 -Target cpu-render-clang` builds the previous
12 physics chunks plus12 profile-selected render chunks with Clang and forced
inline guest memory access. It preserves memory ordering and strict FP options.
`build/switch2-cpu-render-clang` retains commands/hashes/static comparisons.
`-Target game` restores the ordinary GCC source archive. Package name remains
`Dirt2.nro`. The main/render trace must be symbolized against the preserved
`build/switch2-render-profile-baseline/dirt2.elf`, not the new candidate ELF.

The candidate is uploaded (Build ID87feaea915e36cb731d0d6fcc217b74b708694eb).
Existing `DIRT2_COM_CACHE=1` is enabled; PC/indirect sampling is disabled for the
comparison, and low-frequency counters remain. Corrected copy diagnostics report
actual dirty bytes written separately from NO_OVERWRITE scan volume. Strict fresh
exposure and the activated full stock job graph remain enabled. Baseline race
reports at90-120s average20.873FPS. Candidate FPS and gameplay correctness still
need the same handheld race60-90s followed by normal quit and FTP capture.
See HANDOVER.md for tests, exact hashes, backups and profiling limitations.


The latest diagnostic (Build IDfe62b1cd1477dfa3dfef89a0fbe3290a58ebb8d2)
adds inclusive Map/Unmap/copy/lock wall timers, gated by DIRT2_DX11_PERF=1.
Main260 PC sampling is currently enabled for the slow outdoor menu. Stay there
60-90s, then quit/openFTP; no race is needed. Symbolize this next capture with
build/switch2-menu-profile-baseline/dirt2.elf. Do not add nested bridge wall times
as if they were independent CPU phases. The previous capture confirms38.2FPS
in the menu and22.1FPS in race windows; a render-optimization gain is unproven.


The focused menu profile was retrieved: steady window34.7FPS, Map/Unmap about
3ms inclusive, write-copy0.87ms and measured bridge-lock wait0.10ms. It does not
support buffer copying as the main explanation for the gap. A COM-cache candidate
now uses high-bit/four-way indexing to avoid aligned-address thrashing while
retaining generation invalidation. New perf logs expose present-thread cache hit
rate and global retirement counts. Instruction sampling is off for comparison.
Check the same outdoor view/settings60-90s; a device FPS gain is not yet known.


`DIRT2_PROFILE_STACK=1` extends the20Hz PC profiler with at most12 bounded
AArch64 saved-frame links from the selected thread's readable stack mapping.
It requires DIRT2_PROFILE_PC=1; failed bounds/frame validation gives no chain.
The target resumes before aggregation/logging. `prof-stack` records top48 chains
per window; decoding saved returns uses LR-4. Chains can omit frames/tail calls
and measure inclusive wall contexts. This diagnostic is currently enabled for
main260 because the83.4%-hit COM-cache run still averaged36.6FPS. Keep the same
outdoor view/settings60-90s and reopenFTP. The exact native-stack-baseline ELF
is required; the earlier PC-only ELF addresses have changed.
