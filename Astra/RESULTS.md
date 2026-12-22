# BREAKWATER verification report

## Environment

| Item | Tested configuration |
|---|---|
| OS | Windows 11 Pro x64, 26H2 build 26300 |
| CPU | AMD Ryzen 9 7940HX |
| GPU | NVIDIA GeForce RTX 4060 Laptop GPU, 8 GB, driver 616.64 |
| API | Driver reports Vulkan 1.4.350. Application requests Vulkan 1.3. |
| Build | Visual Studio Community 2026, 18.13.12514.329, MSBuild 18.13.2.60702 |
| Compiler | MSVC v145, toolset 14.52.37025, cl.exe 19.52.37032.0 |
| SDKs | Windows 10.0.28000.0, Vulkan 1.4.350.0 with glslc |
| Release | x64, /std:c++latest /permissive- /utf-8 /W4 /O2 /MT /fp:precise |
| Debug | x64, /std:c++latest /permissive- /utf-8 /W4 /Od /MTd, Khronos validation |

## Graphics measurements

The final run used **run.bat --benchmark** with the default high settings. It rendered a 1920 × 1080 client with two 2048 × 2048 shadow maps, a 960 × 540 cloud pass, six 256 × 256 reflection faces and two frames in flight. The driver accepted IMMEDIATE presentation. The game measured steady-clock wall time between consecutive returns from presentation, including driver back pressure. This measures application frame delivery. Display scanout frequency was not measured.

| Metric | Measurement |
|---|---:|
| Frames | 10,972 |
| Elapsed time | 60.006 s |
| Mean FPS | 182.85 |
| Median frame | 5.658 ms |
| 99th percentile | 9.597 ms |
| Longest frame | 14.037 ms |
| Frames above 16.67 ms | 0 |

| Interval | Scene | Mean time in ms | 99th percentile in ms |
|---|---|---:|---:|
| 0–10 s | Takeoff | 6.39 | 7.74 |
| 10–20 s | Coast | 6.21 | 7.59 |
| 20–30 s | Crossing fighters | 7.68 | 10.36 |
| 30–38 s | Cowling and cloud bank | 5.86 | 8.98 |
| 38–48 s | Strike intercept | 4.10 | 9.11 |
| 48–56 s | Breakup and spray | 4.21 | 8.80 |
| 56–60 s | Harbor | 5.08 | 9.84 |

I grouped the CSV by accumulated elapsed time and assigned a frame crossing a segment boundary to the segment in which it started. In an earlier high-detail iteration the crossing-fighters segment averaged 16.95 ms. I kept fine erosion on the view path, simplified the sunward sampling and increased step length at distance. The next run reached 167.89 FPS with three outliers exceeding 16.67 ms, including one 119.642 ms frame. The final rerun after adjusting distant haze is reported above. The earlier hitch did not recur. Its cause is unconfirmed.

The run excluded initialization, shader compilation, the 3.1-second warm-up, screenshots and export. The raw benchmark CSV and text logs are local build outputs. The route, opposing aircraft paths and combat in this workload are deliberately staged. See [aircraft notes](Aircraft.md) for what is accelerated. The separate **--captures** run generated all ten required full-resolution BMPs. These are rendered by the game and never read by it.

## Verification checklist

| Area | Outcome |
|---|---|
| Release and Debug builds | Clean x64 builds succeeded. A separate copy of the Release project built and passed tests in a directory with spaces. |
| Runtime dependencies | Inspected the Release import table. Only KERNEL32.dll, USER32.dll and vulkan-1.dll were listed. Ten compiled shaders accompany the executable. |
| Headless suite | 62 passed, 0 failed. Run `tests.bat` to print the individual flight measurements. |
| Frame independence | At 30, 60 and 144 simulated FPS the 65-second input sequence had zero measured difference in final position, speed and attitude, with matching weapons, damage, state and events. Pause and a one-second hitch were checked separately. |
| Flight | Rotation 162.05 km/h IAS, 383.14 m roll, liftoff at 19.05 s. Clean and landing one-g lift thresholds were 143.58 and 119.79 km/h. Maximum 538.19 km/h TAS, roll 106.81 degrees/s, climb 17.64 m/s at 278.77 km/h. All inside the requested ranges. |
| Combat and mission | Completed all four kills and a precision landing through recorded key changes, with real AI and weapons. The full render regression submitted 10,394 frames over 51,969 physics ticks. A subsequent cloud optimization was followed by another complete input replay through the same victory with selected rendered frames. Additional recordings tested cloud entry, flight at 2,081 m, the return countdown and timeout. |
| Input files | Re-recorded the reference input during a replay and compared with the source. The two files were byte-identical. |
| Window and validation | Exercised Ready, Enter, cowling camera, pause, resize, minimize, restore, restart, rear camera, diagnostic overlay, controls reference, focus loss and menu exit. The Debug sequence reported zero Vulkan validation errors. The test drives Win32 messages and window state changes. |
| Visual checks | Inspected the runway, chase and cowling cameras, airborne player, gunfire, damage, rockets, sea impact, approach, wheel contact and result panel. Reviewed the standardized scenes at 2, 9, 16, 25, 34, 41, 46, 51, 55 and 59 seconds. |
| Resolution | Ran at 1280 × 720, 1920 × 1080, 2560 × 1440 and 1080 × 1920. Inspected full-height clean portrait output. Also launched the game from outside its installation directory with medium cloud and shadow settings and low reflections. The portrait client extends beyond this landscape display. |
| Language | English source, code comments, UI, reports and documentation. Scanned the project text for Cyrillic characters. |

### How the mission was completed

A stand-alone C++ regression pilot generated [the input file](checks/patrol.txt). The game read only controls. It ran the ordinary physics and mission from seed 19440817, without aircraft poses or scripted hits. The flight reached the channel at 41.83 s, hit a Viper by 59.9 s and destroyed enemies at 61.38, 117.83, 181.43 and 241.81 s. Main-wheel contact occurred at 417.76 s. The player reached victory at 433.08 s, with **6,500 points**, 47 hits from 616 gun rounds, 7.6% accuracy, no rockets launched and no damage. The pilot can change controls 120 times a second and has simulation telemetry. This is strong reproducibility evidence. Human difficulty and the difficulty of a rocket-only intercept were not measured.

The suite also uses isolated fixtures for high-incidence stalls, speed and one-g thresholds, convergence, near misses, rocket blasts, damaged engines, asymmetric thrust, detached wings, loss of sight, boundary timeout, landing rules, ammunition failure, retry and score persistence. These checks are distinct from the uninterrupted mission. [Flight.md](Flight.md) explains the test conditions and tolerances.

### Problems found and fixed

The first compiler setup encountered a program database manager error. Embedded object debug information resolved it. Initial frames showed cloud banding, obscured smoke, rocket trail gaps, a hill blocking the lighthouse, flight prompts crossing the tail, and a cramped view during takeoff. Reworked the sample spacing and upsampling, split out transparency, increased trail sampling, lowered the hill, revised the camera and moved prompts to the mission panel. An initial resize regression repeated a pause command, and Windows initially limited the tall client to 1,421 pixels. Both were corrected and retested. A later high-altitude flight revealed a visible line at the far edge of the ocean. Blending the horizon and fading out the distant weather field removed the line. A terrain change invalidated an early input recording. The checked-in recording was regenerated from ordinary controls for the final simulation.

### Rendered evidence

[Ready screen](../images/astra-Ready.jpg) · [Channel engagement in the input replay](../images/astra-Channel.jpg) · [Staged crossing in the benchmark](../images/astra-Crossing.jpg) · [Portrait replay](../images/astra-Portrait.jpg) · [Mission complete](../images/astra-Victory.jpg)

## Limits and unverified items

- There was no human keyboard playthrough, physical portrait monitor, RTX 3060, or separate Windows installation without an SDK available for testing. All GPU figures are specific to this machine. A driver and loader are required even to start the linked headless executable.
- The strip and near shoreline largely hide the sea from the parked chase camera. The open water and sun path become easier to see after climbing and banking west. The tree crowns and distant houses remain visibly polygonal. The water surface is level geometry shaded with moving normals and foam.
- Cloud shapes and self-shadowing are sampled approximations. The AI shares coarse bank coverage and can disagree with fine visual wisps. Cloud edges can shimmer, and particles can overlap imperfectly. The renderer uses spatial filtering without cloud history. Cubemap mip filtering approximates roughness. Reflection faces update at different times. There is no exact reflection of other aircraft, exhaust or debris.
- Major scenery uses collision boxes. Small decorative features such as individual trees and fence wires do not collide. Wheel, wing and aircraft contacts approximate continuous surfaces. Extreme glancing contacts or narrow ridges can be missed. Aircraft mass and principal inertias stay fixed after separation and ammunition use.
- Bullet marks on moving surfaces project onto nearby fixed skin. The propeller and cowling generally leave together with the engine. Large engine and wing pieces tumble independently, while many small shards and fire effects use simplified geometry. The bounded pools can discard new effects under saturation and do not implement a full visibility-priority replacement system.
- F3's CPU number covers simulation and scene preparation before the Vulkan submission function. Its triangle count totals submitted geometry across passes, including repeated draws for shadows and reflections. GPU timestamps return asynchronously. The benchmark is the source for end-to-end frame timing.
