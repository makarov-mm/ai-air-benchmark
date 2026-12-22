# BREAKWATER

**Harbor Patrol** is a single-player Windows x64 air combat game. Fly Kestrel 07 from the home strip, clear two Vipers from the channel, intercept a twin-engine Manta and its escort, then bring the Kestrel back to the runway. The game has one mission and no sound.

## Start here

Open **bin/x64/Release/Breakwater.exe** or run **run.bat**. Keep the executable and all ten SPIR-V files together. A 64-bit Vulkan 1.3 driver with the Windows Vulkan loader, dynamic rendering and anisotropic filtering is required. The Release executable uses the static CRT. The SDK and development tools are only required for builds. A console reports the device, window dimensions and presentation mode.

1. Press **Enter** at READY. Hold **W** for about three seconds to set full throttle. Release W. The setting stays put.
2. Keep the runway centered. As the tail lifts, use small taps of Q or E if necessary. At **160 km/h IAS**, pull with **Down** for about one second and release. Let the aircraft accelerate in a shallow climb.
3. When climbing, press **G**, then **F** once to clean up. Stay northbound. The blue diamond marks the channel. The first pair activates at north 1,000 m. Climb toward 500–700 m as you approach.
4. Bank with A or D and pull gently with Down. Roll back toward level before releasing the elevator. For fine corrections, use short taps. Watch speed in steep turns.
5. The amber diamond marks the selected hostile. Within 1,000 m, fly the white sight onto the small green lead circle. Use short gun bursts near the 300 m convergence. Allow extra lead for rockets. They leave alternating rails and have no guidance.
6. After all four kills, return to the strip. The approach waypoint is 2.5 km south of the threshold. Either runway direction counts. Extend the gear and select LANDING flaps. Aim for 150–165 km/h on final. Ease power off, flare gently and hold **B** after touchdown. Keep both main wheels on the runway below 25 km/h for three seconds.

**If you stall**, release the pull and ease the nose down with Up. Level the wings, apply power and build airspeed before pulling again. A steep recovery close to the ground can trigger another stall. A dead engine leaves you with a glider.

## Controls

| Key | Action |
|---|---|
| Enter | Begin or retry |
| W / S | Raise or lower throttle by 35 percentage points per second |
| Up / Down | Push the nose down or pull up |
| A / D | Roll left or right |
| Q / E | Yaw left or right |
| B | Hold wheel brakes |
| G | Toggle gear, interlocked on the ground |
| F | Cycle TAKEOFF, UP, LANDING, TAKEOFF |
| Space | Fire four wing guns, 1,600 rounds in total |
| R | Launch one of eight rockets, at least 0.35 seconds apart |
| Tab | Select the next living enemy |
| C / V | Toggle chase and cowling views or hold V to look back |
| H | Show controls |
| F2 / F3 | Toggle clean capture mode or diagnostics |
| F12 | Save the rendered frame as a BMP in the working directory |
| Esc | Pause or resume |
| Up / Down and Enter in menus | Select and confirm |

The keyboard uses physical scan codes. Losing focus clears held inputs and pauses an active interactive flight. The 6 km radar is heading-up. It marks the airfield in blue and the waypoint in green. Fading circles represent last sightings. Contacts beyond the range sit at the rim. Clouds and terrain can hide enemies. Stay within 12 km of the patrol center and below 4,000 m. Crossing a limit starts a 20-second return countdown.

A Viper scores 1,000 points and the Manta scores 2,000. Landing earns another 1,000. The 500-point precision bonus requires a first main-wheel landing on the runway within 5 m of centerline, at most 2 m/s sink and no bounce. A completed interactive flight saves the best score in **best.txt** next to the executable if the directory is writable. Replays and test flights leave the local record alone.

## Build and verification

Use Windows 11 x64, Visual Studio 2026 with Desktop development with C++, the Windows SDK and the Vulkan SDK. The scripts use vswhere and the latest installed matching MSBuild. They use VULKAN_SDK or search the standard C:\VulkanSDK installation directory. The solution uses v145, C++ latest, strict conformance, UTF-8 and warning level 4. Open Breakwater.sln in Visual Studio or run these commands from a standard command prompt.

```bat
build.bat Release clean
build.bat Debug
tests.bat
run.bat
run.bat --width 1920 --height 1080
run.bat --width 1080 --height 1920 --clean
run.bat --benchmark
run.bat --captures
```

Omit **clean** for an incremental C++ build. The pre-build step always compiles the GLSL entry points with glslc. The default game window is 1600 by 900, or 1280 by 720 on smaller desktops. Explicit dimensions set the actual client area. A tall portrait window can extend below a landscape desktop. Use a portrait display to see the entire tall window at once.

**Performance controls** accept integers 0, 1 and 2. All default to 2. For example, `run.bat --shadows 1 --clouds 1 --reflections 1` reduces GPU work. The three shadow settings use 512, 1024 and 2048 pixels per cascade. Cloud dimensions are a quarter, third or half of the client dimensions with corresponding density step sizes. Reflection faces are 64, 128 or 256 pixels square. These switches leave gameplay unchanged.

The benchmark defaults to 1920 by 1080. It warms up for 3.1 seconds and then times 60 seconds of real elapsed frame delivery. It requests IMMEDIATE, then MAILBOX, then FIFO. **benchmark.csv** contains frame durations in milliseconds and **benchmark.txt** contains the summary. Captures use a separate run and save ten 32-bit BMP files under **captures**. The benchmark and these ten frames use an accelerated staged route.

### Record or check a real mission

```bat
run.bat --record-input
run.bat --replay-input flight.txt
run.bat --replay-input checks\patrol.txt
run.bat --replay-input checks\patrol.txt --verify-flight
run.bat --replay-input checks\patrol.txt --snap 0,29,60.9,117.86,181.5,241.87,413,417.76,433.08
bin\x64\Debug\Breakwater.exe --verify-window
```

Recording starts on Enter. A restart begins a new **flight.txt**. Working-directory paths apply to recordings, benchmarks and captures. The shader search always uses the executable directory. The supplied regression recording contains only tick numbers and control changes. Its authoring controller is a separate C++ test utility. See [the recording format](checks/README.md).

Normal replay runs in real time. **--verify-flight** uses five real physics ticks per rendered frame and runs until a result. **--snap** simulates all intermediate ticks and writes frames at the requested ascending times, in seconds, with requested tick numbers in the filenames. **--verify-window** drives Win32 input messages and exercises the menus, camera changes, focus handling and swapchain recreation. **tests.bat** runs the simulation in the Release executable without initializing Vulkan or opening a window. The linked Vulkan loader must still be present. The optional **tools/checks.bat** builds the stand-alone controller and an original BMP preview utility.

## Project guide

| Files | Responsibilities |
|---|---|
| main.cpp | Win32 messages, timing, input files, benchmark and window checks |
| math3.h, mesh.h | Vector and quaternion math, mesh construction and linear materials |
| sim.h, sim.cpp, tests.cpp | Flight, AI, weapons, damage, effects, mission and headless checks |
| aircraft.cpp, world.cpp, clouds.h | Procedural airframes, scenery, elevation and shared weather |
| scene.cpp, hud.cpp | Camera, render poses, visual effects, bitmap lettering and instruments |
| render.cpp, shaders | Vulkan resources, render passes and original GLSL |
| benchmark.cpp | Staged benchmark and comparison captures only |
| checks, tools | Regression inputs and independent C++ utilities |
| bin, obj | Runtime builds and intermediate products |

### Coordinates and simulation

The world uses a right-handed east, north, up basis in meters. Local axes point right, forward and up. Positive heading runs clockwise from north. A unit quaternion maps body vectors into world space. Products rotate the right operand first. Camera transforms take dot products with the right, up and forward axes. The equivalent view matrix uses those vectors as rows acting on column vectors. The shaders use column-vector multiplication. Clip X and Y are signed, clip Y is inverted for Vulkan's downward-positive viewport, and depth is in [0,1]. Perspective projection uses positive forward distance as W and 0.075 m as clip Z. Reversed floating-point depth clears to zero, compares greater-or-equal and has an infinite far plane. Shadow cameras use orthographic projection and the same reversed comparison.

The Kestrel weighs 3,400 kg and has 22 square meters of wing and a 1,250 kW engine. A 120 Hz rigid-body solver computes half-wing forces, tail forces, thrust, inertia and three suspension contacts. The AI sends continuous controls through this solver. Patrol, approach, attack, break, evade, extend, regroup, avoidance and disabled states respond to sight, separation, terrain and damage. Fighters predict lead with reaction delay, check firing arcs and nearby friendlies, then fire finite bursts. The Manta heads for the harbor and circles the channel.

### Graphics and limitations

All game pixels, including the bitmap HUD, are Vulkan draws. The renderer uses two frames in flight, static device-local geometry, instanced scenery, distance levels, spatial cells and per-pass culling. Lighting uses GGX, Schlick Fresnel, sky and ground fill, two stabilized shadow cascades and localized flash lighting. A six-face cubemap is initialized before display and updated one face per frame. A mip chain approximates rough reflection filtering. Reflections use scenery and a simplified sky. Small moving objects and the player are omitted.

The sea uses moving normal detail, depth color, specular glints, Fresnel and foam. Cloud shading samples advected three-dimensional fractal noise, regional weather and sunward density. A depth-aware pass upsamples the clouds. An additional transparent layer handles glass, propellers, smoke and luminous effects against opaque depth. The final image uses an adaptive exposure meter, localized bloom, edge smoothing, tone mapping and a separate HUD pass. Fine cloud noise, particle ordering, vegetation transitions and reflections can show artifacts. The camera avoids terrain and major collision boxes. There is no modeled interior cockpit view beyond the cowling camera.

See [flight and AI](Flight.md), [aircraft construction](Aircraft.md), [archipelago](World.md) and [measured results and limits](RESULTS.md).
