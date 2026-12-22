# BREAKWATER — Harbor Patrol

**BREAKWATER** is a single-player 3D propeller-era air combat game for Windows 11 x64 built from scratch in C++ (`/std:c++latest`) and Vulkan 1.3 with GLSL 450 shaders and zero third-party libraries, engines, or external assets.

## Mission Overview — Harbor Patrol

Set in a fictional late-afternoon coastal archipelago evoking early 1940s aviation, you pilot the **Kestrel K-1** fighter from Home Airfield through four continuous mission phases:

1. **Take Off** — Release brakes from Runway 36, accelerate down the coastal strip, rotate, retract landing gear and flaps, and climb toward the channel patrol waypoint.
2. **Clear the Channel** — Intercept two inbound **Viper V-3** fighters crossing the channel from the north.
3. **Intercept the Formation** — Destroy a twin-engine **Manta M-2** strike aircraft and its escorting **Viper V-3** approaching the sheltered harbor.
4. **Return and Land** — Follow the approach guidance back to Home Airfield, lower gear and landing flaps, touch down on the runway, and come to a safe stop (< 25 km/h for 3 continuous seconds).

## Requirements

- **OS:** Windows 11 x64
- **GPU:** Vulkan 1.3 compatible graphics card and driver (Release runs without the Vulkan SDK or validation layers installed)
- **Build Tools (to compile from source):** Visual Studio 2026 (`v145` MSVC toolset), Windows 10/11 SDK, and Vulkan SDK (for `glslc.exe` and Vulkan headers/loader)

## Build, Test and Launch Commands

Run all commands from a standard Windows Command Prompt in the repository root (paths with spaces are supported; no developer command prompt required):

```bat
build.bat Release
build.bat Debug
tests.bat
run.bat
```

### Command-Line Options (`run.bat`)

| Option | Description |
| --- | --- |
| `--width <W> --height <H>` | Explicit client viewport dimensions (supports `1280x720`, `1920x1080`, `2560x1440`, and vertical portrait `1080x1920`) |
| `--benchmark` | Runs the standardized 60-second real-time graphics benchmark (after a >3 s warm-up) with uncapped presentation where supported, outputting `benchmark_frames.csv` and `benchmark_summary.txt` |
| `--captures` | Runs the standardized 60-second capture sequence separately and writes full-resolution uncompressed BMP frames at 2, 9, 16, 25, 34, 41, 46, 51, 55, and 59 seconds to `bin\x64\Release\captures\` |
| `--record-input [file]` | Saves player control changes by physics tick to `[file]` (defaults to `recorded_input.txt`; inputs only, never aircraft poses) |
| `--replay-input <file>` | Replays a recorded input file deterministically through the live simulation from the initial seed |
| `--shadow-quality <0\|1\|2>` | Shadow quality: `0` Low (512 px, 2 cascades), `1` Medium (1024 px, 3 cascades), `2` High (2048 px, 4 cascades) |
| `--cloud-quality <0\|1\|2>` | Volumetric cloud quality: `0` Low, `1` Medium, `2` High |
| `--reflection-quality <0\|1\|2>` | Dynamic cubemap reflection quality: `0` Low (sky fallback), `1` Medium, `2` High |
| `--f2` / `--f3` | Start with clean capture HUD (`F2`) or diagnostic telemetry (`F3`) enabled |

Runtime binaries and compiled SPIR-V shaders live under `bin\x64\Release\` and are resolved relative to the executable regardless of the current working directory.

## Controls

All keyboard bindings use physical scan codes and work identically regardless of OS keyboard layout. Simultaneous throttle, flight control, and weapon inputs are supported.

| Key | Action |
| --- | --- |
| `Enter` | Start mission from READY / retry from results / confirm menu selection |
| `W` / `S` | Increase / decrease throttle at 35% per second (retains setting on release) |
| `Up` / `Down` | Pitch nose down / pull nose up |
| `A` / `D` | Roll left / right |
| `Q` / `E` | Yaw left / right |
| `B` | Hold wheel brakes on the ground |
| `G` | Toggle landing gear (locked while weight is on wheels) |
| `F` | Cycle flaps: `TAKEOFF` -> `UP` -> `LANDING` -> `TAKEOFF` |
| `Space` | Hold to fire four wing-mounted guns (1,600 rounds total) |
| `R` | Fire one unguided rocket per press (8 total, alternating outer rails inward) |
| `Tab` | Cycle selected target among living hostile aircraft |
| `C` | Toggle Chase view and Cowling forward view |
| `V` | Hold for rear view; release to return |
| `H` | Toggle expanded controls reference |
| `F2` | Toggle clean capture HUD (minimal speed, altitude, ammo, gunsight, urgent warnings) |
| `F3` | Toggle diagnostic performance and flight telemetry overlay |
| `Esc` | Pause / resume menu (Resume, Restart Mission, Quality Settings, Exit) |

## Flight Procedures

### Takeoff Procedure
1. Press `Enter` on the READY panel to release the parking brake and start the mission clock.
2. Hold `W` until throttle reaches 100%. Maintain centerline with gentle `Q`/`E` rudder inputs as the tail rises around 80 km/h.
3. At 155–175 km/h IAS, pull back gently with `Down` arrow to rotate and lift off.
4. Once climbing cleanly above the runway, press `G` to retract the landing gear (~3 s travel) and `F` once to move flaps from `TAKEOFF` to `UP`.

### Stall Recovery
1. Hard sustained turns or steep low-speed climbs increase angle of attack until airflow separates (indicated by airframe buffet, `STALL` warning, nose drop, and potential wing drop).
2. Immediately release back-pressure and push nose down slightly (`Up` arrow) to reduce angle of attack, advance throttle (`W`), level the wings with `A`/`D` once airflow reattaches, and pull smoothly out of the dive.

### Landing Procedure
1. After all four hostiles are destroyed, follow the approach waypoint 2,500 m south of Runway 36 (either runway direction is accepted for landing).
2. Reduce throttle with `S` below 260 km/h, press `G` to lower the landing gear, and press `F` until `LANDING` flaps are selected.
3. Fly a stabilized final approach around 145–165 km/h aligned with the runway centerline, flare gently before touchdown to keep sink rate below 2 m/s (for the 500-point precision landing bonus within 5 m of centerline and no bounce), and hold `B` after touchdown until speed remains below 25 km/h for 3 continuous seconds.

## Coordinate Conventions & Math

All vector, matrix, quaternion, interpolation, noise, projection, and swept collision math is implemented directly in `src/core/Math.h`:

- **World Space (Right-Handed Y-Up):** `+X` = East, `+Y` = Altitude ASL, `-Z` = North. Mission `(east, north, altitude)` coordinates map directly to `(x, y, z) = (east, altitude, -north)`. Headings increase clockwise from North (`000°` = North, `090°` = East).
- **Aircraft Local Frame (Right-Handed):** `+X` = Starboard wing, `+Y` = Dorsal up, `-Z` = Nose forward. `+Pitch` is nose up (`+X`), `+Yaw` is nose left (`+Y`), `+Roll` is bank left (`+Z`).
- **Matrix Order & Vulkan Clip Space:** Column-major 4×4 matrices (`m[col][row]`), column vectors `v' = M * v`. Projection uses Vulkan Y-down clip space (`-m[1][1]`) and **Reversed-Z** depth (`near = 0.22 m -> 1.0`, `far = 65,000 m -> 0.0`, `VK_COMPARE_OP_GREATER_OR_EQUAL`, clear `0.0f`) to eliminate distant terrain flicker, runway Z-fighting, and cowling clipping.
- **Units:** Meters, kilograms, seconds, and radians internally; km/h, m/km, and m ASL on the HUD.

## Flight Model, Combat & Enemy AI

- **6-DOF Rigid-Body Physics (`src/core/Aircraft.cpp`):** Fixed `1/120 s` timestep with bounded frame accumulator (`0.10 s` max), dropped-step reporting, and interpolated render poses. Aerodynamic lift, induced drag, profile drag, flap increments, stall falloff, and rotary damping are evaluated separately on left wing, right wing, horizontal tail, vertical fin, and fuselage, producing physical roll damping, stall wing drop, and asymmetric loss of control when a wing or engine is damaged or detached.
- **Ground Physics:** Per-wheel spring-damper suspension, runway vs. grass rolling resistance, modulated wheel brakes, lateral tire grip, tailwheel steering, tire smoke on hard touchdowns, bounce on excessive sink rates, and continuous swept collision against terrain, water, and solid structures.
- **Weapons & Component Damage (`src/core/Combat.cpp`):** Swept segment collision against moving component OBBs (fuselage, left/right wings, tail, individual engines). Four Kestrel guns converge at 300 m (`12 rps/gun`, `820 m/s` relative, tracer every 5th round). Eight unguided rockets fire alternating outer-to-inner rails (`0.35 s` interval, `1.2 s` motor burn to `+420 m/s`, `110` direct damage + `45` smooth terrain-occluded blast over `14 m`). Detaching wings reveals exposed spars and ribs and removes the detached collision wing while transferring local surface decals to the tumbling debris mesh.
- **Enemy AI (`src/core/EnemyAI.cpp`):** Explicit state machine (`Patrol`, `Approach`, `Attack`, `Break`, `Evade`, `Extend`, `Regroup`, `TerrainAvoidance`, `Disabled`) driving the exact same 6-DOF flight physics via continuous controls. Respects terrain and shared 3D cloud optical depth for line-of-sight, searches near last known positions when sight is lost in clouds, checks friendly fire, and enforces terrain and patrol-area containment.

## Graphics Techniques & Rendering Pipeline

Implemented purely through the Vulkan 1.3 C API (`src/render/VulkanContext.cpp`, `src/render/VulkanRenderer.cpp`) with GLSL 450 shaders (`shaders/*.vert`, `shaders/*.frag`):

- **Procedural Assets (Seed `19440817`):** Lofted multi-part high-detail aircraft models + LOD1 distance meshes, articulated control surfaces at actual hinges, sequential retracting gear, twisted low-RPM blades blending to high-RPM swept propeller disks, procedural PBR livery textures (albedo/normal/ORM with rivets, seams, markings, and exhaust staining), runway asphalt with tire streaks and numbers, archipelago terrain chunks, radial LOD ocean, world props, 64³ tileable Worley cloud volume, and custom anti-aliased aviation font atlas.
- **Lighting & Reflections:** Linear HDR (`R16G16B16A16_SFLOAT`), Cook-Torrance GGX PBR, texel-snapped 4-cascade PCF shadow maps (`D32_SFLOAT`), runway wheel contact shadows, dynamic `128×128` 5-mip HDR reflection cubemap centered on the player (all 6 faces initialized before frame 1 and on restart; updated incrementally), and explosion flash point lights.
- **Volumetric 3D Clouds:** Half-resolution raymarched 3D cumulus layer (`640–2,180 m`) sharing macro cloud cells with CPU AI visibility, featuring Beer-Powder dual-lobe Henyey-Greenstein scattering, 5-step sun self-shadowing, soft depth transitions, wind advection, temporal reprojection with strict disocclusion/cut rejection, and bilateral depth-aware upsampling.
- **Post-Processing & HUD:** Karis-weighted quarter-res bloom pyramid, smooth eye adaptation, depth+cloud-occluded sun halo and lens flares, ACES filmic tone mapping, FXAA 3.11, and post-tonemap crisp 2D HUD rendering.

## Project Structure

```text
Breakwater.sln                 Visual Studio 2026 solution (Debug|x64, Release|x64)
BreakwaterCore.vcxproj         Simulation, math, physics, AI, mission & procedural assets (.lib)
Breakwater.vcxproj             Win32 host, Vulkan 1.3 renderer & HUD executable
BreakwaterTests.vcxproj        Headless automated verification suite
build.bat / run.bat / tests.bat Build, launch and test automation scripts
shaders/                       GLSL 450 shaders compiled to SPIR-V
src/core/                      Math, World, Aircraft, Combat, EnemyAI, Camera, Mission, ImageIO
src/assets/                    MeshGen, TextureGen, FontGen (all original, seed 19440817)
src/render/                    VulkanRenderer, VulkanContext, HudRenderer
src/app/                       Win32 entrypoint, scan-code input, benchmark & capture modes
src/tests/                     Headless automated unit, flight-tuning & mission tests
bin/x64/<Config>/              Built executables, compiled SPIR-V shaders & runtime outputs
```

## Known Limitations

- Audio and music are intentionally omitted per specification.
- Terrain and ocean collision uses continuous analytical elevation queries matching the rendered mesh, while distant outer islands beyond 12 km patrol boundaries serve as non-playable horizon scenery.
- See `RESULTS.md` for measured hardware performance, flight-tuning results, visual inspection notes, and full specification checklist.
