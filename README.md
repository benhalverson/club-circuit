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
