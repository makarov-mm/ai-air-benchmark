# BREAKWATER verification

[Experiment and screenshots](./README.md) · [Full prompt](./Prompt.md)

## Clean builds

Each project was copied from the original submission without executables, compiled shaders, intermediate files or saved scores. I ran `build.bat Release`, `tests.bat` and `build.bat Debug` from the project directory. The runtime checks used the Release executables on an NVIDIA GeForce RTX 4060 Laptop GPU. The builds used Visual Studio 2026 and Vulkan SDK 1.4.350.0.

| Project guide | Release x64 | Debug x64 | Tests | Benchmark frames | Additional runtime check |
| --- | --- | --- | ---: | ---: | --- |
| [Astra](./Astra/README.md) | Pass | Pass | 62 / 62 | 10 / 10 | `--verify-window` completed its 12-frame sequence. |
| [Fable](./Fable/README.md) | Pass | Pass | 150 / 150 | 10 / 10 | `--selftest` logged 13 passes, including exit from the pause menu. |
| [Opus](./Opus/README.md) | Pass | Pass | 153 / 153 | 10 / 10 | `--window-check` passed 29 checks, including portrait and landscape resolutions. |
| [Carbon](./Carbon/README.md) | Pass | Pass | 43 / 43 | 10 / 10 | `--verify-window-lifecycle` exited with code 0. |
| [Neon](./Neon/README.md) | Pass | Pass | 39 / 39 | 10 / 10 | `--gameplay-captures` saved runway, airborne, cowling and approach views. |

Pass each switch to `run.bat` from the corresponding folder. The checks exercise different parts of the games. Neon sets up its approach separately. The capture checks do not constitute a manual playthrough of each mission.

## Reproduction notes

- **Astra** needs [checks/patrol.txt](./Astra/checks/patrol.txt) for the full input replay. The first test run lacked this file and failed one check. Restoring the original fixture brought the suite to 62 passes. The [regression guide](./Astra/checks/README.md) describes the input stream.
- **Opus** includes a [recorded flight](./Opus/replays/harbor_patrol.txt). Use `run.bat --replay-input replays\harbor_patrol.txt` in the Opus directory. Replay results may vary across compiler builds.
- **Carbon and Neon** use 128-byte buffers for benchmark capture paths. With a long working path both returned success without ten distinct files. I repeated the check using the same executable and shaders in a shorter directory. Both produced all ten images. The original source is preserved.
- **Image review** covered frames at 2, 9, 16, 25, 34, 41, 46, 51, 55 and 59 seconds from each renderer. The gallery keeps two per game. The header comes from the earlier comparison video. Astra's own report also links to five compressed screenshots from its submission.

## Scope of the results

The tests use different pilots and starting conditions. Astra, Fable and Opus report complete simulated flights. Carbon and Neon check mission logic and scoring using prepared states. Their results should not be read as timed, uninterrupted flights.

These checks cover builds, automated tests, launch and rendering. I did not repeat the performance benchmarks or validate every mission objective manually. The project authors' reports contain their own measurements and limitations.

[Astra report](./Astra/RESULTS.md) · [Fable guide](./Fable/README.md) · [Opus report](./Opus/RESULTS.md) · [Carbon report](./Carbon/RESULTS.md) · [Neon report](./Neon/RESULTS.md)
