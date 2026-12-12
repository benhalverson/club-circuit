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
