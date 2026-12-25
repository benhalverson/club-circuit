# Flysky USB radio setup

## Connect

On a Noble NB4 Pro+, connect a USB data cable from the PC to the USB-C socket beside the power button on the battery base. Power on the transmitter. Select **System → USB Setup → USB Function** and return to save. See the [Pro+ manual, printed pages 5 and 97](https://www.flysky-cn.com/s/Noble_NB4_Pro_User_manual-20251020-EN.pdf#page=10). The standard NB4 has its own [manual and downloads](https://www.flysky-cn.com/nb4-xiazai).

Windows supplies the [USB HID class driver](https://learn.microsoft.com/windows-hardware/drivers/usbcon/supported-usb-classes). Check that the radio appears in `joy.cpl` and the axes move. If absent, check the USB setting, a known data-capable cable and a direct PC port. Flysky lists Assistant and firmware on the [Pro+ downloads page](https://www.flysky-cn.com/noble-nb4-pro-downloads). The sim reads DirectInput directly.

## Calibrate once per radio

Open the test straight with `./Play-B74.ps1 -Flysky` or press **N** while driving. **F1** or **?** opens driving help. **Esc** closes help. The HUD shows who controls the car.

| Key | While driving |
| --- | --- |
| N | Open or close setup. Closing cancels unfinished calibration. |
| M | Cycle devices in setup. Check the displayed name before calibrating. |
| P | Select NB4 Pro+ or NB4 for unidentified hardware in setup. Recognized hardware keeps its model. |
| U | Request activation, cancel a pending request or return to keyboard/Xbox. Works with setup closed. |
| C | Start or restart calibration in setup. Driving input is suppressed during capture. |
| Enter | Record the requested position. |
| H | Assign Marshal. Press a spare transmitter button. |
| G | Assign Retry section. Press a different transmitter button. |
| Delete | Clear the assignment selected with H or G. |

After calibration, open **N** and watch **Down** as you press and release a spare button. To assign or reassign it, use **H** or **G**, then press that button alone. Repeat the same shortcut to cancel. Button numbers come from DirectInput. The two assignments are saved with this transmitter and model and work across tracks and setups.

Only a fresh press after radio activation triggers a recovery. Retry works in section and jump practice. Marshal works in timed practice and keeps the lap running. Both actions keep the current radio authorization through the reset. After a physical disconnect or acquisition loss, release the controls and press **U** again.

Use a simulator profile with full intended travel, centered trim and linear response. Skip calibration if the saved ranges are correct. Press **C**, then **Enter** once at each position. Release both, turn fully left, turn fully right, center and pull full throttle, push full brake, then release both to save. Move only the requested control. Direction and travel come from these samples. The trigger may use one bidirectional axis or separate axes.

**Press U to drive.** Connecting, restarting and saving calibration leave keyboard/Xbox in control. Release both the radio and local controls, including the handbrake, for 100 ms. Until then local steering and braking remain available. Switching devices or models, disconnecting or losing USB acquisition returns control to local inputs. Press **U** again to reactivate.

Push the trigger to brake. Hold it through the stop to stay stopped. To back up, let the trigger return to neutral and push it again. From rest, push and hold once. Pull the trigger to drive forward.

Press **K** to compare shaft and wheel motion. With the real car off and a simulator profile selected, note the current steering dual rate (D/R). Compare full left and right at 100% and 50% steering D/R. Leave both steering endpoints (EPA) unchanged and do not recalibrate between tests. Check for a smaller steering command and less lock at 50%, then restore the original D/R. Try expo at a fixed partial position and lower each trigger endpoint separately. The radio path skips local EPA, steering ramps and the engine’s additional throttle squaring. Both control paths share the [mechanical steering limits](Steering.md).

Profiles live in `Saved/Flysky.ini` under the USB product and vendor IDs, DirectInput instance GUID and model. The old GUID-only Pro+ calibration remains readable. A changed Windows identity may require calibration again. If the preferred radio is absent, select another device explicitly with **M**. The game never hands control to a different transmitter automatically.

## Verification

The standalone `Tests/flysky_input.cpp` exercises reversed and split axes, asymmetric ranges, invalid samples, reduced lock and local EPA bypass. Compile with C++17. Run `Tests/flysky.py` with the Windows offscreen PIE arguments in the project README and add `-FlyskyFixture`. Repeat in a new process with `-FlyskyReopen` to verify profile restoration. The fixture uses two synthetic devices with distinct products, GUIDs and opposite mappings. These tests use `Saved/FlyskyTest.ini` and simulated samples. They never write the driver's profile.

For live diagnostics, build `Tests/flysky_probe.cpp` from a Windows developer command prompt with `cl /EHsc /std:c++17 Tests\flysky_probe.cpp /FoSaved\flysky_probe.obj /FeSaved\flysky_probe.exe dinput8.lib dxguid.lib ole32.lib user32.lib`. Run `Saved\flysky_probe.exe` to list attached controllers. Pass the Flysky device index to sample the axes for 15 seconds. An optional second argument sets the duration in seconds, up to 300. The console probe uses nonexclusive background access for Flysky hardware. The game uses foreground input.

### Hardware observations for issue #3

- **NB4 Pro+** — After a cable change, Windows reported Flysky Noble Pro+ EN, VID 284E and PID 8D0C, using HidUsb. DirectInput reported “4 axis 12 button joystick”. Two sweeps returned X 5418 / 32767 / 60074 (left / center / right) and Y 60074 / 32509 / 5418 (throttle / release / brake) in the requested sequence. These values belong to this transmitter and are stored locally. At rest Y occasionally read 32767. The game suppresses trigger values below 1% without rescaling the rest of the range. The standalone game loaded the profile at neutral and reported 87.7 cm/s at 89% throttle with the real radio active.
- **Pro+ steering** — With steering D/R reduced to 50%, full left held at X 19093 and full right at X 46291. These map to −50.0% and +49.5% using the original calibration. Replaying the captured samples through the provisional model at reference ride height reduced inside wheel lock from 29.8° to 12.3° left and 29.6° to 11.7° right. These angles are simulated. The driver restored D/R to 100%.
- **Pro+ trigger** — With trigger EPA at 50%, full throttle held at Y 46291 (50.0%) and full brake at Y 19093 (49.5%). Physical expo changes remain unverified.
- **Pro+ profile** — After unplugging and reconnecting to the same PC port, the original implementation reactivated the existing profile at neutral. After the handoff change, a new standalone game process restored the same Pro+ ranges and showed local control with the U activation prompt. The simulated reconnect test checks that holding a local brake keeps braking until both inputs are released.
- **NB4** — No physical test or verified product ID. Select the model manually with P for unidentified hardware. The simulated profile tests cover the software path only.
