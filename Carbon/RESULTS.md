# BREAKWATER - Build, Verification, Tuning, and Benchmark Results

## 1. Environment and Toolchain

| Component | Measured Version / Hardware |
| --- | --- |
| **Operating System** | Microsoft Windows 11 Pro x64 (`10.0.26300`, Build `26300`) |
| **CPU** | AMD Ryzen 9 7940HX (`16` physical cores, `32` logical processors) |
| **Primary GPU (Selected)** | NVIDIA GeForce RTX 4060 Laptop GPU (Discrete, Vulkan API `1.4.351`, Driver `616.64` / Win32 `32.0.16.1664`) |
| **Secondary GPU** | AMD Radeon(TM) 610M (Integrated, Vulkan API `1.3.280`) |
| **IDE & Build System** | Visual Studio 2026 Community (`18.13.12514.329`), Platform Toolset `v145`, MSBuild `18.0` |
| **C++ Compiler** | MSVC `cl.exe` `19.52.37032` for x64 (Toolset directory `14.52.37025`), `/std:c++latest /permissive- /utf-8 /W4` |
| **Windows SDK** | `10.0.28000.0` |
| **Vulkan SDK & Shader Compiler** | LunarG Vulkan SDK `1.4.350.0` (`glslc.exe` / `shaderc v2026.2`, `--target-env=vulkan1.3`) |
| **Deterministic World & AI Seed** | `19440817` |

---

## 2. Build, Execution, and Lifecycle Verification

- **Clean Release Build (`build.bat Release`):** Succeeded (`exit code 0`), compiling all 15 GLSL shaders to `bin\x64\Release\shaders\*.spv` and building `BreakwaterCore.lib`, `BreakwaterTests.exe`, and `bin\x64\Release\Breakwater.exe` with `0` errors and `0` warnings at `/W4`.
- **Clean Debug Build (`build.bat Debug`):** Succeeded (`exit code 0`), compiling all 15 shaders to `bin\x64\Debug\shaders\*.spv` and building all three x64 targets with `0` errors and `0` warnings.
- **Vulkan Validation Layers (`VK_LAYER_KHRONOS_validation`):** Enabled automatically in `Debug` builds (`bin\x64\Debug\Breakwater.exe`). Verified across startup, dynamic cubemap prefiltering, cascaded shadow passes, volumetric cloud passes, swapchain resize, minimize/restore, mission restart, and shutdown with **`0` validation errors**.
- **Executable-Relative Asset Resolution:** Verified launching `bin\x64\Release\Breakwater.exe` with working directory set to `C:\Windows` (`exit code 0`); shaders and `best_score.txt` resolve relative to `GetModuleFileNameW` rather than the caller's working directory.
- **Window Lifecycle & Interactive State Checks:** Exercised mission start (`Enter`), camera toggle (`C` chase <-> upper cowling), rear view (`V`), pause/resume (`Esc`), window minimize (`SW_MINIMIZE`), restore (`SW_RESTORE`), live client resize (`1920x1080` -> `1280x720` -> `1600x900`), mission restart, and clean exit (`exit code 0`).
- **Portrait Resolution (`1080x1920`):** Verified native vertical rendering via `run.bat --width 1080 --height 1920` (and `F2` clean HUD mode), using borderless exact-pixel sizing when vertical height exceeds a `1080p` landscape monitor so Windows does not clamp the client height.

---

## 3. Aircraft Physics Tuning Measurements (`tests.bat`)

All measurements below were executed directly on the game's fixed-step (`1/120 s`) 6-DOF rigid-body flight and wheel-suspension physics (`StepAircraftPhysics`) at sea level with the specified `3 m/s` wind from the north and `TAKEOFF` mass `3,400 kg`, wing area `22.0 m^2`, and `1,250 kW` maximum power:

| Kestrel K-1 Measurement | Specification Target | Measured Value | Status |
| --- | --- | --- | --- |
| Full-throttle ground roll (`TAKEOFF` flaps, `3 m/s` north wind) | `350-650 m` | **`433.1 m`** | PASS |
| Recommended rotation / liftoff airspeed | `155-175 km/h` IAS | **`164.6 km/h` IAS** | PASS |
| Clean, wings-level `1 g` stall speed | `135-155 km/h` IAS | **`148.3 km/h` IAS** | PASS |
| `1 g` stall speed with `LANDING` flaps | `110-130 km/h` IAS | **`116.6 km/h` IAS** | PASS |
| Maximum level speed, clean configuration | `510-570 km/h` TAS | **`522.3 km/h` TAS** | PASS |
| Sustained climb rate at `~280 km/h` near sea level | `14-20 m/s` | **`17.33 m/s`** (at `282.9 km/h`) | PASS |
| Full aileron roll rate at `350 km/h` | `90-130 deg/s` | **`118.7 deg/s`** | PASS |

Additional opponent flight measurements from `tests.bat`:
- **Viper V-3:** Full aileron roll rate at `350 km/h` = **`146.3 deg/s`** (faster than Kestrel's `118.7 deg/s`), slightly lower top speed.
- **Manta M-2:** Twin-engine level cruise speed = **`349.7 km/h` TAS** (`~350-360 km/h` target); single-engine failure verified to induce real asymmetric yaw while remaining flyable without instant destruction.

---

## 4. Automated Headless Test Suite (`tests.bat`)

`tests.bat` runs `BreakwaterTests.exe` without creating a window or Vulkan instance, linking directly against `BreakwaterCore.lib`.

- **Result:** **`43 / 43` checks passed (`0` failed), exit code `0`.**
- **Covered Categories:**
  1. **Coordinates, Quaternions & Projection (`4/4`):** Right-handed `(east, alt, -north)` transforms, clockwise aviation headings (`000` N, `090` E), quaternion unit-norm preservation across 5,000 integrations, Reversed-Z Vulkan `[0, 1]` depth mapping.
  2. **Fixed Geography & 3D Cloud Field (`6/6`):** Runway `36/18` level at `18.0 m` over `1,600 m x 44 m`, north shore crossing at `north 1,150 m`, East Head summit at `62.0 m`, sheltered Harbor water basin at `(-1500, 2600)`, North Island eastern ridge peak at `428.0 m`, clear cloud opening above runway and dense cloud bank west of the channel.
  3. **Flight Physics, Ground Handling & Tuning (`12/12`):** Stable idle with brakes (`0.011 m` drift), weight-on-wheels gear retraction lock, all 7 Kestrel tuning targets, stall nose-drop and recovery, Viper/Manta comparative performance, and engine-out mechanical energy bleed (zero unphysical energy gain, zero NaNs/infinities).
  4. **Frame-Rate Independence, Pause & Long Frame (`3/3`):** Tick-scheduled input replay at simulated `30`, `60`, and `144` FPS produced **`0.000000 m`** position difference and **`0.000000 m/s`** speed difference; pause freezes physics/timers; bounded accumulator (`12` max substeps) safely reports dropped steps on a `0.35 s` stall frame.
  5. **Weapons, Component Hitboxes, Damage & Occlusion (`6/6`):** `12 rps x 4` gun cadence and `1,600` ammo cap, single rocket per press with `0.35 s` interval and outer-to-inner alternating rails, high-speed swept hit detaching a moving wing without duplicate full fuselage hit, clean miss through empty quadrant between wingtip and tail, terrain ridge line-of-sight/blast occlusion, and Manta single-engine failure asymmetry.
  6. **Mission Sequence, Cloud LOS, Boundaries & Scoring (`10/10`):** `READY` initial state, `Enter` brake release, `north 1,000 m` airborne Wave 1 trigger (`2` Vipers), `Tab` target cycling, 3D cloud visibility loss and clear-air reacquisition, Wave 2 (`Manta + Escort`) `>= 2 km` spawn shift when player is nearby (`2,073 m` / `2,426 m`), Phase 4 `ReturnToBase`, `20 s` patrol boundary countdown and return cancellation, off-runway landing rejection, precision runway stop awarding maximum **`6,500` points** and persisting `best_score.txt`, and boundary timeout + `Enter` retry.
  7. **Procedural Assets & Custom Font (`2/2`):** Aircraft dimensions (`Kestrel 11.41 m x 9.22 m`, `Manta 18.61 m`), `2048x2048` PBR texture atlas, `95,820`-triangle archipelago terrain mesh, and custom English vector font measurement.

---

## 5. Standardized 60-Second Graphics Benchmark (`run.bat --benchmark`)

Executed at **`1920x1080`** in `Release` on the **NVIDIA GeForce RTX 4060 Laptop GPU** using default **`High`** quality (`2048x2048 x 3` stabilized shadow cascades, half-res `36`-step 3D volumetric clouds with temporal reprojection, live dynamic `128x128 x 6` roughness-prefiltered environment cubemap, multi-scale ocean, bloom, ACES tone mapping, and FXAA), following a separate `3.2 s` warm-up excluded from timing:

| Metric | Measured Result |
| --- | --- |
| **Resolution** | `1920 x 1080` |
| **Presentation Mode** | `VK_PRESENT_MODE_IMMEDIATE_KHR` (Uncapped) |
| **Quality Preset** | `High` (Default) |
| **Elapsed Real Wall-Clock Time** | `60.000 s` |
| **Total Timed Frames** | `23,885` |
| **Mean FPS** | **`398.08 FPS`** |
| **Mean Frame Time** | **`2.512 ms`** |
| **Median Frame Time** | **`2.339 ms`** |
| **99th Percentile Frame Time** | **`6.037 ms`** (`165.6 FPS` 1% low) |
| **Per-Frame Log** | `bin\x64\Release\benchmark_frames.csv` |
| **Summary Report** | `bin\x64\Release\benchmark_summary.txt` |

---

## 6. Visual Inspection and Full-Mission Gameplay Verification

- **Benchmark Frame Captures (`run.bat --captures`):** Saved full-resolution `1920x1080` frames at `2, 9, 16, 25, 34, 41, 46, 51, 55, 59 s` in `bin\x64\Release\captures\`.
- **Full-Mission Live Gameplay Replay (`--record-input` / `--replay-input`):** Flew the entire **Harbor Patrol** mission from `READY` on Runway `36` using recorded digital keyboard inputs only (`PlayerInputState` booleans by physics tick, zero scripted poses or predetermined hits): took off, retracted gear and flaps, destroyed both Wave 1 Vipers, toggled cowling camera, intercepted and destroyed the Wave 2 Manta M-2 and Escort Viper (`4 / 4` hostiles destroyed), lowered gear and `LANDING` flaps, touched down on Runway `18`, and braked to a full stop (`MISSION COMPLETE`, `6,000 / 6,500` points). Inspected live rendered frames across all 8 milestones plus `1080x1920` vertical portrait `F2` clean-HUD frames.
- **Defects Found and Fixed During Visual Inspection:**
  1. *Front-face winding with Vulkan Y-flip projection:* Corrected pipeline front-face state to `VK_FRONT_FACE_COUNTER_CLOCKWISE` so outward right-handed triangles render properly under `proj[1][1] = -f`.
  2. *Tailwheel steering sign on runway roll:* Corrected ground steering torque sign for the rear-mounted tailwheel (`z = +4.45 m`) so `Q / E` rudder commands track straight down Runway `36/18`.
  3. *Runway `36` threshold numbers & tire streaks:* Positioned `"36"` ahead of the `(0, -690)` starting position with dark touchdown tire streaks leading directly across the numbers in the opening frame.
  4. *Harbor hillside transition & ocean whitecaps:* Widened harbor quay terrain blend to eliminate a steep cliff cut behind the warehouses and replaced single-octave grid whitecaps with rotated 2-octave FBM modulated by wave crests.
  5. *Cowling camera framing (`34 s` & live gameplay):* Synchronized `prevPosition` in benchmark updates and positioned `cowlEyeLocal` at `(0, 0.88, -0.92)` ahead of the windscreen so the riveted navy upper cowling, yellow nose ring, and translucent propeller disk frame cleanly below the unobstructed 300 m gunsight.
  6. *Font ampersand glyph:* Added vector strokes for `'&'` in `FontAtlas.cpp`.

---

## 7. Simplifications, Unverified Items, and Known Limitations

- **Interactive Play Verification Method:** End-to-end mission flying in this automated build environment was verified via digital keyboard input replay (`--replay-input`) driving the live 6-DOF flight model, AI, ballistics, and Vulkan renderer, alongside the 43 headless tests and window lifecycle runs, rather than a live human operator sitting at a physical keyboard.
- **Cockpit View:** Consistent with Section 5 ("No detailed first-person cockpit is required") and Section 6, `C` toggles between the third-person chase camera and the forward upper-cowling camera; the cockpit seat, harness, stick, instrument coaming, and pilot silhouette are modeled in 3D inside the transparent bubble/framed canopies.
- **Audio:** Sound effects and music are omitted as specified in Section 1.

---

## 8. Specification Compliance Checklist

- [x] **English Exclusively:** 100% English UI, HUD, code, shaders, scripts, custom numeric error descriptions, tests, and documentation; zero Cyrillic or localized tool output.
- [x] **Toolchain & Zero External Libraries:** Visual Studio 2026 (`v145`), `/std:c++latest /permissive- /utf-8 /W4`, MSBuild Debug & Release x64, official Vulkan 1.3 C API, custom math/noise/meshes/textures/font, seed `19440817`.
- [x] **Fixed Archipelago Geography & Lighting:** Runway `36/18` (`1,600 m x 44 m` at `18 m`), player start `(0, -690, 18)`, north shore `1,150 m`, hangars/tower/windsock, East Head lighthouse `(1150, 1450, 62)`, Harbor `(-1500, 2600)` with intact cargo ship, North Island `(350, 6300)` with `420 m` eastern ridge, `12 km` patrol radius & `4,000 m` ceiling with `20 s` return countdown, sun `az 285 / el 22 deg`, `3 m/s` north wind.
- [x] **Three Distinct Articulated Aircraft:** `Kestrel K-1` (`07`, compass star), `Viper V-3` (clipped wings, orange diamond), and twin-engine `Manta M-2` (twin fins, independent props), with LODs, hinged surfaces, sequenced 3 s landing gear, removable underwing rockets, RPM-blended prop disks, and exposed spar/rib wing & tail stumps.
- [x] **Camera & Scan-Code Controls:** Critically damped `15 m / 4 m` chase camera (`45%` roll follow, quaternion loop continuity, portrait adaptation), upper-cowling camera (`C`), rear look (`V`), physical scan-code input across all specified keys.
- [x] **6-DOF Flight Physics & Kestrel Targets:** Fixed `1/120 s` step, separate left-wing/right-wing/tail/fuselage forces, stalls & recovery, 3-wheel suspension, all 7 Kestrel sea-level targets verified within specification bounds.
- [x] **4-Phase Harbor Patrol Mission & 9-State AI:** `READY` -> Takeoff prompts -> Wave 1 (`2` Vipers at `north 1,000 m`) -> Wave 2 (`Manta + Escort` with `2 km` spawn shift) -> `ReturnToBase` runway stop (`< 25 km/h` for `3 s`), `6,500` max score & local best-score persistence.
- [x] **Weapons, Component Damage & Staged Destruction:** 4 guns (`1,600` rounds, `820 m/s`, `300 m` convergence, 1-in-5 tracer), 8 rockets (`0.35 s` alternating outer-inward, `14 m` terrain-occluded blast), local OBB hitboxes, persistent local decals transferred to detached debris, staged flash-lit explosions, water plumes/foam rings, and land dust/scorch marks.
- [x] **Vulkan 1.3 Renderer, 3D Clouds & Post-Processing:** Reversed-Z floating-point depth, PBR GGX, 3-cascade stabilized PCF shadows + wheel contact shadows, incremental roughness-prefiltered dynamic environment cubemap, multi-scale ocean, raymarched 3D volumetric cumulus clouds affecting both visuals and AI LOS, bloom, eye adaptation, sun flare occlusion, ACES tonemapping, FXAA, custom vector HUD, `F2` clean mode, `F3` diagnostics, `F4` quality presets.
- [x] **Required Scripts & Modes:** `build.bat Release`, `build.bat Debug`, `run.bat`, `tests.bat`, `run.bat --benchmark`, `run.bat --captures`, `--width`/`--height` (including `1080x1920`), `--record-input`/`--replay-input`, `README.md`, and `RESULTS.md`.
