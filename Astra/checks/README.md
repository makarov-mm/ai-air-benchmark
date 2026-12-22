# Harbor Patrol regression flight

From the project directory, `tools\checks.bat` builds two stand-alone C++ utilities in `obj\tools` and replays `checks\patrol.txt` through the same simulation as the game. It needs Visual Studio C++ tools but no window, Vulkan device or external assets. The check expects four enemies destroyed, a mission victory and the precision bonus.

The recorded run reached the channel at 41.83 s. Destruction times were 61.38, 117.83, 181.43 and 241.81 s. The Kestrel touched down at 417.76 s within a metre of the centerline near north −352 m, at an indicated 141 km/h. The result at tick 51,969 was a precision landing, 47 hits from 616 gun rounds, eight rockets remaining and a score of 6,500.

## What this checks

The separate controller in `tools/flight.cpp` uses flight telemetry and target geometry to select keyboard commands. It estimates bank and required lift, tracks the lead point in a narrow firing cone, and flies a left-hand circuit on return. The test controller can change keys at 120 Hz and has access to simulation state. Its accuracy does not establish how easy this mission will be for a human. The controller is excluded from the game build.

The recorded file contains only key changes. Each line gives a zero-based physics tick and an unsigned decimal mask. Bits 0 to 15 represent W, S, pull up, nose down, left roll, right roll, left yaw, right yaw, brakes, guns, rocket, gear, flaps, target cycle, cowling toggle and rear view. A value remains active until the next event. Single-press commands are followed by release on the next tick.

When playing this recording the test utility and the game both start at the initial parking position, engage the mission and feed the key changes through the normal 120 Hz update. The recording contains no transforms, checkpoints, hit events or scoring data. Changes to physics, decision logic or random number consumption may invalidate it.

## Additional visibility checks

Two small input-only logs use the same departure. **straight.txt** holds the initial course after rotation and gear cleanup, climbs above the clouds, crosses the patrol boundary and reaches the timeout result. **climb.txt** adds a brief pull and left turn toward the western cloud bank. Neither is intended to win the mission.

```bat
run.bat --replay-input checks\straight.txt --snap 165,180,225,240
run.bat --replay-input checks\climb.txt --snap 95,115,148
```

## Commands

Run the game in real time with the recorded key changes.

```bat
run.bat --replay-input checks\patrol.txt
```

Inspect selected moments from that same flight and convert a frame to a smaller lossless PNG.

```bat
run.bat --replay-input checks\patrol.txt --snap 0,29,60.9,117.86,181.5,241.87,413,417.76,433.08
obj\tools\preview.exe captures\flight-7308.bmp obj\tools\channel.png 960
```

Generate a new input log without replacing the reference and replay it independently.

```bat
obj\tools\flight.exe --generate obj\tools\new-flight.txt
obj\tools\flight.exe --verify obj\tools\new-flight.txt
```
