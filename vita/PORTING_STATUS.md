# Vita port status

## Implemented

- Vita SDL2 frontend using the existing shared SNES core.
- Existing APU clock-batching optimisation retained.
- Bounded graphics preparation worker pinned to Vita user CPU 1.
- Bounded PCM submission worker pinned to Vita user CPU 2.
- SNES simulation, SPC/APU clocks and DSP synthesis remain ordered on CPU 0.
- Main-thread affinity is pinned to CPU 0 when multicore mode is enabled.
- Original synchronous path remains selectable with multicore=0 or --single-threaded.
- VitaSDK pthread initialization and force-link workaround for libstdc++ std::thread support.
- Host contract tests for frame integrity and PCM packet delivery.
- GitHub Actions workflow builds a VPK in the official VitaSDK container and uploads it.

## Multicore architecture

The graphics worker copies completed 256×224 framebuffer data into bounded,
owned staging slots. The main thread waits for the preceding prepared frame
before uploading it through SDL. The audio worker accepts completed PCM
packets and submits them to the device queue. It does not synthesize samples
or advance APU clocks.

## Build

With VitaSDK, SDL2, CMake, Python 3 and cc65 installed, run:

    bash vita/build.sh

The GitHub Actions workflow performs this build on pushes to main and vita-*
branches, on pull requests targeting main, and on manual dispatch. The
generated PhaseDistorter.vpk is uploaded as a workflow artifact.

## Still requires real-device validation

- Confirm the CI cross-build produces an installable VPK.
- Install and launch on a physical PS Vita.
- Verify controls, display, sound, save persistence, suspend/resume and
  sustained performance under gameplay.
- Compare multicore and --single-threaded modes on device.

A successful host queue test is not proof of a successful VitaSDK build or a
working VPK. The physical-device acceptance criteria remain open until tested.
