# B74.2 steering at 7.4 V

## Live controls

While driving, press **K** to remove the shell and view the steering from above. Physics and controls remain live. Press **K** again to return to the previous camera.

| Keys | Adjustment |
| --- | --- |
| 1 / 2 | Decrease / increase left EPA by one percentage point |
| 3 / 4 | Decrease / increase right EPA by one percentage point |
| 5 | Move the linkage ball between the outer 20 mm and inner 16.5 mm holes |
| 0 | Restore both endpoints to 100% and select the outer hole |

The game reads legacy `GameUserSettings.ini` values under `B74.Steering` until the first save. The board and steering panel share `B74Board.sav`. Automated runs with `-CarpetTest` bypass both user files. Each EPA scales the requested shaft excursion before servo motion. Changing holes keeps the connecting rod length fixed, which may shift neutral. The [Flysky input](Flysky.md) selects `B74::Source::Radio` to bypass local EPA. Both paths enforce the same stops.

## Current calibration status

The PTK-160T uses the 7.4 V reference of 0.06 s per 60° (1,000°/s). Its acceleration, zero additional latency, zero deadband, 13° left and 12.2° right shaft excursions and 14° left and 13° right stops are provisional. The stops stay inside the feasible CAD sweep. Physical interference can occur earlier. The [horn](https://www.amainhobbies.com/protek-rc-aluminum-clamping-servo-horn-black-25tprotek-ptk-7819-bk/p292307) has a 25T spline. The visual model approximates its 31 mm envelope and 3.5 mm arm. Confirm the active outer hole separately.

The [solver](../../Source/RCRacingPractice/B74Steering.h) uses millimetres, degrees and seconds. CAD points come from the neutral Fusion occurrences for 92165 posts, 92169 rack bushings, 92308 ball cups, 92187 hinge pins and 92171 steering blocks. The chassis axes are forward, right and up. Right steering is positive. Each front lower arm follows its own Chaos suspension input. The upper link closes the caster carrier and the tie rod sets kingpin rotation. The tire model uses the resulting axle heading and tangential contact offset. Chaos still traces vertically at the original suspension anchors. This model omits tire load feedback to the servo, flex, stall, backlash and electrical effects.

During a drive, each steering trial fits the tire contact within the installed shock stops. Compression beyond a stop contributes to the bump reaction. A tire that cannot reach the surface at full droop carries zero load. If the requested angle binds, the solver checks the last position at the new travel, finds a reachable angle and refines the stop toward the request. The [geometry bench](../../Tests/b74_geometry.cpp) sweeps the four wheel traces independently. The [Unreal test](../../Tests/b74_geometry.py) checks the imported cups against their studs, the driveshaft ends against the axles and outdrives, and the installed rear pins against the C and D markers through alternating turns.

## Measure the installed car

1. Fit the race battery and normal tires. Record ride height at both ends, toe, radio model settings, trim, steering rate, expo and left/right EPA. Use the same 7.4 V supply throughout. Support the chassis at ride height with the tires free to turn for the low-load sweep.
2. Measure the horn shaft center to the installed ball center, ball height and neutral horn orientation. Record the center-to-center servo rod and tie lengths, rack and arm inserts, ball stud positions, spacers and post locations. Compare with the straight CAD assembly. Photograph the setup with a millimetre reference.
3. Align a camera square to the chassis above the front axle. Mark the chassis centerline and both wheel planes. Measure both signed headings relative to the chassis, including toe. Use a second aligned view perpendicular to the shaft to read the horn. A mark on the horn gives shaft rotation relative to its neutral reference.
4. Sweep from zero to 25%, 50%, 75% and 100% each way. Repeat in reverse order. Record both wheel angles and shaft angle at every position. Stop at the first sign of binding. Record both endpoints independently. Repeat at droop and compression on each side, recording vertical lower outer hinge displacement relative to the reference pose.
5. Film at 240 fps or faster with a synchronized command indication. Record neutral to both locks, both returns, partial steps and both full reversals. Time from command onset until the shaft reaches the target within 0.1°. Record first motion separately for latency. Use repeated small commands to establish deadband.
6. Use one set of runs to update `Calibration` and any verified hardpoints in the solver. Keep a separate repeat for validation. If geometry changes, adjust the corresponding reference meshes so their ball centers agree. Recheck the full travel envelope before raising either stop.

## Validate

Run from the project root with assertions enabled.

```sh
g++ -std=c++17 -O2 Tests/b74_mechanism.cpp -o /tmp/b74_mechanism
/tmp/b74_mechanism
/tmp/b74_mechanism /path/to/independent-measurements.csv
```

Use this CSV header with one measured transition per row.

```csv
from,to,left_mm,right_mm,shaft_deg,fl_deg,fr_deg,ms,fps
```

Commands are signed percentages from −100 to +100. Use zero displacement at the reference pose, positive for compression. Enter the final shaft and wheel angles, elapsed milliseconds and video frame rate. Include every quarter-step destination at reference height, both lock entries and returns, both full reversals, bump and droop. The validator checks wheel error within 1°, neutral toe within 0.25° and timing within 10% or one video frame. The sweep alone cannot establish calibration.

Run the [Windows driving checks](../../README.md#repeat-the-braking-and-steering-checks-on-windows), including the hero, barrier and jump scripts. Finish with a physical Xbox lap. Both input sources share provisional stops. USB input tests do not validate the car’s linkage. Keep mechanical calibration pending until the measured lock, servo timing and driver checks pass.
