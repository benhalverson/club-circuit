# Club Circuit

Club Circuit includes the Unreal vehicle template and a measured B74.2 carpet course. To build a fresh checkout on Windows 11, install Git, Unreal Engine 5.9.0, Visual Studio 2022 17.14 with the C++ game development tools, and Windows SDK 10.0.26100. The project uses the bundled Chaos Vehicles, Enhanced Input and Windows GameInput plugins.

## Run the demo

From PowerShell in your preferred projects folder, run

```powershell
git clone https://github.com/benhalverson/club-circuit.git
cd club-circuit
Start-Process .\RCRacingPractice.uproject
```

Allow Unreal to build the project module on first launch. The editor and game start on `/Game/ClubCircuit/Lvl_Carpet_Editor`. Press **Play** in Unreal to open the track tools. Draw a centerline or choose **Open → Preset · Nor-Cal Hobbies CCW**, then select **Drive**. Press **E** to return to editing. Save your changes with **Ctrl+S** before stopping Play.

From a built checkout, run `.\Play-B74.ps1` in PowerShell to go straight to the track editor in a window that fits the primary display. Use `.\Play-B74.ps1 -NorCal` for the measured test straight.

## Vehicle template keyboard controls

For the original sports car demo, open **Content → VehicleTemplate → Maps → Lvl_VehicleBasic** and press **Play**.

| Action | Keys in `IMC_Vehicle_Default` |
| --- | --- |
| Throttle | W or Up arrow |
| Brake | S or Down arrow |
| Steer left | A or Left arrow |
| Steer right | D or Right arrow |
| Handbrake | Space |
| Toggle camera | Tab |
| Reset vehicle | Backspace |
| Headlights | L |

## Windows smoke test

**Vehicle template check, December 12, 2026.** Before the switch to the carpet editor as the startup level, a fresh checkout opened `Lvl_VehicleBasic` on Windows 11 Home with UE 5.9.0 (build 61469031), Chaos Vehicles and Windows GameInput. The editor reported zero map-check errors or warnings.

In Play, automated Windows key presses drove the template sports car. **W** accelerated it from rest, **A** and **D** turned it in opposite directions, and **S** slowed it from 8.7 m/s to 0.2 m/s on a straight run. The arrow keys, Space, Tab, Backspace, and L were confirmed in the input mapping. Their in-game behavior is unverified.

After stopping Play and closing the editor, `git status --short` was empty. Reopening the checkout from its `.uproject` loaded the same map and left the working tree clean.

## Sketch and drive a carpet layout

Open **Content → ClubCircuit → Lvl_Carpet_Editor** and press **Play**. The blank floor measures 85 × 40 ft. Choose **New** for a named room with custom dimensions. The **Open** menu includes three built-in tracks. Each opens as a fresh editable copy. Use **Save As** to give your version a distinct name.

- **Preset · Nor-Cal Hobbies CCW** uses an estimated 91 × 43.5 ft floor. Open a fresh preset for the six jump sections. Existing saved copies keep their layouts.
  Start leftward on the back straight. Stay on the flat lane or ride the left wall, then turn around the green divider tip at 33 ft. The wall ride spans the left edge with an estimated 3.25 ft rise and rounded ends.
  Climb the short entry after the hairpin, turn right on the tabletop and descend toward the outbound double. The smaller return double lands on a low speed bump. On the front straight, cross the white-taped drop first and the red-faced drop second. Round the single green marker, exit diagonally toward the triangular island and pass between its rounded nose and the short rail to line up for the far-right double.
  The right hairpin and chicane allow at least 8 ft ([ROAR §5.3.2](https://www.roarracing.com/downloads/ROAR_Rule_Book.pdf#page=52)). Choose **Jumps**, select any section and choose **Test jump** to drive its saved approach.
- **Demo · Carpet club** has tight hairpins and two right-angle corners.
- **Demo · Double practice** has a straight lane, one double and a saved approach 5 m behind the takeoff lip.

### Editing controls

- Click **Help** or press **?** to open the drawing guide. Press **?** again to close it. The hint below the tools changes as you draw.
- Click to extend an open centerline. **Close loop** connects the ends after three points. On a closed centerline, clicking empty space clears the selection. Double-click a segment away from existing handles to insert a point.
- Select **Left edge** or **Right edge** to shape that boundary independently. Drag a handle to move it, or select it and press **Delete**. Deleting an open centerline endpoint also removes the edge handles on the discarded segment.
- Pan with the middle mouse button, zoom with the wheel and use **Fit** to see the room again. The status bar measures the lane across the centerline nearest the pointer. It shows the default width if a cross section is unavailable. Red crosses mark conflicts.
- Choose **Start pose**, then click and drag in the direction the buggy should face. **Drive** works on an unfinished section too. Use the Nor-Cal controls below, including **F2** and **Tab**. Press **E** or click **Return to editor** to continue editing.
- **Ctrl+Z** and **Ctrl+Y** undo and redo edits. **Ctrl+S** saves even an invalid draft. **Save As** gives a copy its own identity and stand settings. Save before stopping Play. Local layouts use two alternating generations in `Saved/SaveGames/CarpetLayouts_*.sav`.

### Shape and practice a jump

Choose **Jumps** and select **Double**, **Drop-off** or **Corner tabletop**. For a corner, start with **90° left** or **90° right**. Click at the lip or the entry to the deck. Drag the assembly to move it and enter **Yaw** in degrees. **Attach / detach** snaps the anchor to the centerline and makes the angle relative to the direction of travel. Drag the attached jump along the line. Detaching keeps its pose. **Duplicate** makes a free copy with a new ID and its own attached pieces.

Double-click the jump or choose **Profile**. The graph uses the same scale horizontally and vertically. Drag a yellow handle or enter exact dimensions in feet and inches. **Apply** commits one undoable change. **Cancel** or **Esc** discards the draft.

**Width mode → Fill to rails** extends the carpet and wheel collision to the inside faces of nearby dividers and perimeter walls. This is on for all six jumps in a fresh Nor-Cal preset. The entered widths are minimums. Each side follows the rails independently, and the editor reports the finished entry and exit widths. A rail crossing the minimum width still blocks driving. On a 90° tabletop, match the entry width to the deck width. The top of the exit meets the full deck edge even when you lengthen the deck. **Fixed** keeps the exact widths. Existing saved jumps start in their saved mode, with older versions defaulting to **Fixed**.

- **Double** keeps independent takeoff and landing slopes. Choose **Ramp** for a conventional landing or **Bump** for a rounded crown. **Front slope** is the average angle up to the crown. **Landing length** measures from the crown to the far toe. Adjust **Landing curve** to change the shoulders.
- **Drop-off** rises to a vertical face above flat carpet. The displayed incline uses rise and horizontal run. A curve of 0% gives a straight wedge. Higher values ease the approach at both ends. Choose a dark or red face.
- **Corner tabletop** unfolds the driving path into a side profile next to a plan view. Set the turn from 30° to 150° or drag the exit in plan. Entry and exit lengths, widths and curves are independent. The entry fits the deck width and the exit fits its length. The deck is level. Drag the white rail ends to change the inset, start and extension onto the deck, or switch **Inside rail** off.

Place a rail or green dot fully on a ramp or deck to attach it. Its position follows changes to that surface and its real size stays fixed. Drag it onto clear carpet to detach it. Deleting the jump removes its attached pieces. Red outlines identify unsupported pieces and intersections. Extending beyond lane paint is a warning. Keep jumps inside the carpet and clear of one another and floor barriers.

Select **Set approach** and drag from the desired buggy position toward the jump. **Test jump** starts a manual run. Press **T** for a fresh buggy at that pose, **E** to edit, **Tab** to switch views or **F2** to adjust the stand. The approach moves with the assembly. **Drive** uses the independent start pose. Version 7 opens versions 1–6. Older jumps load as ordinary doubles. Opening a layout leaves its saved copy unchanged.

#### Nor-Cal reference dimensions

The photos, 4 ft and 8 ft rails and available approach clearances give working estimates. Each jump can be edited separately. All three doubles keep their original takeoff profiles, start positions and headings.

| CCW order | Section | Fresh preset |
|---|---|---|
| 1 | Right tabletop | 90° right, 7 in high. The 2.8 ft entry and deck share an 8.05 ft width, including the white rail that continues up the ramp from the straight. The 2.5 ft exit widens to 7.67 ft. |
| 2 | Outbound double | Starts on the level deck at the original position and heading. Widens from 7.70 to 8.54 ft, 7 ft peak gap, ramp landing |
| 3 | Return double | 7.43 ft wide, 4.5 ft peak gap, 6 ft long speed bump with a 4.5 in crown just above the 10 cm boundary |
| 4 | White-taped drop | 8.94 ft at the lip, 4.75 ft run, 4.5 in rise, 4.51° |
| 5 | Red-faced drop | 8.94 ft wide, 4.5 ft run, 4.75 in rise, 5.03° |
| 6 | Far-right double | 7.82 ft wide, 7 ft peak gap, ramp landing |

Use the [Windows carpet checks](#windows-carpet-checks) below with `Tests/jump_sections.py`. Run once for save and reopen, then add `-JumpSectionsReopen` on the next launch. Use `-JumpPreset` to test the original approaches without writing a layout. Add `-JumpLegacy` only in a test directory with a version 6 `Nor-Cal practice copy` from the old barrier test. Look for `JUMP SECTIONS PASSED`. Checks include collision traces, a clean corner and a deliberate cut, the return landing, both drops, raised pieces and **T** retries for all six starts.

Add `-JumpEdges` to drive the buggy along the outside of the corner tabletop and close to both boundaries of each straight. The test also checks the finished collision against the actual rail faces and restores the original approaches.

Run `Tests/jump_views.py` with the same offscreen PIE options to refresh `Saved/Jump62`. Open the [local photo comparison](Tests/jump_gallery.html) in a browser. It reads the original JPEGs from `../norcal images/iCloud Photos` relative to the project. The first view pairs IMG_4794 with the tabletop approach. Choose **Overhead** to check the rail alignment, **Return double → Boundary** for the low bump or **Both drops** for their spacing on the front straight.

For a separate readability check, run the same script with `-JumpMenus -FlyskyFixture`. It clicks **Open**, checks layout names, jump controls and simulated Flysky calibration in both docked and immersive Play, and saves screenshots in `Saved/Jump62`. Look for `JUMP MENUS PASSED`.

### Airborne calibration and repeatability

With all four wheel traces clear, **W** spins the wheels up and pitches the nose up relative to coast. **S** slows them and pitches the nose down. Release the input to let rotation continue. Chaos supplies the axle torques and engine speed limit. Its stock unloaded wheel update skips brake torque and limits free spin. The B74 replaces that increment, uses linear airborne throttle before the motor speed limit and applies the opposite change in angular momentum about local Y at each vehicle simulation step. Contact immediately restores the stock wheel calculation.

Provisional inertia per wheel is 0.2641 kg cm² for a 50 g disk of radius 3.25 cm plus 0.055 kg cm² of drivetrain inertia referred to each wheel. This approximation and the default 26° lip, 45° back, 35° front and 50% curves need real-car evaluation. The test measures changes relative to a matched coast run at each frame rate. Launch pitch and airtime can differ between frame rates.

Run `Tests/jumps.py` with the same Windows PIE arguments as the carpet checks below. Use `-JumpBaseline` for the stock simulation, repeat with `-JumpReopen` to drive the saved layout after restart, and run `-JumpScenarios` for off-center approaches and retry controls. Look for `JUMP COMPARE`, `JUMP CHECK PASSED` and `JUMP SCENARIOS PASSED`. The script logs every rejected launch and fails after five attempts. Compare two runs per input at the same elapsed time before the earliest landing. The separation must exceed the largest within-input pitch spread.

On December 13, 2026 the stock simulation showed no directional separation above repeat noise. With the provisional inertia, the same saved double produced these mean pitch values 0.20 s after all wheels cleared, using two matched passes per input. Positive pitch is nose up. The last column is the largest within-input spread.

| Simulated FPS | Coast | Brake | Throttle | Repeat spread |
|---|---:|---:|---:|---:|
| 30 | 1.80° | −9.10° | 4.14° | 0.0227° |
| 60 | 12.87° | −1.21° | 16.17° | 0.0049° |
| 120 | 10.40° | −4.32° | 14.23° | 0.0013° |

The test samples wheel speeds, suspension contacts, chassis motion and inputs together at the start of each physics step. It rejects takeoffs differing from the first coast by more than 1% in speed or any wheel speed, 0.25° in pitch or 1°/s in pitch rate. Keyboard changes arrive on game frames, so the delay between lift-off and the first changed input varies with FPS.

### Time an open-practice run

Close the circuit and place a start pose. Select **Timing loop** and click in the lane to place or move a stripe between the two edges. The pink arrow shows race direction. Press **R** to reverse the arrow and renumber the splits. Open tracks and layouts without a timing loop remain untimed.

For an infield split, choose **Timing loop → Sector lines**. Click inside the lane to add a numbered line, drag a line to move it or select it and press **Delete** to remove it. If a lane edit makes two stripes overlap, move or delete a conflicting line before driving. Click **Timing loop** to return to editing the main stripe. **Delete** in that mode removes the loop and all its splits. **Undo** restores them. Save the layout to keep your changes.

Choose **Drive**. The first forward crossing starts lap one. The clock uses interpolated physics-step times and checks signed progress around the centerline. Backing over the stripe and immediately returning cannot complete a lap. If you drive back onto the track after leaving the lane or teleport across the circuit, cross the stripe in the arrow direction to start a fresh lap.

Cross the numbered lines in order between their marked ends. **S1** runs from the timing loop to the first line. With two lines, **S2** measures the section between them and **S3** runs back to the loop. Place the lines where your whole racing line fits between the lane edges. Passing outside a line on the Nor-Cal bank misses that split. A marshal keeps the recorded splits and the recovery time counts toward the current sector.

**End Run** or **E** saves the session and shows numbered laps. Each local `Saved/SaveGames/PracticeRun_<id>.sav` contains start and end times in UTC, simulated duration from the first crossing, layout ID and revision, direction, starting setup and lap times. Steering settings are locked during timed runs. The report omits an ordinary unfinished lap. If a cut interrupted that attempt, the report keeps it as invalid and excludes it from the completed count. Out-lap marshals appear separately. `-CarpetTest` uses separate run slots. `ClubCircuit.Carpet.PracticeTiming` covers directional crossings, shortcuts and saved results.

Choose **Timing loop → Valid lap range** to adjust the inclusive 11–240 second default. Save the layout to keep that range. Out-of-range laps, missed splits and interrupted attempts stay visible in orange with their reason and any recorded sectors. They break consecutive sequences and are excluded from all pace statistics, including the best time for each sector in that run.

**Reports** reopens local runs, newest first. Choose **Compare with…** for aligned laps, equal graph scales and highlighted setup differences. The saved settings and range stay fixed after later edits. Older runs show the original setup description and keep their recorded laps. Top 5, 10 and 15 average the fastest valid laps. Best 3 consecutive sums uninterrupted laps. Consistency is 100 × (1 − population standard deviation / mean). A dash indicates insufficient samples. The C++17 test in `Tests/practice_stats.cpp` checks the [Nor-Cal practice example](https://norcalhobbies.liverc.com/practice/?p=view_session&id=25542316).

`ClubCircuit.Carpet.PracticeSectors` replays forward and reverse laps, a marshal and a missed line on the Nor-Cal bank. `ClubCircuit.Carpet.NorCalTimingReplay` assigns synthetic 13.400 s and 14.100 s laps to the Nor-Cal CCW centerline to check interpolation and scoring with one and three lines. These timestamps test the clock and do not measure vehicle performance. Run `Tests/practice_timing.py` with the Windows carpet check arguments below to save and reopen Nor-Cal CCW, then drive through the first split on the back straight.

### Retry a section or marshal a timed run

Select **Section**, click at the approach and drag in the direction the buggy should face. **Test section** works before the layout is finished and on closed circuits. Save the layout to remember the mark. **Delete** removes it. **T**, **Retry** or the assigned radio button puts a fresh buggy at that mark with the same car settings and camera. Jump practice uses its own approach. Section and jump attempts never create lap records.

In **Timing loop**, adjust the remembered marshal delay from 0 to 30 seconds in half-second steps. The default is 3 seconds. Start a timed drive and choose **Marshal** or press its assigned transmitter button. The current lap continues through the countdown. If a crash takes you off track, use **Marshal** before starting a fresh lap to resume from your last on-course position. The time spent off track counts, even if the buggy bounced back onto the lane.

Release steering, throttle, brake and handbrake before the upright buggy returns to a clear spot on the same lane. The run stores the selected delay and recovery events. If no nearby placement is clear, the car stays where it is.

See [radio setup](Docs/B74/Flysky.md) to assign the two controls. For the automated checks use `ClubCircuit.Carpet`, then the PIE arguments below with `Tests/practice_recovery.py`, `-CarpetTest` and `-FlyskyFixture`. Repeat in a new process with `-RecoveryReopen` to verify saved assignments and delay.

### Windows carpet checks

The interaction test times 50 demo handle moves after five warmups. Add `"-CarpetBenchmark"` alongside `"-NullRHI"` below to enforce the local targets of 8 ms median and 16.67 ms at the 95th percentile. Search the log for `Demo drag ms` to see both timings.

Set `$editor` to the path to UnrealEditor.exe and run from the built project in PowerShell. The second offscreen launch verifies the first launch's save and runs the existing driver-stand regression. Both use the separate `CarpetTest` layout slots. The first run resets those test slots and captures both demo views in `Saved/Screenshots/WindowsEditor`.

```powershell
$project = (Resolve-Path .\RCRacingPractice.uproject).Path
$test = (Resolve-Path .\Tests\carpet_editor.py).Path
$common = @("`"$project`"", "-NoSound", "-Unattended", "-NoLiveCoding")
Start-Process -Wait $editor -ArgumentList ($common + @("-NullRHI",
  '"-ExecCmds=Automation RunTests ClubCircuit.Carpet;Quit"', '"-TestExit=Automation Test Queue Empty"'))
Select-String .\Saved\Logs\RCRacingPractice.log -Pattern "Test Completed.*ClubCircuit.Carpet"
$check = $common + @("-EnablePlugins=PythonScriptPlugin", "-CarpetTest", "-RenderOffscreen",
  "-ResX=1856", "-ResY=1000", "-ExecutePythonScript=`"$test`"")
Start-Process -Wait $editor -ArgumentList $check
Select-String .\Saved\Logs\RCRacingPractice.log -Pattern "CARPET .*PASSED|CHECK FAILED"
Start-Process -Wait $editor -ArgumentList ($check + "-CarpetReopen")
Select-String .\Saved\Logs\RCRacingPractice.log -Pattern "CARPET RESTART|DRIVER STAND CHECK|CHECK FAILED"
```

## Drive the Nor-Cal B74.2

Open **Content → ClubCircuit → Lvl_B74_NorCal_Test**, press **Play**, and focus the viewport. Use **W** for throttle, **S** for brake and **A/D** for steering. Stop and press Play again to repeat from the starting line. The carpet fixture has a 10 m straight with meter marks, an orange brake marker at 7 m, and a 90° right turn with a 2 m centerline radius. The lane is 8 ft (2.4384 m) wide.

Hold **S**, Xbox **LT**, or the radio brake to slow down. Keeping it held after stopping keeps the brakes on. To reverse, return to neutral, then press and hold the brake again. If the buggy is already stopped, a single press and hold backs it up. Use **W**, Xbox **RT**, or the radio throttle to drive forward.

Tap **A/D** or **Left/Right** for corrections and hold for tight turns. Keyboard steering builds more gradually at speed. The Xbox left stick controls steering proportionally. Both inputs return smoothly to center.

Press **F1** or **?** while driving for controls, steering and radio help. **Esc** closes help. The track editor’s **Help (?)** also includes these bindings.

Press **N** for [Flysky NB4 and NB4 Pro+ USB setup](Docs/B74/Flysky.md). In setup, use **M** to cycle devices, **P** to choose the model for unidentified hardware, **C** to start or restart calibration and **Enter** to capture each position. Closing setup with **N** cancels unfinished capture.

**U** requests radio control, cancels a pending request or returns to keyboard/Xbox. Both sets of controls must be released for 100 ms before takeover. Startup, calibration and reconnect always leave control with keyboard/Xbox until you press **U**. Check the HUD for the current source.

Press **K** while driving the B74.2 for a live body-off steering view. Use **1 / 2** for left EPA, **3 / 4** for right EPA, **5** to switch horn holes and **0** to reset. Press **K** again to restore the driving camera. Xbox and keyboard share these settings.

### Setup board

Choose **Setup board** in the layout editor or press **F3** while driving a layout. The run pauses. Drag the view to orbit, right-drag to pan, scroll to zoom or pick a camera preset. **Body off** exposes the adjusters while retaining body-on mass. Drag a C marker to move one spring collar or L for a turnbuckle. Choose Both to edit an axle together. Type a value and press Enter, or use the step buttons. Height and camber solve for the same collars and ball-to-ball lengths as the manual controls. Positive camber means top out.

Every edit rebalances the four corners. Ride heights are in millimetres at the underside of the plate at the axle stations, 32 mm either side of centre. A positive collar reading is travel toward the spring cup from Fusion zero.

From the layout editor, **Save Setup** stores the complete setup in `B74Board.sav` and returns to the editor, even on a blank layout. Version 4 reads versions 1–3 with the original Pin Swag and Mezzo tires. Version 3 retains saved powertrain settings. Earlier versions receive the Nor-Cal powertrain defaults. The next drive uses that setup. **Save & Drive** also starts a drive at a clear start pose. During a drive, use **F3** and **Save & Drive** to apply the changes on a fresh start. **Cancel** discards unsaved edits.

The Fusion pivots, shock motion ratios, tire inclination and a force balance at the current mass and center of mass determine the static pose. The 0.8 N/mm reference wheel rate and 9 mm droop / 7 mm bump are from the simulation assets. Collar limits (−2 to +3 mm), link range (±3 mm), spring free seats, tire profile and mass distribution are provisional. The default suspension retains the existing Chaos damping and roll bars. Run `Tests/b74_board.cpp` with C++17 and `Tests/b74_board.py` with `-CarpetTest -BoardFixture`, then add `-BoardReopen` in a fresh process. The fixture uses a separate slot.

### Find a setup and racing line on Nor-Cal CCW

Start with **Setup board → Save Setup** and exit the running project. In Windows PowerShell from the project directory, run

```powershell
.\Optimize-B74.ps1 -Build -Motor Both -Budget 120 -Repeats 5
```

The launcher uses the UE 5.9 editor and its bundled Python. Use `-Editor` to change the default `E:\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe`. Build after changing C++. Each invocation prints a new folder under `Saved\Racing`. It reads the real `Saved\SaveGames\B74Board.sav`, loads the **fresh Nor-Cal Hobbies CCW** preset in memory and leaves the saved board, layouts and practice history in place. The search runs one standalone Unreal process without graphics. The lap times are simulation time.

`-Motor Both` runs two separate studies in sequence with the full budget and repeat count for each. Choose `-Motor 17.5` or `-Motor 13.5` for one class. Omit the option to use the saved wind. The selected motor is fixed for every candidate and control in that study. Both classes retain the saved motor constants, timing and battery voltage. The simulator scales the torque curve and RPM limit by wind. The two selections model the same motor family.

Every timed board has glued front sidewalls, unglued rears, a fitted front bar and **0° boost and 0° turbo**. The saved-board control uses these same conditions. If the saved front bar is missing or marked `?`, the control uses 1.7 mm, the model's reference diameter. The script records the specified Hobbywing XeRun XR10 Pro G3X Stock Spec when the saved Hobbywing model is unknown. It leaves mechanical motor timing alone. Use the [Hobbywing manual](https://www.hobbywing.com/en/uploads/file/20241106/c7d3c7445c6c46a653755be1f5e0b710.pdf) to check zero timing on the physical ESC. Item 4A and item 5A should both be 0°, with a slow red blink at neutral. App punch and response values do not translate directly to Hobbywing rate numbers.

Open `report.html` in that folder. Compare the actual paths, scrub the lap or jump to a sector or ramp entry. The setup table distinguishes the changes to make on F3 from the resulting settled measurements. Double-click **Drive.cmd** beside the report to drive the selected setup with its measured line in Unreal. The equivalent PowerShell command uses the printed folder name.

```powershell
$winner = '.\Saved\Racing\<session>\winner.json'
.\Optimize-B74.ps1 -Practice $winner
```

Drive normally. Cyan follows the recorded buggy, including its jump arcs. Red marks brake requests above 5%. Ending the run removes the guide. The drive uses a copy of the selected board and any saved Flysky calibration in a separate `Saved\Racing\Practice\<session>\Saved` directory. Changes and run reports in that window stay there. Close it before starting another search.

Use a linear Flysky simulator profile for the closest match. The test driver applies the board's endpoints once. Live USB input already includes transmitter settings, and the sim normalizes the recorded calibration range. With a [full-travel calibration](Docs/B74/Flysky.md), set the transmitter endpoints **after** calibration. Recalibrating with reduced travel maps that endpoint back to 100%. Press **N** and check the steering and trigger readings at full travel against the report. Release the controls before pressing **U**. Keyboard and Xbox use a different ground throttle curve.

To refine a result, run `.\Optimize-B74.ps1 -Resume $winner -Budget 30 -Repeats 5` with the same saved board and preset. A `checkpoint.json` from an interrupted search works too. This starts a new search seeded with the previous targets and setup. It retimes the starting point. The default random seed is 74. Use `-Seed` to explore other adjustments.

Refinement tests the saved car against the faster line, checks speed and gearing, varies trigger timing in flight and tries reverting individual setup changes. A more forgiving control path lets both boards attempt the same targets if the quicker path is too tight. When the fastest line lacks a complete control group, the report links to a separate setup comparison if one qualified. To try that combination, pass its `comparison\winner.json` to `-Practice`. Its setup and racing line can both differ from the overall winner.

For the longer hardware sweep use `-Budget 450` or more per motor. Check `setup-tests.csv` for the actual trials, rejected fits, target hashes and settled wheel-center spacing. The search includes nine front bar diameters from 1.3 to 2.1 mm, all 36 combinations of 4.5–7 mm hexes in 0.5 mm steps, all 16 front and rear axle height pairs, A/B front and C/D rear arm inserts and four ESC controls. A hex value applies to both wheels on that axle. Axle insert changes request a corresponding ride-height correction. Check the resulting camber and toe. The pill coordinates are board settings. The simulation uses a provisional 0.5 mm step. Check the [B74.2C kit manual](https://img2.associatedelectrics.com/pdf/cars_and_trucks/RC10B74.2/CE_Team/90044_RC10B742C_CE_Kit_Manual_1_17_2025.pdf#page=26) before transferring an insert orientation to the car.

For a three-page **TrackGuide** with both racing lines, ramp entries and setup diagrams, use the two successful study folders printed by the launcher. The guide checks the measured lines and requires both studies to use the same saved board, the fresh preset and the stock XR10 Pro G3X. Substitute the two session IDs below.

```powershell
$python = 'E:\UE_5.9\Engine\Binaries\ThirdParty\Python3\3.13\Win64\python.exe'
& $python -B .\Scripts\race_guide.py '.\Saved\Racing\<session-13.5>' '.\Saved\Racing\<session-17.5>' --output .\Saved\Racing\TrackGuide.html
```

Open the new HTML file in a browser and print to PDF using Letter paper, landscape orientation and no headers or footers. Choose a new output name when updating the guide. The timed lap drawn on each page is the actual run closest to the group median.

To test the airborne controls separately, close the guided drive and run

```powershell
.\Optimize-B74.ps1 -AirCheck $winner -Repeats 2
```

This runs 54 unscored jump tests per motor. Each double gets the same approach for left, center and right steering crossed with coast, full throttle and full brake. The command changes on the controller update after all wheel contacts disappear. The script checks that the approach and lift-off samples match and the driver holds the requested input until first tire contact. It reports angles at 200 ms and compares every airborne sample.

Open `air-controls.html` in the printed session folder. Choose a jump and repeat, then compare trigger inputs or select steering at a fixed trigger position. Scrub through pitch, roll, heading, the two front-wheel angles and wheel speed. The viewer links to `air-controls.csv` and the individual `flight-*.csv` files. The existing model applies the reaction from a change in unloaded wheel speed about the pitch axis. Turning the front wheels in these tests gave no measurable airborne change in chassis roll or heading. A steered tire can produce a lateral force after contact.

#### What the lap times measure

- The [trial-and-reward idea](https://www.youtube.com/watch?v=1AGVABna3xQ) is implemented as a seeded search. The driver follows a smooth line, regulates speed and adjusts pitch with the trigger in flight. Progress guides recovery until the first clean lap. Quicker clean laps guide subsequent trials.
- For an exact course match, `Scripts/norcal_ccw.json` supplies a previously trained reference for each motor. Each row contains world X, world Y and target horizontal speed in cm and cm/s. The optimizer tries changes on either side of each targeted corner and tests earlier and later braking. It combines promising changes from different sectors and drives another full lap to evaluate them. The initial targets came from Unreal trials guided by the Friday Expert 13.5 4WD A Main and Q2 recordings. Visible landmarks informed apex choices, landing direction and the diagonal after the drops. LiveTime supplies the official race times. Counting frames estimates intermediate splits. The 17.5T study uses the same footage as a line reference. Only the Unreal practice clock scores simulated laps. On unrecognized geometry the planner generates new targets from the course, with separate flat and bank options.
- Other board changes include the pinion, shock and diff oils, shock mounts, rear link holes, steering rack holes, front inner spacers, toe trim, battery position, ride height, camber, rear tread, inserts, center drive, slipper adjustment and transmitter endpoints. Toe trim is an input. Check the resulting toe-in on the settled board. The board solver sets collars and links on both sides. The optimizer rejects invalid fits and checks the setup applied to every timed buggy. It leaves the carpet, grip coefficients, motor constants, battery voltage and practice clock intact.
- The simulation uses a fixed 120 Hz game clock and the project's 240 Hz physics substeps. The timing loop is at (46, 4) ft on the main straight. Four splits make five sectors. The practice clock and separate gate replay check validation times. A missed split, course interruption, rollover, stall or barrier overlap disqualifies a trial. The optimizer also checks all six jumps in order and requires a clear gap and first wheel contact over the landing ramp on each double. The swept tire envelope must also have positive clearance between recorded physics samples. An inconclusive clearance bound excludes the lap from recommendations. A lap that passed the practice clock but failed an optimizer check keeps its time and `practice_valid` flag in `trials.jsonl`.
- The budget covers training attempts. Use at least 7 per class for the additional shared-line comparison and a larger budget to explore new corners and hardware. Each validation repeat starts a fresh car and requires a clean warm-up followed immediately by a timed lap. Five repeats use the nominal start and paired perturbations of ±1.5 and ±3 cm, ±0.25° and ±0.5° yaw, and ±0.8% and ±1.6% steering response. Every contender faces the same variants. The original is the script's initial pace on the saved board. **Line only** uses the selected targets on that board. A setup-only delta requires clean runs on both boards.
- Only complete validation groups can win. When both groups finish, a challenger must win a majority of pairs. Its median advantage and median paired gain must each reach the larger of 0.010 s and the median absolute deviation of the paired gains. A resumed or supplied reference stays in place unless another eligible combination also beats it on that test. Among those improvements the lowest median wins. This is the best tested combination within the search budget. Track dimensions, tire response and unmeasured hardware limit transfer to a physical buggy.

`line.csv` is the simulated validation lap nearest the winning median. It contains Unreal coordinates in cm, horizontal speed and target in m/s, steering and trigger fractions, ESC outputs, body and front-wheel angles, and wheel contact bits (FL, FR, RL, RR from low to high). `targets.csv` lists the requested X, Y and speed in cm and cm/s. Inertia, steering response and flight make the driven path differ from these targets. `baseline.csv` uses the same start variant when the original finishes all repeats. If the line-only control differs from the original and passes every repeat, `matched.csv` captures that same variant. The validation folder keeps the warm-up and flying traces separately.

The wheel traces also include angular speeds, loads, bar forces and the projected tire envelope. The `landing_mask` stores four bits per jump in track order. For zero-based jump index `j`, `(landing_mask >> (4*j)) & 15` identifies tires whose contact points are within that landing ramp. A double needs a tire inside the landing footprint on the first contact sample with the chassis over the ramp. Bouncing onto it later fails the test.

`B74Board.sav` is a separately exported and reloaded board. `winner.json` records the policy, settings, measurements and jump checks. The launcher checks the recorded targets before resuming and the measured line before driving. Keep the session files together in their original directory. `track.json`, `trials.jsonl`, `summary.json` and `validation\` retain the evidence, including failures. No setup is exported if every validation group fails.

Run the offline checks with `python -B -m unittest discover -s Tests -p "test_race*.py"`. A short Unreal smoke run is `.\Optimize-B74.ps1 -Build -Budget 2 -Repeats 2`.

### Load from ChassisNotes

1. Open **Setup board → Load from ChassisNotes** and choose **Sign in with a passkey**. Approve the prompt for the site shown on the board. The embedded ChassisNotes page handles authentication. An active browser session opens your garage automatically. Choose **Sign out** to end it.
2. Choose an owned car, then **Current** or another saved setup. If a compatible B74.2 has no saved setups, the board previews the stock 4WD defaults. If it has saved setups but none is current, you can choose the defaults or any saved setup. Check the car, setup, version, track, surface and source link before applying.
3. Each import starts from stock B74.2 settings. Review the imported values, stock defaults and anything left out. A spacer needs a mounting point. Shock oil in cSt needs a manufacturer's wt conversion. The board checks mechanical fit and settles the buggy before allowing **Apply working copy**.
4. Adjust the working copy and choose **Save & Drive**. **View source** shows the imported response, including notes, raw values and unmapped fields, even offline. The viewer displays legacy motor units as **T**. Board save version 9 reads older saves and keeps the exact original response separate from local adjustments. The sim only reads garage records.

Check the motor shown in review. ChassisNotes can supply the winding separately or at the end of a product name such as **Team Powers Actinium 13.5T**. A separate winding takes priority when the two disagree. Review flags the conflict before you apply. If the sheet lists multiple conflicting windings with equal priority, review shows the stock 17.5T and a warning. Part numbers such as `TP-135` stay in the model.

The editor and game default to `https://chassisnotes.com`. For local development, launch with `-ChassisNotesLocal` to use the existing `rc-mech` worker (`pnpm worker:dev`) at `http://localhost:8787`. Board fixtures default to localhost. Shipping always uses production. Use a passkey registered for the selected site in **ChassisNotes → Settings → Passkeys**. Local and production use separate browser profiles.

Run `ClubCircuit.Carpet.ChassisNotes` for browser navigation and response mapping. Run `ClubCircuit.PIE.ChassisNotes` with `-CarpetTest -BoardFixture -RenderOffscreen` for the fixture import and Nor-Cal Hobbies CCW drive. Repeat in a fresh process with `-ChassisNotesReopen` to check the saved copy and original. Add `-ChassisNotesBrowser` to check the local page and passkey support. For interactive testing run with `-ChassisNotesLocal` in a visible editor, approve a local test passkey and verify the garage opens. This test uses a separate test profile and signs out after checking the available cars and setups.

### Geometry and alignment

Open **F3 → Geometry** to inspect the car with the shell off. Choose **Front** or **Rear**. **Both** displays the left value and writes the entered value to both sides. Choose **Left** or **Right** for an asymmetric setup. A marker selects one side and scrolls to the corresponding control. **I/O** mark the inner and outer camber mounts, **R/P** mark the rack and steering plate, and **A–D** mark the arm blocks.

The readout compares the last two settled poses. WB is the distance between axle midpoints. Track is wheel-center spacing. Roll center is the average of the two projected heights. Caster is the inclination of the solved kingpin in side view, including the installed chassis geometry. The outer shaft reading is the bend per joint at the wheel.

Toe is positive inward on either side. Use **Suspension → Toe** to target a measured reading at neutral. The board solves for the selected side or both sides. **Geometry → Toe trim** sets the underlying adjustment. Front trim changes the reference tie length using the fitted rack and plate. Moving a mount or changing ride height can change the measured toe again. Steering stops at a reachable angle if the linkage binds. **Suspension** also adjusts the collars and links. Use **Shocks** to select shock holes.

| Setting | How to enter it |
|---|---|
| Arm inserts | Each block uses a 5 × 5 grid. Enter −2 through +2 from center for each axis. Positive is outboard or up, mirrored by side. |
| Shim and rear hub | Enter displacement from Fusion in mm. Positive moves forward. The shim moves the arm. Rear hub spacing moves the hub, axle and link pickup together along the outer pin. |
| Wheel hex and axle | Enter width in mm and axle location 0–3. The reference is 5 mm front, 6 mm rear and location 3. |
| Camber links | Front uses columns 1–2 and rows 0–2 from the top, sharing the original stud controls. Rear inner and outer holes count from 1. **Outer stack** raises the stud along its axis. Rear **Link mount** spaces the entire bracket inboard. Fusion uses 2 mm on each. Reverse changes the stack direction. |
| Steering | Select rack hole 1 or 2 and enter plate offset and absolute rack and plate stacks in mm. Fusion has 3 mm under each rack stud and 0 mm on the plates. |
| Anti-roll bar | Enter diameter in mm, 0 to remove, or ? for the original Chaos demand. |
| Arms and towers | Enter the measured drop of the lower shock mount or lift of the upper mount from Fusion in mm. Positive values increase shock extension. The board recomputes preload, motion ratio and travel. Enter part IDs separately for comparison. |
| Differential and shaft | Select a front diff rise of 0 or 2 mm, or a rear rise of 0–3 mm. The outdrives follow this setting. ? uses the Fusion position. CVA models a single outer joint. DCV splits the bend across two ideal joints. Other axle labels use CVA motion. |

**Save A/B** stores geometry including the front studs. **Load A/B** applies only those settings to the draft. **Fusion geometry** resets those same fields. **Save & Drive** commits the whole car. Version 8 reads v1–6 with their original links, collars and studs. Version 7 board saves and geometry slots receive the Fusion arm, tower and rear bracket dimensions. A v7 zero outer or rack stack retains the factory spacers that were built into the old meshes. A v8 zero leaves that mount bare. Comparisons leave incomplete historical records intact.

**Island 2024** applies geometry from [Jovy Levin’s June 9 B74.2 sheet](https://img2.associatedelectrics.com/pdf/cars_and_trucks/RC10B74.2/setup_sheets/B74_2_2024_Levin_JC_Summer_Carpet.pdf) and sets front toe to 0° at the current settled height. It keeps the existing rear toe trim, collars, camber-link lengths, shock packages, tires and electronics. Then choose **Set 11 mm ride · −2° camber · 0° front toe** to adjust the collars, camber links and tie rods together. This also works on other hardware if all targets are reachable. An unsuccessful fit leaves the draft unchanged. Use **Cancel** to discard the preview.

The 0.5 mm insert pitch, 40 mm block span, unmeasured hole offsets and rear arm/hub displacements are provisional. The bar model assumes equal material and lever length, scaling the existing front and rear demand by the fourth power of diameter relative to 1.7 and 1.9 mm respectively. The simulation still limits transfer to supported wheel loads. Neither flex nor driveshaft losses are inferred from part numbers.

Run the standalone C++17 test in `Tests/b74_geometry.cpp`. With `-CarpetTest -BoardFixture`, `Tests/b74_geometry.py` exercises both geometry slots, invalid values, saved readings, rear steering and the Island preset through alternating turns in PIE. These tests reset test slots only.

Run `Tests/b74_corner.py` with `-CarpetTest -BoardFixture -GeometryMatrix` to check front anti-roll bar transfer. At the same entry speed and steering input, the test compares the measured wheel-load change against the original Chaos demand for at least 20 matched, unsaturated physics steps. Look for `B74 BAR TRANSFER PASSED` with multipliers near 0, 1 and 1.56034 for a removed, 1.7 mm and 1.9 mm bar respectively. The four 60 FPS Nor-Cal runs then check the 90° turn and hairpin with stock geometry, rear toe, the front bar removed and a heavier front bar.

### Carpet tires

Choose **Tires**, then **Front** or **Rear**. The front choices are pink Pin Swag LP Wide (4062-101011) and [pink Fuzz Bite LP 4WD](https://blog.jconcepts.net/2022/03/jconcepts-new-release-fuzz-bite-lp-4wd-front-pre-mounted/) (3108-101011). The rears are yellow Mezzo (U6891), yellow Mini Dart (U6835) and [pink Fuzz Bite LP](https://blog.jconcepts.net/2021/12/jconcepts-new-release-pre-mounted-pin-swag-and-fuzz-bites/) (3152-101021). Part numbers identify the reference assembly. Each axle keeps its own compound override, insert, wheel, preparation and sidewall glue when changing tread.

Use **Save pair A** and **Save pair B** to keep two sets of front and rear tires. These buttons save immediately. **Load A** or **Load B** changes only the tires in the working setup. Choose **Save & Drive** to apply them.

Select a named insert or wheel to keep that part when changing the tread. The [Pin Swag reference](https://jconcepts.net/pin-swag--wide-2wd-front--pre-mounted) uses a scalloped insert and 3347W wheel. The [Mezzo reference](https://www.racing-cars.com/wheels-tyres/mezzo-tyre-rear-yellow-pre-glued-pr-u6891) uses a Tubby insert and Schumacher 12 mm wheel. These identifiers describe the setup. Their individual force responses and physical fit on the B74.2 have not been measured.

**As listed** uses the specified compound. **As supplied** follows the reference product's insert or wheel. **Firm** and **Flex** are simulation options. The firm compound and scrubbed preparation adjust the combined force limit. The insert, wheel flex and sidewall glue change cornering response. The tire shape, diameter and mass remain fixed. Surface grip stays independent. The model uses provisional ratios. Only the tendency of fresh Fuzz Bite rears to slide more than Mezzos with the same Pin Swag fronts comes from driver feedback. Compare Mini Dart and Mezzo on track.

Run `Tests/b74_tires.cpp` with C++17. Run `Tests/b74_tires.py` in PIE with `-CarpetTest -BoardFixture` to reset the test board, reload both axles and compare rear slip through the flat Nor-Cal 90° turn. The fixture logs each pass and removes the test board save on success.

### Power & Electronics

Select **Power** for a top view with the shell removed. Click **M** for the motor, **E** for the ESC, **S** for the servo and **B** for the battery. Drag **B** or a numbered ballast tile up to move it forward. The panel reports spur / pinion, final drive ratio, rollout per motor revolution, unloaded wheel RPM, static loads, ride height and camber. The center of mass is in millimetres forward, right and up from nominal ground at the axle midpoint.

Under **Motor**, enter `13.5` or `13.5T` in **Winding** and press Enter, or use **− / +**. The board shows **13.5T** and updates the motor label immediately. With the stock manufacturer and no known model, the label reads **Team Powers 13.5T**. If a pasted product name includes a different winding, the board asks you to edit **Winding** separately and leaves the draft unchanged. The HUD and run reports use the same label. Older setups and runs keep their recorded numeric winding even if a product name contains a different suffix.

The NB4 Pro+ supplies its own EPA, dual rate and expo. In-game endpoints apply to keyboard and Xbox. The ProTek 160T starts at 7.4 V with the PTK-7819-BK outer hole. Servo response scales provisionally with the independent BEC voltage. Radio and ESC reference fields accept external setup references. Enter **?** for an unknown ESC setting. Bracketed values are simulation defaults.

The starting 17.5T, 30° and 7.4 V scale the existing 0.18 N·m and 19,000 RPM curve at unity. Wind, voltage and timing change the torque and RPM scales. Boost ramps with motor RPM and turbo activates at full demand. The board calculates unloaded wheel RPM at steady full demand with no voltage sag. Punch and response affect how quickly the motor gets there. Drag brake applies at neutral. An active brake command uses the maximum brake setting scaled by the command. Punch limits rising throttle and response sets a smoothing time in milliseconds. The optional pack resistance uses an estimated 40 A stall current, limited by capacity and C rating when known. The zero-resistance fallback preserves the baseline. These settings are provisional pending measurements.

The 95.8 × 46.5 × 19.8 mm Cayote 2S LCG pack defaults to the position of Fusion part 9. **Fusion position** resets its offset. The 2.5 mm stop washers must clear the right guard at 64.204 mm and the front post at 170.064 mm. The simulated travel is −4.10 to +0.88 mm. The provisional 200 g pack is included in 1,620 g. The model subtracts that pack before adding the configured one and shifts the diagonal inertia about the new center of mass. **Ballast** supports four provisional 12 × 10 mm tungsten tiles on the outer pack shoulder or left chassis pad. Tile offsets are relative to each mounting area.

### Powertrain Test

If the car pulls with the steering centered, check the signed front wheel angles and cross weight on **Test**. Positive angles point right. Cross weight is the share of the static load carried by the front right and rear left tires. Matching ride heights can still leave the diagonals uneven.

**Preview factory alignment** restores all four collars and camber link lengths, toe trims, the front inner stud positions and spacers, and the outer servo horn in the draft. It preserves the rest of the geometry. Use **Geometry → Fusion geometry** for a full geometry reset. It keeps the fitted shocks, tires, ballast, powertrain and endpoint settings. **Cancel** discards the draft. **Start / Repeat Pass** saves it over the current setup.

Select **Test**, choose **Accel**, **Brake** or **Coast**, then **Start / Repeat Pass**. This saves the draft and loads the existing Nor-Cal straight while retaining the layout. Let the buggy settle, then drive straight from rest. Acceleration ends at 10 m. Brake and coast take over longitudinal input at the first physics sample across 7 m. The clock interpolates marker crossings and the 0.05 m/s stop threshold using the elapsed physics interval. Peak RPM records the highest motor speed reported by the Chaos engine. The simulation uses the flat runoff past the 10 m stripe. Use less throttle if you reach the end wall before stopping.

The test keeps the launch controller’s endpoint policy for the pass. Keyboard and Xbox apply the saved endpoints, including brake EPA during automatic braking. Flysky uses the transmitter’s processed input and skips the local endpoints. The automatic command at 7 m requests full braking from the ESC on a Flysky launch. USB input does not expose the transmitter’s programmed endpoint values. Changing controllers or losing USB acquisition leaves the original policy in place.

The comparison shows the launch controller and flags a change during a pass or a different controller between passes. For local inputs the last throttle or brake key or trigger identifies the controller. Older passes show Unknown. Each ballast tile counts as one change and empty slots ignore position and mount.

The comparison opens after a pass. **Edit Setup** returns to Power. Change just the pinion to 26T, then repeat. Restore 25T for the brake tests and match the 7 m speed within 0.05 m/s. The table flags differing grip, speeds, test modes and multiple changes. Leaving with **E** records an interrupted pass. An excursion or insufficient stopping room gives a partial result. **Clear Comparison** removes the two local results in `PowerPass.sav`.

Run `Tests/b74_power.cpp` with C++17, the `ClubCircuit.Carpet.Powertrain` automation check and `Tests/b74_power.py` with `-CarpetTest -BoardFixture`. Include `-FlyskyFixture` for a simulated USB disconnect during braking. Add `-PowerReopen` in a fresh process to verify persistence. The first run resets only the board and comparison test slots.

Run `Tests/b74_straight.py` with `-CarpetTest -BoardFixture -FlyskyFixture` for five stock passes per input and throttle level (25%, 50%, 75%, 100%), plus a throttle release at 3 m. It uses W with local throttle EPA and a simulated Flysky trigger. It checks lateral displacement at 1, 3, 5, 7 and 10 m against a 5 cm limit. The test uses the board, comparison and radio fixture files.

### Front inner studs

Select **Both** for a paired change or pick an **S** marker to select that side. Choose the top, middle or bottom bore and use **+ 1 mm spacer** or **− 1 mm spacer**. The front panel shows both stacks before and after. The collars and ball-to-ball link lengths stay fixed. Recheck height and camber before deciding whether to readjust. Mount changes persist with the board. Version 1 setups open on the top holes with no spacers.

The 92314 tower's installed inner column has three bore centers 0, 2.6284 and 5.1426 mm down its plane. A spacer follows the 91048 stud toward the back of the car and slightly down. The simulation permits 0–3 one-millimetre washers per side. This is a simulation range. The upper link constrains the upright at each travel sample. The front-view instant center sets the vertical reaction to lateral tire force from the preceding physics step. The tire model uses the inclined contact point and nonnegative wheel load. Spring, tire and load-transfer magnitudes remain provisional.

The B74 uses the suspension trace to distinguish a tire still touching carpet during rebound from a tire in the air. The anti-roll bar shifts load between supported tires on an axle. That shift is limited by the unloading tire’s available normal force and applies equally to chassis roll and tire grip. If the linkage cannot close, the stock spring and damper remain subject to the same load limits.

For a driver check, repeat the same flat Nor-Cal 90° turn and hairpin from the stand before and after adding 1 mm on both sides. Keep tires, track grip and the rest of the setup fixed. Watch which tire leaves the carpet on exit, where it comes back down and whether a faster pass on the same line rolls the car. Brush the divider on a separate pass. A slide or a briefly unloaded tire alone does not establish visible lift.

Run `Tests/b74_corner.py` with `-CarpetTest -BoardFixture`. It resets only the B74 board test slot. The 60 FPS passes include two repeats at 500 cm/s, a 550–700 cm/s stress sweep and a separate rail brush. The paced runs at 30, 60 and 120 FPS vary the approaches as well as the straight-line demand. For each `B74 MATCHED` pair, the test checks the setup loaded by the car, grip at every loaded tire and measured entry speeds within 5 cm/s. It interpolates the entry and exit crossings and compares the gates and positions every 0.1 ft along the driven path within 0.5 ft. If either car rolls, the comparison includes completed turns and the shared approach through the rollover. `B74 UNMATCHED` gives the reason a comparison failed or a turn was missed.

`Saved/CornerExits.csv` records each physics step. Side −1 is baseline, 0 paired, 1 left, 2 right. The `hits` column retains the collision count when each batch of physics steps arrived. Inspect `contacts`, wheel loads in N, effective grip and the fitted tire clearance in `bottom_mm`. The `mesh_mm` columns contain rendered tire clearance only on the step whose suspension pose was displayed. Both measurements bound clearance above the flat floor from below using a 32.5 mm radius and the full 25 mm front or 36 mm rear width. This accounts for the lower shoulder of a tilted tire. A clean pass completes both turns in order with the suspension solved, no rail contact or rollover, chassis origin below 2 cm and surface slopes below 1°.

Lift requires at least 25 ms of lost trace contact while another tire supports the car, with both fitted and visible clearance above 3 mm on exit. The log gives the wheel index (FL, FR, RL, RR from zero), trace loss and first qualifying visible frame in seconds, and visible clearance in mm. Recovery needs all four wheels loaded for 25 ms and both clearances back within 3 mm.

The test counts a flat rollover at 90° after a confirmed lift. If all wheels lose support, the car must already be rolling toward that side and continue rotating in the same direction. The test allows up to 25 ms from the last supported sample before takeoff, including when contact first disappears at 90°. Touching down cannot extend that window. Other airborne events require fresh evidence of lift.

Handling remains inconclusive until both setups show a clean recovery and a faster roll on the same line in each turn. Each turn needs a common frame rate and approach across both setups. Run `python3 -B Tests/test_b74_corner_metrics.py` to check these rules independently of Unreal.

The [mechanical steering model](Docs/B74/Steering.md) drives the front wheels through a ProTek 160T at 7.4 V, the PTK-7819-BK horn, both bellcranks, rack and fixed-length rods. The shaft travel and servo motion are provisional pending measurements on the assembled car.

### Driver’s stand

Play starts on the stand. The loaded buggy setup appears in the upper left. The camera holds its orientation while the chassis stays inside the central rectangle. Outside it, the camera pans or tilts toward the crossed edge. **Tab** switches between the stand and the buggy’s chase camera.

| With **F2** stand settings open | Adjustment |
| --- | --- |
| Left / Right and Up / Down | Move across or forward and back within the trackside area |
| Page Up / Page Down | Raise or lower eye height |
| Horizontal FOV | Widen or narrow the lens |
| Region width / height | Change how far the buggy can move across the screen before the stand follows |
| Reset to level defaults | Restore this level’s authored stand position, height, FOV and region |

WASD and existing controller bindings remain active during adjustment. Press **F2** again to hide the outline and restore arrow-key driving. The game saves changes on key release or slider release in the local `DriverStand` SaveGame. Each map has its own entry. To author another stand, place one `/Game/ClubCircuit/Stand/BP_DriverStand` at floor height, point it toward the course, and set its defaults and travel limits in Details.

### Inspect the buggy

While stopped in either view, press **I** to inspect the B74.2. Drag with the left mouse button to orbit and scroll to zoom. **B** removes the shell, **V** swaps the body and wing, and **I** resumes driving. See the [B74.2 asset guide](Docs/B74/README.md) for the Blender source, in-game views and performance tests.

### Stand framing at the brake marker

![B74.2 crossing the orange 7 m brake marker from the driver’s stand](Docs/DriverStand.png)

The capture uses an eye position of (260, −540, 170) cm, a 65° horizontal FOV and a 35% × 25% region. At the 7 m marker the camera was pitched down about 12°, with yaw 62° and level roll. The two green foreground dots mark the near edge of the measured straight. The white edges lead into the far turn.

In the 0:21 GoPro frame, green dots sit closer to the bottom of the image, several lanes cross the foreground and the far wall meets the carpet roughly three-fifths of the way down. In the sim capture that boundary is about one-third of the way down. The fixture models one straight and turn. The GoPro sits above the driver’s eyes and rolls with their head. The 1.7 m eye height is provisional, and the driver judges the framing. [GoPro footage at 0:21](https://youtu.be/JKCBFZr8hhI?t=21)

### Nor-Cal setup

The level spawns `BP_B74_NorCal`, the local setup for the Team Powers 17.5T at 30°, Hobbywing ESC, 25T pinion and 72T spur. The single-speed reduction is 2.88 × 2.50 = 7.20:1. The mounted front and rear wheel classes represent pink Pin Swags and yellow Mezzos respectively. [B74.2 kit specifications](https://www.teamaj.jp/pdf/RC10B74.2_RC10B74.2D_Products%20Information.pdf)

| Geometry or setup | Basis |
| --- | --- |
| Wheelbase | Measured 282.97 mm between axle-average wheel-hex centers in the driver's Fusion assembly. The sim uses 283.0 mm. |
| Front / rear spacing | Fusion bounding-box centers of the two 91862 front hexes are 234.31 mm apart. The two 91609 rear hexes are 208.60 mm apart. The mounted tire centerlines are estimated from these spacings. |
| Nominal contacts | Relative to the midpoint between axles on the carpet, with X forward and Y right, front contacts are at (+141.5, ±117.15, 0) mm and rear contacts at (−141.5, ±104.30, 0) mm. Tire radius is provisionally 32.5 mm. |
| Running mass / center of mass | Provisional 1.62 kg with the center of mass 5 mm behind the wheelbase midpoint and 30 mm above nominal ground. The Fusion chassis is labeled as a photo reconstruction. |
| Roll inertia | The B74 movement component scales roll inertia by 2, keeping pitch and yaw at 1. This simulation setting stabilizes the suspension after a turn and can slow body roll during cornering. The real buggy’s roll inertia has yet to be measured. |
| Drivetrain / grip | Provisional electric torque curve and four-wheel drive split. The decoupled slipper is approximated with limited drive torque and rear-biased braking. Exact ESC model, brake strength, slipper adjustment and carpet grip need driver confirmation. |

### Windows driving check

A fresh local checkout passed in UE 5.9.0 on Windows 11 on December 12, 2026. The test sent W/A/S/D through Enhanced Input. All four wheel traces contacted the carpet at rest. The measured contact patches gave a 283.0 mm wheelbase and 234.3 / 208.6 mm front / rear spacing.

- The buggy advanced 72 cm coasting and 29 cm under brake over 0.32 s from similar entry speeds (1.93 m/s coasting and 1.83 m/s braking).
- A and D changed heading by −46° and +46° in separate passes. An automated drive completed the 10 m straight and the right turn, with a maximum centerline error of 24 cm.
- The project uses physics substeps and Chaos force-based suspension. The default constraint solver launched the 1.62 kg buggy at rest. The original template map also opened, spawned its sports car, accelerated and braked with the new solver settings. The checkout was clean after the editor closed.

The driver tried the adjustable stand and reported no issues during the initial check. Flysky input and the real car's brake and off-throttle feel still need a driver check. To compare handling, identify the setup in the screen-space readout, run the straight twice to compare coasting and braking, then drive the marked corner.

### Repeat the braking and steering checks on Windows

With `$editor` set to the full path to UnrealEditor.exe, run these checks from a built checkout.

- `buggy_rest` checks braking at 24, 30, 60 and 120 fps, both camera views and holding the brake through a stop.
- `chase_rest` checks for body roll and wheel bounce after braking through a turn, including movement on screen once the chase camera settles.
- `keyboard_steering` replays short A/D taps, compares D with Right at speed and checks the handoff to analog steering.
- `b74_steering` measures raw keys and stick, mapped and physics inputs, both front wheel angles, skeletal and visible wheel and hub angles, release, and matched turning circles at 30, 60 and 120 fps. Add `-SteeringCapture` to the offscreen launch for rear and overhead views of both directions in `Saved/B74Steering`. The scripted inputs exercise Enhanced Input. Confirm stick centering and feel with a physical controller.

```powershell
$project = (Resolve-Path .\RCRacingPractice.uproject).Path
foreach ($name in "buggy_rest", "chase_rest", "keyboard_steering", "b74_steering") {
  $test = (Resolve-Path ".\Tests\$name.py").Path
  Start-Process -Wait $editor -ArgumentList @("`"$project`"", "-EnablePlugins=PythonScriptPlugin",
    "-ExecutePythonScript=`"$test`"", "-CarpetTest", "-RenderOffscreen", "-NoSound", "-Unattended")
  Select-String -Path .\Saved\Logs\RCRacingPractice.log -Pattern "B74 REST|CHASE REST|B74 STEERING|B74 TURN|B74 RESPONSE|B74 PER-WHEEL"
}
```

### Repeat the stand check on Windows

From a built checkout, run the following in PowerShell with `$editor` set to the full path to `UnrealEditor.exe`.

```powershell
$project = (Resolve-Path .\RCRacingPractice.uproject).Path
$test = (Resolve-Path .\Tests\driver_stand.py).Path
Start-Process -Wait $editor -ArgumentList @("`"$project`"", "-EnablePlugins=PythonScriptPlugin",
  "-ExecutePythonScript=`"$test`"", "-RenderOffscreen", "-NoSound", "-Unattended", "-ResX=1856", "-ResY=1000")
Select-String -Path .\Saved\Logs\RCRacingPractice.log -Pattern "DRIVER STAND CHECK (PASSED|FAILED)"
```

The test opens the original template, then drives the B74.2 on both sides of the straight, steers around the far turn and brakes. It checks the four region edges at 30 and 60 simulated fps, including motion inside the region and after re-entry. Each run writes the sampled transforms to `Saved/StandCheck/transforms.csv` and a stand capture to `Saved/Screenshots/WindowsEditor`.

## Floor walls and track barriers

Every carpet layout has low outer walls with taller invisible vehicle collision to
keep the buggy on the floor. The driver’s stand and chase camera ignore these walls.

Choose **Add rail** or **Dots**, then click empty floor to place a piece or drag an
existing piece. Select a rail and choose **4 ft**, **8 ft**, **45°**, **90°**, or
**135°** to replace it. Enter an angle in **Yaw °** and press Enter to rotate.
**Mirror bend** changes its turning direction. **Delete** removes the selection.

**Fit from edges** proposes two runs of fixed-size pieces. Select **Next conflict**
to inspect a problem. Red endpoints mark gaps over 1 mm. Red rails overlap or
extend outside the carpet. Drag a piece to snap its endpoint, add or replace
pieces, or try **Connect joints** to adjust both runs. Open runs can have free
ends. Each closed run must join all the way around.

**Apply / replace rails** becomes available when all conflicts are resolved.
Undo and redo stay within the preview until you apply or cancel. Applying replaces
floor rails and preserves mounted rails and all green dots. Undo restores the
prior fit in one step. If the catalog cannot fit, choose **Cancel preview**,
adjust the edges and fit again. Save and Drive are disabled during preview.
Drive also requires a clear start and supported barriers inside the room.

Rail cross sections (10 cm), bend radius (30 cm), and dots (30 cm diameter, 3 cm
height) are provisional simulation dimensions, not verified CRC measurements.
Existing version-1 layouts open with perimeter walls and no placed track barriers.
The `ClubCircuit.Carpet.Barriers` automation test covers catalog dimensions,
containment construction, explicit refitting, and saved barrier identities.

### Barrier validation

`Tests/barriers.py` drives from the Nor-Cal front straight through the hairpin
and chicane to the third double. It checks ten ordered gates, verifies a separate
brush against the visible island rail, then repeats the clean route after save
and reopen with simulated Xbox and keyboard input.
It also runs the Nor-Cal fitting workflow, drives two lines through the
demo hairpin, checks contact with specific rail instances and a green dot, and
tests containment on ten approaches. Run it with the offscreen carpet test
options above, then repeat with `-CarpetBarrierReopen` to drive the saved
chicane in a fresh session and check the barrier fixture’s IDs, positions,
types, mirror flags and angles. Both runs use the separate `CarpetTest`
slots and exit the test editor.

### Shock packages (#25)

Open **Setup board → Shocks** and choose an axle. Save A/B stores both ends immediately in local shock-only slots. Load changes the draft. **Reset both** restores the reference shocks and leaves links and collars in place. If a combination cannot settle within its travel, adjust collars on Suspension first. Inspect the upper and lower attachments with **Body off**. Arm positions 1–3 correspond to A–C. The hole spacing is provisional.

Rate in N/mm overrides the automatic spring rate derived from the original 0.8 N/mm wheel rate. Entering a spring name alone preserves the rate. Enter measured free length and cup offset separately. Shock oil uses the manufacturer's wt scale. For a provisional damping estimate the simulation scales the existing signed Chaos damper force by relative oil weight and piston thickness, inversely by hole count and bore to the fourth power, bounded to 0.25–4×. Travel stays inside the original wheel trace. External stops add progressive resistance, and shortened droop removes support beyond extension. The stock geometry and reference dimensions preserve the original baseline. These are simulation estimates.

To compare a single edit, save a package, load **Demo · Double practice**, choose **Test jump** and allow 1.5 s after touchdown before returning with E. Check Shocks, change one value, save and repeat the same approach. The board retains two measurements for this editor session. Peak compression and rebound are relative to settled wheel travel. Bump stops count entries into full compression as a proxy for bottoming. Peak g measures vertical acceleration. Contact measures time to all four loaded tires and settling requires 100 ms within 1 mm of rest. A dash indicates an unavailable result.

Board version 5 reads versions 1–4. The [Levin reference sheet](https://img2.associatedelectrics.com/pdf/cars_and_trucks/RC10B74.2D/setup_sheets/B74_2_2024_Levin_JC_Summer_Carpet.pdf) supplies the example in the Powertrain migration test. Run Tests/b74_board.cpp and offscreen Tests/b74_shocks.py with -CarpetTest -BoardFixture. The latter uses the isolated board and shock test slots.

### Drivetrain packages (#26)

Use **Setup board → Drivetrain**. Select Gear and enter oil in K for each axle (1K–200K, including decimals). Both 12.5 and 12.5K mean 12.5K. Use ? for unknown. Open and Spool bypass oil. Switching away from a fitted part hides its controls and marks the corresponding snapshot fields N/A. Returning to it restores the draft settings. Select Center diff for separate center coupling, or Decoupled / Slipper for pads and turns from locked. Save and load A/B affect only drivetrain hardware. Board version 6 preserves existing builds with unknown oils and turns.

Gear oil controls the provisional relative speed relaxation rate (12/s at 10K, scaled by the square root of relative oil weight). The four equal-inertia wheel model applies opposing torques to the two axle pairs and front/rear averages. Spool requests equalization within a physics step. These simulate coupling, without imposing rigid constraints. Unknown oil preserves the base torque split. Decoupled preserves the existing rear-biased brake distribution. Standard slipper and center diff share braking equally. Adjusted slipper capacity at the wheels is estimated at 0.85 N·m per pad divided by (1 + twice the turns backed off). Unknown turns leave the original motor ceiling. Gear material, build description, pad compound and stack identifiers are recorded for reference. No physical calibration is implied.

Use **Test → Accel** for the 7 m comparison. For turns, drive the same layout and press E. Check Drivetrain for the last two runs. Absolute peak longitudinal wheel slip uses a minimum reference speed of 0.5 m/s. Speed spread and coupling torque are absolute peaks per axle. Slipper time counts torque clipping. A turn begins above 30°/s and ends below 15°/s at speeds of at least 1 m/s. Compare the same line, tires, grip and corner. **Clear Comparison** clears both histories.

Run Tests/b74_drivetrain.cpp with C++17. Use offscreen PIE with -CarpetTest -BoardFixture for Tests/b74_drivetrain.py and repeat with -DriveReopen. Tests/b74_corner.py with the same flags and -DiffMatrix compares seven front/rear oil pairs through the flat 90 and hairpin, repeating 30K/10K at 30 and 120 FPS.
