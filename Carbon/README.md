# BREAKWATER — Harbor Patrol

**BREAKWATER** is a standalone, single-player 3D propeller-era air combat game for Windows x64 written from scratch in modern C++ (`/std:c++latest`, `/permissive-`, `/utf-8`, `/W4`), Win32, GLSL/SPIR-V, and the official Vulkan 1.3 C API.

Every mesh, PBR material, normal map, emblem, aircraft number, runway marking, volumetric 3D cloud bank, ocean wave surface, explosion, custom English instrument font, 6-DOF aerodynamic surface, AI pilot, and HUD element is procedurally generated and simulated deterministically from seed **`19440817`** with zero third-party libraries or external asset files.

---

## 1. Requirements

- **Operating System:** Windows 11 x64
- **GPU & Driver:** Vulkan 1.3 compatible graphics processor and Windows driver (discrete GPU automatically preferred on multi-GPU systems)
- **Build Toolchain:**
  - Visual Studio 2026 (`v145` platform toolset, MSBuild, C++ Desktop workload, Windows 10/11 SDK)
  - LunarG Vulkan SDK (`VULKAN_SDK` environment variable or installed under `C:\VulkanSDK\*`, providing `vulkan-1.lib`, official Vulkan headers, and `glslc.exe` or `glslangValidator.exe`)
  - Note: The compiled `Release` build runs on any Windows x64 machine with a Vulkan 1.3 GPU driver without requiring validation layers or an installed Vulkan SDK.

---

## 2. Build, Launch, Test, and Benchmark Commands

All commands work directly from a standard Windows Command Prompt (`cmd.exe`) or PowerShell without requiring a preconfigured developer shell, and support paths containing spaces:

```bat
:: Compile all GLSL shaders to SPIR-V and build Release or Debug x64 binaries
build.bat Release
build.bat Debug

:: Launch the playable Release build (assets resolve relative to Breakwater.exe)
run.bat

:: Run the headless automated physics, tuning, determinism, weapon, AI, and mission test suite
tests.bat

:: Run the standardized 60-second real-time graphics benchmark (writes CSV & summary next to exe)
run.bat --benchmark

:: Render and save full-resolution inspection screenshots (2, 9, 16, 25, 34, 41, 46, 51, 55, 59 s)
run.bat --captures

:: Launch at explicit client dimensions, including real vertical portrait gameplay
run.bat --width 1920 --height 1080
run.bat --width 1080 --height 1920

:: Deterministic player input recording and replay by physics tick (stores digital inputs only)
run.bat --record-input flight_run.inputs
run.bat --replay-input flight_run.inputs
```

Runtime binaries and compiled SPIR-V shaders are placed in `bin\x64\Release\Breakwater.exe` (and `bin\x64\Debug\Breakwater.exe`). Intermediate object files and test executables are kept separate under `build\`.

---

## 3. Controls

Controls read hardware **IBM PC AT Set-1 physical keyboard scan codes** so flight and weapon inputs remain identical across all international keyboard layouts and support simultaneous multi-key input.

| Key | Action |
| --- | --- |
| **Enter** | Begin mission from `READY` panel or retry immediately from results screen |
| **W / S** | Increase / decrease throttle at 35 percentage points per second (retained on release) |
| **Up / Down Arrow** | Pitch nose down / pull nose up |
| **A / D** | Roll (bank) left / right |
| **Q / E** | Yaw rudder (and ground tailwheel steering) left / right |
| **B** | Hold wheel brakes on the ground |
| **G** | Toggle retractable landing gear (locked down while weight is on wheels; 3.0 s transit) |
| **F** | Cycle flaps unambiguously through `TAKEOFF` -> `UP` -> `LANDING` |
| **Space** | Hold to fire four wing-mounted guns (converged at 300 m, 1-in-5 tracer) |
| **R** | Fire one unguided underwing rocket per press (outer-to-inner alternating rails) |
| **Tab** | Cycle tracked target through living hostile aircraft |
| **C** | Toggle between third-person chase camera and forward upper-cowling camera |
| **Hold V** | Look backward behind the tail; release to restore previous forward view |
| **H** | Toggle expanded in-game controls reference panel |
| **F2** | Toggle clean capture HUD mode (keeps speed, altitude, ammo, sight, and urgent warnings; leaves bottom 15% clear) |
| **F3** | Toggle real-time diagnostic telemetry overlay (FPS, CPU/GPU ms, physics, aero, AI, draw calls) |
| **F4** | Cycle graphics quality preset (`HIGH` / `MEDIUM` / `LOW`) while preserving identical physics & AI |
| **Esc** | Pause or resume (`Resume`, `Restart Mission`, `Exit`; navigated with **Up / Down** and **Enter**) |

---

## 4. Flight Procedures

### Takeoff Procedure
1. Review the live runway scene on Runway `36` (`heading 000`) and press **Enter** to release the automatic parking brake and start the mission clock.
2. Hold **W** to advance throttle smoothly to `100%` (`2,700 RPM`). Keep the aircraft tracking down the centerline dashes with light **Q / E** rudder taps if needed; the tail lifts naturally around `95–115 km/h` IAS.
3. At **`155–175 km/h` IAS** (prompted by `DOWN - PULL UP`), gently hold **Down Arrow** to rotate and lift off (`~395–440 m` ground roll).
4. Once airborne in a positive climb (`> 15 m` AGL), press **G** to retract the landing gear (`3.0 s` door and strut sequence).
5. Above **`195 km/h` IAS**, press **F** once to move flaps from `TAKEOFF` to `UP`, then climb north over the channel toward the `CHANNEL` navigation marker at `(0, 3200, 550)`.

### Stall Recovery Procedure
1. Approaching critical angle of attack (`~15.5 deg`, `~148 km/h` IAS clean at `1 g` or higher speeds under high-G turns) triggers airframe buffet, reduced aileron authority, nose drop, and the red **`STALL`** warning.
2. Immediately **release back-pressure and press Up Arrow** to lower the nose and reduce angle of attack below the stall threshold.
3. Advance throttle to **`100%` (`W`)**, level the wings gently with **A / D** once airflow reattaches, and pull out smoothly above `190 km/h` IAS.

### Landing Procedure
1. After all four hostiles are destroyed (`AREA CLEAR - RETURN TO BASE`), align with either **Runway 36 (`HDG 000` from the south)** or **Runway 18 (`HDG 180` from the north)** using the approach guidance marker and radar runway strip.
2. Reduce throttle (**S**) to `25–35%` to slow below `250 km/h` IAS. Press **G** to extend landing gear (verify `GEAR DOWN` in green) and press **F** until `FLAPS LANDING` is selected (`1 g` stall speed drops to `~117 km/h` IAS).
3. Fly final approach at **`145–160 km/h` IAS** aiming for the runway threshold numbers. Over the asphalt, cut throttle to `0%` (**S**) and gently flare (**Down Arrow**) to touch down softly (`<= 2.0 m/s` sink rate and within `5 m` of centerline with no bounce earns the **`+500` Precision Landing Bonus**).
4. Hold **B** to apply anti-nose-over metered wheel brakes until ground speed remains below **`25 km/h` for 3 continuous seconds** on the asphalt runway to trigger **`MISSION COMPLETE`**.

---

## 5. Coordinate System, Math, and Depth Conventions

- **SI Units Internally:** Meters (`m`), kilograms (`kg`), seconds (`s`), Newtons (`N`), Watts (`W`), and radians (`rad`). HUD displays speeds in `km/h`, altitudes in `m` ASL/AGL, and distances in `m` or `km`.
- **Geographic to Right-Handed World Mapping:**
  - World geography positions are specified as `(east, north, altitude)` in meters relative to sea level directly beneath the runway midpoint `(0, 0, 0)`.
  - Mapped to right-handed 3D Cartesian coordinates:
    `(x, y, z) = (east, altitude, -north)`
    (`+X` = East / `090 deg`, `+Y` = Up / Altitude ASL, `-Z` = North / `000 deg`, `+Z` = South / `180 deg`).
  - Aircraft local body coordinates use the identical right-handed basis centered at the Center of Mass: `+X` right wing, `+Y` dorsal up, `-Z` forward nose.
- **Matrix Order & Vulkan Clip Space:**
  - `Mat4` is column-major (`m[col * 4 + row]`), matching GLSL `mat4` layout directly.
  - Vulkan clip space has `X in [-1, 1]` (left-to-right), `Y in [-1, 1]` (top-to-bottom, handled by negating `proj[1][1] = -f`, which preserves standard counter-clockwise `VK_FRONT_FACE_COUNTER_CLOCKWISE` winding for outward 3D triangles), and depth `Z in [0, 1]`.
- **Reversed-Z Floating-Point Depth:**
  - Main scene and cubemap passes use **`VK_FORMAT_D32_SFLOAT`** with **Reversed-Z** (`zNear = 0.25 m -> 1.0`, `zFar = 65,000 m -> 0.0`, `VK_COMPARE_OP_GREATER_OR_EQUAL`, clear value `0.0f`), eliminating Z-fighting across runway markings, close cowling views, and distant 30 km island silhouettes.

---

## 6. Project Structure

- `Breakwater.sln` — Visual Studio 2026 solution (`Debug|x64` and `Release|x64`)
- `BreakwaterCore.vcxproj` — Headless static library shared identically by the game and automated tests:
  - `src/core/Math.h/.cpp` — Vectors, matrices, quaternions, Reversed-Z projections, frustum, OBB/segment intersections, critically damped springs
  - `src/core/Random.h`, `src/core/Noise.h/.cpp` — Deterministic PCG32 RNG & 2D/3D gradient, value, Worley, FBM, and ridged noise (`seed 19440817`)
  - `src/core/World.h/.cpp` — Archipelago terrain, bathymetry, Runway 36/18, East Head lighthouse, Breakwater Harbor, North Island 420 m ridge, scenery colliders, and 3D volumetric cloud field
  - `src/core/FlightModel.h/.cpp` — Fixed `1/120 s` 6-DOF rigid-body flight dynamics, separate left-wing/right-wing/tail/fuselage forces, engine/propeller thrust & slipstream, damage asymmetry, and 3-wheel taildragger suspension
  - `src/core/Combat.h/.cpp` — Ballistic wing guns (300 m convergence), unguided rockets, swept component hit detection, persistent local decals, structural detachment, staged explosions, and bounded debris/particle pools
  - `src/core/AI.h/.cpp` — Reproducible 9-state tactical fighter & twin-engine strike AI with cloud/terrain LOS checks and friendly-fire avoidance
  - `src/core/Camera.h/.cpp` — Critically damped 45%-bank chase camera, cowling camera, rear view, portrait adaptation, and terrain clearance
  - `src/core/GameSim.h/.cpp` — 4-phase Harbor Patrol mission script, scoring, local best-score persistence, and tick-exact input recording/replay
  - `src/core/BenchmarkScript.h/.cpp` — Isolated 60-second standardized graphics benchmark choreography
  - `src/assets/` — Procedural lofted/airfoil aircraft (`Kestrel K-1`, `Viper V-3`, `Manta M-2`), 16 architectural/maritime landmarks, `2048x2048` PBR texture generator, vector `FontAtlas`, and BMP/PNG writers
- `Breakwater.vcxproj` — Win32 + Vulkan 1.3 application (`src/render/VulkanContext.*`, `Renderer.*`, `HudRenderer.*`, `src/app/Win32App.*`, `main.cpp`)
- `BreakwaterTests.vcxproj` — Headless automated verification & aerodynamic measurement suite (`tests/TestMain.cpp`)
- `shaders/` — 15 GLSL 4.50 shaders compiled to Vulkan 1.3 SPIR-V (`shadow`, `sky`, `pbr`, `ocean`, `clouds`, `cloud_composite`, `particle`, `bloom`, `tonemap`, `ui`)

---

## 7. Flight Parameters, AI, Graphics, and Performance Settings

- **Aircraft Roster:**
  - **Kestrel K-1 (Player Fighter):** `3,400 kg`, `11.4 m` span, `9.2 m` length, `22.0 m^2` wing area, `1,250 kW` single tractor engine, 4 wing guns (`1,600` rounds), 8 underwing rockets.
  - **Viper V-3 (Enemy Fighter):** `3,080 kg`, `10.6 m` clipped-wing span, `8.8 m` length, `1,130 kW`, faster roll rate, 2 wing guns (`700` rounds).
  - **Manta M-2 (Enemy Strike Aircraft):** `7,400 kg`, `18.6 m` span, `13.8 m` length, twin wing-mounted engines (`2 x 680 kW`), `~350–360 km/h` level speed, capable of asymmetric single-engine flight.
- **Enemy AI:** Explicit `PATROL`, `APPROACH`, `ATTACK`, `BREAK`, `EVADE`, `EXTEND`, `REGROUP`, `TERRAIN AVOID`, and `DISABLED` states using the identical `StepAircraftPhysics` integrator, aerodynamic stall limits, finite ammunition, and 3D cloud transmittance visibility field as the player.
- **Graphics & Quality Presets (`F4`):**
  - `HIGH` (Default): `2048x2048 x 3` stabilized PCF shadow cascades, `36`-step half-res 3D volumetric cloud raymarching with temporal reprojection & bilateral depth upsampling, live incremental dynamic `128x128 x 6` roughness-prefiltered cubemap reflections.
  - `MEDIUM`: `1536x1536 x 3` shadow cascades, `28`-step volumetric clouds, dynamic cubemap updates.
  - `LOW`: `1024x1024 x 3` shadow cascades, `20`-step volumetric clouds, static initialized archipelago cubemap reflections.
  - Gameplay, physics (`120 Hz`), AI decisions, and hit detection are 100% identical across all quality presets.

---

## 8. Known Limitations

- Audio and music are intentionally omitted in accordance with the project specification.
- First-person cockpit interior instrumentation is modeled as a visible 3D exterior/canopy pilot & instrument tub; forward close-up aiming uses the specified upper-cowling camera (`C`).
