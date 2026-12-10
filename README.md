# Farming Simulator 25 VR (FS25 VR)

[![CI](https://github.com/spectral-byte/FarmingSimVr/actions/workflows/ci.yml/badge.svg)](https://github.com/spectral-byte/FarmingSimVr/actions/workflows/ci.yml)
[![Release](https://img.shields.io/github/v/release/spectral-byte/FarmingSimVr?color=success)](https://github.com/spectral-byte/FarmingSimVr/releases)
![OpenXR 1.0](https://img.shields.io/badge/OpenXR-1.0-blue.svg)
![Direct3D 12](https://img.shields.io/badge/Direct3D-12-orange.svg)
![Platform Windows x64](https://img.shields.io/badge/platform-Windows%20x64-lightgrey.svg)

A virtual reality mod for **Farming Simulator 25** (Direct3D 12). Works with any OpenXR PC VR runtime, including Meta Quest Link/AirLink, Virtual Desktop, SteamVR, Pimax, Valve Index, and Bigscreen Beyond.

[Features](#features) · [Installation](#installation) · [Controls](#controls) · [Console Commands](#console-commands) · [Troubleshooting](#troubleshooting) · [Building from Source](#building-from-source)

---

## Features

### Rendering & Display

- **6DOF Head Tracking**: Full positional and rotational tracking on foot, in vehicle cabs, and in Outside Cameras.
- **Two Stereo Presentation Modes**:
  - **Sequential Dual-Pass (SDP)** *(default)*: Renders both eyes every frame; suited for high-end GPUs.
  - **Alternate Frame Rendering (AFR)**: Alternates left and right eyes across frames for midrange GPUs (`vrRenderingMode afr`).
- **Temporal Upscaling**: **DLSS/DLAA** and **FSR3** work in both modes with isolated per-eye history and Per-Eye Motion Vector Correction. Do not use the in-engine TAA—it ghosts in VR.
- **FOV Overscan**: Widen the rendered field of view (`vrFovOverscan`) to keep black edges from appearing at the display borders during head movement.
- **Desktop Mirror Window & Mouse Confinement**: An unscaled desktop mirror that can be disabled during VR play to save GPU time (`vrDesktopMirror`), paired with Mouse Confinement (`vrMouseConfinement`) to keep the Desk Mouse inside the game window.

### HUD, Menus & Comfort

- **VR HUD Groups**: Four independently placed and scaled groups (**Map**, **Speedometer**, **Info**, **Controls**) with adjustable depth (`vrHudDepth`) and a separate **HUD Safe Area** for warnings, notifications, and other mods. Cycles between **Full**, **Streamlined**, and **Hidden**.
- **Floating Menus & 2D Floating Window Mode**: 2D menus float in front of you at your chosen distance (`vrMenuDistance`) with both Pointer Ray and Desk Mouse input. Switch between stereoscopic 3D VR and **2D Floating Window Mode** at any time.
- **Seat Offset**: Lean to where you want your eyes in a cab and press **Set VR Seat Position**, or enter exact offsets in metres with `vrSeatOffset`. Saved independently per vehicle model and in-cab camera.
- **Snap Turn**: Turn in fixed steps of any angle above 0° up to 360° (90° default) on foot and in vehicles.
- **Stereo Dialogs** *(Highlands Fishing DLC)*: Keeps the fish catch dialog in stereoscopic 3D at its own depth (`vrDialogDepth`), or answers it automatically (`vrFishCatch`).

### Motion Controllers, Hands & World Interaction

- **Virtual Hands & Wrist Watch**: Gloved hands follow each Motion Controller with finger curl on trigger and grip. A lit **Wrist Watch** (`vrWristWatch`) shows game time, time scale, vehicle fuel/fill levels, or farm money on foot—useful when playing with the HUD Hidden.
- **Virtual Gamepad**: Exposes Motion Controller triggers, grips, thumbsticks, and buttons as an Xbox-style pad bindable in the in-game Controls screen (`vrVirtualGamepad`), with adjustable rumble, a configurable D-pad chord, and optional Valve Index trackpad bindings.
- **Wheel Grab**: In-cab, squeeze the grip with a Virtual Hand at the Steering Wheel rim to steer with one or both hands (`vrWheelGrab`), with adjustable turn scaling (`vrWheelGrabGain`).
- **Cab Controls** *(experimental)*: Enable with `vrCabControls on` to grip and tilt loader/crane **Cab Joysticks** and **Drive Joysticks** (skid steers, track loaders, feller bunchers, skidders) directly in the cab.
- **Hand Tools**: Hold and aim the pressure washer lance, flashlight, chainsaw, spray can, horse brush, and fishing rod *(Highlands Fishing DLC)* in your **Tool Hand** (`vrHandTools`, `vrToolHand`), with per-tool pose adjustment (`vrHandToolOffset`).
- **Object Grab**: On foot with empty hands, aim the Pointer Ray at a liftable object and squeeze the grip to pick it up, carry it, drop it, or swing to throw it (`vrObjectGrab`).
- **World & Mod Interactions**: Point the **Pointer Ray** (with optional **Hover Labels** via `vrPointerLabels`) and pull the trigger to operate:
  - **Animated Objects**: Open, close, or reverse building doors, roller doors, gates, and barriers while standing in their trigger zone.
  - **Interactive Control**: Select and trigger **Click Points** inside cabs and on vehicle exteriors.
  - **Manual Attach**: Attach/detach Implements at the hitch, connect/disconnect PTO stubs, and connect/disconnect hose couplers at **Coupling Points**.

---

## Installation

**Requirements**: Windows 10/11 (64-bit), Farming Simulator 25 (Steam, Epic Games, or GIANTS standalone), and an OpenXR-capable PC VR headset.

> [!NOTE]
> Make sure Farming Simulator 25 is closed before installing, upgrading, or uninstalling.

### Installer (recommended)

1. Download `FS25_VR_v<version>_Setup.exe` from the [latest release](https://github.com/spectral-byte/FarmingSimVr/releases) and run it (requires administrator rights).
2. Select your game installation. If it is not detected automatically, click **Browse...** and choose the folder containing `x64\FarmingSimulator2025Game.exe`.
3. *(Optional)* Tick **Render Resolution** to set the game to your headset's per-eye resolution (windowed, 640 to 8192). Your `game.xml` is backed up first. Launch the game once before using this option on a brand-new install.
4. Complete the wizard.

> [!NOTE]
> The Installer is not code-signed, so Windows SmartScreen will show a warning. Click **More info**, then **Run anyway**.

The Installer places `version.dll` (the **Injector**) into the game's `x64` folder and `FS25_VRCompanion.zip` (the **Companion Mod**, kept zipped) into your `mods` folder.

<details>
<summary>Installer details: ReShade, upgrading from 1.1.9, crash dumps, silent install, and uninstall</summary>

- **ReShade compatibility**: ReShade and other tools that provide a `dxgi.dll` remain untouched and continue working alongside FS25 VR, including in the headset.
- **Existing `version.dll`**: Any non-FS25 VR `version.dll` is backed up to `version.dll.fs25vr-backup` and restored on uninstall.
- **Upgrading from 1.1.9 or earlier**: Earlier releases installed as `dxgi.dll`. The Installer removes that old `dxgi.dll` and restores any `dxgi.dll` it had moved aside (such as ReShade).
- **Windows crash dumps**: The Installer configures Windows Error Reporting `LocalDumps` for `FarmingSimulator2025Game.exe` so crashes produce a dump file for bug reports (see [The game crashed](#the-game-crashed)). Existing settings for the game are left untouched. Untick the box on the **Crash Dumps** wizard page—or pass `/FS25VR_NOCRASHDUMPS`—to skip this.
- **Silent install**:
  ```powershell
  FS25_VR_v<version>_Setup.exe /VERYSILENT /DIR="<game folder>"
  ```
  Optional flags: `/FS25VR_RESOLUTION=WxH` (e.g. `4000x2500`), `/FS25VR_NOCRASHDUMPS`.
- **Uninstall**: Run the Setup exe again and choose **Uninstall**, remove **FS25 VR** from *Settings > Apps > Installed apps*, or run `FS25_VR_v<version>_Setup.exe /FS25VR_UNINSTALL`. Uninstall removes `version.dll`, `FS25_VRCompanion.zip`, `fs25_vr.log`, and `fs25_vr_crash.dmp`; restores backed-up `version.dll` and Render Resolution; removes any Windows crash dump setting the Installer created (unless you changed it); leaves `dxgi.dll` (such as ReShade) alone; and keeps your saved VR settings.

</details>

### Manual install

1. Copy `version.dll` from the release zip into the game's `x64` folder (next to `FarmingSimulator2025Game.exe`):
   - **Steam**: `C:\Program Files (x86)\Steam\steamapps\common\Farming Simulator 25\x64\`
   - **GIANTS Standalone**: `C:\Program Files\Farming Simulator 2025\x64\`
   - **Epic Games**: `C:\Program Files\Epic Games\FarmingSimulator25\x64\`
2. If that folder contains a `dxgi.dll` from FS25 VR 1.1.9 or earlier, delete it (FS25 VR stays inactive while it is present). Keep any `dxgi.dll` belonging to another tool such as ReShade.
3. Copy `FS25_VRCompanion.zip` into `Documents\My Games\FarmingSimulator2025\mods\`. **Do not unzip it.**

To temporarily disable VR, rename or remove `version.dll`.

### Launch

1. Start your OpenXR runtime (Quest Link/AirLink, Virtual Desktop, SteamVR, etc.) and connect your headset.
2. Launch **Farming Simulator 25**.
3. When loading or creating a savegame, enable **FS25 VR Companion Mod** in the mod list.

---

## Controls

All actions below can be rebound in the in-game Controls screen under **FS25 VR**.

| Action | Keyboard | Gamepad |
| :--- | :--- | :--- |
| **Recenter VR View** | `NumPad 5` | `L3` (Left Stick Click, Button 11) |
| **Set VR Seat Position** | `Right Ctrl + NumPad 5` | *(unbound; bind in Controls screen)* |
| **Reset VR Seat Position** *(in-cab)* | *(unbound; bind in Controls screen)* | *(unbound; bind in Controls screen)* |
| **Toggle VR View Mode** *(3D VR / 2D Floating Window Mode)* | `Right Ctrl + V` or `NumPad 0` | `Back` (Button 9) · *Virtual Gamepad: `L3 + Start`* |
| **Toggle VR HUD Mode** *(Full / Streamlined / Hidden)* | `Right Ctrl + H` | `Start` (Button 10) |
| **VR Snap Turn Left** | `NumPad 4` | `LB` (Button 5) |
| **VR Snap Turn Right** | `NumPad 6` | `RB` (Button 6) |

### Motion Controllers & Virtual Gamepad

Motion Controller triggers, grips, thumbsticks, and buttons reach the game through the **Virtual Gamepad** (`vrVirtualGamepad`, on by default), which appears as an Xbox-style pad in the highest free XInput slot. Each control on each hand is an independent input you can bind in the Controls screen for both game and VR actions.

- **D-pad chord**: Hold the click of the chord thumbstick (right stick by default; change with `vrVirtualGamepadDpad`) and push that stick to press D-pad directions. Clicking and releasing without pushing acts as the stick's normal click.
- **Valve Index trackpads**: Enable `vrVirtualGamepadTrackpad on` to map left trackpad press to `Start` and right trackpad press to `Back`.
- **Coexistence with wheels/gamepads**: You can set Motion Controllers down at any time and drive with a Wheel Peripheral, physical gamepad, or keyboard.

---

## Console Commands

Open the in-game console with `` ` `` / `~`. Running any command that takes arguments without arguments prints its usage and current value.

Settings are saved automatically to:
`Documents\My Games\FarmingSimulator2025\modSettings\FS25_VRCompanion\settings.xml`

*(Every setting command below is saved unless noted otherwise.)*

### Display, Performance & Mouse

| Command | Default | Description |
| :--- | :--- | :--- |
| `vrRenderingMode <afr\|dualpass\|toggle>` | `dualpass` | Switch Stereo Presentation Mode between Sequential Dual-Pass and Alternate Frame Rendering. |
| `vrFovOverscan [0-20]` | `0` | Render the view this many percent wider than the headset FOV to hide black borders during head movement. Takes effect immediately; higher values slightly soften the image. |
| `vrDesktopMirror [on\|off]` | `on` | Toggle the Desktop Mirror Window while the headset is in use to save a small amount of GPU time. Always shows when the headset is asleep/on the dashboard or before a savegame loads. |
| `vrMouseConfinement [on\|off]` | `on` | Keep the Desk Mouse inside the game picture while the headset is active and the window has focus. Always holds in the main menu until a savegame loads (and again after returning to the main menu). |
| `vrDlssObjMotion <on\|off>` | `on` *(not saved)* | Toggle moving-object recovery in the second eye of Sequential Dual-Pass under DLSS/DLAA or FSR3 so fast vehicles and traffic stay sharp in both eyes. Requires `vrDlssMvFix` on; disables itself for the session if the GPU cannot allocate the extra textures. |

### HUD, Menus & Dialogs

| Command | Default | Description |
| :--- | :--- | :--- |
| `vrHudState <0\|1\|2>` | `0` | Set HUD visibility state: `0` Hidden, `1` Streamlined, `2` Full. |
| `vrHudDepth [1.0-5.0]` | `2.5` | Distance in metres to the HUD Groups panel. Further looks smaller and nearer the centre; nearer grows toward the corners. Takes effect immediately. |
| `vrHudGroup <map\|speedometer\|info\|controls> <h> <v> [scale]` | *(see note)* | Set horizontal/vertical corner margins and optional scale for a HUD Group. Defaults: `speedometer 0.30 0.20 0.82`, `map 0.30 0.22 0.82`, `info 0.30 0.30 0.82`, `controls 0.30 0.30 0.82`. |
| `vrHudGroupShow <group> <streamlined\|full> <on\|off>` | — | Choose which HUD Groups appear in Streamlined and Full HUD states. |
| `vrHudSafeArea <horizontal> <vertical>` | `0.30 0.22` | Viewport margin keeping non-group HUD elements (warnings, notifications, other mods) inside the headset sweet spot. |
| `vrHudLoadNotification <true\|false>` | `false` | Show a notice with the active HUD state when a savegame loads. |
| `vrHudReset` | — | Reset all HUD settings (Safe Area, HUD Groups, HUD Depth, load notification) to defaults and save. Leaves Seat Offsets, Menu Distance, and Motion Controller settings unchanged. |
| `vrMenuDistance [1.0-5.0]` | `1.5` | Distance in metres for 2D menus (including the main menu from startup) and 2D Floating Window Mode. Takes effect immediately. |
| `vrDialogDepth [0.5-5.0]` | `2.5` | Depth in metres for Stereo Dialogs (such as the Highlands Fishing DLC fish catch dialog). |

### Camera, Seating & Locomotion

| Command | Default | Description |
| :--- | :--- | :--- |
| `vrSnapTurnAngle <degrees>` | `90` | Snap Turn step in degrees (any value above `0` up to `360`). |
| `vrRecenterMode [Both\|VehicleOnly\|toggle]` | `Both` | What **Recenter VR View** resets: `Both` the vehicle camera and VR tracking space, or `VehicleOnly`. |
| `vrSeatOffset [<forward> <up> <right> \| reset]` | `0 0 0` | Move your in-cab head rest position in metres from the vehicle's eye point (`±0.5` per axis). Saved per vehicle model and in-cab camera. |

### Motion Controllers & Virtual Gamepad

| Command | Default | Description |
| :--- | :--- | :--- |
| `vrMotionControllers <on\|off>` | `on` | Master switch for Motion Controller input. |
| `vrVirtualGamepad <on\|off>` | `on` | Expose Motion Controllers as an Xbox-style pad in the highest free XInput slot without restarting. Reads neutral while `vrMotionControllers` is `off`. |
| `vrVirtualGamepadRumble [0.0-1.0]` | `0.5` | Intensity of game rumble sent to Motion Controllers through the Virtual Gamepad (`0.0` disables rumble). |
| `vrVirtualGamepadDpad [right\|left\|off]` | `right` | Choose which thumbstick click activates the Virtual Gamepad's D-pad chord (hold click and push stick). |
| `vrVirtualGamepadTrackpad <on\|off>` | `off` | *(Valve Index)* Map left trackpad press to Start and right trackpad press to Back on the Virtual Gamepad. |

### Hands, Wheel Grab, Cab Controls & Wrist Watch

| Command | Default | Description |
| :--- | :--- | :--- |
| `vrWheelGrab <on\|off>` | `on` | Steer in-cab by squeezing grip with a Virtual Hand on the Steering Wheel rim. Turn `off` if resting hands near the wheel while driving with a Wheel Peripheral. |
| `vrWheelGrabGain [<gain>\|reset]` | `1.0` | Steering Wheel rotation multiplier (`0.5` to `3.0`). `1.0` matches your hands 1:1; higher values reach full lock with less hand-over-hand turning. |
| `vrCabControls <on\|off>` | `off` | *(Experimental)* Grip and tilt loader/crane Cab Joysticks and Drive Joysticks in-cab. Independent of `vrWheelGrab`; see details below. |
| `vrCabControlsDeadzone [degrees\|default]` | `2` | Tilt deadzone in degrees (`0` to `15`) before a held Cab Joystick sends movement. |
| `vrCabControlsFullDeflection [degrees\|default]` | `20` | Tilt angle in degrees (`5` to `60`) for full movement. Sticks with smaller engine travel ranges (15° loader stick, 8° Drive Joystick drive axis) reach full movement at their own range. |
| `vrWristWatch [off\|left\|right]` | `left` | Show the Wrist Watch on the left or right Virtual Hand, or hide it. Independent of `vrToolHand`. Displays game time, time scale, vehicle fuel and fill levels (first by name, additional ones as percentages beside fuel), or farm money on foot. |

<details>
<summary>More about Cab Controls & Drive Joysticks</summary>

- **Loader & crane Cab Joysticks**: Squeeze the grip with a Virtual Hand at a cab joystick and tilt forward/back and left/right to drive its axes. Releasing returns it to neutral. With `vrCabControls on`, the in-cab loader stick also animates with the arm even when an attachment has no arm of its own.
- **Drive Joysticks** *(skid steers, track loaders, feller bunchers, skidders)*: Grip the left drive stick and tilt left/right to steer. On skid steers and track loaders, tilt forward to drive forward and back to drive in reverse regardless of direction-change mode (the machine brakes to a stop before reversing). Tilting past the deadzone disengages cruise control; haptics pulse on grab and at full steering lock; releasing returns steering and pedals to the game.
- **Two-handed operation**: One hand can hold the Drive Joystick (or Steering Wheel) while the other operates a loader or crane Cab Joystick. Wheel Grab steps aside automatically on vehicles with a Drive Joystick.

</details>

### Hand Tools, Object Grab, Pointer & DLC

| Command | Default | Description |
| :--- | :--- | :--- |
| `vrHandTools <on\|off>` | `on` | Place supported Hand Tools (pressure washer lance, flashlight, chainsaw, spray can, horse brush, fishing rod) in your Tool Hand so they aim and act where you point them. |
| `vrToolHand <left\|right>` | `right` | Choose which Motion Controller is your Tool Hand. The opposite hand acts as the Pointer Hand for Click Points. |
| `vrChainsawReach [<metres> \| default \| game]` | `default` | Distance past the bar tip (`0` to `3` m; `0.15` for contact-only) at which the chainsaw detects a tree, or `default`/`game` for the game's own reach. |
| `vrHandToolOffset [<tool> <nudge dx dy dz \| turn rx ry rz \| reset> \| reset]` | `0` | Move (`nudge`, in metres) or rotate (`turn`, in degrees about hand X/Y/Z) a tool in your Tool Hand. `<tool>`: `lance`, `flashlight`, `chainsaw`, `spraycan`, `horsebrush`, or `fishingrod`. Saved per tool. |
| `vrObjectGrab <on\|off>` | `on` | On foot with empty hands, aim with the Pointer Ray and squeeze grip to pick up, carry (keeping grab orientation; game rotate/level actions still apply), drop, or swing-throw liftable objects. Respects game mass limits, pickup reach, and super strength. |
| `vrPointerCone [degrees]` | `5` | Cone width (`0.5` to `45` degrees) around the Pointer Ray used to select the nearest Interactive Control Click Point or Manual Attach Coupling Point. |
| `vrPointerLabels <on\|off>` | `off` | Show **Hover Labels** above the Pointer Ray endpoint naming the target or trigger action for Click Points, Coupling Points, Animated Objects, and Object Grab targets. |
| `vrFishCatch [ask\|sell\|release]` | `ask` | *(Highlands Fishing DLC)* Choose whether catching a fish opens the sell-or-release dialog (`ask`) or answers it immediately (`sell` / `release`) with a brief confirmation message. |

### Diagnostics

| Command | Saved | Description |
| :--- | :--- | :--- |
| `vrStatus` | Read-only | Print a one-field-per-line summary of the VR state to the console and `log.txt`, ready to paste into a bug report: Companion Mod and Injector versions, Stereo Presentation Mode, Pass-Through Mode, 2D Floating Window Mode, active camera and Seat Offset, HUD/Menu/Dialog depths, active upscaler with Per-Eye Motion Vector Correction state and auto-near estimate, and each hand's OpenXR interaction profile. Fields an older Injector cannot report read `unavailable`. |

---

## Troubleshooting

### Black edges at the borders of the view during head movement

Most commonly seen on Virtual Desktop, where a thin black strip appears briefly at the edges when turning your head. Open the console and try `vrFovOverscan 5`, increasing to `vrFovOverscan 10` if edges still appear. It takes effect immediately and is saved. Because the same Render Resolution covers a wider view, the image softens slightly; increase Render Resolution by the same percentage to restore sharpness.

### Ghosting or double vision with anti-aliasing

Do not use the in-engine TAA in VR—it causes temporal ghosting between eyes. Switch to **DLSS/DLAA** or **FSR3** in the game's graphics settings instead; both maintain separate per-eye history buffers in SDP and AFR.

### The Injector and the Companion Mod are from different versions

When a savegame loads, a blinking warning says the Companion Mod is one version and the Injector another, and ends with `"Install both files from the same release."` FS25 VR consists of two paired files: `version.dll` (the Injector) and `FS25_VRCompanion.zip` (the Companion Mod). If only one was updated, features may be missing or behave unexpectedly while VR keeps running as well as it can.

1. Download the release you want from the [GitHub Releases](https://github.com/spectral-byte/FarmingSimVr/releases) page and take both files from it.
2. Replace `version.dll` in the game's `x64` folder and `FS25_VRCompanion.zip` in `Documents\My Games\FarmingSimulator2025\mods\` (do not unzip it)—or run the Installer, which always installs both.

If the warning says the Injector is **an older version**, it is from FS25 VR 1.2.0-pre.1 or an earlier release, which did not report its version number. FS25 VR 1.2.0 and later report their version directly. Install `version.dll` from the same release as the mod.

Both `log.txt` (in `Documents\My Games\FarmingSimulator2025`) and `fs25_vr.log` record both versions every time a savegame loads. Include them in bug reports.

### The game crashed

When filing a bug report, run `vrStatus` if possible and attach the log and crash dumps. **Zip crash dumps first**—they can contain local file paths and your Windows user name.

- **`fs25_vr.log`**: The Injector's log in the game's `x64` folder (next to `FarmingSimulator2025Game.exe`). A crash writes a final Crash Line naming what faulted.
- **`fs25_vr_crash.dmp`**: The Injector Crash Dump in the same folder, overwritten by the next crash. If the last line of `fs25_vr.log` says `no dump written`, it explains why.
- **Windows crash dump**: The newest `FarmingSimulator2025Game.exe.<number>.dmp` in `%LOCALAPPDATA%\CrashDumps` (paste into the File Explorer address bar). Windows keeps the last three.

The Installer enables Windows crash dumps for `FarmingSimulator2025Game.exe` automatically (unless you unticked the **Crash Dumps** box, passed `/FS25VR_NOCRASHDUMPS`, or already had a setting for the game).

<details>
<summary>Manual install: enable or disable Windows crash dumps</summary>

To turn Windows crash dumps **on**, open an Administrator Command Prompt and run:

```cmd
powershell -NoProfile -Command "$k = 'HKLM:\SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps\FarmingSimulator2025Game.exe'; New-Item $k -Force | Out-Null; @{DumpType=0; CustomDumpFlags=0x1060; DumpCount=3}.GetEnumerator() | ForEach-Object { New-ItemProperty $k -Name $_.Key -Value $_.Value -PropertyType DWord -Force | Out-Null }"
```

To turn them **off** again, open an Administrator Command Prompt and run:

```cmd
powershell -NoProfile -Command "$p = 'HKLM:\SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps'; Remove-Item ($p + '\FarmingSimulator2025Game.exe') -Recurse -ErrorAction SilentlyContinue; if ((Test-Path $p) -and -not (Get-Item $p).ValueCount -and -not (Get-ChildItem $p)) { Remove-Item $p }"
```

This removes the game's key, and removes the parent `LocalDumps` key if nothing else remains in it. (The Installer's uninstaller only removes `LocalDumps` if the Installer originally created it.) Note that Windows will not write a dump if automatic application crash debugging (a JIT debugger) is configured on your machine.

</details>

---

## How It Works

FS25 VR consists of two parts:

- **Injector (`version.dll`)**: Loaded by the game from its `x64` folder. Hooks Direct3D 12 swapchain presentation via the system `dxgi.dll`, manages the OpenXR session and per-eye upscaler contexts, and shares poses and frame state with the game through the global `VRBridge` Luau table.
- **Companion Mod (`FS25_VRCompanion.zip`)**: A Luau mod running inside GIANTS Engine 10. Reads `VRBridge` to drive stereo cameras, HUD Groups, Seat Offsets, Snap Turn, Virtual Hands, Hand Tools, Wheel Grab, Cab Controls, and world/mod interactions.

For architecture decisions and domain terminology, see [`CONTEXT.md`](CONTEXT.md) and [`docs/adr/`](docs/adr/).

---

## Building from Source

Local builds run the same steps as CI. Execute commands in PowerShell from the repository root.

### Prerequisites

- **Visual Studio 2022+** (or Build Tools for Visual Studio) with the *Desktop development with C++* workload (MSVC x64 compiler and Windows SDK).
- **CMake 3.20+** and **Ninja** on `PATH` (Visual Studio's *C++ CMake tools for Windows* component provides both after running `enter_msvc_env.ps1`).
- **Git** and internet access on the first configure: CMake fetches OpenXR-SDK, GoogleTest, Luau, and MinHook at pinned commits into `.deps`.
- **Inno Setup 6** *(optional)*: Only needed to build the Installer via `scripts\package_release.ps1`.

### Configure, build, and test

```powershell
scripts\enter_msvc_env.ps1      # adds MSVC x64 compiler to PATH for this shell
cmake --preset local
cmake --build build --target injector fs25_vr_tests
ctest --test-dir build --output-on-failure --timeout 120
```

This outputs the Injector to `build\version.dll`. Run `ctest` without `-j` because some tests share files, or run the entire suite in one process with `build\fs25_vr_tests.exe --gtest_brief=1`.

- `local` preset: Shipped configuration (`Ninja`, `RelWithDebInfo`, build tree in `build`, dependencies in `.deps`).
- `ci` preset: Same as `local` with warnings treated as errors—use this to verify changes match CI.
- **No headset required for tests**: Tests point the OpenXR loader at a nonexistent runtime manifest so no installed VR runtime is launched, and VR session tests use an in-process fake runtime.

### Deploy to the game

```powershell
scripts\deploy.ps1 -GameDir "D:\Games\Farming Simulator 25"
```

Copies `build\version.dll` into the game's `x64` folder and packs `FS25_VRCompanion.zip` into `Documents\My Games\FarmingSimulator2025\mods\`. Omit `-GameDir` to use the default Steam location. Close the game before deploying.

---

## License & Credits

Copyright © 2026 spectral-byte. Licensed under the [GNU General Public License v3.0](LICENSE).

- Built with Khronos OpenXR, Luau, MinHook, and GoogleTest (release bundles include `THIRD_PARTY_NOTICES.txt`).
- Virtual Hand glove model: *"Gloved Hand"* by J-Toastie ([source](https://poly.pizza/m/MTB4egc4Vh)), licensed under [CC BY 3.0](https://creativecommons.org/licenses/by/3.0/), modified for FS25 VR (scaled, rigged for GIANTS Engine 10, mirrored for the right hand); see [`mods/FS25_VRCompanion/models/VirtualHand_ATTRIBUTION.txt`](mods/FS25_VRCompanion/models/VirtualHand_ATTRIBUTION.txt).
- Farming Simulator 25 is a trademark of GIANTS Software GmbH.
