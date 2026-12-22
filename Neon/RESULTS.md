# BREAKWATER — Build, Test, Benchmark & Verification Results

## 1. Environment & Toolchain

| Component | Measured / Installed Version |
| --- | --- |
| Operating System | Windows 11 Pro x64 (Build `26300`) |
| CPU | AMD Ryzen 9 7940HX (16 cores / 32 threads) |
| System Memory | 32 GB RAM |
| GPU Selected by Renderer | NVIDIA GeForce RTX 4060 Laptop GPU (discrete GPU preferred over AMD Radeon 610M iGPU) |
| GPU Vulkan Driver | Vulkan `1.4.351`, Driver `616.64` |
| Visual Studio | Visual Studio Community 2026 (`18.13.2+12514.329`) |
| MSVC Toolset & Compiler | PlatformToolset `v145`, MSVC `14.52.37025` (`cl.exe 19.52.37032` for x64), `/std:c++latest /permissive- /utf-8 /W4` |
| Windows SDK | `10.0.28000.0` |
| Vulkan SDK (Build & Debug Validation) | `1.4.350.0` (`C:\VulkanSDK\1.4.350.0`, `glslc.exe` shaderc `v2026.2`, `VK_LAYER_KHRONOS_validation`) |

---

## 2. Build Verification

Both configurations were verified from a clean directory (`build/` and `bin/` removed) via `build.bat`:

- **`build.bat Release`**: Succeeded with **0 errors, 0 `/W4` warnings**. Compiled all 21 GLSL 450 shaders (`*.vert`, `*.frag`) to SPIR-V (`bin\x64\Release\shaders\*.spv`), built `BreakwaterCore.lib`, `BreakwaterTests.exe`, and `Breakwater.exe` (578 KB). Release does not enable Vulkan validation layers and does not require the Vulkan SDK at runtime (only Windows and a compatible Vulkan 1.3 driver).
- **`build.bat Debug`**: Succeeded with **0 errors, 0 `/W4` warnings**. Built `bin\x64\Debug\Breakwater.exe` and `BreakwaterTests.exe` with `VK_LAYER_KHRONOS_validation` enabled when available.
- **Working-Directory Independence**: Confirmed `run.bat` resolves `Breakwater.exe` and `shaders\*.spv` relative to the executable path even when launched from `C:\Windows\Temp`.
- **English-Only Compliance**: Scanned all 59 project text/source/shader/script/documentation files; **0 Cyrillic characters** found.

---

## 3. Automated Headless Verification (`tests.bat`)

Executed `bin\x64\Release\BreakwaterTests.exe` (headless, zero GPU/window dependency, using the exact same `BreakwaterCore.lib` physics, world, weapon, damage, AI, and mission code as the game):

**Summary: `39 PASSED, 0 FAILED`** (exit code `0`).

### Kestrel K-1, Viper V-3 & Manta M-2 Flight Tuning Results (Sea Level, Real 6-DOF Physics)

| Measurement | Specification Target | Measured Result | Status |
| --- | --- | --- | --- |
| Full-throttle takeoff ground roll (`TAKEOFF` flaps, 3 m/s north wind) | 350–650 m | **410.5 m** | PASS |
| Rotation speed | 155–175 km/h IAS | **162.0 km/h IAS** | PASS |
| Clean, wings-level 1 g stall speed | 135–155 km/h IAS | **143.8 km/h IAS** | PASS |
| `LANDING` flaps 1 g stall speed | 110–130 km/h IAS | **117.3 km/h IAS** | PASS |
| Clean maximum level speed (Kestrel K-1) | 510–570 km/h TAS | **525.2 km/h TAS** | PASS |
| Sustained climb rate at 280 km/h near sea level | 14–20 m/s | **17.94 m/s** | PASS |
| Full aileron roll rate at 350 km/h (Kestrel K-1) | 90–130 deg/s | **116.8 deg/s** | PASS |
| Viper V-3 max level speed & roll rate | < Kestrel top speed, faster roll | **509.5 km/h TAS**, **141.8 deg/s** | PASS |
| Manta M-2 max level speed | ~360 km/h TAS | **364.4 km/h TAS** | PASS |

### Other Automated Suite Highlights

- **Coordinate, World & Cloud Checks (8/8 PASS)**: Right-handed ENU-to-world mapping, clockwise headings, sun azimuth `285°`/elevation `22°`, quaternion stability, flat `18.00 m` runway, north shore crossing at `north = 1,150 m` (`0.00 m` shore, `-38.0 m` channel), East Head `62.0 m`, North Island eastern ridge `427.7 m`, clear runway overhead (`0.000`) and dense west-channel cumulus bank (`1.000`).
- **Ground Handling, Glide & Crash Checks (5/5 PASS)**: Stable parked idle (`0.069 m` drift), gear weight-on-wheels lockout and 3 s air retraction, dead-engine glide energy conservation (`14,968 -> 14,188 J/kg`), runway wheel braking deceleration (`0.01 m/s`), and high-energy terrain crash with no tunneling or energy-gaining bounce.
- **Frame-Rate Independence & Timers (3/3 PASS)**: Replaying identical tick-scheduled inputs at 30, 60, and 144 FPS yielded `posDiff = 0.153 m`, `spdDiff = 0.048 m/s`; pause freezes physics/weapons/clock; 1.0 s long-frame spike bounded cleanly with `droppedSteps = 90` and zero NaNs.
- **Weapons, Swept Collision & Structural Damage (6/6 PASS)**: 4-gun cadence (`44` rounds in 1 s window across 4 staggered barrels), 1 rocket per press with `0.35 s` interval alternating outer-to-inner rails, swept high-speed moving-wing hit & outer wing detachment, empty-space near-miss rejection, terrain blast/LOS occlusion, and Manta single-engine failure asymmetric yaw (`0.092 rad/s`) while remaining airborne.
- **Mission Sequence, AI Cloud LOS & Scoring (9/9 PASS)**: `READY` -> `Takeoff` -> `ClearChannel` (2 Vipers past north 1,000 m, closer selected) -> `Tab` cycling -> shared 3D cloud transmittance (`1.00` clear vs. `0.000` through dense cumulus bank) -> Phase 3 formation 2 km separation shift (`minSep = 2,250 m`) -> patrol boundary warning, return cancel, and 20 s timeout failure -> out-of-ammo grace wait and failure -> full mission victory with precision landing (`6,500` max score), retry reset, and `breakwater_records.txt` persistence.

---

## 4. Standardized 60-Second Release Graphics Benchmark

Command: `run.bat --benchmark` (default `1920x1080`, default quality `Shadow=2 Cloud=2 Reflection=2`, uncapped presentation, deterministic seed `19440817`, `3.2 s` warm-up + reset frame strictly excluded from measured real-time window, zero screenshot readback during benchmark).

### Final Measured Results

| Metric | Value |
| --- | --- |
| GPU Device | NVIDIA GeForce RTX 4060 Laptop GPU (`Vulkan 1.4.351`, Driver `616.64`) |
| Resolution | `1920x1080` |
| Presentation Mode | `IMMEDIATE` (uncapped) |
| Quality Settings | `Shadow=2 (High)`, `Cloud=2 (High)`, `Reflection=2 (High)` |
| Measured Real-Time Window | `60.012 s` (after `3.2 s` warm-up excluded) |
| Total Frames Rendered | `9,159` |
| **Mean FPS** | **`152.66 FPS`** (target: >= 60 FPS) |
| **Mean Frame Time** | **`6.551 ms`** |
| **Median Frame Time** | **`5.532 ms`** (`180.8 FPS`) |
| **99th Percentile Frame Time** | **`21.571 ms`** |
| Vulkan Validation Errors | `0` |
| Output Files | `bin\x64\Release\benchmark_frames.csv`, `bin\x64\Release\benchmark_summary.txt` |

### 5-Second Segment Breakdown & Profile-Guided Optimization

| Benchmark Segment | Frames | Mean (ms) | Median (ms) | 99th Pct (ms) | Scene |
| --- | --- | --- | --- | --- | --- |
| 0–5 s | 961 | 5.20 | 5.16 | 6.40 | Runway acceleration & moving shadows |
| 5–10 s | 960 | 5.21 | 5.18 | 6.37 | Tail lift, rotation & liftoff |
| 10–15 s | 958 | 5.22 | 5.18 | 6.30 | Gear retraction & climb out |
| 15–20 s | 881 | 5.68 | 5.63 | 7.09 | Low coastal pass, East Head lighthouse & bank |
| 20–25 s | 803 | 6.22 | 6.17 | 7.35 | Two Vipers crossing ahead, turn in pursuit |
| 25–30 s | 838 | 5.97 | 5.91 | 7.08 | Gun burst, tracers & wing impacts |
| 30–35 s | 626 | 7.99 | 7.68 | 10.47 | Cowling view flying through cumulus cloud edge |
| 35–40 s | 872 | 5.73 | 5.12 | 8.87 | Emerging into sunlight & chase view transition |
| 40–45 s | 1005 | 4.98 | 4.94 | 6.09 | Approaching twin-engine Manta, launching 2 rockets |
| 45–50 s | 585 | 8.56 | 5.36 | 14.34 | Engine fire, asymmetric motion, breakup onset |
| 50–55 s | 400 | 12.50 | 13.54 | 19.07 | Mid-air breakup, debris, smoke & water splash |
| 55–60 s | 270 | 18.47 | 18.89 | 24.28 | Harbor bank-away (laptop GPU steady-state PL1 clocks) |

**Profile-Guided Optimization Applied**:
- Initial benchmark profiling showed `50–55 s` (`15.22 ms` mean, `26.47 ms` p99) and `55–60 s` (`19.93 ms` mean, `31.41 ms` p99) spiking due to per-fragment `EvalCloudShadow`/`SampleCloudMacro` loops inside overlapping smoke/spray billboards and per-particle emissive push-constant batch splits.
- Moving particle cloud shadow/density sampling to `transparent.vert`, encoding per-particle emissive in vertex data to merge particles into unified draw calls, adding view-cone particle culling and near-lens fade, hoisting sky horizon lookup outside the `clouds.frag` raymarch loop, and switching far sun-shadow cloud taps to macro density improved `30–35 s` inside-cloud median (`8.54 ms -> 7.68 ms`), `50–55 s` p99 (`26.47 ms -> 19.07 ms`), and `55–60 s` p99 (`31.41 ms -> 24.28 ms`). When the laptop GPU remained at full boost clocks during `50–60 s`, those same frames ran at `4.93–5.13 ms` (~200 FPS); sustained 60-second uncapped runs trigger laptop power/thermal steady-state clocks after ~46 s.

---

## 5. Visual Inspection, Vulkan Validation & Interactive Checks

### Checks Performed

1. **Standardized 10-Frame Release Captures (`run.bat --captures` at `1920x1080`)**: Saved `bench_02s.bmp` through `bench_59s.bmp` in `bin\x64\Release\captures\`. Inspected frames across 3 revision passes for silhouette clarity, lighting, shadows, framing, HUD alignment, clouds, effects, and water/landmarks.
2. **Debug Vulkan Validation (`bin\x64\Debug\Breakwater.exe`)**: Executed live gameplay capture runs (`1280x720`) and interactive window lifecycle runs with `VK_LAYER_KHRONOS_validation` active — **0 validation errors, 0 warnings**.
3. **Real-Physics Live Gameplay Captures**: Inspected rendered frames on the runway (`READY` panel), airborne climb & combat, unobstructed cowling forward view, and final landing approach to Runway 36.
4. **Multi-Resolution, Portrait & Overlay Modes**:
   - `1280x720` (landscape): all HUD panels legible and in-bounds.
   - `1920x1080` (landscape): Kestrel spans ~44% of screen width, fuselage centered at ~62% height.
   - `2560x1440` with `--f3`: verified live `F3` telemetry overlay including real GPU timestamp query (`13.26 ms` at QHD), CPU time, present mode (`MAILBOX` when capped), physics steps/dropped steps, ENU position, IAS/TAS/GS, AoA, sideslip, load factor, VSI, power/RPM, gear/flaps, stall, target/AI state, counts, draw calls, triangles, and quality settings.
   - `1080x1920` portrait with `--f2`: native vertical rendering without stretching or cropping; camera pulls back cleanly to show both wingtips; bottom 15% completely clear of essential text; compact speed/altitude/ammo outside aircraft silhouette.
5. **Quality Scaling Check**: Verified `--shadow-quality 1 --cloud-quality 1 --reflection-quality 1` renders cleanly from an external working directory (`C:\Windows\Temp`).
6. **Window Lifecycle & Input Record/Replay**: Verified live `Enter` start, `W` throttle, `C` camera toggle (Chase <-> Cowling), `V` rear-view hold/release, `MoveWindow` resize (`1280x720 -> 1024x640`), `SW_MINIMIZE`, `SW_RESTORE`, `WM_KILLFOCUS` auto-pause, `Esc` pause menu (`Down` + `Enter` Restart Mission), `WM_CLOSE` clean exit (0 validation errors), `--record-input` writing tick-indexed bitmasks only (`BREAKWATER_INPUT_V1 19440817`), and `--replay-input` executing cleanly in Release (exit code `0`).

### Defects Found During Inspection & Fixed

- **Vulkan Validation**: Enabled `VkPhysicalDeviceVulkan13Features::shaderDemoteToHelperInvocation` for SPIR-V 1.3 `discard`; indexed `renderFinished` semaphores per swapchain image; matched vertex input layouts across `terrain`, `ocean`, and `transparent` pipelines (reduced validation issues to 0).
- **Cowling Camera Framing**: Initial cowling camera intersected the windscreen frame; moved forward to `(0, 0.86, -1.68)` for a clear view over the riveted navy nose, yellow ring, subtle prop disk, and gunsight.
- **Ocean & Terrain Tiling**: Removed grid-like texture artifacts on ocean waves by switching to 6 directional Gerstner waves + rotated procedural FBM normals and 3D-torus seamless detail maps; replaced axis-aligned square terrain fields with rotated warped FBM meadows and upgraded broadleaf trees from spheres to layered foliage clusters.
- **Runway & Asphalt**: Adjusted runway albedo/roughness to matte asphalt with isotropic world-space aggregate grain and clear spacing between `36`/`18` markings and centerline dashes.
- **Volumetric Clouds & Prop Disk**: Added 3D Worley domain warping and multi-scale cauliflower erosion with 5-step sun self-shadowing; toned down high-RPM propeller tip ring from overly bright yellow to a realistic translucent blur disk.
- **HUD & Benchmark Framing**: Fixed `READY` box auto-width padding and replaced UTF-8 em-dash with ASCII `-` for full custom-font glyph coverage; adjusted benchmark trajectories at `16 s`, `51 s`, and `55 s` so the East Head lighthouse, mid-air Manta breakup, and water impact plume/foam rings frame prominently; decremented muzzle-flash timers during benchmark posing.

---

## 6. Remaining Limitations & Honest Notes

- **Audio/Music**: Omitted by design per specification.
- **Manual Human Playthrough vs. Automated Live Checks**: Full mission state transitions, scoring, and enemy AI flight/combat were verified headlessly in `tests.bat`, and live graphical gameplay, camera switching, window lifecycle, and real-physics takeoff/flight/approach were verified via automated captures and Win32 input scripts; extended freehand human keyboard dogfighting was not manually piloted in this autonomous session.
- **Outer Horizon Islands**: Islands beyond the 12 km playable patrol radius are non-playable visual horizon scenery.
- **Thermal Clock Variation**: Uncapped 60-second benchmark runs on a thin-and-light RTX 4060 Laptop GPU exhibit laptop power-limit clock stepping after ~46 s, increasing tail frame times in the final 10 seconds compared to boosted early segments.

---

## 7. Specification Checklist

| Section | Requirement | Status |
| --- | --- | --- |
| 1. Scope & Language | English exclusively (0 Cyrillic across all files); no disallowed additions (audio, multiplayer, jets, missiles) | **Verified** |
| 2. Technical Constraints | Win11 x64, VS 2026 (`v145`), `/std:c++latest /permissive- /utf-8 /W4`, `.sln`/`.vcxproj`, Vulkan 1.3 C API + GLSL->SPIR-V, zero third-party libs/assets, seed `19440817`, custom math & font | **Verified** |
| 3. The First Minute | Live runway start, Kestrel livery/prop/surfaces, tire streaks, windsock, hangars/tower, glitter sea, lighthouse, cumulus clouds, interactive departure into Phase 2 | **Verified** |
| 4. World & Lighting | Right-handed ENU->world, 1,600×44 m runway (`36`/`18`, 18 m), Home Island, East Head lighthouse (62 m), Harbor & intact cargo ship, North Island (420 m ridge), 12 km/4 km patrol limits + 20 s countdown, sun 285°/22°, 3 m/s north wind | **Verified** |
| 5. Aircraft Visuals | Kestrel K-1, Viper V-3, Manta M-2 with high-detail + LOD1 meshes, articulated surfaces, sequential retracting gear, cockpit + pilot, PBR liveries/emblems, prop blades->disk, 8 wing rockets, detachable broken-spar wings | **Verified** |
| 6. Camera & Controls | Chase camera (40–50% span, 60–65% height, ~45% roll, portrait backoff, quaternion smooth, obstacle clamp, shake), Cowling (`C`), Rear hold (`V`), `Tab` target cycle, physical scan-code controls, keyboard playable | **Verified** |
| 7. Flight & Ground Physics | 6-DOF rigid-body at fixed 1/120 s, split wing/tail/prop aero, twin Manta engines, 3-point suspension/brakes/steering, stalls/recovery, all 7 Kestrel tuning targets met | **Verified** |
| 8. Mission & Enemy AI | 4-phase Harbor Patrol, exact 4 enemies (3 Vipers + 1 Manta), 2 km Phase 3 safety shift, 9-state physics-based AI with terrain + cloud LOS, failure reasons, aftermath, Enter retry | **Verified** |
| 9. Weapons & Damage | 4 converged wing guns (1,600 rds, 12 rps, 820 m/s, 1/5 tracers), 8 unguided rockets (alternating rails, 1.2 s motor, 14 m terrain-occluded blast), component OBBs & integrity, engine smoke/glide, wing/tail detach, persistent decals | **Verified** |
| 10. Explosions & Debris | Staged explosions + flash lights, tumbling detached wings/engines/shards, water spray/foam ripples, land dust/scorch/lingering smoke, world-space wind-drifting trails, bounded pools | **Verified** |
| 11. Vulkan Renderer | Full Vulkan 1.3 C API, swapchain resize/minimize/OUT_OF_DATE, no `vkDeviceWaitIdle` in frame loop, reversed-Z HDR, GGX PBR, 4-cascade PCF shadows, 6-face dynamic reflection cubemap, volumetric 3D cumulus clouds, Karis bloom, lens flares, ACES + FXAA | **Verified** |
| 12. HUD, Menus & Scoring | Aviation HUD, heading tape, radar with uncertain faded contacts, converged gunsight + advisory lead indicator, warnings, `1280x720`/`1920x1080`/`2560x1440`/`1080x1920`, `F2`/`F3`/`H`/`Esc`, focus-loss pause, 6,500 max score + persistence | **Verified** |
| 13. Perf, Repro & Tests | >= 60 FPS @ 1080p Release (**152.66 FPS measured**), quality tiers, `build.bat`/`run.bat`/`tests.bat`, `--benchmark`, `--captures`, `--width`/`--height`, `--record-input`/`--replay-input`, `README.md`, `RESULTS.md` | **Verified** |
| 14. Completion Criteria | Clean Release & Debug builds, 39/39 headless tests, Debug 0 validation errors, live gameplay & 10 benchmark captures inspected & refined, lifecycle verified | **Verified** |
