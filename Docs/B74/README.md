# B74.2 4WD • Nor-Cal

![Switchback package in UE 5.9 on the measured straight](Unreal/Custom.png)

[Rear view](Unreal/Rear.png) · [Stock](Unreal/Stock.png) · [Body off](Unreal/BodyOff.png) · [Chase](Unreal/Chase.png) · [Driver’s stand](Unreal/Stand.png)

## Drive and inspect

Build the [project](../../README.md) and press **Play** on the default **Lvl_Carpet_Editor** level. Draw a lane or choose **Open → Demo**, then select **Drive** to spawn the B74. Press **E** to return to editing. For the measured straight, open **Content → ClubCircuit → Lvl_B74_NorCal_Test** and press **Play**.

| Control | Action |
| --- | --- |
| W / S, A / D | Accelerate and brake, steer |
| N | [Flysky USB radio setup](Flysky.md) |
| H or G in radio setup | Assign Marshal or Retry to a transmitter button |
| T | Retry a [section or jump](../../README.md#retry-a-section-or-marshal-a-timed-run) from the marked approach |
| K | [Live steering setup and calibration](Steering.md) |
| Tab | Switch between the driver’s stand and chase view |
| I while stopped | Pause the simulation and inspect the buggy |
| Left drag / scroll | Orbit and zoom during inspection |
| B | Remove or refit the body shell |
| V | Switch between the two complete body and wing packages |
| I again | Refit the shell and return to the previous driving view with the selected kit |

The default is the cab-forward shell with a 171.2 mm Switchback, vented insert and low 2.4 mm wickerbill. The alternate uses the stock 92251 shell and a 91741 wing with an estimated carpet trim. Both have gloss white paint, dark window masks and white dish wheels. The choice resets on a fresh spawn. Swapping aero changes appearance only.

## Edit the car

Open [B74.blend](../../Art/B74/B74.blend) in Blender 5.2 LTS. Keep the [Textures folder](../../Art/B74/Textures) alongside it. In the Outliner select **B74 | Pose**, then use **Object Properties → Custom Properties** to move the battery, turn the steering, roll the wheels and adjust each corner through ±6 mm. In the Outliner switch both the viewport and render visibility of `ShellCustom` and `WingCustom` together with `ShellStock` and `WingStock`. Hide just the active shell to work on the electronics.

| Blender Cycles | |
| --- | --- |
| [![Cab forward](Custom.png)](Custom.png) | [![Switchback rear view](Rear.png)](Rear.png) |
| [![Stock](Stock.png)](Stock.png) | [![Nor-Cal equipment](BodyOff.png)](BodyOff.png) |

The [CAD snapshot](../../Art/B74/B74_cad.npz) combines a read-only tessellation of the B74.2 Assembly v313 with neutral transforms and stock components from v311. The Fusion document and its temporary pose were left untouched. A new Fusion capture is unnecessary for a rebuild. For a future CAD revision, [fusion_export.py](../../Art/B74/fusion_export.py) needs a local output path in place of `__DESTINATION__`. Check the occurrence and body ID mappings in [prepare.py](../../Art/B74/prepare.py) and [cad.py](../../Art/B74/cad.py) before replacing the snapshot.

The Nor-Cal equipment includes a Team Powers 17.5T motor at 30°, 25T pinion, 72T spur, decoupled drive, Hobbywing ESC, Cayote 2S LCG pack, ProTek 160T servo, receiver and wiring. The exact ESC, cable routing, wing trim and tread patterns are visual approximations. The motor casing is relieved to clear both shells. The Pin Swag and Mezzo treads use the current simulation’s provisional 65 mm outside diameter and 25/36 mm widths. These dimensions and the linkage motion are for game use, with no claim of physical fit.

## Runtime

[The presentation component](../../Source/RCRacingPractice/B74Presentation.cpp) hides the original body after all 81 mesh groups load. The battery includes its terminal hardware and stops. Its leads stretch about the fixed ESC terminals. Use `--power` with the Blender build and `-MeshOnly -PowerOnly` with the importer to rebuild the four affected groups.

The linkage, adjustable studs, arms, hubs, outdrives and wheel centers follow the mechanical solver. Wheel spin follows the Chaos bones. Both axles use the setup board’s adjustable upper links and spring geometry. All added meshes have collision disabled. The Blender pose controls provide a simplified authoring preview. To regenerate the [42 affected runtime groups](../../Art/B74/geometry_groups.py) from the CAD snapshot, append `-- --geometry` to the Blender build command and add `-MeshOnly -GeometryOnly` to the importer. Use **K** in Unreal to check steering and **F3 → Geometry** to inspect the installed parts.

UE coordinates are centimeters, +X forward, +Y right and +Z up. The nominal front wheel centers are at (14.15, ±11.715, 3.25) cm and the rears at (−14.15, ±10.43, 3.25) cm. The wheelbase is 283 mm. Blender uses +Y left. The FBX exporter and UE importer handle the axis conversion.

| Active configuration | LOD0 | LOD1 | LOD2 | LOD3 |
| --- | ---: | ---: | ---: | ---: |
| Switchback | 302,579 | 140,311 | 46,245 | 12,339 |
| Stock | 286,870 | 137,206 | 44,548 | 11,594 |

These [source triangle totals](../../Art/B74/triangles.json) include one body package and exclude instanced spacers. Each nonzero stack adds one scaled spacer with 92, 56, 30 and 18 triangles respectively. Inspection forces LOD0. Driving chooses detail per part by screen coverage. The electronics use two levels and cull at 210 cm. The 4K clear-coated shell and 2K parts materials each use base color, packed occlusion/roughness/metallic and a normal map. The importer flips the normal map green channel for UE.

## Standalone performance

Run [Play-B74.ps1](../../Play-B74.ps1) in PowerShell from a built checkout. The launcher targets `E:\UE_5.9` by default. For a different installation add `-Editor` with the full path to UnrealEditor.exe.

```powershell
.\Play-B74.ps1
.\Play-B74.ps1 -NorCal
.\Play-B74.ps1 -Benchmark
.\Play-B74.ps1 -Benchmark -ProjectQuality
```

The first command opens the carpet editor. `-NorCal` skips to the measured test straight. Both use a window up to 1600 × 900, sized to fit the primary display’s work area. Only `-Benchmark` forces 2560 × 1440 for a repeatable offscreen run on the test straight.

The launcher uses temporal AA and screen-space reflections, disables hardware ray tracing and motion blur, and retains global illumination. `-ProjectQuality` leaves those four rendering choices at the project defaults. Launches use 100% render scale with dynamic resolution, VSync and the frame cap disabled. These settings apply to that process alone.

UE 5.9 on Windows 11, RTX 3090 and Ryzen 9 3900XT, December 12, 2026. Each cell shows **average FPS / 95th percentile frame time** over 300 frames after warm-up. The standalone test runs offscreen with `-game`, toggles inspection, then drives along the straight in each camera. It checks the viewport, camera changes, pause state and movement and writes to `Saved/B74Profile.log`.

| Render settings | Stand | Chase | Inspection |
| --- | ---: | ---: | ---: |
| Launcher | 133.9 / 8.59 ms | 138.0 / 8.29 ms | 135.3 / 8.31 ms |
| Project quality | 104.0 / 10.81 ms | 104.9 / 10.75 ms | 97.9 / 11.36 ms |

The launcher cleared the 120 FPS driving and 60 FPS inspection targets on average. Some frames exceeded the 8.33 ms driving budget. The project defaults missed 120 FPS in both driving views. Results cover this single buggy on the test straight. Packaged builds, busy race scenes and sustained lap times remain untested.

## Rebuild and verify

The game assets in [Content](../../Content/ClubCircuit/B74/Hero) are ready to use. The following optional steps regenerate source files and overwrite existing changes to the master, exports and imported assets. Keep a copy of any hand edits first. Run from the project root with Blender 5.2 and a Python environment with NumPy and Pillow.

```powershell
$blender = 'C:\Program Files\Blender Foundation\Blender 5.2\blender.exe'
python Art/B74/textures.py
& $blender -b --factory-startup --python-exit-code 1 -P Art/B74/build.py
& $blender -b Art/B74/B74.blend --python-exit-code 1 -P Art/B74/check.py
& $blender -b Art/B74/B74.blend --python-exit-code 1 -P Art/B74/studio.py -- Custom
```

The last two commands can run independently on the committed master. The check covers 24 corner poses at ±6 mm and neutral, including ±30° front steering. It checks driver validity, wheel centers, spring length changes, wheel clearance to both shells and the shock assemblies, and electronics clearance to both shells. The studio script also accepts `Stock`, `Rear` and `BodyOff`.

Use the UE 5.9 FBX and texture factories for the reimport. The importer reads the FBX files in [Art/B74/FBX](../../Art/B74/FBX) and checks the resulting materials and LOD counts. Skip the import block to run the gameplay test alone.

```powershell
$editor = 'E:\UE_5.9\Engine\Binaries\Win64\UnrealEditor.exe'
$project = (Resolve-Path .\RCRacingPractice.uproject).Path
$common = @(('"{0}"' -f $project), '-EnablePlugins=PythonScriptPlugin', '-RenderOffscreen',
            '-NoSound', '-NoLiveCoding', '-NoAutoReimport', '-NoP4', '-Unattended', '-NoSplash')
$import = $common + @(
    '-ResX=1280', '-ResY=720',
    '-ini:Engine:[ConsoleVariables]:Interchange.FeatureFlags.Import.FBX=0',
    '-ini:Engine:[ConsoleVariables]:Interchange.FeatureFlags.Import.Texture=0',
    ('-ExecutePythonScript="{0}\Art\B74\unreal_import.py"' -f $PWD)
)
Start-Process -Wait -WindowStyle Hidden -FilePath $editor -ArgumentList $import
Select-String -Path Saved/Logs/RCRacingPractice.log -Pattern 'HERO IMPORT DONE|LogPython: Error'

$test = $common + @(
    '-ResX=2560', '-ResY=1440', '-ForceRes', '-NoVSync', '-CarpetTest', '-B74Benchmark',
    ('-ExecutePythonScript="{0}\Tests\b74_hero.py"' -f $PWD)
)
Start-Process -Wait -WindowStyle Hidden -FilePath $editor -ArgumentList $test
Select-String -Path Saved/Logs/RCRacingPractice.log -Pattern 'B74 HERO CHECK|B74 HERO benchmark'
```

[The gameplay test](../../Tests/b74_hero.py) verifies wheel bounds and tracking, motion under steering and throttle, body swaps and removal, camera orbit, return to both driving views and rejection of inspection at speed. It saves images and PIE frame times under `Saved/B74Hero`. The UE images above come from this test at project quality. The benchmark in the table uses standalone mode to exclude editor UI overhead.
