# RESULTS

State of the final sources on 22 December 2026. Every number was measured with this project on the computer described below. The word "fixture" marks an isolated situation that a test sets up directly, "gameplay" a flight that is controlled only by key presses.

## Environment

| Item | Value |
| --- | --- |
| Operating system | Windows 11 x64, build 10.0.26300 |
| Compiler | Visual Studio Community 2026, MSVC toolset 14.52.37025, `/std:c++latest /permissive- /utf-8 /W4` |
| Windows SDK | 10.0.28000.0 |
| Vulkan SDK | 1.4.350.0, glslc from shaderc v2026.2, target Vulkan 1.3 |
| Graphics | NVIDIA GeForce RTX 4060 Laptop GPU, driver 616.64, 8 GB. Second device: AMD Radeon 610M, driver 24.10.02 |
| Processor, memory | AMD Ryzen 9 7940HX (16 cores), 31.2 GB |
| Display | 3440 x 1440 at 240 Hz |

## Builds and tests

| Check | Result |
| --- | --- |
| `build.bat Release clean` | Passed, 0 warnings, 0 errors, 21.6 s |
| `build.bat Debug clean` | Passed, 0 warnings, 0 errors, 14.7 s |
| `build.bat Release` from a copy in a folder with spaces in its name | Passed, with an earlier state of the sources |
| `tests.bat` | 153 checks, 0 failed, 2.8 s |
| The same tests in the Debug build | 153 checks, 0 failed, 19.1 s |
| Libraries needed by the Release executable | USER32, SHELL32, KERNEL32 and the Windows synchronization API. The Vulkan loader of the graphics driver is opened at run time |

### Kestrel tuning targets

Measured by the tests with the flight model of the game at sea level.

| Measurement | Target | Measured |
| --- | --- | --- |
| Ground roll, TAKEOFF flaps, 3 m/s headwind | 350 to 650 m | 400.9 m |
| Rotation speed | 155 to 175 km/h | 163.1 km/h |
| Stall speed, clean | 135 to 155 km/h | 139.0 km/h |
| Stall speed, LANDING flaps | 110 to 130 km/h | 119.5 km/h |
| Maximum level speed, clean | 510 to 570 km/h | 542.4 km/h |
| Sustained climb at 280 km/h | 14 to 20 m/s | 18.3 m/s |
| Roll rate at 350 km/h | 90 to 130 deg/s | 97.5 deg/s |

No target is missed. Other measurements:

| Measurement | Value |
| --- | --- |
| Lift-off | 166.6 km/h, 19.4 s after brake release |
| Tail lifts | 116 km/h |
| Gear travel | 3.00 s |
| Loop from 470 km/h | 13.6 s, 437 m gained, 5.6 g |
| Stall recovery | 8.8 s, 24 m of altitude |
| Glide ratio with a dead engine | 10.1 : 1 |
| Braking distance from 100 km/h | 137 m |
| Viper | 107.3 deg/s roll rate, 520.6 km/h |
| Manta | 41.8 deg/s roll rate, 355.4 km/h, 242 km/h on one engine |
| Guns | 48 rounds in the first second, 817.8 m/s, mean offset at 300 m 0.05 m, dispersion 0.65 m |
| Rocket | 420.0 m/s gained after 1.2 s |
| Blast | 44.9, 35.8, 17.4, 2.3 and 0 points at 0.2, 4, 8, 12 and 14.5 m |
| Sky coverage | 35.5 percent, dense cloud between 660 and 2,160 m |
| Eastern ridge, lighthouse ground | 419.3 m, 62.0 m |

### Complete mission

The scripted pilot of the test program reads the state of the simulation, but acts only through the key presses that a player has. It took off, destroyed all four opponents, returned and landed after 490 s with 6,500 points. First shots fell 60.9 s after brake release. The two fighters appeared 41 s after brake release at north 1,000 m.

The recorded key presses (15,867 changes) were replayed with simulated 30, 60 and 144 frames per second, with a pause of 5 s and with a single frame of 2 s. Position, speed, attitude, ammunition, damage and mission events were identical to the last digit. The documented tolerance is zero for the same build. The game with the real renderer ended the same replay with the same state digest (f4bf9a5652108405) as the test program.

## Graphics benchmark

`run.bat --benchmark`, Release, 1920 x 1080, default quality (shadows, clouds and reflections high, 4x multisampling), presentation mode IMMEDIATE, 4.5 s warm-up, 60.0 s measured.

| Measurement | Value |
| --- | --- |
| Frames | 10,520 |
| Mean frame rate | 175.3 FPS |
| Median frame time | 5.571 ms |
| 99th percentile of the frame time | 7.700 ms |
| Longest frame | 16.582 ms |
| Mean GPU time, mean CPU work | 5.672 ms, 0.434 ms |

| Scene | Mean FPS | Median ms | 99th percentile ms |
| --- | --- | --- | --- |
| Runway acceleration and liftoff | 181.1 | 5.449 | 7.075 |
| Coastal pass | 189.8 | 5.185 | 6.631 |
| Pursuit and gun burst | 180.8 | 5.522 | 6.986 |
| Cowling view through a cloud | 144.8 | 6.841 | 8.253 |
| Rocket attack | 186.4 | 5.325 | 6.634 |
| Breakup and water impact | 170.7 | 5.822 | 7.285 |
| Harbor turn | 153.7 | 6.369 | 8.001 |

The target was 60 FPS on an RTX 3060-class device. No such device was available, so the measurement above is the only evidence.

With vertical synchronization the same sequence reached a mean of 167.2 FPS on the 240 Hz display, with a 99th percentile of 7.82 ms and a longest frame of 10.75 ms.

Scenery at the start: 1.9 million triangles and 118 draw calls. Memory during a complete mission replay at 1280 x 720: 349 to 350 MB working set, 1,824 MB private memory, 469 to 471 handles, no growth. Device memory at 1920 x 1080: 1,517 MB.

An earlier run was discarded. After 3.4 s its frame time jumped from 5.5 to about 500 ms, while other software held more than 1 GB of video memory on the same device, and the mean fell to 10 FPS. The run above started after the device had been idle.

## Checks in the running game

| Check | Result |
| --- | --- |
| `run.bat --window-check`, Release | 29 of 29 passed |
| The same check in Debug with validation layers | 29 of 29 passed |
| Validation layers during captures at high, medium and low quality with 1, 4 and 8 samples, and during the window check | No message |
| `run.bat --captures` | Ten frames with 1920 x 1080 pixels |
| Mission replay in the game | Complete, 6,500 points, 4 of 4 opponents |
| `--record-input` during the window check | Written with the key changes of 635 ticks |
| Second graphics device (`--device 1`), earlier state of the sources | Two test pictures drawn correctly in 53 and 72 ms per frame at 1280 x 720 |

The window check sends key messages with scan codes to the running game and covers: READY and start, throttle, chase, cowling and rear view, controls, clean display and diagnostics, pause with frozen simulation, focus loss with released keys, resume, client sizes 1280 x 720, 1920 x 1080, 1080 x 1920, 2560 x 1440 and 720 x 480, maximize, minimize, restore, restart with the initial state, menu selection and exit.

Frames looked at: the ten benchmark captures and about thirty frames of the mission replay on the runway, during takeoff, in flight, in combat with guns and rockets, inside a cloud, during approach, touchdown and rollout, the results screen, and the pictures of the window check including the portrait format.

## Failed checks

None in the final state. These failed on the way and were fixed:

- The first Debug run reported a missing device feature (`shaderDemoteToHelperInvocation`) nine times. It is enabled now.
- One Debug run of the window check failed in 6 of 29 steps because another window took the focus. The game paused as intended, the check now handles this case.
- The inspection of frames led to corrections of cloud shadows, seams on cliffs, speckles at pavement edges, halftone patterns in near fog, overlapping display elements in small windows, marker labels that were hard to read in front of clouds, and the sun shining through dense smoke.

## Not verified

- No person has flown the finished build. Handling, difficulty and aiming were judged from measurements, from the scripted pilot and from frames.
- The keyboard was tested with key messages, not with a physical keyboard.
- The frame rate on an RTX 3060 and on other graphics cards.
- Computers without a Vulkan SDK or with other versions of Windows. The import list above shows no dependency on either.
- Displays with HDR or with different scaling factors, and moving the window between them.
- Sessions much longer than one mission.

## Simplifications

- Rounds pass through trees, and field walls, hedges and fences are not solid. Aircraft are damaged by tree crowns.
- Light and shadows of the clouds are computed once at the start and drift with the wind. They do not follow the slow internal motion of the clouds.
- Water reflects the sky and the distant surroundings from the environment cube. Ships and aircraft have shadows but no mirror image on the water.
- Trees farther away than about 165 m are drawn as baked pictures.
- Cockpit and pilot are simple shapes, as the specification allows.

## Checklist against the specification

| Section | State |
| --- | --- |
| 1 Scope and language | Done. English only, fixed names, no extra modes, no audio |
| 2 Technical constraints | Done. C++, GLSL, Win32 and Vulkan 1.3 only, no third-party code, no ray tracing |
| 3 First minute | Done. Fighters appear 41 s and first shots fall 61 s after brake release in the recorded flight |
| 4 World and lighting | Done |
| 5 Aircraft | Done. Three designs with separate control surfaces, gear, damage and three levels of detail |
| 6 Camera and controls | Done. Wing span 45 percent of the width and fuselage center at 62 percent of the height at 16:9 |
| 7 Flight and ground physics | Done, all tuning targets met |
| 8 Mission and opponents | Done |
| 9 Weapons and damage | Done, with the simplifications above |
| 10 Explosions and debris | Done |
| 11 Rendering | Done, with the simplifications above |
| 12 HUD, menus and scoring | Done |
| 13 Performance, commands and tests | Done. The RTX 3060 target is not measured on such a device |
| 14 Completion checks | Done except for a flight by a person |
