# AI Air Benchmark · BREAKWATER

I gave five AI models the [same English prompt](./Prompt.md) and one attempt each to build a playable 3D air combat game from an empty folder. Each model had to design the aircraft, write the flight physics and Vulkan renderer, and get the player through a complete mission on Windows.

All five games are called **BREAKWATER**. They share a mission, **Harbor Patrol**, down to the aircraft markings, runway dimensions and timing of the benchmark flight. That makes it possible to put the same moment from five independently built games side by side.

[![Five Kestrel fighters crossing the coast in the Astra, Fable, Opus, Carbon and Neon versions of BREAKWATER](./images/air-comparison.jpg)](./images/air-comparison.jpg)

*00:16 in the comparison video, from left to right — Astra, Fable, Opus, Carbon and Neon. Click any screenshot to open the larger image.*

## Models and results

**All five games built in Release and Debug, launched and rendered the benchmark.** The five test suites passed 447 checks in total. Each model wrote its own tests, so the counts describe coverage differently and do not rank the games.

| Model | Setting | Source | Release checks | One result from the tests |
| --- | --- | --- | ---: | --- |
| OpenAI GPT-6.3 Astra (ChatGPT) | Ultra | [Astra](./Astra/) | 62 / 62 | A recorded sequence of controls took the Kestrel from the runway to four kills and a precision landing in 433 seconds. |
| Anthropic Claude Fable 5.2 | Max | [Fable](./Fable/) | 150 / 150 | The test pilot destroyed all four enemies and returned without taking damage in 604 seconds. |
| Anthropic Claude Opus 5.6 | Max | [Opus](./Opus/) | 153 / 153 | The scripted pilot completed the mission in 490 seconds and scored 6,500 points. |
| Google Gemini Carbon | High | [Carbon](./Carbon/) | 43 / 43 | The landing check rejected an off-runway stop and awarded 6,500 points for a valid precision stop. |
| Google Gemini Neon | Extra High | [Neon](./Neon/) | 39 / 39 | The mission test verified a 6,500-point finish, retry and best-score persistence. |

[Build and runtime checks](./RESULTS.md) · [Original assignment](./Prompt.md) · [Racing benchmark](https://github.com/makarov-mm/ai-racing-benchmark)

## The mission

Take off in **Kestrel 07**, a silver single-engine fighter. Climb over the coast and clear two Viper V-3 fighters from the channel. A twin-engine Manta M-2 and its escort are heading for the harbor. Intercept them, then return to the airfield and bring the aircraft to a stop on the runway.

The prompt called for a chase camera, a view over the engine cowling, working landing gear and flaps, stalls, gunfire, unguided rockets, aircraft damage, explosions and falling debris. Clouds should obscure targets, and a damaged aircraft should handle differently on the way home.

## The same flight in five games

These frames came directly from the clean Release builds. The first column shows the coastal pass. The second catches the rocket attack at different stages, from contrails over the water to a burning aircraft.

| Project guide | 00:16 · Coastal pass | 00:46 · Rocket attack |
| --- | :---: | :---: |
| [Astra](./Astra/README.md) | [![Astra at 16 seconds](./images/astra-16.jpg)](./images/astra-16.jpg) | [![Astra at 46 seconds](./images/astra-46.jpg)](./images/astra-46.jpg) |
| [Fable](./Fable/README.md) | [![Fable at 16 seconds](./images/fable-16.jpg)](./images/fable-16.jpg) | [![Fable at 46 seconds](./images/fable-46.jpg)](./images/fable-46.jpg) |
| [Opus](./Opus/README.md) | [![Opus at 16 seconds](./images/opus-16.jpg)](./images/opus-16.jpg) | [![Opus at 46 seconds](./images/opus-46.jpg)](./images/opus-46.jpg) |
| [Carbon](./Carbon/README.md) | [![Carbon at 16 seconds](./images/carbon-16.jpg)](./images/carbon-16.jpg) | [![Carbon at 46 seconds](./images/carbon-46.jpg)](./images/carbon-46.jpg) |
| [Neon](./Neon/README.md) | [![Neon at 16 seconds](./images/neon-16.jpg)](./images/neon-16.jpg) | [![Neon at 46 seconds](./images/neon-46.jpg)](./images/neon-46.jpg) |

## Ground rules

- One shared brief, one independent attempt per model. The models could build, run, test and revise their own code.
- Windows 11 x64, Visual Studio 2026, MSVC in `/std:c++latest` mode, MSBuild, Win32 and Vulkan 1.3. Compile GLSL shaders to SPIR-V.
- Generate the aircraft, terrain, scenery, materials and effects offline. No external engines, third-party libraries, downloaded assets or sound.
- Use English throughout the game, code and documentation.

## Build and fly

Install Visual Studio 2026 with **Desktop development with C++**, the Windows SDK and the Vulkan SDK. Open a Command Prompt in one of the five project folders. Each folder builds its own executable.

```bat
build.bat Release
tests.bat
run.bat
```

Press **Enter** on the runway, hold **W** to increase throttle and gently pull back with **↓** as the aircraft gains speed. Raise the gear with **G** after liftoff.

| Controls | Action |
| --- | --- |
| W / S | Increase / decrease throttle |
| ↑ / ↓ | Nose down / nose up |
| A / D · Q / E | Roll · yaw |
| G · F · B | Toggle gear · cycle flaps · hold wheel brakes |
| Space · R · Tab | Fire guns · launch a rocket · cycle targets |
| C · V | Switch camera · hold for rear view |
| H · F3 · Esc | Controls · diagnostics · pause |

## Reproduce the comparison

Use `run.bat --captures` to save ten frames or `run.bat --benchmark` for the standardized 60-second run. **Use a short checkout path such as `C:\Air` for Carbon and Neon.** Long paths can silently truncate capture filenames. This affects saved images even when the game exits successfully.

The video uses a scripted flight rendered by each game. It opens with all five portrait views, gives each game 15 seconds full screen, then returns to the five-way comparison. The capture sequence is separate from the playable mission. Its timing cannot establish how fast a pilot completed the mission or whether the game reached the 60 FPS target.

[MIT License](./LICENSE)
