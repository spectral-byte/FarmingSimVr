# Farming Simulator 25 VR (FS25 VR)

[![CI](https://github.com/spectral-byte/FarmingSimVr/actions/workflows/ci.yml/badge.svg)](https://github.com/spectral-byte/FarmingSimVr/actions/workflows/ci.yml)
[![OpenXR](https://img.shields.io/badge/OpenXR-1.0-blue.svg)]()
[![DirectX](https://img.shields.io/badge/Direct3D-12-orange.svg)]()
[![Platform](https://img.shields.io/badge/platform-Windows%20x64-lightgrey.svg)]()
[![Release](https://img.shields.io/github/v/release/spectral-byte/FarmingSimVr?color=success)](https://github.com/spectral-byte/FarmingSimVr/releases)

A VR mod for **Farming Simulator 25** (Direct3D 12). It works with any OpenXR runtime: Meta Quest Link/AirLink, Virtual Desktop, SteamVR, Pimax and Bigscreen Beyond.

## How it works

Two parts work together:

- **`version.dll`** is the Injector, placed in the game folder. The game loads it at startup. It hooks the swapchain through the system's `dxgi.dll`, runs the OpenXR session, and shares head poses with the game through the `VRBridge` table.
- **`FS25_VRCompanion.zip`** is a Luau mod that runs inside the game. It reads `VRBridge` and drives the cameras, HUD, Snap Turn and view toggles.

## Features

- **6DOF head tracking** on foot and in vehicle cabs.
- **Two stereo modes**:
  - **Sequential Dual-Pass (SDP)**, the default. Renders both eyes each frame and suits high-end GPUs.
  - **Alternate Frame Rendering (AFR)** alternates eyes per frame and is lighter on midrange GPUs. Enable it with `vrRenderingMode afr`.
- **Upscaling**: DLSS/DLAA and FSR3 work in both modes with per-eye history. The in-engine TAA ghosts in VR, so don't use it.
- **VR HUD** split into four groups (Map, Speedometer, Info, Controls) that you can place, scale and show or hide. It cycles Full, Streamlined and Hidden.
- **Floating menu layer** for 2D menus, with a mouse cursor.
- **2D view toggle** between full VR and a floating virtual screen.
- **Snap Turn** by any angle above 0 up to 360 degrees (90 by default) on foot and in vehicles.
- **Desktop Mirror Window** that stays unscaled whatever the headset resolution.
- **Seat Offset**: lean to where you want your eyes in a cab and press *Set VR seat position*, or type the offset in metres with `vrSeatOffset`. Bind *Reset VR seat position* in the Controls screen to clear it again from the headset. Each in-cab camera of each vehicle model keeps its own.
- **Virtual Hands**: a gloved hand drawn where each Motion Controller is held. The trigger curls the index finger and the grip the other three. The Pointer Ray starts at the index fingertip and runs along the finger.
- **Hand Tools** (on foot): the pressure washer lance, the flashlight, the chainsaw, the spray can, the horse brush and the fishing rod (Highlands Fishing DLC) sit in your Tool Hand, the right Motion Controller unless you choose the left with `vrToolHand left`. Switch it off with `vrHandTools off`.
- **Wheel Grab** (in the in-cab camera): squeeze the grip with a Virtual Hand at the Steering Wheel's rim and turn it to steer, with one hand or both. Switch it off on its own with `vrWheelGrab off`, and scale how far the Steering Wheel turns for each turn of your hands with `vrWheelGrabGain` (1.0 by default, from 0.5 to 3.0).
- **Object Grab** (on foot, empty hands): point the Pointer Ray at an object the game lets you pick up and squeeze the grip to pick it up, hold the grip to carry it, let go to drop it, or swing and let go to throw it. Switch it off with `vrObjectGrab off`.
- **Virtual Gamepad**: the Motion Controllers' triggers, grips, thumbsticks and buttons as an Xbox-style pad in the game, bound in the game's Controls screen. Switch it off with `vrVirtualGamepad off`.
- **Interactive Control Click Points** (with the Interactive Control mod): the icons it places in a cab or on a vehicle's exterior are selected with the Pointer Ray and pressed with the trigger.
- **Animated Objects** (on foot): standing in the zone around a building's door or gate, or a barrier placed on the map, point the Pointer Ray at one of its moving parts (or touch it up close) and pull the trigger: it opens, closes, or turns back while it moves.
- **Manual Attach** (on foot, with the Manual Attach mod): standing within its reach of a tractor's hitch, point at the hitch and pull the trigger to attach or detach an Implement. Point at the PTO stub to connect or disconnect the PTO, or at a hose coupler to connect or disconnect all the hoses.

## Installation

**Requirements**: Windows 10/11 (64-bit), Farming Simulator 25 (Steam, Epic or GIANTS standalone), and an OpenXR-capable PC VR headset.

### Installer (recommended)

1. Download `FS25_VR_v<version>_Setup.exe` from the [latest release](https://github.com/spectral-byte/FarmingSimVr/releases) and run it. It needs administrator rights.
2. Pick your game installation. If it isn't found, use **Browse...** to select the folder that contains `x64\FarmingSimulator2025Game.exe`.
3. Optional: tick **Render Resolution** to set the game to your headset's per-eye resolution (windowed, 640 to 8192). Your `game.xml` is backed up first. If you've never launched the game, launch it once and run the Installer again.
4. Finish the wizard. The game must be closed.

The Installer copies `version.dll` to the game's `x64` folder and `FS25_VRCompanion.zip` (not extracted) to your `mods` folder.

- **ReShade stays where it is.** ReShade and other tools that install a `dxgi.dll` keep working alongside FS25 VR, in the headset too.
- **Another `version.dll`** that isn't part of FS25 VR is moved to `version.dll.fs25vr-backup`.
- **Upgrading from 1.1.9 or earlier**, when FS25 VR was `dxgi.dll`: the Installer deletes that old `dxgi.dll` and puts back the `dxgi.dll` it had moved aside, such as ReShade.
- **Crash dumps for the game.** The Installer turns on Windows' own crash dumps for `FarmingSimulator2025Game.exe`, a registry setting, so a crash leaves a file to attach to a bug report (see [The game crashed](#the-game-crashed)). A setting you already had for the game is left alone. The wizard has a *Crash Dumps* page with a ticked box that says what Windows will keep; untick it to leave the setting alone. For a silent install, `/FS25VR_NOCRASHDUMPS` leaves the setting alone (and unticks the box in a wizard run).

> [!NOTE]
> The Installer isn't code-signed, so Windows SmartScreen will warn you. Click **More info**, then **Run anyway**.

**Uninstall**: run the Setup exe again and choose **Uninstall**, or use *Settings > Apps > Installed apps*. For scripts, use `/FS25VR_UNINSTALL`. This removes `version.dll`, the mod zip, `fs25_vr.log` and the Injector's crash dump, restores your backed-up `version.dll` and Render Resolution, removes the crash dump setting the Installer made (unless you changed it since), leaves a `dxgi.dll` such as ReShade's alone, and keeps your VR settings.

### Manual install

1. Copy `version.dll` from the release zip into the game's `x64` folder (next to `FarmingSimulator2025Game.exe`).
2. If that folder has a `dxgi.dll` from FS25 VR 1.1.9 or earlier, delete it. FS25 VR stays inactive while it is there. Keep a `dxgi.dll` that belongs to something else, such as ReShade.
3. Copy `FS25_VRCompanion.zip` into `Documents\My Games\FarmingSimulator2025\mods\`. **Do not unzip it.**

To disable VR, rename or delete `version.dll`.

### Launch

1. Start your OpenXR runtime (Quest Link, SteamVR, Virtual Desktop, etc.) and connect your headset.
2. Launch Farming Simulator 25.
3. When you start a savegame, make sure **FS25 VR Companion Mod** is enabled in the mod list.

## Controls

| Action | Keyboard | Gamepad |
| :--- | :--- | :--- |
| Recenter view | `NumPad 5` | L3 (left stick click, Button 11) |
| Set VR seat position | `Right Ctrl + NumPad 5` | none; bind a pad input in the Controls screen |
| Reset VR seat position (in a cab) | none; bind it in the Controls screen | none; bind it in the Controls screen |
| Toggle 3D VR / 2D window | `Right Ctrl + V` or `NumPad 0` | Back (Button 9); on the Virtual Gamepad L3 + Start |
| Cycle HUD (Full, Streamlined, Hidden) | `Right Ctrl + H` | Start (Button 10) |
| Snap Turn left | `NumPad 4` | LB |
| Snap Turn right | `NumPad 6` | RB |

You can rebind these in the in-game Controls menu under **FS25 VR**.

## Settings and console commands

Settings are saved to `Documents\My Games\FarmingSimulator2025\modSettings\FS25_VRCompanion\settings.xml`.

Open the console with `` ` `` / `~`. Commands that take arguments print their usage and current values when run without any.

| Command | Purpose |
| :--- | :--- |
| `vrStatus` | Print a summary of the VR state, one field per line, to the console and `log.txt`, ready to paste into a bug report: the Companion Mod and Injector versions, the Stereo Presentation Mode, whether Pass-Through Mode and 2D Floating Window Mode are on, the camera (in-cab, Outside Camera or on foot) with its Seat Offset in a cab, the HUD Depth, Menu Distance and dialog depth, the active upscaler with its Per-Eye Motion Vector Correction state and auto-near estimate, and the OpenXR interaction profile of each hand. A field an older Injector cannot report reads `unavailable` |
| `vrRenderingMode <afr\|dualpass\|toggle>` | Switch stereo mode |
| `vrDesktopMirror [on\|off]` | Turn the Desktop Mirror Window on or off while the headset is in use, to save on a small amount of performance. Nothing changes in the headset. It shows by itself while the headset is asleep or on the dashboard and before a savegame has loaded. Saved, on by default. No arguments reports the current state |
| `vrMouseConfinement [on\|off]` | Keep the Desk Mouse on the game picture while the headset is in use and the game window has focus. Takes effect at once. It always holds in the main menu until a savegame has loaded, and again after you leave to the main menu. Saved, on by default. No arguments reports the current state |
| `vrFovOverscan [0-20]` | Render the picture this many percent wider than the headset needs, so the black edges that can show at the borders during head movement stay covered. Takes effect at once. Saved, 0 by default. A higher value makes the picture slightly softer. No arguments reports the current value and the field of view being rendered |
| `vrMenuDistance [1.0-5.0]` | How far in front of you, in metres, menus and 2D Floating Window Mode are shown. The panel keeps its size, so further away it fills less of the view. A menu that is showing moves at once, and the main menu uses it too, from the moment the game starts. Saved, 1.5 by default. No arguments reports the current value |
| `vrHudDepth [1.0-5.0]` | How far away, in metres, the HUD is in the headset. The whole HUD moves back or forward like a panel in front of you: further away it looks smaller and sits nearer the middle of the view, nearer it grows toward the corners. Raise it if the HUD feels too close or too far out at the edges. Takes effect at once. Saved, 2.5 by default. No arguments reports the current value |
| `vrSnapTurnAngle <degrees>` | Snap Turn step, any angle above 0 up to 360 degrees (default `90`). Saved |
| `vrHudGroup <map\|speedometer\|info\|controls> <horizontal> <vertical> [scale]` | Place and scale a HUD group |
| `vrHudGroupShow <group> <streamlined\|full> <on\|off>` | Choose which groups show in each HUD state |
| `vrHudSafeArea <horizontal> <vertical>` | Keep other HUD elements (warnings, notifications, other mods) inside the lens |
| `vrHudState <0\|1\|2>` | Set the HUD state: 0 Hidden, 1 Streamlined, 2 Full. Saved |
| `vrHudLoadNotification <true\|false>` | Show the HUD state in a notice when a savegame loads. Saved, off by default |
| `vrHudReset` | Put the HUD back to its defaults at once: the HUD Safe Area, every HUD Group's margins, scale and visibility in the Streamlined and Full HUD, the HUD depth and the load notification. Saved. Seat Offsets, Menu Distance, Motion Controllers and every other setting stay as they were |
| `vrDialogDepth [0.5-5.0]` | How far back, in metres, the fish catch dialog (Highlands Fishing DLC) reads in the headset. Saved, 2.5 by default. No arguments reports the current value |
| `vrRecenterMode [Both\|VehicleOnly\|toggle]` | What *Recenter view* resets: `Both` the vehicle camera and the VR tracking space, `VehicleOnly` the vehicle camera alone. Saved. No arguments reports the current mode |
| `vrChainsawReach [<metres> \| default \| game]` | How far past the tip of its bar the chainsaw in your Tool Hand still finds a tree: 0 to 3 metres (`0.15` for contact-only cutting), or `default` / `game` for the game's own reach and end of cut, the default. Saved. No arguments reports the current value |
| `vrPointerCone [degrees]` | How wide, in degrees (0.5 to 45), the cone around the Pointer Ray is inside which the nearest Interactive Control Click Point or Manual Attach Coupling Point is selected. Saved, 5 by default. No arguments reports the current value |
| `vrPointerLabels <on\|off>` | Hover Labels: a short text drawn above the end of the Pointer Ray, on a Click Point, Coupling Point, Animated Object or object Object Grab can pick up, naming what a pull would do there (an Animated Object's open or close text, for instance). `off` leaves the bare beam: the Pointer Ray, its colours, haptics and targets are unchanged (default `off`, saved). No arguments reports the current value |
| `vrSeatOffset [<forward> <up> <right> \| reset]` | Move where your head rests in the cab you are in, in metres from the vehicle's own eye point (each axis up to 0.5 either way; saved, for that vehicle model and camera). Without arguments it prints the current offset |
| `vrMotionControllers <on\|off>` | Use Motion Controllers (default `on`, saved). `off` makes the mod ignore Motion Controller input |
| `vrVirtualGamepad <on\|off>` | The Motion Controllers' triggers, grips, thumbsticks and buttons as an Xbox pad in the game, bound in the game's Controls screen (default `on`, saved). Appears in the highest XInput slot no real pad occupies, `off` removes it from the game, either way without a restart, and it reads neutral while `vrMotionControllers` is `off`. |
| `vrWheelGrab <on\|off>` | Wheel Grab: steer by squeezing the grip with a hand at the Steering Wheel's rim and turning it, in the in-cab camera (default `on`, saved). `off` switches only Wheel Grab off, e.g. to rest your hands near the wheel while driving with a Wheel Peripheral |
| `vrWheelGrabGain [<gain>\|reset]` | Wheel Grab: how far the Steering Wheel turns for each turn of your hands, from `0.5` to `3.0` (default `1.0`, saved). At `1.0` it turns exactly as far as your hands do; a higher gain reaches full lock with less hand-over-hand turning, e.g. when seated at a desk. `reset` goes back to `1.0`; with no argument it reports the current gain |
| `vrWristWatch [on\|off]` | Wrist Watch: a watch on the wrist of the hand that is not your Tool Hand, showing the game time and the speed it runs at, and below it the fuel and fill levels of the vehicle you control (its first fill level by name, such as a seeder's seed, and any others as percentages beside the fuel), or the farm's money on foot (default `on`, saved). `off` hides it at once and `on` shows it again on the wrist the Tool Hand leaves free; with no argument it reports whether the watch is on, its wrist and the text of each line |
| `vrCabControls <on\|off>` | Cab Controls (experimental): in the in-cab camera, squeeze the grip with a hand at a loader or crane joystick and tilt it forward or back and to either side to move the loader or crane (a joystick with two tilt directions drives both axes, and so do crane joysticks); letting go of the grip returns it to neutral (with Cab Controls on, the loader stick the game draws moves with the arm even when an attachment holds no arm of its own). A vehicle whose left drive stick is its steering (the skid steer and track loader, the feller buncher and skidder) has a Drive Joystick: squeeze the grip with a hand at its handle and tilt it to either side to steer; on the skid steer and track loader, whose stick also shows the drive direction, tilt it forward to drive forward and back to drive in reverse, whichever direction change setting you play with (the machine brakes to a stop before it changes direction, and the stick selects the direction the way the game's direction-change button does); gamepad and keyboard steering and pedals lose while you hold it, a tilt beyond the deadzone turns cruise control off as the pedals do, a short pulse marks taking hold and a firmer one steering reaching full lock, and letting go gives the steering back to the game. One hand can hold the Drive Joystick while the other works the loader's joystick, and Wheel Grab steps aside on such a vehicle (default `off`, saved). Independent of `vrWheelGrab` |
| `vrCabControlsDeadzone [degrees\|default]` | Cab Controls: how far, in degrees (0 to 15), a hand must tilt a joystick before it moves the loader or crane; inside it nothing is sent. Saved, 2 by default. No arguments reports the current value |
| `vrCabControlsFullDeflection [degrees\|default]` | Cab Controls: how far, in degrees (5 to 60), a hand tilts a joystick for full movement of the loader or crane; between the deadzone and this the movement grows evenly. A stick the game draws moving over a smaller range (15 degrees for a loader stick, 8 for a Drive Joystick's drive axis) reaches full movement at that range instead. Saved, 20 by default. No arguments reports the current value |
| `vrHandTools <on\|off>` | Hand Tools: the pressure washer lance, the flashlight, the chainsaw, the spray can, the horse brush and the fishing rod go into your Tool Hand (the right Motion Controller, or the left with `vrToolHand left`) and follow it, so the lance washes, the flashlight shines, the chainsaw cuts, the spray can marks, the horse brush cleans and the rod casts where the hand points it (default `on`, saved). `off` leaves every Hand Tool as the game has it, and so does `vrMotionControllers off` |
| `vrToolHand <left\|right>` | Hand Tools: which Motion Controller is your Tool Hand, the one that holds the Hand Tool (default `right`, saved). With `left`, the tool sits in the left Virtual Hand, the left trigger uses it (and reads as released on the pad), and the right hand is the one that points at Click Points |
| `vrHandToolOffset [<tool> <nudge dx dy dz \| turn rx ry rz \| reset> \| reset]` | Hand Tools: move or turn where a tool sits in your Tool Hand while you look at it. `<tool>` is `lance`, `flashlight`, `chainsaw`, `spraycan`, `horsebrush` or `fishingrod`; `nudge` moves it by metres, `turn` rolls it by degrees about the hand's X, Y and Z axes, and `<tool> reset` puts that tool back where the mod has it. `vrHandToolOffset reset` does that for every tool. Each change is saved, per tool, so you tune a tool once and it stays that way after a restart. No arguments lists every tool's offset |
| `vrObjectGrab <on\|off>` | Object Grab: on foot with empty hands, the Pointer Hand aims what the game targets by looking (the Pointer Ray lands on an object the hands can pick up, squeezing its grip there picks the object up, and the hand carries it as you hold the grip, with the angle it had when you grabbed it (the game's rotate and level actions still turn it); letting go of the grip drops it, or throws it along the way the hand is moving if the hand is moving fast enough) (default `on`, saved). The game's own mass limit, pickup distance and super strength apply and `off` leaves picking up as the game has it, and so does `vrMotionControllers off` |
| `vrFishCatch [ask\|sell\|release]` | What happens when you catch a fish with the fishing rod (Highlands Fishing DLC). `ask` (the default) lets the game's sell-or-release dialog show. `sell` or `release` answers it for you the moment it opens and shows a short message instead: "Sold trout for 100 $" or "Released trout" (just "Fish sold" or "Fish released" if the dialog's text is not the English one). No arguments reports the current choice. Saved |
| `vrDlssObjMotion <on\|off>` | Compare the picture with and without the recovery of moving objects in the second eye of Sequential Dual-Pass under DLSS/DLAA or FSR3, so fast vehicles and traffic stay as sharp in the right eye as in the left. It needs `vrDlssMvFix` on and switches itself off for the session if the graphics card cannot make the extra textures. Takes effect at once. On by default, not saved |

### Motion Controller buttons

The Motion Controllers' buttons, triggers, grips and thumbsticks reach the game as the Virtual Gamepad, an Xbox-style pad (`vrVirtualGamepad`, on by default). Bind it in the game's Controls screen like any gamepad, for any game action and for the VR actions (Snap Turn, Recenter view, Cycle HUD, Toggle 3D VR / 2D window). Each control on each hand is its own pad input, so each one can be bound to any action you like.

## Troubleshooting

### Black edges at the borders of the view during head movement

Most often seen on Virtual Desktop. For an instant after you move your head, a thin black strip shows at the top, bottom, left or right of the picture. Open the console and try `vrFovOverscan 5`, then `vrFovOverscan 10` if the edges are still there. It takes effect at once and is saved, so you set it once. The picture gets slightly softer, because the same Render Resolution is spread over a wider view. Raise the Render Resolution by the same percentage to win the sharpness back.

### The Injector and the Companion Mod are from different versions

When a savegame loads, a blinking warning says the Companion Mod is one version and the Injector another, and ends with "Install both files from the same release." FS25 VR is two files that belong together: `version.dll` (the Injector) and `FS25_VRCompanion.zip` (the Companion Mod). If you updated one and not the other, features can be missing or behave oddly, with no other message. VR keeps running as well as it can.

1. Download the release you want from the GitHub releases page and take both files from it.
2. Copy `version.dll` into the game's `x64` folder and `FS25_VRCompanion.zip` into `Documents\My Games\FarmingSimulator2025\mods\` (see Manual install), replacing the old ones. Do not unzip the mod. The Installer always places both.

If the warning says the Injector is **an older version**, it is from FS25 VR 1.2.0-pre.1 or an earlier release, which did not report which release it was. FS25 VR 1.2.0 and later do, and the warning then names the version. Install `version.dll` from the same release as the mod.

Both logs name the two versions every time a savegame loads, matching or not: the game's `log.txt` (in `Documents\My Games\FarmingSimulator2025`) and `fs25_vr.log`. Include them in a bug report.

### The game crashed

The log and the crash dumps show where the game crashed, so attach them to your bug report. Zip the dumps first: a dump can contain file paths and your Windows user name.

- **`fs25_vr.log`**: the Injector's log, in the game's `x64` folder (next to `FarmingSimulator2025Game.exe`). A crash finishes it, and its last line says what crashed.
- **`fs25_vr_crash.dmp`**: the Injector's own crash dump, in the same folder, written by the crash. The next crash replaces it. If the last line of the log says `no dump written`, it also says why there is none.
- **Windows' crash dump for the game**: the newest `FarmingSimulator2025Game.exe.<number>.dmp` in `%LOCALAPPDATA%\CrashDumps` (paste that into the Explorer address bar). Windows keeps the last three.

The Installer turns on Windows' crash dump for `FarmingSimulator2025Game.exe`, unless you unticked the box on its *Crash Dumps* page, ran it with `/FS25VR_NOCRASHDUMPS`, or Windows already had a setting for the game, which the Installer leaves as it is. If you installed by hand, turn it on yourself: open a Command Prompt as administrator and run

```
powershell -NoProfile -Command "$k = 'HKLM:\SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps\FarmingSimulator2025Game.exe'; New-Item $k -Force | Out-Null; @{DumpType=0; CustomDumpFlags=0x1060; DumpCount=3}.GetEnumerator() | ForEach-Object { New-ItemProperty $k -Name $_.Key -Value $_.Value -PropertyType DWord -Force | Out-Null }"
```

To turn it off again, open a Command Prompt as administrator and run

```
powershell -NoProfile -Command "$p = 'HKLM:\SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps'; Remove-Item ($p + '\FarmingSimulator2025Game.exe') -Recurse -ErrorAction SilentlyContinue; if ((Test-Path $p) -and -not (Get-Item $p).ValueCount -and -not (Get-ChildItem $p)) { Remove-Item $p }"
```

That removes the game's key, and the `LocalDumps` key above it too when nothing else is left in it. The Installer's uninstall does the same, except that it removes `LocalDumps` only when the Installer created it.

Windows writes no dump if automatic debugging for application crashes is set up on your machine, that is, a debugger that Windows starts when an application crashes.

## Building from source

A local build runs the same commands as CI. Run them in PowerShell from the repository root.

**Prerequisites**

- Visual Studio 2022 or later, or the Build Tools for Visual Studio, with the *Desktop development with C++* workload (the MSVC x64 compiler and a Windows SDK).
- CMake 3.20 or later and Ninja, on `PATH`. The copies Visual Studio installs with its *C++ CMake tools for Windows* component work once you've entered its environment (below).
- Git, and internet access the first time you configure: CMake fetches OpenXR-SDK, GoogleTest, Luau and MinHook at pinned commits into `.deps`.
- Inno Setup 6, only to build the Installer (`scripts\package_release.ps1`).

**Configure, build and test**

```powershell
scripts\enter_msvc_env.ps1      # puts the MSVC x64 compiler on PATH for this PowerShell
cmake --preset local
cmake --build build --target injector fs25_vr_tests
ctest --test-dir build --output-on-failure --timeout 120
```

This writes the Injector to `build\version.dll`. Run `ctest` without `-j`: some tests share files. To run the suite in one process instead, run `build\fs25_vr_tests.exe --gtest_brief=1`.

The `local` preset is the shipped configuration (Ninja, RelWithDebInfo, the build tree in `build`, fetched dependencies in `.deps`). The `ci` preset is the same with compiler warnings treated as errors; use it to check a change the way CI will.

The tests never talk to a real OpenXR runtime. The test executable points the OpenXR loader at a runtime manifest that does not exist, so a headset, SteamVR or any other installed runtime is never started, and the tests that need a running VR session use a fake runtime built into the tests.

**Deploy to the game**

```powershell
scripts\deploy.ps1 -GameDir "D:\Games\Farming Simulator 25"
```

It copies `build\version.dll` into the game's `x64` folder and packs the Companion Mod into `Documents\My Games\FarmingSimulator2025\mods\FS25_VRCompanion.zip`. Without `-GameDir` it uses the default Steam folder. Close the game first.

## License

Copyright (C) 2026 spectral-byte. Licensed under the [GNU General Public License v3.0](LICENSE). Built with Khronos OpenXR, Luau, MinHook and GoogleTest; release bundles include `THIRD_PARTY_NOTICES.txt`.
The Virtual Hand glove model is "Gloved Hand" by J-Toastie ([source](https://poly.pizza/m/MTB4egc4Vh)), licensed under [Creative Commons Attribution 3.0](https://creativecommons.org/licenses/by/3.0/) (CC BY 3.0) and modified here (scaled, rigged for the game engine, mirrored for the right hand); see `mods/FS25_VRCompanion/models/VirtualHand_ATTRIBUTION.txt`.
Farming Simulator 25 is a trademark of GIANTS Software GmbH.
