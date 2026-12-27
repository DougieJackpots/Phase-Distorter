# PlayStation Vita port

## APU clock batching experiment

The `vita-apu-clock-batching` branch coalesces main-CPU clock deliveries to the
SPC between mailbox accesses and session barriers. It still runs the original
SPC instructions and DSP, flushes before audio consumption and snapshot saves,
and finishes all pending audio work before `advance_frame` returns. Pending
requests are bounded to approximately 65,536 master clocks. No game frames or
audio samples are deliberately skipped. Audit builds keep immediate scheduling.

`EB_VITA_BATCH_APU_CLOCKS` defaults to `ON` on this experimental branch. For an
otherwise identical comparison, configure with
`cmake -S vita -B build-vita -DEB_VITA_BATCH_APU_CLOCKS=OFF`, then rebuild.
The log records `apu_clock_batching`, `apu_clock_callbacks_per_update` and
`apu_batched_updates`. Disable per-call timing with `CORE_TIMING=OFF` for FPS
comparisons. Compare the same scene and settings on the same physical Vita.

The asset-free `apu_clock_batch_tests` compares real SPC/DSP snapshots, ordered
SPC writes, mailbox transfers and PCM at 2,285 barriers, including IPL upload,
echo, timers, port aliases, cancellation and snapshot restore. Its source-driver
test reduces 122,045 clock callbacks to 1,903. `apu_clock_batch_tests --benchmark`
measures only the audio scheduling workload; a host result is not a whole-game
or Vita FPS result. Full-game replay and physical-hardware validation remain
necessary before treating this as a stable replacement.

The `vita-port` branch contains an initial native Vita frontend. The existing
desktop targets remain the reference implementation and are kept separate.

## Current implementation

- Shared C++20 game/session, CPU, native sprite runtime, asset validation and
  DSP libraries.
- SDL2 2D renderer uploads the native 256x224 ARGB framebuffer. The image is
  scaled with aspect preservation to the Vita's 960x544 display.
- Vita `SceCtrl` input is translated to the existing SNES JOY1 bit layout.
- Existing SDL audio queue plays the 32 kHz stereo DSP output.
- User asset packs and SRAM live in
  `ux0:data/PhaseDistorter/`, outside the VPK.
- VitaSDK CMake packaging produces a SELF and VPK.

This first frontend intentionally avoids desktop OpenGL, vitaGL, and ImGui.
Desktop menus, debug UI, screenshots, save-state snapshots, and desktop
preferences are not part of this first Vita baseline.

## Build environment

Install VitaSDK, its SDL2 port, CMake, Python 3, and cc65 (the `ca65` and
`ld65` tools). Set `VITASDK` to the SDK installation root and run:

```sh
bash vita/build.sh
```

The script configures `vita/CMakeLists.txt` with the Vita toolchain, disables
the desktop frontend and test suite, regenerates the translated C++ sources
from the assembly checkout, builds the Vita executable, and packages
`PhaseDistorter.vpk`.

The SDL2 lookup expects the SDK's standard
`arm-vita-eabi/include/SDL2` and `arm-vita-eabi/lib` locations when no
SDL2 CMake package is found.

## Game data and saves

The VPK does not contain a ROM or extracted game data.

1. On a desktop build, use the asset importer with your own supported
   EarthBound or Mother 2 ROM.
2. Copy the resulting user-created asset pack to
   `ux0:data/PhaseDistorter/game.ebpak` on the Vita.
3. Launch the installed bubble. SRAM is written to
   `ux0:data/PhaseDistorter/earthbound-us.srm` or
   `ux0:data/PhaseDistorter/mother2-jp.srm` periodically and on clean exit.

The original ROM is not packaged or modified.

## Controls

| Vita control | In-game input |
| --- | --- |
| D-pad | Direction |
| Cross | A |
| Square | X |
| Circle | B |
| Triangle | Y |
| L / R | L / R |
| Start / Select | Start / Select |

## Validation still required

This is a porting baseline, not a verified release. The VitaSDK build script
has not yet been run in a VitaSDK environment; no ELF, SELF, or VPK has been
produced or tested. SDL2 renderer/audio behavior, compiler/linker compatibility,
filesystem durability, performance, audio underruns, suspend/resume, and actual
hardware input all need testing on a physical Vita. Do not treat the current
source as a proven 60 FPS build.

## Performance diagnostics and LiveArea update

This update always displays each completed session update. It removes the
catch-up rule that could hide many consecutive images on an overloaded Vita.
A late update resets the host pacing backlog; it does not skip simulation or
speed up the game. SDL present-vsync remains disabled, with one NTSC host clock.
SRAM is compared with the last successfully saved contents; unchanged saves
no longer rewrite the file every ten seconds. The ARM clock request is 444 MHz.

Release builds enable link-time optimisation across shared libraries and the
frontend when the SDK passes CMake's IPO check. Unsupported SDKs fall back with
a warning. To disable it for comparison, configure with `-DEB_VITA_LTO=OFF`.
The normal build script already selects Release (including core optimisation).

Each launch replaces `ux0:data/PhaseDistorter/performance.log`. It records the
renderer name/flags and actual ARM clock, followed by five-second summaries:
`game_fps`, `displayed_fps`, late updates, and average/maximum milliseconds in
simulation, audio submission, texture upload, presentation, sleeping and saves.
Simulation includes CPU execution, PPU rendering and DSP synthesis; audio_submit
only measures copying samples into the playback queue. The log is diagnostic,
not a claim of measured speed improvement. Play overworld and battle scenes for
at least 30 seconds, exit, and copy this log back for bottleneck analysis.

The supplied bubble icon is preserved byte-for-byte as a 128x128 indexed 8-bit
PNG. The 840x500 LiveArea background and 280x158 startup gate are opaque indexed
8-bit PNGs. Packaging includes both images and their template. Package version
is now 01.01 and LiveArea content revision is 2. The build script validates PNG
headers, dimensions, CRCs, decompression and template references before compiling.
The title ID and save paths are unchanged. Install the rebuilt VPK as an update;
do not delete the installed application to refresh its artwork.

Validation here: host C++ syntax check with SDL/Vita API declarations, existing
frame-pacer tests, asset validation and whitespace checks. VitaSDK, VPK install,
physical scanout and game performance still require validation on your Vita.
If the LiveArea still errors, record its exact error code/message; valid image
encoding alone does not establish the cause of a device-side failure.

## Allocation optimisation follow-up

The Vita audio handoff now swaps two preallocated sample buffers. It no longer
moves the DSP queue away and allocates a replacement each frame. The original
owning audio API remains available to desktop/export callers. Shared sprite
snapshot assignments reuse vector capacity instead of constructing conditional
vector temporaries. The bounded 30-actor ordering pass uses a fixed array and
stable insertion sort, preserving priority/depth ties without heap scratch.

Validation: 120 generated audio blocks match the existing API sample-for-sample
with zero allocations measured in the recycled production/drain path; original
DSP and audio playback tests pass. 100,000 host actor-order fixtures match the
previous stable sort, including ties, empty lists and 30 actors. Changed renderer,
session and Vita frontend pass host syntax checks (Vita APIs are declaration
stubs). These checks do not measure physical Vita FPS or full-game parity.

## Sampled CPU/PPU/DSP diagnostics (v3)

The log now includes `cpu_hardware_sample_avg_ms`, `ppu_sample_avg_ms`,
`dsp_sample_avg_ms`, their maxima, `core_samples`, `ppu_calls`, and `dsp_calls`.
Only one complete session update in 61 is sampled; the other updates do not
read the clock inside DSP/PPU timing scopes. Categories are exclusive even when
scopes nest. CPU/hardware includes the main CPU, SPC sound CPU, scheduling,
sprite preparation outside scanline drawing, and other unclassified work.
PPU measures visible `render_scanline` calls; DSP measures synthesis and its
sample-queue insertion. Samples are host observations, not emulated clocks.

These sampled timings include profiling overhead and are averages per sampled
session update, not per DSP call or scanline. Use several five-second log lines
from representative overworld and battle play. The sampled averages need not
sum to the all-update `simulation_avg_ms`, because they use different subsets.
If a line has `core_samples=0`, it has no component measurements.

The feature defaults on in Vita builds. To compare without detailed counters:
`cmake -S vita -B build-vita -DEB_VITA_RUNTIME_TIMING=OFF`, then run the normal
build script. Re-enable with `-DEB_VITA_RUNTIME_TIMING=ON`. Desktop builds do not
include these core timing probes by default. Neither setting changes game-clock
policy, instruction execution, audio samples, or frame rendering decisions.

Host validation covers enabled/disabled probes, nested phases, resets and
exception cleanup. DSP regression fixtures also pass with profiling active,
including sample equality and zero allocations in recycled audio handoff.
Vita cross-build and device timings still need checking on your SDK/hardware.

## Isolated timing/stride experiments

These changes live on `vita-timing-stride-experiments`. Without a configuration
file, behavior remains enhanced timing on, stride 1, physical input and SRAM on.
No threshold, multiplier, toolchain ABI or DSP batching changes are included.

The Vita frontend reads `ux0:data/PhaseDistorter/performance.cfg`. Four presets
in `vita/experiments/` compare timing on/off crossed with composition stride 1/2.
Copy one preset to that path and copy your replay as `route.txt` into the same
directory. Script format matches the desktop: each non-comment line contains
`<hardware-frame> <SNES-joymask>`; masks may be decimal or `0x` hexadecimal.
Inputs remain held until the next listed change. Use a route that reaches the
scene under test. A blank/boot-only route does not measure overworld or battle.

Replay presets cold-start without loading or writing SRAM, ignore physical
controller input, run 3600 hardware frames and exit. Save each `performance.log`
under a different name before the next run. Replay-only always disables SRAM,
even if a config requests saving. For manual testing use `replay_only=0`, remove
`input_script`, set `frames=0`, and decide explicitly whether to enable SRAM.
Removing performance.cfg restores defaults. Invalid keys/values cause a setup
error rather than silently choosing a different experiment.

The frontend also accepts `--input-script route.txt --replay-only --frames 3600`,
`--enhanced-timing 0|1`, `--composition-stride 1|2|3`, and `--no-save` if your Vita
launcher supplies arguments. CLI options override the file. These are Vita
options; the desktop launch parser is unchanged.

Diagnostics v4 adds per-update simulation p50/p95, over-budget count/fraction,
composed/skipped hardware-frame counts and composed FPS. `displayed_fps` counts
SDL presents, including repeated pictures; it is not the number of unique
pictures at stride 2. Percentiles use actual simulation update times (up to 512
updates per five-second report), not percentiles of window averages. Core phase
samples remain one update in 61 and include measurement overhead.
`ppu_state_sample_*` covers scanline setup and flags-only work on skipped rows;
`ppu_compose_sample_*` includes sprite pixel sampling/overflow on composed rows,
composition, and presentation capture. Sprite overflow on composed rows is not
separately timed because that would require another OAM pass. Remaining PPU
scope overhead stays in the total PPU counter.

Stride 2 composes hardware frame indices 0,2,4,..., keeps scene preparation and
OAM-upload handlers running, and retains range/time-over evaluation on skipped
scanlines. HDMA, IRQs, CPU/SPC/DSP clocks and sample generation continue normally.
The last complete picture is presented on skipped ticks. Skipping is rejected
with widescreen, flash-reference effects or direct-scene rendering enabled.
Fixed-stride output may miss alternating-frame visual effects; adaptive skipping
is not implemented. Host composition settings/counters are excluded from machine
snapshots and reset to stride 1 when loading a snapshot.

Disabling enhanced timing removes the existing extra entity CPU allowance; it
retains the Vita frontend's native sprite runtime and ActorFrames policy. It is
not a promise of exact original-SNES gameplay. Timing modes can diverge in game
state, so compare scene distributions rather than matching their frame hashes.

### Correctness comparison before relying on stride 2

The optional host target `composition_stride_differential` runs two cores from
one asset pack with identical input and timing settings. It compares complete
serialized machine states with only native framebuffer bytes normalized, PCM,
and composed pictures at their original indices. It checks that skipped frames
hold the previous picture. With `EB_GAMEPLAY_AUDIT=ON`, it additionally compares
ordered CPU/DMA/HDMA bus access vectors. Without audit it reports that this check
was not built; run both builds to cover the ordinary native-batching path too.

Configure the host C++ project with frontend off, tests on, checked-in generated
sources and (for the audit run) `-DEB_GAMEPLAY_AUDIT=ON`. Build and run:

```sh
cmake --build build-host --target composition_stride_differential
build-host/composition_stride_differential --assets /path/game.ebpak \
  --input-script /path/route.txt --replay-only --frames 3600 --stride 2 \
  --enhanced-timing 1
```

Repeat with `--enhanced-timing 0`, both audit settings, and representative US/JP
routes including battle swirls/PSI. `--native-sprites 0` additionally tests hardware
OAM rendering. A mismatch is a blocker to trusting skipped composition.

Validation available here is limited to host syntax checks, strict option and
composition-policy tests, runtime timing tests, and 4096 randomized hardware-OAM
fixtures comparing flags-only against composed overflow results. No user game
asset pack or VitaSDK is available here, so the full replay differential, VPK
cross-build and physical-Vita performance have NOT been run. This is an opt-in
experiment, not an established 60-game-tick result.

Diagnostics v4 also logs the CMake configuration and optimisation probes compiled
inside the session and DSP translation units. The older `compiler_optimisation`
field describes only the frontend and is insufficient to identify an optimised
core build. The new probes likewise do not prove flags for every generated CPU
translation unit; use verbose build commands for a complete flag audit.

### Clean measurement before further optimisation

All four replay presets set `core_timing=0`. This disables per-call timer reads
while retaining whole-update simulation timing and instruction/clock counters.
For the strongest comparison, compile with `EB_VITA_RUNTIME_TIMING=OFF` as well;
that removes the per-call probe branches entirely. Re-enable runtime samples by
setting `core_timing=1` only in a build with `EB_VITA_RUNTIME_TIMING=ON`.

Logs include main and SPC instructions and master clocks per hardware frame,
native batch counts, and `simulation_ns_per_main_instruction`. This last field
is whole-simulation nanoseconds divided by main-CPU source instruction count. It
includes SPC, DSP, PPU and scheduling; it is NOT a direct measurement of the
cost of executing one CPU instruction and has no established tens-of-ns target.
The counter represents source/translated instructions rather than host ARM
instructions. Use timing-off/stride changes and comparable scene distributions
to interpret it. Do not infer CPU instruction-cache misses from this ratio alone.

The tile-row cache is scanline-local: HDMA scroll updates between scanlines do
not invalidate cache hits within one scanline. Persistent multi-line caching
would need correct VRAM/register invalidation. RGB565 would change the current
32-bit presentation contract, and DSP batching must preserve shared RAM/echo and
register ordering. Those structural changes are deliberately excluded here.

## Compact SPC dispatch architecture experiment

Branch: `vita-compact-spc-experiment`, based on the isolated timing/stride branch.
This changes SPC source-site dispatch, not the SPC/DSP clock schedule or opcode
semantics. The original path does a global PC switch and a source-routine PC
switch. The compact path indexes a four-byte entry by source PC, rejects gaps,
validates all loaded instruction bytes in the same order, and invokes the same
`execute_opcode_semantics` implementation. It never decodes replacement RAM
instructions or accepts an unowned PC. Generated source label/file/line evidence
is retained in `generated/compact_spc_sites.inc`.

The generator emits both alternatives. Vita selects compact dispatch by default
on this branch; the general host CMake option defaults off. To compare the same
hardware route with switches instead:

```sh
cmake -S vita -B build-vita -DEB_VITA_COMPACT_SPC_DISPATCH=OFF
bash vita/build.sh
```

Re-enable with `-DEB_VITA_COMPACT_SPC_DISPATCH=ON`. Keep detailed runtime timing
off (`-DEB_VITA_RUNTIME_TIMING=OFF`) for the first A/B test, with identical input,
enhanced-timing, stride, build configuration, SRAM policy and device. The log
prints `compact_spc_dispatch=0|1`. Measure both overworld and battle routes.
This is not a claim that the game will reach a particular FPS.

Host checks compare all 65,536 possible PCs and 1,173,000 single-byte code
mutations against the independent original generated switches, including read
order, accept/reject decisions and semantic arguments. A second fixture executes
all 2,163 source instruction sites through the real SPC/DSP implementations and
compares complete SPC/DSP snapshots, RAM/registers/timers/clocks, ordered writes,
ports and 18,414 emitted interleaved PCM samples. These are synthetic single-step
fixtures, not a full game route or a physical-Vita test.

With host g++ -O2, `size` reports about 44 KB combined code/read-only-data for the
compact dispatcher object versus 200 KB for the switch object. Host dispatch-only
microbenchmarks also improve, but omit real opcode execution and hardware work.
They do not establish Vita instruction-cache behavior or end-to-end speed. This
layout trades constant-site specialization opportunities for a smaller dispatch
working set; LTO and Cortex-A9 behavior must be measured on the device.

Host test targets: `compact_spc_dispatch_tests` and
`compact_spc_execution_tests`. Original source-map and instruction-stream hashes
are unchanged. No scheduling batching, DSP deferral, threading, ISA/ABI changes,
or revised CPU timing budgets are included in this change.

## Main-core memory and scheduling fast paths

Branch: `vita-core-fastpaths`, based on `vita-compact-spc-experiment`.
This adds three independently selectable core changes, preserving full composition
and the existing timing policy unless the user explicitly configures otherwise.

1. **ROM and instruction fetch:** in-image ROM reads return their direct offset
   instead of running address folding and modulo. Mirrored reads retain the
   original address-line algorithm. Discarded instruction fetches may be handled
   together only when every byte is ordinary in-image ROM in one bank. The final
   open-bus byte (including Threed restoration) and total wait clocks are retained.
   Debug ROM hooks, ordered bus-audit observers, I/O, WRAM, mirrors and bank-wrap
   cases use individual reads. Both ported and legacy instruction paths use the
   same helper. This relies on this engine's existing instruction-boundary clock
   model; it does not claim microcycle-accurate instruction fetches.
2. **Scheduler:** a derived absolute deadline caches the next hardware event.
   A shorter interval updates raster/master/joypad countdown state directly,
   then calls the APU with the exact same original instruction clock slice.
   Event-crossing intervals retain the original scheduler. PPU/I/O writes and
   snapshot loads invalidate the cache; changes to the public frame epoch also
   decline it. Refresh, IRQ, HDMA, raster composition, frame callbacks and autojoy
   boundaries are never crossed by the fast path. No DSP or APU work is deferred.

3. **Native PPU composition:** the original simple mode-0/1 fast path stays
   first. A second layer-major path handles the other native configurations,
   including colour math, main/subscreen windows, and all background modes.
   It resolves main/sub winners into compact arrays, computes the six window
   layers from four shared interval regions, and uses a 4 KB channel table for
   add/subtract/half saturation. Both paths retain the same background sampler.
   Flash-reference effects still use the canonical compositor. Sprite overflow,
   HDMA and emulated clocks are unchanged. This is CPU composition, not GXM
   offloading. `fast_composition=0` selects the canonical compositor.

Vita builds default these features on only on this experimental branch. General
host builds default them off. Build controls are
`EB_VITA_FAST_MEMORY_ACCESS=ON|OFF` and
`EB_VITA_FAST_EVENT_SCHEDULER=ON|OFF`, and
`EB_VITA_FAST_NATIVE_COMPOSITION=ON|OFF` (host counterparts omit `VITA_`).
When compiled in, performance.cfg also supports `fast_memory=0|1` and
`fast_scheduler=0|1`, and `fast_composition=0|1` to compare with the scalar paths without rebuilding. Logs
show `fast_core_compiled_mask` (bit 0 memory, bit 1 scheduler, bit 2 native composition) and the requested
runtime settings. A requested feature cannot enable code compiled out of a build.
Use mask 7, detailed core timing off, stride 1 and identical enhanced-timing/input
settings for the first comparisons. The scalar runtime selection shares helper
entry points, so compare with the parent branch too if small timings matter.

Validation includes 33,554,432 mirror mappings; over a million production fetch
cases covering memory windows, wait clocks, open bus, US/JP Threed restoration,
debug/audit rejection and bank wrapping; and 524,288 clock advances comparing the
actual production scheduler kernel with the original kernel. Clock-model checks
compare raster/IRQ/refresh/joypad/frame state and ordered PPU/HDMA/frame/APU events,
including register writes, odd short lines, zero/large advances and cache resets.
The kernel is extracted from production source during test generation rather
than maintained as a duplicate implementation. The reference kernel is retained
as an independent pre-change oracle. This event model does not replace a complete
PPU/DMA/game replay test.

The optional `core_fastpath_differential` target compares scalar and fast paths
inside the actual core using one user asset pack. It checks complete machine
snapshots, all composed frame pixels, PCM and, in audit builds, ordered bus
accesses. Configure a host build with `EB_BUILD_FRONTEND=OFF`,
`EB_PREGENERATED_DIR=/absolute/path/to/generated`, `EB_FAST_MEMORY_ACCESS=ON`,
`EB_FAST_EVENT_SCHEDULER=ON`, `EB_FAST_NATIVE_COMPOSITION=ON` and tests on, then run:

```sh
cmake --build build-host --target core_fastpath_differential
build-host/core_fastpath_differential --assets /path/game.ebpak \
  --input-script /path/route.txt --replay-only --frames 3600 --stride 1 \
  --enhanced-timing 1
```

Repeat for timing off, US/JP, native sprites off, and audit on/off. Audit forces
individual instruction fetches (to preserve every observed read), so the ordinary
non-audit comparison is also necessary to exercise aggregate fetches. Optional
routes should cover overworld, battle swirls/PSI, DMA and scene changes.

Host helper/kernel tests and syntax checks pass here. No game pack or VitaSDK is
available, so the complete game differential, cross-build and device benchmarks
remain unrun. No FPS or end-to-end speedup is claimed from the model tests.

The native PPU fast-path check compares 1,048,576 output pixels with the canonical
compositor across random background modes, priorities, palettes, windows, colour
math, mosaic and scroll, with both cached and uncached views. It covers selected
simple-mode fast paths and fallback cases. The lightweight check uses inactive
scene-owner link stubs; the registered host target links the actual core and
skips if native fast composition was not compiled. It is not a full-game visual
regression test. `fast_composition=0` restores canonical composition at runtime.

Logs also count `fast_ppu_rows`, `canonical_ppu_rows` and `fast_ppu_fraction`.
These refer to composed native scanlines, excluding forced-blank/skipped rows;
they show whether the guarded compositor actually applies in the measured scene.
The counters do not read a host clock and are excluded from machine snapshots.

## Native compositor revision 2

Branch: `vita-native-compositor`, based on `vita-core-fastpaths`. The stable
parent branch is unchanged. Logs print `native_compositor_revision=2`; build and
runtime fast-path switches are otherwise the same. Compare the same outdoor
route with the parent and with `fast_composition=0`. Keep enhanced timing, stride,
input and device/emulator unchanged. `fast_ppu_fraction` should now cover native
window/colour-math rows that previously fell back, provided effects are off.

The existing simple fast path is preserved ahead of the broader path. The old
canonical colour-math compositor remains an independent comparison oracle.
Tests cover 4,194,304 output pixels across all background modes with randomized
scroll, mosaic, palettes, priorities, windows, colour math and moderate Mode 7
matrices, using cached and uncached views. Every test row uses a fast path with
effects off. The lightweight host run uses inactive scene-owner link stubs;
the registered `native_ppu_fastpath_tests` target links the actual core.

`native_color_math_tests` separately checks all 4096 channel arithmetic cases,
393216 window cases (including reversed and single-point bounds), and one million
full colour-policy cases against scalar arithmetic. Original simple-path pixel
semantics are preserved; flash-reference/widescreen-specific paths remain on
the canonical implementation. These checks are not full-game or physical-Vita
benchmarks. No new FPS claim is made until the scene is measured.

### Native tile-run experiment (compositor revision 3)

This branch extends scanline-local decoded-row caching to mode 3 (8bpp/4bpp),
including direct colour. Native composition consumes cached lanes in runs up to
8 pixels rather than checking tile coordinates and copying a PpuPixel for every
pixel. Modes with offset-per-tile, affine sampling and active mosaic retain scalar
sampling. Scroll, palette and VRAM changes between scanlines always use fresh
scratch storage. No emulated frames, audio samples or composition frames are skipped.
The original per-pixel compositor remains the test oracle; the differential test
uses an uncached reference and covers cached/uncached native runs independently.

For a hardware diagnostic build, explicitly override an old timing-disabled cache:

```sh
CORE_TIMING=ON JOBS=10 bash vita/build.sh
```

Keep `core_timing=1` in `performance.cfg`. The log must say
`native_compositor_revision=3`, an enabled `core_timing` status
and contain nonzero `core_samples` after gameplay. `core_timing_runtime=1` alone
cannot enable instrumentation that was compiled out. Timing reads add overhead on
sampled updates; benchmark the final build with `CORE_TIMING=OFF` separately.
No Vita performance target is established by the host pixel-equivalence tests.

### Native row kernels (compositor revision 4)

This experiment replaces the revision 3 native row callback with direct opaque
colour emission. Modes 0, 1 and 3 resolve map geometry, palette selection and
priority once per tile run, without constructing eight full `PpuPixel` records.
The planar decoder exposes two 32-bit words, avoiding variable 64-bit shifts in
the ARMv7 pixel loop. Ordinary mosaic samples each repeated horizontal block
once; mode 7 retains the existing affine semantics. Offset-per-tile modes retain
the scalar address calculation. Every borrowed raster view reads current VRAM,
CGRAM and registers; there is no retained texture cache to invalidate.

The compositor also uses its simpler main-screen path for any mode with no
window clipping or effective colour math. The general path avoids sub-screen
sampling when colour math cannot consume it, and avoids window-mask construction
when no active policy needs it. Sprite overflow evaluation, CPU/SPC/DSP scheduling,
HDMA and the canonical effect-reference renderer are unchanged. No frame skipping
or reduced simulation rate is introduced. `fast_composition=0` retains the
canonical compositor for differential checks.

Host validation compares 16,777,216 individual background pixels, including those
hidden by other layers, and 4,194,304 final composed pixels with the uncached scalar
reference. It covers all modes, 8/16-pixel tiles, flips, scroll, mosaic, direct
colour, windows, priority ties and colour math. The planar-row tests compare both
32-bit decoder halves with scalar bitplane sampling, including VRAM wrapping.

Synthetic host renderer benchmark against revision 3 (`42d45fc`), GCC `-O3`, no
LTO or per-call profiling, same procedural data and matching output checksums:

| Case | Revision 3 ms/frame | Revision 4 ms/frame | Reduction |
|------|--------------------|--------------------|-----------|
| Mode 1 plain | 1.837 | 1.444 | 21% |
| Mode 1 sub-screen math | 2.798 | 2.078 | 26% |
| Mode 3 static-like math | 1.960 | 1.394 | 29% |
| Mode 1 windows | 2.694 | 2.113 | 22% |
| Mode 7 | 1.563 | 1.092 | 30% |
| Mode 1 mosaic | 6.953 | 1.929 | 72% |
| Mode 1 fixed-colour math | 2.971 | 2.026 | 32% |

Values average the medians of two runs per revision, in A/B/B/A order; each run
uses five batches of 40 synthetic frames per case. These are renderer-only host
measurements, not emulator or Vita frame rates, and do not establish a 60 FPS game
result. CPU, SPC and DSP remain outside this benchmark.

To build the optional benchmark on a desktop toolchain:

```sh
cmake -S cpp -B build-bench -DCMAKE_BUILD_TYPE=Release \
  -DEB_PREGENERATED_DIR="$PWD/generated" -DEB_BUILD_FRONTEND=OFF \
  -DEB_BUILD_TESTS=OFF -DEB_BUILD_BENCHMARKS=ON -DEB_FAST_NATIVE_COMPOSITION=ON
cmake --build build-bench --target native_composition_benchmark --parallel 10
./build-bench/native_composition_benchmark
```

For the next **emulator** comparison, keep the same input route, emulator settings,
enhanced timing and composition stride as revision 3. Use
`CORE_TIMING=ON JOBS=10 bash vita/build.sh`; the header must report
`native_compositor_revision=4`. Compare whole-update average/p95 and sampled PPU
composition times in matching scenes. Sampled instrumentation adds overhead, so
compare builds with the same timing setting. Confirm the final frame rate with
`CORE_TIMING=OFF` after profiling.

### Core overhead experiment (compositor revision 5, DSP output revision 2)

This branch builds on `vita-native-row-kernels` revision 4. It targets the remaining
CPU/SPC and colour-composition work while retaining the same enhanced timing,
clock synchronization, audio samples and composition stride.

* The DSP output buffer persists across SPC instruction callbacks. Only newly
  produced samples are appended to the queue; calls producing no output do not
  enter vector insertion. The host cursor resets infrequently, with conservative
  capacity headroom below the DSP's external-buffer overflow boundary. DSP `run`
  still executes at every original instruction boundary. RAM/echo/register timing
  and immediate sample availability are preserved; this is not DSP batching.
  Snapshot loading resets this host-only cursor without changing the save format.
* SPC timers increment all three prescalers first, then take one early return when
  no timer boundary was crossed. The existing target-counter/output rules still
  run for every elapsed prescaler tick. DSP callbacks retain their original order.
* Colour math uses three spaced five-bit channels in a 32-bit word rather than
  three channel-table lookups. Guard bits isolate carries/borrows; subtraction
  clamps at zero, and halving precedes upper saturation. Windows, sprite priority,
  brightness and the independent canonical compositor remain the reference.

Validation without a game pack:

* 20,000 variable DSP clock slices compare exact PCM availability/values (132,484
  samples), all DSP registers, shared BRR/echo RAM and full processor snapshots with
  a reference using revision 4's output-drain strategy. Includes 64 restore round
  trips with a partially consumed host buffer; address/UB checks also pass.
* 262,144 SPC timer states compare all divider/counter/latch values with an
  independent quotient/tick model. The real source-site SPC differential passes
  2,163 instructions, including ordered writes, timers, clocks and DSP state.
* 196,608 packed-colour triples, 4,096 scalar channel cases, 393,216 window cases
  and one million full colour policies match scalar arithmetic. The 16,777,216
  background-pixel and 4,194,304 final-pixel comparisons also pass.
* The recycled audio-output test retains zero steady-state allocations and exact
  PCM. No game pack replay, emulator run or Vita SDK build was available here.

Host `-O3` microbenchmarks show about 18% less time in the isolated timer helper
(5.13 to 4.23 ns per slice in one median-of-seven run). Packed arithmetic is faster
than channel-table lookup in its isolated benchmark, but compiler vectorization
and host architecture influence that result. Whole renderer differences were
smaller and varied by scene/run; DSP wrapper gains were modest/variable. None of
these measurements establish emulator FPS or a locked 60 FPS game result.

The optional benchmark targets now include `spc_timer_benchmark`,
`native_color_benchmark`, `dsp_output_benchmark` and
`native_composition_benchmark`. Configure with `EB_BUILD_BENCHMARKS=ON` as above.
The timer and colour benchmarks compare implementations inside one executable;
the DSP/whole-renderer benchmark can be built at revision 4 and this branch for
A/B checks with identical compiler flags and profiling disabled.

For the fastest emulator build, restore `fast_composition=1` in
`ux0:data/PhaseDistorter/performance.cfg`, then build:

```sh
CORE_TIMING=OFF JOBS=10 bash vita/build.sh
```

The header must show `native_compositor_revision=5`, `dsp_output_revision=2` and
`core_timing=disabled`. Whole-frame average/p95/FPS counters remain available.
For subsystem comparisons, build **both** revisions with `CORE_TIMING=ON` and
compare identical scenes; do not attribute profiling-on/off differences to these
code changes. The previously reported sprite appearance issue remains deferred.

### Fixed-colour row cache (compositor revision 6)

This child of `vita-60fps-core-pass` narrows another composition optimization to
fixed-colour scenes. Fixed-colour mixing and brightness use channel lookup tables
owned by the renderer. The tables persist across scanlines and frames when their
mathematical inputs are unchanged. Their complete key contains the 15-bit fixed
colour, brightness, and both window regions' add/subtract/half operations. They
retain no RAM, palette, VRAM, raster pointers or source pixels. Changing CGRAM or
scrolling still supplies fresh input colours to those same mathematical tables.

The cache is a value copied with its renderer. It is host scratch, excluded from
emulated snapshots; its key makes reuse after loading safe without changing the
save format. The scalar single-pixel colour function remains an independent
reference. Sub-screen colour math keeps that calculation. An earlier prepared
sub-screen policy experiment was rejected after a windowed benchmark slowed down.

Main-screen colour-math enables are also intersected with the enabled main-screen
layers. Backdrop enable and the arithmetic mode bits are preserved. Layers that
cannot win on the main screen cannot require sub-screen sampling or force the
more expensive colour-math path. Sprite sampling, game timing, audio and frame
composition stride are unchanged.

Validation adds 1,048,576 final row pixels against independent scalar arithmetic,
including warm cache hits, changes to every key input, both colour-window regions,
clipping, half suppression and brightness rounding. The all-mode background and
composition differential remains in use (16,777,216 background pixels and
4,194,304 final pixels). An adjacent-source-row reuse experiment was also rejected: its repeated-artwork
saving came with regressions in other fixtures. Repeated-row fixtures remain in
the tests to exercise palette/flip independence.

The benchmark adds `mode1-unused-math` for enabled math
bits on disabled main-screen layers, and `mode3-repeated` for adjacent repeated
source tiles. Host benchmark times are renderer-only;
no emulator FPS or locked 60 FPS result can be inferred from them.

Build for the next emulator run with the same settings as revision 5:

```sh
CORE_TIMING=OFF JOBS=10 bash vita/build.sh
```

Keep `fast_composition=1`. The log must show `native_compositor_revision=6` and
`dsp_output_revision=2`. Use matching scenes and the same profiling setting for
comparisons. A clean whole-frame log can show whether the remaining over-budget
updates decrease; subsystem sampling requires `CORE_TIMING=ON` on both builds.

Final host `-O3` comparison (same procedural driver, production revision-5 headers
for the baseline, A/B/B/A order; mean of two median-of-five runs per revision):

| Targeted case | Revision 5 ms/frame | Revision 6 ms/frame |
|---------------|--------------------|--------------------|
| Fixed-colour math | 1.440 | 1.246 |
| Math enabled only on disabled main layers | 1.002 | 0.289 |

Output checksums match. These are synthetic renderer cases, not game-wide gains.
Other cases varied slightly between runs and do not establish further speedups.
The fixed-colour loop is kept out of line on GCC to limit growth of the general
compositor's hot code. Full emulator timing and a Vita SDK build remain unverified
in this environment.

### Native hook dispatch experiment

This branch follows `vita-fixed-color-cache` and targets CPU work outside the
pixel compositor. The compatibility CPU probes native sprite services before
source instructions. Previously, even unrelated PCs entered the effect, surface,
depth-order, map-strip and ordinary-draw handlers, which then normalized the PC
and rejected it. The new guards reject those calls at their callers. Entry sites
for both regions are shared with the original handler layouts; ROM aliases use
the original mapping, including the WRAM/low-bank exclusions.

The main sprite runtime is still called at all its original positions. Region
validation, teleport handling and creation/release stack cleanup remain in place.
Effect-reset callbacks that mutate native state and return false are retained.
The draw guard checks the PC current after the runtime call. No instructions,
clocks, DSP work, audio samples or composed frames are omitted.

`EB_VITA_FAST_HOOK_DISPATCH` defaults to ON on this experimental branch and forces
the corresponding core option. Configure it OFF to retain the prior call pattern:

```sh
cmake -S vita -B build-vita -DEB_VITA_FAST_HOOK_DISPATCH=OFF
```

The original function bodies remain behind the gates; their address constants
now come from one shared definition. A disabled build keeps the prior dispatch
sequence. The log's `fast_hook_dispatch` is reported by the compiled core, not
inferred from the frontend configuration. `native_hook_dispatch_revision=1`
identifies this implementation; compositor revision 6 and DSP output revision 2
are unchanged.

Validation: the isolated test checks all 16,777,216 PC values against revision 6's
entry addresses and alias rules. It extracts the actual bus dispatcher from
`snes_bus.cpp` and compares its observable handler order with the old pipeline
using controlled handlers, including false-return effects, cleanup, disabled
runtime, both regions, all return masks, and PC changes before draw dispatch.
Address/UB checks pass. Changed production units pass host syntax checks with
guards enabled; the bus/runtime also pass with guards disabled. These are admission
and dispatch-contract checks, not a full asset-backed gameplay replay or a measured
hardware speedup. A Vita SDK build and full game run were unavailable here.

Each report line now has the same `run_id` as its header. This distinguishes a
current session from stale trailing data if the emulator/filesystem retains an
older tail. Analyse only windows whose ID matches the current header.

For a **current hardware diagnostic** build:

```sh
CORE_TIMING=ON JOBS=10 bash vita/build.sh
```

Keep `core_timing=1` and `fast_composition=1` in `performance.cfg`. Confirm
`fast_hook_dispatch=1` and `core_timing=enabled` in the header. Run the static,
menu and outdoor sections for roughly 20–30 seconds each and collect the log.
The earlier shared hardware log was compositor revision 2 with core timing
compiled out, so it cannot establish the current subsystem split. Sampled timing
includes measurement overhead; whole-update distributions include mostly
uninstrumented frames. Compare guarded/unguarded builds using the same route
and timing setting. Use `CORE_TIMING=OFF` for the final performance build.


### Multicore execution and automated Vita builds

The default Vita configuration uses bounded worker queues:

- CPU 0 runs SNES simulation, including cycle-sensitive SPC/APU clocking and DSP synthesis.
- CPU 1 prepares an owned copy of each completed 256×224 framebuffer. SDL upload and presentation remain on the main thread.
- CPU 2 submits completed PCM packets to the SDL audio queue. Audio synthesis is not moved off the simulation timeline.

Set multicore=0 in ux0:data/PhaseDistorter/performance.cfg or launch with
--single-threaded to use the original synchronous path. APU clock batching
is retained in both modes.

The Vita VPK GitHub Actions workflow runs host queue-contract tests, builds
the VPK with the official vitasdk/vitasdk:2026.08 container, and uploads
PhaseDistorter.vpk as a workflow artifact. Open the workflow run's Artifacts
section to download it. The worker tests do not replace testing the VPK on
a physical Vita.
