# BREAKWATER — One-prompt 3D air combat challenge

Build a complete, playable, single-player 3D air combat game for Windows x64 in the current empty directory. The game is called **BREAKWATER**. Its single mission is **Harbor Patrol**. Implement the game, create all assets, compile the shaders and executable, run the tests, play through the mission, inspect the rendered images and fix the problems you find. Deliver the actual project and a working Release build.

You have one user prompt and one autonomous attempt. You may edit, compile, run, inspect, test, profile and revise as many times as needed within that attempt. Start working immediately. Do not ask questions, wait for plan approval or stop after describing an architecture.

## 1. Quality, scope and language

Aim for the best finished game you can produce. I am evaluating the game on screen and in my hands. Use the available time, context and tools to improve the result. Do not impose your own token, source-line, file-count, polygon-count or iteration quota. A concise final reply is welcome. Saving tokens by leaving the game unfinished is not a goal.

A first successful build, a flyable prototype or a passing test suite is an intermediate milestone. After each milestone, review the remaining requirements and continue. Spend effort where it changes the experience, especially aircraft silhouettes and surfaces, flight response, close combat, clouds, damage, lighting and frame pacing. Use measured performance to guide optimization. If a real platform limit intervenes, preserve the latest working build and state exactly what remains incomplete. Do not claim to have bypassed platform limits.

**Use English exclusively throughout the entire project.** This includes the game title, menus, HUD, tutorials, messages, fictional markings, in-world signs, credits, filenames, directory names, identifiers, comments, shader code, scripts, project metadata, documentation, reports, logs, test names, diagnostics and your final response. Use English even if the operating system uses another language. No Russian text, Cyrillic characters, transliterated Russian or alternative language packs anywhere in the deliverables. Write your own English descriptions for system errors and retain numeric error codes. Do not package localized output from external tools.

The design below is fixed so different implementations can be compared. Keep the names, aircraft roles, counts, colors, geography, mission sequence, camera views, controls, ammunition and scoring. Make your own engineering decisions where the specification leaves room. Do not add a different setting, campaign, multiplayer, aircraft selection, upgrades, ground combat, jets, helicopters, guided missiles, audio or music.

## 2. Technical constraints

- Windows 11 x64, Visual Studio 2026, latest installed MSVC, /std:c++latest, /permissive-, /utf-8, /W4. Use compiler features actually supported by the installed toolset. Record the compiler and SDK versions used.
- Supply a Visual Studio solution (.sln or .slnx) and .vcxproj projects with Debug and Release x64 configurations. Build with MSBuild. Write all gameplay, physics, AI, asset generation, tools and rendering code in C++. Write shaders in GLSL and compile them to SPIR-V.
- Allowed dependencies are the C++ standard library, CRT, Windows SDK, Win32 for windows, input, timing, files and system services, Vulkan 1.3 through the official C API, Vulkan headers and loader, glslc or glslangValidator from the Vulkan SDK and optional Vulkan validation layers. Use standard Windows batch files and PowerShell for build and test automation.
- Draw every visible pixel of the game, including text, menus, HUD and debug overlays, through Vulkan. Create a custom bitmap or vector font covering all required English characters. No DirectX, OpenGL, GDI drawing, hardware ray tracing, software ray tracing, path tracing or ray-traced reflections. Physics intersection tests, AI visibility checks and finite-step sampling of atmospheric density in shaders are allowed.
- No game engines, rendering engines, physics engines, external frameworks, third-party libraries or header-only dependencies. This excludes SDL, GLFW, GLM, DirectXMath, ImGui, VMA, Volk, stb, Assimp, Bullet, PhysX, Jolt, FastNoise, external shader libraries and sample projects used as a foundation.
- No downloads, network access, package managers, external asset generators, marketplace content, stock meshes, textures, fonts, HDRIs, copied code or resources from neighboring projects. Build every mesh, texture, material, cloud, effect and UI element yourself using C++, shaders or original data defined in source. Use deterministic procedural generation with seed 19440817.
- Write your own vector, matrix, quaternion, interpolation, noise, geometry, projection and collision math. Document handedness, matrix order, Vulkan clip space and depth conventions. Use meters, kilograms, seconds and radians internally. Display speeds in km/h, distances in meters or kilometers and altitudes in meters above sea level.

## 3. The first minute

The first playable frame shows a silver single-engine fighter from directly behind and slightly above, lined up on a coastal runway. Its yellow nose, navy spine, red tail band, moving control surfaces and spinning propeller are visible. Dark tire streaks lead toward the runway numbers. A windsock moves beside the strip. Hangars and a control tower stand to the left. Sunlight glitters on the sea beyond the runway. A lighthouse stands on the right headland. A few large cumulus clouds rise above the distant island.

The player presses Enter, advances the throttle and rolls forward. The tail lifts, the runway edges accelerate past the wings, the wheels leave the ground and the landing gear folds away on command. The coastline drops below the tail. Two dark fighters approach against the clouds. The player banks toward one of them, follows the lead indicator and fires. Tracers cross the sky, small flashes walk across the enemy wing, a panel breaks away and a thin smoke trail develops. A damaged aircraft can lose a wing, roll out of control, break up and hit the sea in a column of spray.

All of this must be possible in ordinary interactive play. Do not force the player through a cinematic sequence. The first engagement should occur roughly 35–60 seconds after brake release during a normal full-power departure.

## 4. Fixed world and lighting

Use a fictional temperate coastal archipelago in the late afternoon. The setting should evoke the propeller aircraft era of the early 1940s. Use an original visual identity throughout. No real national insignia, historical political symbols, branded aircraft or copied locations.

Use positions written as (east, north, altitude) in meters. The origin is at sea level directly below the runway midpoint. North is heading 000 degrees, east is 090 degrees and headings increase clockwise. A valid right-handed implementation maps these coordinates to (x, y, z) = (east, altitude, -north). Use the same geography for rendering, physics, navigation and AI.

- **Home airfield.** Build a 1,600 m long, 44 m wide asphalt runway oriented north–south, centered at (0, 0, 18). The runway surface is level at 18 m. Mark the northbound approach end 36 and the opposite end 18. Place the player at (0, -690, 18) at wheel contact height, facing north. The aircraft starts on its landing gear with the engine idling, brakes held, flaps in TAKEOFF and throttle at idle.
- **Home island.** The north shore crosses the runway axis at north 1,150 m. From there the flight path continues over open water. Put three curved-roof hangars, an apron, connecting taxiways, a small tower, fuel drums, parked service vehicles and perimeter fencing west of the strip. Put a windsock, sparse grass, drainage ditches and a tree line east of it. Keep the takeoff corridor clear.
- **East Head.** Place a white lighthouse with two red bands on a rocky headland near (1,150, 1,450, 62). Add a winding road, a keeper's house, cliffs and breaking waves. Make the lighthouse easy to identify from the runway and the air.
- **Harbor.** Center a sheltered harbor near (-1,500, 2,600, 0). Add two breakwaters, piers, warehouses, cranes, fishing boats and one large moored cargo ship. The ship is scenery. Keep it intact throughout the mission.
- **North Island.** Center the main combat island at (350, 6,300, 0). Give it an irregular coastline roughly 4 km east–west and 3 km north–south, a 420 m ridge on its eastern side, beaches, fields, stone walls, a village, roads, forest patches and a broad valley on the west. Leave a clear approach from the south over the channel.
- **Outer scenery.** Add distant islands, receding mountain silhouettes and ocean to the horizon. Provide a playable radius of 12 km around (0, 3,500) and a ceiling of 4,000 m. Warn the player 1 km before the lateral boundary or 300 m below the ceiling. Outside either limit show RETURN TO PATROL AREA with a 20-second countdown and a direction arrow. Cancel the countdown on return. Do not teleport the aircraft.
- **Light and weather.** Fix the sun at azimuth 285 degrees and elevation 22 degrees. Use warm light from the left on departure, cool blue shadows, pale atmospheric haze and deep blue-green water. Use a gentle 3 m/s wind from the north, consistent across flight, smoke, the windsock, clouds and water. No time-of-day or weather changes during a run.

The environment must hold up at runway height, at 20 m over the sea and at 2,000 m above the islands. Use continuous terrain elevation and normals, shoreline transitions, vegetation variation and distance-dependent detail. Avoid a visible terrain edge, obvious repeated tiles, floating buildings, submerged roads and objects appearing suddenly in front of the player.

## 5. Aircraft visual specification

Build exactly three distinct original flyable aircraft designs. The player always flies the first. Keep proportions plausible for the era. Use separate high-detail meshes for nearby aircraft and simpler levels of detail at distance. All aircraft must be recognizable by silhouette without HUD markers.

| Aircraft | Role | Dimensions | Configuration | Finish |
| --- | --- | --- | --- | --- |
| Kestrel K-1 | Player fighter | 9.2 m long, 11.4 m span | One nose-mounted three-blade tractor propeller, low tapered wings with rounded tips, bubble canopy, single fin, retractable taildragger gear | Brushed silver aluminum, navy upper fuselage and wing tips, yellow spinner and cowling ring, red tail band, white number 07 |
| Viper V-3 | Enemy fighter | 8.8 m long, 10.6 m span | One nose-mounted three-blade tractor propeller, clipped wing tips, angular framed canopy, tall fin, retractable taildragger gear | Dark olive upper surfaces, pale gray underside, orange nose and two diagonal white tail stripes |
| Manta M-2 | Enemy strike aircraft | 13.8 m long, 18.6 m span | Two wing-mounted engines, one three-blade tractor propeller per side, broad wings, glazed nose, twin fins and retractable gear | Blue-gray camouflage, orange engine rings, white chevrons on the tail fins |

Use a white compass star inside a navy circle as the player's fictional emblem. Use an orange diamond with a narrow dark border for the opponents. Apply markings to the actual surfaces so they follow panel curvature, lighting and damage.

### Geometry and materials

- Build the fuselage from shaped cross sections. Model the engine cowling, spinner, cooling openings, exhaust stacks, oil cooler, wing roots, fillets, tail cone, antenna mast, wire, pitot tube, navigation lights, access hatches and cockpit framing. Make the aircraft look complete from the rear, below and in profile.
- Give wings and tail surfaces real thickness, curved leading edges, thin trailing edges, camber, taper, dihedral and rounded or clipped tips as specified. Model separate ailerons, flaps, elevator and rudder with hinge gaps. Rotate each around its actual hinge in response to the same controls used by the flight model.
- Model struts, hydraulic links, wheel wells, doors, tires, hubs, brakes and a tailwheel. Wheels rotate on the ground, suspension compresses under load and doors open and close in sequence during retraction. Avoid intersection with the wings and fuselage.
- Give the canopy curved transparent glazing, reflected sky, metal frames and a visible interior with a seat, harness, instrument panel, stick and a simple helmeted pilot silhouette. No detailed first-person cockpit is required.
- Separate paint, bare aluminum, fasteners, rubber, glass, exhaust metal and propeller materials. Add restrained rivet rows, panel seams, inspection markings, chipped paint, exhaust staining and oil streaks. Break up roughness so sunlight moves convincingly over the wings during a bank.
- At low RPM show individual twisted blades with painted tips. Blend into a translucent swept propeller disk at high RPM. Preserve the spinner and a faint tip ring, avoid reverse-looking rotation and sorting artifacts. Animate the two Manta engines independently. A failed engine winds down or windmills.
- Place four visible rockets under each Kestrel wing on individual rails. A fired rocket leaves its rail empty. Model muzzle openings and ejection ports. All effects originate at the correct moving attachment points.
- Make detachable sections match the intact geometry. A missing wing must leave an exposed spar, broken ribs, torn skin and a dark interior. Do not leave a complete invisible collision wing behind.

## 6. Camera and controls

The primary camera is a third-person chase camera directly behind the player, like a rear chase camera in a racing game. The aircraft remains the visual anchor. The player should see the tail, both wing tips, the ground ahead and enough sky to track an opponent.

- Start about 15 m behind and 4 m above the center of mass, looking toward a point 12 m ahead of the aircraft. At 16:9, frame the wingspan at roughly 40–50% of screen width and the fuselage center around 60–65% of screen height. Tune framing to meet these targets. Support portrait windows as well, moving the camera back or adjusting FOV to keep both wing tips visible.
- Use critically damped position and orientation smoothing, short velocity look-ahead and a modest FOV change with speed. Follow pitch and yaw promptly. Follow about 45% of roll during ordinary banking. Use continuous quaternion-based orientation through loops, steep banks and inverted flight. Avoid sudden horizon flips, Euler discontinuities and camera lag that makes aiming impossible.
- Keep the camera above terrain and water, resolve obstacles between the camera and its target and restore the normal distance smoothly. Add brief, restrained shake for rough ground, gunfire, damage and nearby explosions. Reset camera history immediately on restart.
- C toggles between chase view and a forward view just above the engine cowling. The second view shows the upper cowling, a subtle propeller disk and an unobstructed gunsight. Both views use the same world-space aim point. Hold V to look backward and release it to return to the previous view. TAB changes the tracked target without taking control of the camera or aircraft.

Use physical keyboard scan codes so controls work independently of keyboard layout. Support simultaneous throttle, pitch, roll, yaw and weapon input. Gameplay must be fully usable with a keyboard alone.

| Key | Action |
| --- | --- |
| Enter | Begin the mission from READY or retry from the results screen |
| W / S | Increase / decrease throttle at 35 percentage points per second. Retain the setting on release |
| Up / Down arrow | Pitch nose down / pull nose up |
| A / D | Roll left / right |
| Q / E | Yaw left / right |
| B | Hold wheel brakes on the ground |
| G | Toggle landing gear |
| F | Cycle flaps through TAKEOFF, UP and LANDING |
| Space | Hold to fire guns |
| R | Fire one unguided rocket per press |
| Tab | Cycle through living enemy aircraft |
| C / V | Toggle chase or cowling view / hold rear view |
| H | Toggle the expanded controls reference |
| F3 | Toggle diagnostic information |
| Esc | Pause or resume. The pause menu offers Resume, Restart Mission and Exit |
| Up / Down and Enter in menus | Move selection and confirm |

Smooth digital flight controls into continuous surface deflections. Return the stick and rudder toward neutral when released. Throttle stays where the player left it. Use modest pitch trim and coordinated-turn assistance to make keyboard flight approachable. Never steer toward an enemy automatically, snap the nose onto a target or fly the mission for the player.

## 7. Flight and ground physics

Deliver an accessible flight model with believable inertia, energy loss, stalls and ground handling. The player should be able to take off on the first few attempts, perform a loop, roll, dive, recover from a stall and land again.

- Integrate six-degree-of-freedom rigid-body motion, mass, center of mass, inertia tensor, linear and angular velocity and quaternion orientation. Use a fixed 1/120 s physics step, a bounded time accumulator and interpolated render poses. Normalize orientation, handle near-zero airspeed and report dropped steps. Keep physics, weapon cadence and mission timers independent of frame rate.
- Compute air-relative velocity using wind. Derive angle of attack, sideslip, dynamic pressure, lift, drag, side force and aerodynamic moments in a consistent local frame. Use smooth coefficient curves, including a lift peak and post-stall falloff. Include induced drag, air density variation with altitude, angular damping, control authority that changes with airspeed and asymmetric lift after damage.
- Calculate lift and drag separately for at least the left wing, right wing and tail. Apply forces at their own locations. Use torque from the propeller, a modest slipstream effect at low speed and asymmetric thrust when one Manta engine fails. Do not rotate the body directly from button presses.
- Model engine RPM, throttle response, available power, thrust varying with airspeed and the drag of an idle or damaged propeller. Lowered flaps increase lift and drag. Extended gear increases drag. Prevent gear retraction under weight on wheels. Gear travel takes about 3 seconds. Show intermediate states.
- Model each wheel's ground contact, suspension compression, damping, rolling resistance, braking and lateral grip. Include tailwheel steering, tail lift during takeoff, tire smoke on hard touchdown and bouncing on an excessive sink rate. Use continuous collision checks for terrain, buildings, water and aircraft at high speed.
- Stalling should produce buffet, reduced control effectiveness, nose drop and possible wing drop. Recovery requires reducing angle of attack and regaining airspeed. A hard turn bleeds speed. A dive builds speed. A climb trades speed for altitude. Do not enforce a minimum flying speed by secretly adding energy.
- A survivable wheels-down landing on the runway must be possible. A gentle belly landing on level ground may end in a sliding wreck. A high-energy collision with terrain or water ends the flight. Prevent tunneling, repeated impact damage from one contact and bouncing wreckage that gains energy.

### Kestrel tuning targets

Use approximately 3,400 kg takeoff mass, 22 square meters of wing area and 1,250 kW maximum engine power as starting values. Tune the flight model against the following measurable outcomes at sea level.

| Measurement | Target |
| --- | --- |
| Full-throttle ground roll with TAKEOFF flaps and the specified wind | 350–650 m |
| Recommended rotation speed | 155–175 km/h indicated |
| Clean, wings-level stall speed at 1 g | 135–155 km/h indicated |
| Stall speed with LANDING flaps | 110–130 km/h indicated |
| Maximum level speed, clean configuration | 510–570 km/h true airspeed |
| Sustained climb at 280 km/h near sea level | 14–20 m/s |
| Full aileron roll rate at 350 km/h | 90–130 degrees per second |

Measure these values using the same aircraft physics as the game. Keep tuning parameters together and report the measured results. Give the Viper slightly better roll response and a slightly lower top speed than the Kestrel. The Manta is heavier, slower to turn and capable of about 360 km/h in level flight.

## 8. Mission script and opponent behavior

Implement this exact mission. There are four hostile aircraft in total, three Vipers and one Manta. There are no allies, respawning enemies or additional waves. Use an identical initial world and AI seed on every restart.

### Phase 1 — Take off

Start with the live chase view and a compact READY panel showing BREAKWATER, HARBOR PATROL, the objective and PRESS ENTER TO START. The engine is already running. Enter removes the panel, releases the automatic parking brake and starts the mission clock. The player controls throttle and rotation.

Show contextual prompts in sequence. Use W — INCREASE THROTTLE, DOWN — PULL UP near rotation speed, G — RETRACT GEAR after positive climb and F — SET FLAPS UP when safe. Make the flap cycle unambiguous. One press from TAKEOFF selects UP. One more press selects LANDING. Show the requested setting while the flaps are moving. Once airborne, show a navigation marker over the channel at (0, 3,200, 550).

### Phase 2 — Clear the channel

When the player is airborne and first crosses north 1,000 m, activate two Vipers at (-320, 4,700, 720) and (260, 4,950, 860). They fly south at about 320 km/h. Maintain formation until contact. Announce TWO FIGHTERS INBOUND and select the closer one. Keep the aircraft distant enough at activation to avoid visible popping. If the player leaves the intended route, keep the navigation marker and provide guidance back to the channel.

The lead Viper makes a crossing attack and climbs away. The wingman approaches from a different altitude, delays its first pass by approximately 5 seconds and tries to get behind the player. After the opening pass, both respond to the player's actual position, speed and maneuvers. Destroy both to advance.

### Phase 3 — Intercept the formation

After both initial fighters are destroyed, show INTERCEPT THE STRIKE AIRCRAFT. Introduce a Manta and one escorting Viper on a southwesterly route toward the harbor. Their nominal starting positions are (1,900, 9,600, 1,150) and (2,180, 9,850, 1,280). Initial speed is 285 km/h. If the player is within 2 km of either spawn, shift the entire formation along the inbound route away from the player until separation is at least 2 km. Keep it inside the patrol area and above terrain.

The Manta flies toward the harbor, then circles offshore over the channel at about 850 m while alive. It has no turret and does not attack ground targets. It banks away under fire and can continue on one engine with reduced performance. The escort stays near the Manta until threatened, then attacks the player and tries to draw the player away. The player may engage either target first. Destroy both to clear the area.

### Phase 4 — Return and land

After all four enemies are destroyed, show AREA CLEAR — RETURN TO BASE. Place an approach marker 2,500 m south of the runway threshold at 160 m above runway elevation. Show the runway heading, distance, gear and flap reminders. The marker is guidance only. Accept a safe landing in either runway direction.

Mission success requires all four enemies destroyed, the player alive, landing gear fully down, main wheels on the runway and speed below 25 km/h for 3 continuous seconds. Show MISSION COMPLETE with elapsed time, aircraft destroyed, accuracy, rockets fired, damage taken, landing score, total score and best local score.

Mission failure occurs on player destruction, an unrecoverable crash, patrol boundary timeout or running out of all ammunition while an enemy remains capable of flight. Allow already-fired projectiles and ongoing fatal damage to resolve before declaring ammunition failure. Display the specific reason, show the aftermath for up to 4 seconds and allow an immediate retry with Enter. Do not require an application restart.

### Enemy AI

- Implement explicit patrol, approach, attack, break, evade, extend, regroup, terrain avoidance and disabled states. Give each state entry and exit conditions. Keep decisions reproducible. Stagger decisions so aircraft do not maneuver in perfect synchrony.
- AI uses the same flight integration, aerodynamic limits, damage, projectile simulation and collision rules as the player. It may use continuous control inputs. No teleportation, instantaneous heading changes, unlimited thrust, guaranteed hits or immunity to the ground.
- Predict the target's motion, check line of sight against terrain and cloud density, respect firing arcs, avoid friendly fire and use short bursts. Add limited reaction speed and aim error. Give the player time to recognize an attack and react. No enemy gunfire before the player is airborne.
- Fighters should occasionally overshoot, lose sight inside a cloud, search near the last known position and make another pass. Prevent endless head-on ramming, permanent tail chases, repeated ground impacts and enemies circling outside the playable area.
- An enemy counts as destroyed exactly once when it breaks up, crashes or suffers irreversible structural failure. An aircraft with one damaged engine or a temporary loss of control is still a live target. Remove destroyed aircraft from targeting immediately, while letting the wreck continue its physical trajectory.

## 9. Weapons, hits and damage

Use fictional game parameters consistently. The player has two weapon systems. There is no midair rearming, automatic resupply, target lock or guided flight.

| Weapon | Placement | Ammunition | Behavior |
| --- | --- | --- | --- |
| Guns | Four wing-mounted guns, two per side | 400 rounds per gun, 1,600 total | 12 rounds per second per gun, 820 m/s initial speed relative to the aircraft, one visible tracer every fifth round |
| Rockets | Four rails under each wing | 8 total | One rocket per R press, alternating wings from the outer rails inward, 0.35 s minimum interval, unguided, visible motor flame and smoke trail |

- Guns converge 300 m ahead of the aircraft. Account for the firing aircraft's motion, gravity, projectile travel time and modest dispersion. Each round is a simulated projectile. Use swept segment tests between previous and current positions against moving aircraft, terrain, water and solid scenery. Keep muzzle flashes brief and slightly varied. Emit a few visible spent casings during a burst.
- Rockets inherit the aircraft's velocity, leave along the rail direction, accelerate for 1.2 seconds to approximately 420 m/s relative to the launch aircraft's initial velocity and then coast under gravity and drag. They never steer toward a target. Detonate on impact or expire after 8 seconds. Use a short owner-collision exclusion during separation. Apply direct and distance-based blast damage once per affected component, with a 14 m maximum blast radius. Do not let explosions pass through terrain.
- Vipers fire guns only, with the same projectile behavior, visible tracers and finite ammunition. Give each Viper two guns with 350 rounds each. A hit on the player must come from an actual projectile, collision or explosion.
- Use separate local collision volumes for the fuselage, each wing, tail, each engine and major control surfaces. Transform them with the aircraft. Use a broad phase followed by component-level intersection. Resolve the earliest valid hit. Avoid hits on empty space between the tail, propeller, wing tips and fuselage.
- Give each fighter 100 fuselage integrity points, 55 per wing, 45 for the tail and 50 for the engine. Give the Manta 170 for the fuselage, 85 per wing, 65 for the tail and 65 per engine. Start with 8 damage per gun hit to the struck component and 110 for a direct rocket hit, plus blast damage up to 45 at the center falling smoothly to zero. Do not route every component hit into a second full fuselage hit.
- Below 60% engine integrity, show intermittent gray smoke and reduce power progressively. Below 25%, show dense smoke, occasional flame and irregular RPM. At zero, that engine stops producing thrust. A single-engine aircraft can still glide and attempt a landing. A lost engine alone must not instantly vaporize the aircraft.
- Damage to a wing reduces lift and roll authority on that side. Tail damage reduces pitch and yaw authority. At zero wing or tail integrity detach the affected section, apply the resulting imbalance and allow the remaining body to tumble. At zero fuselage integrity trigger catastrophic breakup. Use the same rules for the player.
- Add persistent bullet holes, chipped paint and scorch decals anchored in local aircraft coordinates. Transfer marks to a detached section when it separates. Impacts should show a brief flash, a directional spray of sparks or small fragments and a short-lived hit marker. A miss over the sea should produce a small splash at the actual impact point.

## 10. Explosions, debris and atmosphere

The player must be able to follow a damaged aircraft from the first hit through the final impact. Preserve its direction, speed and scale throughout the sequence.

- Stage a major explosion with a very brief bright core, expanding orange flame, darker rolling smoke, glowing fragments and a longer drifting smoke column. Light nearby surfaces for a fraction of a second. Avoid a single expanding opaque sphere, identical repeated sprites or an instant disappearance.
- On catastrophic breakup, detach recognizable wing sections, tail pieces, cowling panels, propeller parts and smaller shards. Spawn 3–8 major pieces when the damage warrants it and several dozen lightweight fragments. Do not duplicate parts that already separated. Keep surviving sections attached until they actually fail.
- Initialize each fragment with the velocity of its original attachment point, including angular motion, plus a bounded separation impulse. Integrate rotation, gravity, drag and wind. Large flat pieces should flutter or tumble differently from heavy engine blocks. Retain the silhouette of a falling wreck long enough to see it hit the ground or water.
- At a water impact, produce a tall spray plume, expanding foam ring, ripples and sinking heavy parts. At a land impact, generate dust, dirt, scattered debris, a dark scorch mark and lingering smoke. A low-energy forced landing should look different from a high-speed impact.
- Smoke and contrails from damage and rocket motors remain in world space after emission. They expand, drift with the wind, fade and respond to depth and lighting. Keep engine smoke attached at the source without dragging the entire trail around with the aircraft. Break trails on reset.
- Use bounded pools for rounds, fragments, particles and decals. Prioritize visible nearby events. Fade distant debris and reuse memory without erasing a fresh explosion in front of the camera.

## 11. Vulkan rendering and visual quality

Implement a custom rasterized renderer. Aim for a cohesive, detailed and readable aviation scene in motion, from fine metalwork at takeoff to distant aircraft silhouettes against bright clouds.

### Vulkan foundation

- Create the instance, Win32 surface, physical device, graphics and presentation queues, logical device, swapchain, depth and HDR targets, buffers, images, samplers, descriptors, pipelines, command buffers, staging uploads, barriers, semaphores and fences. Manage memory and resource lifetimes yourself.
- Handle window resizing, minimize and restore, focus loss, OUT_OF_DATE and SUBOPTIMAL. Avoid vkDeviceWaitIdle in the normal frame loop. Enable validation layers in Debug when available. Log and fix validation errors. Release must run without validation layers or an installed Vulkan SDK.
- Use a depth strategy suitable for a camera close to the aircraft and a horizon tens of kilometers away. Prevent distant terrain flicker, runway decal fighting, cloud intersections and clipping of the aircraft in either camera view.

### Light, surfaces and shadows

- Use linear HDR lighting, physically based metallic/roughness materials, GGX specular highlights, Schlick Fresnel, geometric masking and energy conservation. Handle sRGB conversions, normal maps, mipmaps, anisotropic filtering and output color correctly.
- Implement a directional sun, diffuse sky and ground illumination, filtered stabilized cascaded shadow maps and contact shadows near the wheels. The aircraft casts a moving shadow on the runway and terrain. Propeller shadows must remain stable at high RPM. Cloud shadows should move slowly over the islands and water.
- Render local reflections on polished metal and canopy glass using a dynamic environment cubemap centered near the player aircraft. Exclude the player and HUD. Initialize all six faces before the first visible frame and after a restart. Update faces incrementally, prefilter for roughness and prevent obvious seams. Reflections should change as the aircraft banks above land or sea.
- Give the ocean multiple moving wave scales, wind-driven normals, Fresnel sky reflections, a broken path of sunlight, depth-dependent coastal color, shoreline foam and subtle distant whitecaps. Keep distant highlights stable while the camera moves. Dense vegetation should read as groups of trees at altitude and individual trees near the ground.

### Sky and clouds

- Create a procedural sky with a solar disk, horizon haze, atmospheric perspective and altitude-dependent color. Use scattered cumulus with about 35% sky coverage, cloud bases around 650–900 m and tops around 1,500–2,100 m. Leave a clear opening over the runway. Place a prominent cloud bank west of the channel and a second one over the eastern ridge so the player can fly around, through and above them.
- Use real three-dimensional cloud density generated from layered noise, low-frequency shapes and fine edge erosion. Render with a finite number of density samples through bounded cloud volumes or a stack of depth-aware slices. Include directional illumination, self-shadowing, bright sun-facing edges, darker bases, soft depth transitions and wind advection. No flat cloud ceiling, skybox-only clouds or camera-facing opaque cards.
- Inside a cloud, contrast and visibility must decrease gradually. The player's nearby aircraft remains visible. Enemy silhouettes, tracers, smoke and distant scenery are attenuated according to the cloud depth in front of them. Use the same coarse density field for AI visibility. Do not let enemy labels reveal an exact position through dense clouds or mountains.
- Use reduced-resolution cloud rendering, depth-aware upsampling and stable temporal filtering if helpful. Reject history on camera cuts, rapid disocclusion and restart. Avoid ghost trails behind wings and propellers, noise crawling and clouds sliding with the camera.

### Post-processing

- Add restrained bloom, smooth eye adaptation, tone mapping and edge anti-aliasing. Preserve detail in bright clouds, dark undersides and the silhouette of an approaching aircraft. The sun may produce a subtle halo and a few lens flares. Evaluate visibility using depth samples and cloud transmittance. Fade flares when occluded, behind the camera or beyond the screen.
- Keep the gunsight, aircraft edges and text sharp during fast motion. Avoid heavy vignetting, excessive camera shake, full-screen blur and overexposure. Render the HUD after post-processing. Transparent effects must respect opaque depth and composite correctly against clouds, propeller disks, cockpit glass and other particles.

## 12. HUD and menus

Use a restrained aviation instrument style with dark translucent panels, warm white typography, amber highlights, green confirmations and red warnings. Use one consistent custom English font. Give the world most of the frame.

- Top left shows HARBOR PATROL, the current objective and the number of enemies destroyed out of four. Top right shows mission time and score. Keep the top center available for brief event messages.
- Lower left shows indicated airspeed in km/h, altitude above sea level, height above ground at low altitude, vertical speed, heading, throttle and RPM. Lower right shows ammunition, eight individual rocket indicators, gear, flap position and a small aircraft damage diagram with separate components.
- Add a compact heading tape and a small radar with a clearly stated range, player heading, airfield, waypoint and known hostile contacts. Distinguish the selected target by both shape and color. Show last-known contacts as fading uncertain marks when sight is lost.
- Project the gunsight from the aircraft's actual gun convergence point. Keep it aligned in both forward camera views, including during camera lag and bank. Show a separate, subtle lead indicator for the selected visible target within 1,000 m, calculated from projectile travel time, relative motion and gravity. The lead indicator is advisory. Rockets have no automatic guidance.
- Use edge arrows for visible off-screen threats, restrained incoming-fire direction cues and brief hit confirmation. Show STALL, PULL UP, GEAR DOWN, ENGINE DAMAGED, LOW AMMO and RETURN TO BASE only when relevant. Prioritize urgent flight warnings. Never stack messages over the gunsight.
- At 1280×720, 1920×1080, 2560×1440 and 1080×1920, all essential labels and indicators must remain legible, correctly aligned and within the screen. In portrait mode compact or relocate side panels. Add a clean capture mode on F2 that hides nonessential HUD panels while retaining the gunsight, speed, altitude, ammunition and urgent warnings.
- Pause on focus loss and clear held keys. Freeze physics, AI, weapon timers, effects and mission time while paused. A restart resets the aircraft, enemies, weapons, damage, debris, particles, camera, environment history, score and mission state. Preserve the best completed score locally.

### Scoring

Award 1,000 points for each destroyed Viper, 2,000 for the Manta and 1,000 for a successful runway landing. Add a 500-point precision landing bonus if the first main-wheel touchdown is on the runway, within 5 m of the centerline, with a sink rate no greater than 2 m/s and no subsequent bounce. The maximum is 6,500 points. Award each event once. Display gun accuracy as rounds that hit an enemy divided by rounds fired. Report rocket hits separately. Handle zero shots without division by zero.

## 13. Performance, reproducibility and testing

Target 60 FPS at 1920×1080 in Release on an RTX 3060-class GPU during normal flight and combat. Report actual hardware, resolution, settings and measurements. Do not infer frame rate from a recording. Provide adjustable shadow, cloud and reflection quality. Keep gameplay, AI and physics identical at every quality level.

Use frustum culling, spatial partitioning, terrain and aircraft LOD, instancing, batched draws, reusable allocations and asynchronous GPU work. Profile heavy scenes before reducing detail. Preserve nearby aircraft geometry and the readability of smoke, gunfire and clouds. Avoid per-frame heap churn, synchronous GPU readback in normal play and unbounded resource growth.

F3 must show FPS, CPU and GPU frame times when available, physics steps, dropped steps, position, airspeed, ground speed, angle of attack, sideslip, load factor, vertical speed, engine power, gear and flap state, selected target distance, AI state, live projectile and particle counts, active debris, visible triangles and draw calls. Mark unavailable measurements explicitly.

### Required files and commands

1. **build.bat Release** and **build.bat Debug** locate Visual Studio, MSBuild and VULKAN_SDK, compile all shaders and C++ projects from a clean checkout, check exit codes and explain failures in English. Support paths containing spaces and a standard Windows command prompt. Do not require a preconfigured developer shell.
2. **run.bat** launches the Release game and passes through command-line arguments. Place the executable and all runtime assets in bin/x64/Release. Resolve assets relative to the executable regardless of the working directory. The finished build must run with Windows and a compatible Vulkan driver.
3. **tests.bat** runs automated tests without a window or GPU, using the same physics, AI, collision, weapon, damage and mission code as the game. Print individual results and measurements in English. Return a nonzero exit code on failure.
4. **run.bat --benchmark** runs the standardized 60-second graphics benchmark below. **run.bat --captures** saves actual rendered frames for inspection. Implement both switches. Support --width and --height for explicit client dimensions.
5. **README.md** in English explains the game, requirements, build and launch commands, controls, takeoff procedure, stall recovery, landing procedure, project structure, coordinate conventions, flight parameters, AI, graphics techniques, performance settings and known limitations.
6. **RESULTS.md** in English records the actual build, test and benchmark environment, measurements, completed checks, failed checks, unverified items and any simplifications. Include a short checklist against this specification. Keep generated binaries, local records and temporary build products separate from source.

### Automated checks

- Verify coordinate transforms, quaternion normalization, terrain height, runway contact, stable idle, braking, rotation, takeoff distance, climb, stall, recovery, full roll, glide, gear operation, touchdown and ground handling. Check for NaNs, infinities and unphysical energy gain.
- Replay identical input scheduled by physics tick at simulated 30, 60 and 144 FPS. Compare final position, speed, attitude, ammunition, damage and mission events with documented tolerances. Test pauses and a long frame separately.
- Test gun cadence and convergence, ammunition limits, one rocket per press, alternating rails, a high-speed hit on a moving wing, a near miss, terrain occlusion, blast falloff, one-time damage, wing separation, engine failure, asymmetric thrust, debris cleanup and scoring without duplicate kills.
- Test wave triggers, enemy count, target switching, cloud occlusion, loss and reacquisition of sight, patrol warnings, return to base, valid landing, off-runway touchdown, timeout, failure, retry and best-score persistence. Exercise the complete mission state sequence with reproducible test inputs. Clearly distinguish isolated test fixtures from actual gameplay.
- Provide a repeatable flight test that takes off using only ordinary control inputs and the real flight model. Do not replace physics with scripted poses in that test. Measure the Kestrel tuning targets and report deviations.

### Standardized 60-second graphics benchmark

Use the normal renderer, normal assets, default quality, fixed seed and a separate warm-up of at least 3 seconds. Keep the camera behind the player except during the specified cowling segment. Only this benchmark and its screenshot capture variant may use predefined aircraft trajectories or staged combat events. Never use them in the playable mission or as evidence that the AI can fly.

| Measured time | Required scene |
| --- | --- |
| 0–10 s | Full-power runway acceleration, tail lift, rotation and liftoff with moving wheel and runway shadows |
| 10–20 s | Gear retraction, low coastal pass, lighthouse to the right, water reflections and a bank toward the channel |
| 20–30 s | Two Vipers cross ahead, the player turns in pursuit and fires a gun burst with visible tracers and wing impacts |
| 30–38 s | Switch to the cowling camera and follow a smoking fighter through the edge of a cloud, then emerge into sunlight |
| 38–48 s | Return to chase view, approach the twin-engine Manta, fire two rockets and show a hit, an engine fire and asymmetric motion |
| 48–56 s | Major breakup with a detached wing, tumbling engine, illuminated smoke and a water impact visible in the same shot |
| 56–60 s | Bank away above the harbor with the surviving aircraft, drifting smoke and the shoreline in view |

Disable the frame cap where supported and report the actual presentation mode. Record each frame's duration in CSV, mean FPS, median frame time and the 99th percentile of frame time. Exclude warm-up, shader compilation, screenshot readback and file export from the timed result. Benchmark time must use elapsed real time. Run --captures separately and save full-resolution frames at 2, 9, 16, 25, 34, 41, 46, 51, 55 and 59 seconds. Use an original BMP or uncompressed TGA writer if needed.

### Visual consistency and capture for comparison

Also support run.bat --width 1080 --height 1920 for real vertical gameplay. Render directly at that aspect ratio without stretching or cropping a landscape image. In F2 mode, keep the aircraft centered horizontally, leave the bottom 15% clear of essential text and keep speed, altitude and ammunition outside the aircraft silhouette. Use the same camera and control code in normal play and during live gameplay capture. Provide an optional --record-input flag to save player control changes by physics tick and a --replay-input <file> flag to feed those controls back through the normal simulation from the initial seed. Store inputs only, never aircraft poses or predetermined hits. This enables repeatable verification of actual flying.

## 14. Completion criteria

Work in stages within this single request. First produce a working build with a visible aircraft, runway, chase camera, takeoff and landing. Then implement combat, enemies, damage, the complete mission and restart. Finish the aircraft, world, clouds, effects, HUD and optimization. Rebuild throughout. Keep going after the first playable version.

Before declaring the game complete, perform a clean Release build, build Debug, run tests.bat and, when a graphical environment is available, launch the game, test both cameras, fly the mission, check pause, resize, minimize, restore, restart and exit, run the benchmark and inspect the captured frames. Check at least one actual gameplay frame on the runway, in flight, during combat and during landing. Review the images for bad framing, inverted normals, flat silhouettes, clipping, detached effects, unreadable text, excessive bloom, missing shadows and visual discontinuities. Fix visible defects and repeat the relevant checks.

Do not substitute placeholder geometry, static screenshots, prerecorded video, fake telemetry, nonfunctional menu entries or empty systems for required features. Do not silently drop difficult requirements. If the environment prevents a specific check, give the exact reason and continue all independent work.

In your final response, give the executable path, build and run commands, checks actually performed, measured results, remaining defects and missing features. Keep the report factual and in English. The main deliverables are the playable game, its complete original source code and the English documentation.
