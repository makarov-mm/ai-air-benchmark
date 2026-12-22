# Flight mechanics and verification

## Flying the Kestrel

Press Enter, hold W until full power and release W. At about 160 km/h indicated, hold Down for roughly one second, then release. Keep the nose gently above the horizon. Retract the gear with G after the climb is established and select flaps UP with F. At full power, holding Down for too long can trade away the airspeed needed to keep climbing. Unload with a brief Up input if the nose gets too high.

On approach, get lined up early. Set gear DOWN, cycle flaps to LANDING, aim for 150–165 km/h indicated on short final and reduce your descent to 1–2 m/s over the runway. Reduce power and hold B as the wheels settle. Keep the wheels on the pavement and stay below 25 km/h for three seconds. The precision bonus requires the first main-wheel contact within 5 m of centerline, a sink rate at most 2 m/s and no bounce.

## Integrator

The aircraft origin is the center of mass. Local axes are right, forward and up. Multiplication by the attitude quaternion maps body vectors into east, north and up. Angular velocity is expressed in body coordinates. The solver advances linear and angular momentum with semi-implicit Euler at 120 Hz, includes the angular cross product with angular momentum and renormalizes the attitude every step. The game interpolates between previous and current poses. The frame accumulator limits catch-up to 30 steps and counts dropped steps. Paused frames contribute no elapsed time.

All three models share the same integrator in sim.cpp. The Model table holds their mass, area, span, power, static thrust, parasite drag coefficient, aileron authority, tail lever, principal moments and component strengths. Internal units are meters, kilograms, seconds and radians. Power is tabulated in kilowatts. The 3 m/s southerly airflow is subtracted before computing indicated airspeed, sideslip and angle of attack.

| Quantity | Kestrel | Viper | Manta |
| --- | ---: | ---: | ---: |
| Mass in kg | 3,400 | 3,150 | 8,600 |
| Wing area in square meters | 22 | 20 | 48 |
| Span in meters | 11.4 | 10.6 | 18.6 |
| Rated power per engine in kW | 1,250 | 1,130 | 860 |
| Static thrust per engine in N | 10,600 | 9,800 | 9,200 |
| Clean parasite drag coefficient | 0.0217 | 0.024 | 0.045 |

Each half wing samples the local flow at its own pressure center, including angular motion. The lift curve peaks near 16 degrees, then transitions to a separated-flow approximation. Profile and induced drag, engine and propeller losses, flaps, gear and damaged surfaces affect energy. Three spring and damper contacts generate load-dependent tire forces with separate tailwheel steering. Trim estimates lift demand from speed, gravity and bank. Elevator and rudder commands drive tail forces with rate feedback. The keyboard inputs have finite slew rates. The solver does not clamp speed or point the player's nose at targets.

## Opponents and damage

Decisions are staggered with a seeded reaction delay. Fighters patrol in formation, approach an intercept, fire finite bursts through a narrow cone, break away, extend and re-engage. They evade after hits, regroup around remembered positions after losing sight, and override pursuit to clear terrain. The Manta follows the harbor route and circles the channel. The escort leaves station when threatened. The inner loop converts desired direction and speed into ordinary roll, pitch, rudder and throttle commands. Terrain and the coarse cloud field limit vision.

The weapon solver integrates rounds and rockets separately from rendering. A relative segment crosses the target's previous and current local frames. Ellipsoids and segmented boxes represent the fuselage, engines, wing panels, trailing controls and tail. The earliest hit applies component damage. Detached geometry loses its collision volumes. Blast damage tapers smoothly with distance and checks occlusion. Wreckage inherits attachment-point velocity, spins and falls with drag. Live limits are 1,024 projectiles, 4,096 particles, 40 large sections and 64 impact marks per aircraft.

## Measurements

Run **tests.bat** from a Windows command prompt. The checks run the game's C++ simulation without creating a graphics device. The takeoff and input replay tests start from the runway. Other tests deliberately set up specific initial conditions to isolate the behavior being measured.

| Measurement | Measured | Target |
| --- | ---: | ---: |
| Ground roll | 383.14 m | 350–650 m |
| Rotation input | 162.05 km/h IAS | 155–175 km/h |
| Clean one-g lift threshold | 143.58 km/h IAS | 135–155 km/h |
| Landing-flap one-g lift threshold | 119.79 km/h IAS | 110–130 km/h |
| Low-altitude clean maximum | 538.19 km/h TAS | 510–570 km/h |
| Stabilized climb at 278.77 km/h IAS | 17.64 m/s | 14–20 m/s at 280 km/h |
| Aileron rate near 350 km/h | 106.81 degrees/s | 90–130 degrees/s |

The departure test holds W and begins a 113-tick pull when indicated airspeed exceeds 45 m/s. It sends G 290 ticks after the start of the pull and F after 410 ticks. Liftoff occurs at 19.05 seconds. The first Viper passes within 41.86 m in this trial. The trial uses no prescribed trajectory, gunfire or damage. The first enemy fires on its own.

The lift tests search for zero vertical acceleration at the crest of the lift curve in low-altitude inflow. They measure a one-g threshold. A separate high-incidence fixture tests dynamic stall and recovery. The speed test starts near cruise at 85 m and maintains level flight for 52 seconds with feedback on the elevator. Viper and Manta maximum speeds were 518.31 and 355.19 km/h. Their roll rates were 123.75 and 24.76 degrees/s. The climb measurement averages ten seconds after twelve seconds settling.

The timing test feeds the same controls for 7,800 ticks at simulated 30, 60 and 144 frames per second. It requires differences below 0.001 m, 0.001 m/s and 0.00001 radians, with matching mission phase, kills, damage, hits, ammunition and random state. All reported differences were zero. A separate one-second stall in frame delivery produced 30 catch-up steps and 90 dropped steps.

## Full mission check

The separate tools/flight.cpp regression pilot generated checks/patrol.txt using discrete control changes. Each line contains a zero-based physics tick and an unsigned input mask. The recording contains only controls. To view it, run **run.bat --replay-input checks/patrol.txt** from the project directory. This is a computer-flown regression run. It tests the real aircraft, AI, projectiles, collisions, scoring and landing. The benchmark stage code is excluded from this flight.

| Simulation time | Event | Score |
| ---: | --- | ---: |
| 61.38 s | First Viper destroyed | 1,000 |
| 117.83 s | Second Viper destroyed | 2,000 |
| 181.43 s | Manta destroyed | 4,000 |
| 241.81 s | Escort destroyed | 5,000 |
| 417.76 s | Main wheels touch the runway | 5,000 |
| 433.08 s | Precision landing and full stop | 6,500 |

The verified flight finished on tick 51,969. The pilot scored 47 hits from 616 gun rounds, fired no rockets and took no damage. Separate tests exercise rockets, structural failure, engine loss, a gear-up skidding landing and failure conditions.

## Modeling limits

The airframe model uses fixed mass and inertia after firing and damage. Controls, trim assistance, wing sections, propeller efficiency, ground friction and stalls use simplified empirical curves. Damage volumes approximate the skin. Aircraft collisions sweep several points per airframe. The visibility model samples coarse cloud cover and terrain at finite intervals. These approximations can miss narrow features. The AI uses a finite set of pursuit and escape rules, so it can lose contact or overshoot. The deterministic flight recording is sensitive to simulation changes and floating-point code generation.
