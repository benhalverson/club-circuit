# Club Circuit

Club Circuit currently runs the Unreal vehicle template. You need Windows 11, Git, and Unreal Engine 5.9.0 with its bundled Chaos Vehicles and Windows GameInput plugins.

## Run the demo

From PowerShell in your preferred projects folder, run

```powershell
git clone https://github.com/benhalverson/club-circuit.git
cd club-circuit
Start-Process .\RCRacingPractice.uproject
```

Wait for the editor to finish preparing assets and shaders. The startup and game default map is `/Game/VehicleTemplate/Maps/Lvl_VehicleBasic`. Click **Play** in the editor toolbar and click inside the viewport to drive. Press **Esc** to stop Play.

## Keyboard controls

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

**Passed on December 12, 2026** on Windows 11 Home with UE 5.9.0 (build 61469031). A fresh checkout opened `Lvl_VehicleBasic` with Chaos Vehicles and Windows GameInput loaded. The editor reported zero map-check errors or warnings.

In Play, automated Windows key presses drove the template sports car. **W** accelerated it from rest, **A** and **D** turned it in opposite directions, and **S** slowed it from 8.7 m/s to 0.2 m/s on a straight run. The arrow keys, Space, Tab, Backspace, and L were confirmed in the input mapping. Their in-game behavior is unverified.

After stopping Play and closing the editor, `git status --short` was empty. Reopening the checkout from its `.uproject` loaded the same map and left the working tree clean.

## Drive the Nor-Cal B74.2

Open **Content → ClubCircuit → Lvl_B74_NorCal_Test**, press **Play**, and focus the viewport. Use **W** for throttle, **S** for brake and **A/D** for steering. Stop and press Play again to repeat from the starting line. The carpet fixture has a 10 m straight with meter marks, an orange brake marker at 7 m, and a 90° right turn with a 2 m centerline radius. The lane is 8 ft (2.4384 m) wide.

The level spawns `BP_B74_NorCal`, the local setup for the Team Powers 17.5T at about 27°, Hobbywing ESC, 25T pinion and 72T spur. The single-speed reduction is 2.88 × 2.50 = 7.20:1. The mounted front and rear wheel classes represent pink Pin Swags and yellow Mezzos respectively. [B74.2 kit specifications](https://www.teamaj.jp/pdf/RC10B74.2_RC10B74.2D_Products%20Information.pdf)

| Geometry or setup | Basis |
| --- | --- |
| Wheelbase | Measured 282.97 mm between axle-average wheel-hex centers in the driver's Fusion assembly. The sim uses 283.0 mm. |
| Front / rear spacing | Fusion bounding-box centers of the two 91862 front hexes are 234.31 mm apart. The two 91609 rear hexes are 208.60 mm apart. The mounted tire centerlines are estimated from these spacings. |
| Nominal contacts | Relative to the midpoint between axles on the carpet, with X forward and Y right, front contacts are at (+141.5, ±117.15, 0) mm and rear contacts at (−141.5, ±104.30, 0) mm. Tire radius is provisionally 32.5 mm. |
| Running mass / center of mass | Provisional 1.62 kg with the center of mass 5 mm behind the wheelbase midpoint and 30 mm above nominal ground. The Fusion chassis is labeled as a photo reconstruction. |
| Drivetrain / grip | Provisional electric torque curve and four-wheel drive split. The decoupled slipper is approximated with limited drive torque and rear-biased braking. Exact ESC model, brake strength, slipper adjustment and carpet grip need driver confirmation. |
