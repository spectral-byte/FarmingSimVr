param(
    [string]$ReleaseVersion = ""
)
$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$builtDll = Join-Path $repoRoot "build\version.dll"
$builtPdb = Join-Path $repoRoot "build\version.pdb"
$companionDir = Join-Path $repoRoot "mods\FS25_VRCompanion"
$releaseDir = Join-Path $repoRoot "build\release"
$modDescPath = Join-Path $companionDir "modDesc.xml"
$licensePath = Join-Path $repoRoot "LICENSE"

function Assert-TarSucceeded([string]$zipPath) {
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $zipPath)) {
        $exitCode = $LASTEXITCODE
        Remove-Item -LiteralPath $zipPath -Force -ErrorAction SilentlyContinue
        Write-Error "tar.exe failed to create $zipPath (exit code $exitCode)."
    }
}

function Invoke-Tar([string]$zipPath, [string[]]$arguments) {
    $previous = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        & tar.exe -a -cf $zipPath @arguments
    } finally {
        $ErrorActionPreference = $previous
    }
    Assert-TarSucceeded $zipPath
}

Write-Host "Packaging FS25 VR Release..."

& (Join-Path $PSScriptRoot "check_build_config.ps1") (Join-Path $repoRoot "build")

if (-not (Test-Path $builtDll)) {
    Write-Error "build\version.dll not found. Build project first (cmake --preset local, then cmake --build build --target injector)."
}

if (-not (Test-Path $builtPdb)) {
    Write-Error "build\version.pdb not found. The linker writes it next to version.dll, and every release must carry the Injector's symbols (the symbols zip). Rebuild the Injector (cmake --build build --target injector); do not copy a version.dll in without its PDB."
}
. (Join-Path $PSScriptRoot "symbols_identity.ps1")
Assert-PdbBelongsToDll $builtPdb $builtDll

& (Join-Path $PSScriptRoot "check_injector_imports.ps1") $builtDll

[xml]$modDesc = Get-Content $modDescPath -Raw
$version = $modDesc.modDesc.version
if ([string]::IsNullOrWhiteSpace($version)) {
    Write-Error "No <version> element found in $modDescPath."
}
$publishedVersion = $version -replace '\.0$', ''
if ($ReleaseVersion -ne "") {
    if ($ReleaseVersion -cnotmatch '^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)(-[a-z0-9]+(\.[a-z0-9]+)*)?$') {
        Write-Error "The release version '$ReleaseVersion' is not a version. Expected MAJOR.MINOR.PATCH, optionally followed by a pre-release suffix (1.2.0, 1.2.0-pre.1), without the leading v."
    }
    if (($ReleaseVersion -replace '-.*$', '') -ne $publishedVersion) {
        Write-Error "The release version '$ReleaseVersion' is not the Companion Mod's version $version (in $modDescPath), which is released as $publishedVersion."
    }
    $publishedVersion = $ReleaseVersion
}
$assetVersion = if ($ReleaseVersion -ne "") { $ReleaseVersion } else { $version }
$bundleName = "FS25_VR_v$assetVersion"
$bundleDir = Join-Path $releaseDir $bundleName

if (Test-Path $releaseDir) {
    Remove-Item $releaseDir -Recurse -Force
}
New-Item -ItemType Directory -Path "$bundleDir\x64" -Force | Out-Null
New-Item -ItemType Directory -Path "$bundleDir\mods" -Force | Out-Null

Copy-Item $builtDll "$bundleDir\x64\version.dll" -Force
Copy-Item $builtDll "$releaseDir\version.dll" -Force
Copy-Item $builtPdb "$releaseDir\version.pdb" -Force
Write-Host "[Package] Staged version.dll and version.pdb"

$depsDir = Join-Path $repoRoot "build\_deps"
$cmakeCache = Join-Path $repoRoot "build\CMakeCache.txt"
if (Test-Path $cmakeCache) {
    $baseDirLine = Select-String -Path $cmakeCache -Pattern '^FETCHCONTENT_BASE_DIR:[A-Z]+=(.+)$' | Select-Object -First 1
    if ($baseDirLine) {
        $depsDir = $baseDirLine.Matches[0].Groups[1].Value.Trim()
    }
}
$notices = @(
    @{ Name = "MinHook";            File = "minhook-src\LICENSE.txt" },
    @{ Name = "Luau";               File = "luau-src\LICENSE.txt" },
    @{ Name = "Lua (used by Luau)"; File = "luau-src\lua_LICENSE.txt" },
    @{ Name = "OpenXR SDK";         File = "openxr-src\LICENSE" }
)
$noticeText = foreach ($notice in $notices) {
    $path = Join-Path $depsDir $notice.File
    if (-not (Test-Path $path)) {
        Write-Error "$path not found. Configure the build first (cmake --preset local) so dependencies are fetched."
    }
    "=" * 80
    "  $($notice.Name)"
    "=" * 80
    Get-Content $path -Raw
    ""
}
$modelAttribution = Join-Path $companionDir "models\VirtualHand_ATTRIBUTION.txt"
if (-not (Test-Path $modelAttribution)) {
    Write-Error "$modelAttribution not found."
}
$noticeText += "=" * 80
$noticeText += "  Virtual Hand model (Gloved Hand)"
$noticeText += "=" * 80
$noticeText += Get-Content $modelAttribution -Raw
Set-Content -Path "$bundleDir\THIRD_PARTY_NOTICES.txt" -Value $noticeText -Encoding utf8
Write-Host "[Package] Wrote THIRD_PARTY_NOTICES.txt"

Copy-Item $licensePath "$bundleDir\LICENSE" -Force
Write-Host "[Package] Staged LICENSE"

Push-Location $companionDir
try {
    Invoke-Tar "$bundleDir\mods\FS25_VRCompanion.zip" @("modDesc.xml", "icon_vr.png", "src/*.lua", "models/*", "-C", $repoRoot, "LICENSE")
    Copy-Item "$bundleDir\mods\FS25_VRCompanion.zip" "$releaseDir\FS25_VRCompanion.zip" -Force
    Write-Host "[Package] Packaged FS25_VRCompanion.zip"
} finally {
    Pop-Location
}

$readmeContent = @"
================================================================================
  Farming Simulator 25 VR (FS25 VR) - Version $version
  Virtual Reality for GIANTS Engine 10 under Direct3D 12
================================================================================

RECOMMENDED: USE THE INSTALLER
--------------------------------------------------------------------------------
Run FS25_VR_v${publishedVersion}_Setup.exe (published next to this zip on the GitHub Release).
It finds your Farming Simulator 25 folder (Steam, Epic Games or GIANTS) and
pre-selects it; if there are several you pick one, and if none is found you
browse to the folder that contains x64\FarmingSimulator2025Game.exe. It places the
files below for you and adds FS25 VR to Add/Remove Programs for uninstalling.
Close the game first.

- Render Resolution page: optionally tick "Set the game's Render Resolution" and
  enter your headset's per-eye width and height (640 to 8192). The Installer sets
  the game to windowed mode at that size and keeps a copy of your game.xml as
  game.xml.fs25vr-backup. Launch the game once first if there is no game.xml yet.
- Silent install: FS25_VR_v${publishedVersion}_Setup.exe /VERYSILENT /DIR="<game folder>"
  Add /FS25VR_RESOLUTION=WxH (for example /FS25VR_RESOLUTION=4000x2500) to set the
  Render Resolution without the wizard page. An invalid value fails the install.
  If game.xml can't be edited (for example it is read-only), FS25 VR stays
  installed and Setup exits with code 20.
  A silent run over an existing install upgrades it and never asks anything.
- FS25 VR is version.dll, so a dxgi.dll in the game folder (ReShade, for one)
  stays where it is and keeps working. A version.dll that is not part of
  FS25 VR is moved to version.dll.fs25vr-backup before FS25 VR is installed.
- Upgrading from FS25 VR 1.1.9 or earlier (which was dxgi.dll) removes that
  dxgi.dll and puts back a dxgi.dll it had moved aside for it, such as ReShade.
- Crash dumps for the game: the Installer turns on Windows' own crash dumps for
  FarmingSimulator2025Game.exe (a registry setting), so a crash leaves a file to
  attach to a bug report. See "IF THE GAME CRASHES" below. A setting you already
  had for the game is left alone. The wizard has a "Crash Dumps" page with a
  ticked box that says what Windows will keep; untick it to leave the setting
  alone. A silent install can leave the setting alone with /FS25VR_NOCRASHDUMPS
  (which also unticks the box in a wizard run).

Windows may show "Windows protected your PC" because the Installer is not
code-signed yet. This is expected: click "More info", then "Run anyway".

MANUAL INSTALLATION INSTRUCTIONS
--------------------------------------------------------------------------------

1. INSTALL INJECTOR DLL:
   Copy 'version.dll' from the 'x64' folder into your Farming Simulator 25 'x64' directory.
   If that folder has a 'dxgi.dll' from FS25 VR 1.1.9 or earlier, delete it: FS25 VR stays
   inactive while it is there. Keep a 'dxgi.dll' that belongs to something else, such as ReShade.
   
   - Steam Default Path:
     C:\Program Files (x86)\Steam\steamapps\common\Farming Simulator 25\x64\
   
   - GIANTS Standalone Default Path:
     C:\Program Files\Farming Simulator 2025\x64\
   
   - Epic Games Default Path:
     C:\Program Files\Epic Games\FarmingSimulator25\x64\

   (This folder contains 'FarmingSimulator2025Game.exe'.)

2. INSTALL COMPANION MOD:
   Copy 'FS25_VRCompanion.zip' from the 'mods' folder into your Farming Simulator 25 mods folder:
   
   %USERPROFILE%\Documents\My Games\FarmingSimulator2025\mods\

   NOTE: Do NOT extract or unzip 'FS25_VRCompanion.zip'! Farming Simulator reads it directly.

3. PLAY:
   - Start your VR runtime (Meta Quest Link / AirLink, Virtual Desktop, or SteamVR).
   - Launch Farming Simulator 25 normally.
   - When loading or starting a Career / Savegame, make sure "FS25 VR Companion Mod" is checked/enabled.
   - Put on your VR headset and enjoy!


CONTROLS & KEYBINDINGS
--------------------------------------------------------------------------------
- Recenter VR View:        NumPad 5  or  Gamepad L3 (Left Stick Click / Button 11)
- Set VR Seat Position:    Right Ctrl + NumPad 5  (no gamepad binding; bind one in the Controls screen)
- Reset VR Seat Position:  not bound by default; bind it in the Controls screen  (in a cab, clears the Seat Offset of the camera you are in)
- Toggle VR View Mode:     Right Ctrl + V or NumPad 0  or  Gamepad Back (Button 9)   (switches between 3D VR and 2D Floating Window Mode)
- Toggle VR HUD Mode:      Right Ctrl + H  or  Gamepad Start (Button 10)
- VR Snap Turn Left:       NumPad 4  or  Gamepad LB (Left Bumper / Button 5)
- VR Snap Turn Right:      NumPad 6  or  Gamepad RB (Right Bumper / Button 6)


PERFORMANCE & SETTINGS
--------------------------------------------------------------------------------
- Sequential Dual-Pass (SDP):
  Default mode. Renders both eyes each frame and suits high-end GPUs.

- Alternate Frame Rendering (AFR):
  Alternates eye rendering per frame. Lightweight for midrange GPUs.

- Upscaling and anti-aliasing:
  DLSS/DLAA and FSR3 work in both modes, with a separate history for each eye.
  Do not use the in-engine TAA: it ghosts in VR.

- In-Game Console Commands (press ~ to open console). Commands that take
  arguments print their usage and current values when run without any. Every
  command that changes a setting saves it, except vrDlssObjMotion; vrStatus only
  reads the VR state and saves nothing:
  * vrStatus                             (print the VR state, one field per line, to paste into a bug report: versions,
                                          Stereo Presentation Mode, Pass-Through Mode, 2D Floating Window Mode, camera
                                          and Seat Offset, HUD Depth, Menu Distance, upscaler and controller profiles;
                                          "unavailable" where an older Injector cannot say)
  * vrRenderingMode <afr|dualpass|toggle>
  * vrDesktopMirror [on|off]             (turn the Desktop Mirror Window on or off; on by default, untested with frame generation)
  * vrFovOverscan [0-20]                 (widen the field of view the eyes are rendered with, in percent, to hide black edges during head movement; 0 by default)
  * vrMouseConfinement [on|off]          (keep the Desk Mouse on the game picture while the headset is in use; on by default)
  * vrHudGroup <map|speedometer|info|controls> <horizontal> <vertical> [scale]
                                         (defaults: speedometer 0.30 0.20 0.82, map 0.30 0.22 0.82,
                                          info 0.30 0.30 0.82, controls 0.30 0.30 0.82)
  * vrHudGroupShow <map|speedometer|info|controls> <streamlined|full> <on|off>
                                         (which HUD groups show in the Streamlined and the Full HUD)
  * vrHudSafeArea <horizontal> <vertical>      (HUD Safe Area, default: 0.30 0.22)
  * vrHudDepth [1.0-5.0]                 (how far away the HUD is, in metres; further away it looks smaller and nearer
                                          the middle of the view; 2.5 by default)
  * vrHudState <0|1|2>                   (the HUD state: 0 = Hidden, 1 = Streamlined, 2 = Full)
  * vrHudLoadNotification <true|false>   (show the HUD state in a notice when a savegame loads; off by default)
  * vrHudReset                           (put every HUD setting back to its default and save; Seat Offsets, Menu
                                          Distance, Motion Controllers and all other settings stay as they were)
  * vrDialogDepth [0.5-5.0]              (how far back the fish catch dialog reads in the headset, in metres; 2.5 by default)
  * vrMenuDistance [1.0-5.0]             (how far away menus, the main menu included, and 2D Floating Window Mode
                                          are shown, in metres; 1.5 by default)
  * vrSnapTurnAngle <degrees>            (any angle above 0 up to 360 degrees; default: 90)
  * vrRecenterMode [Both|VehicleOnly|toggle]
                                         (what Recenter VR View resets: Both = the vehicle camera and the VR tracking
                                          space, VehicleOnly = the vehicle camera only)
  * vrSeatOffset [<forward> <up> <right> | reset]
                                         (move where your head rests in the cab you are in, in metres from the vehicle's
                                          own eye point, up to 0.5 each way, kept for that vehicle model and camera;
                                          Set VR Seat Position sets it from where your head is, Reset VR Seat Position clears it)
  * vrMotionControllers <on|off>         (use the Motion Controllers; on by default)
  * vrVirtualGamepad <on|off>            (the Motion Controllers as an Xbox pad you bind in the Controls screen; on by default)
  * vrVirtualGamepadRumble [0.0-1.0]     (how strongly the game's rumble plays on the Motion Controllers through the Virtual
                                          Gamepad, 0.0 is off; 0.5 by default)
  * vrVirtualGamepadDpad [right|left|off] (which thumbstick click makes the Virtual Gamepad's D-pad: hold the click and push
                                          the stick; right by default, left for left-handers, off for none)
  * vrVirtualGamepadTrackpad <on|off>   (Valve Index: the left trackpad press is Start and the right one is Back on the
                                          Virtual Gamepad; off by default)
  * vrWheelGrab <on|off>                (steer by gripping the Steering Wheel with a Virtual Hand; on by default)
  * vrWheelGrabGain [<gain>|reset]       (how far the Steering Wheel turns for each turn of your hands in Wheel Grab,
                                          0.5 to 3.0; 1.0 turns it exactly as far as your hands, the default)
  * vrCabControls <on|off>              (move a loader or crane with a joystick in the cab by gripping it with a Virtual Hand; off by default.
                                         A vehicle whose left drive stick is its steering, such as a skid steer, has a Drive Joystick
                                         under the same switch: grip its handle and tilt it to either side to steer, and on a skid steer tilt it
                                         forward to drive forward and back to drive in reverse, whichever direction change
                                         setting you play with (the machine brakes to a stop before it changes direction); gamepad and
                                         keyboard steering and pedals lose while you hold it, and letting go gives them back to the game.
                                         The loader's stick also moves with the arm you drive)
  * vrCabControlsDeadzone [degrees]     (how far a hand tilts a Cab Joystick before it moves anything, 0 to 15; 2 by default)
  * vrCabControlsFullDeflection [degrees]
                                         (how far a hand tilts a Cab Joystick for full movement, 5 to 60; 20 by default. A stick the
                                          game draws moving over a smaller range, such as the 15 degrees of a loader stick or the 8 degrees
                                          of a Drive Joystick's drive axis, reaches full movement at that range instead)
  * vrHandTools <on|off>                 (hold the pressure washer lance, flashlight, chainsaw, spray can, horse brush and
                                          fishing rod in your Tool Hand; on by default)
  * vrToolHand <left|right>              (which Motion Controller is the Tool Hand; right by default)
  * vrChainsawReach [<metres> | default | game]
                                         (how far past the tip of its bar the chainsaw finds a tree: 0 to 3 metres, or
                                          the game's own reach; the game's own by default)
  * vrHandToolOffset [<tool> <nudge dx dy dz | turn rx ry rz | reset> | reset]
                                         (move or turn where a tool sits in your Tool Hand: <tool> is lance, flashlight,
                                          chainsaw, spraycan, horsebrush or fishingrod; nudge is in metres, turn in degrees.
                                          Each change is saved per tool; "<tool> reset" puts one tool back, "reset" all of them)
  * vrObjectGrab <on|off>                (pick up objects with a Motion Controller's grip while on foot; on by default)
  * vrPointerCone [degrees]              (how wide the cone around the Pointer Ray is inside which the nearest Click Point
                                          or Manual Attach Coupling Point is selected, 0.5 to 45; 5 by default)
  * vrPointerLabels <on|off>             (Hover Labels: the text drawn above the end of the Pointer Ray naming what a pull would do;
                                          off by default)
  * vrFishCatch [ask|sell|release]       (answer the fish catch dialog of the Highlands Fishing DLC for you; ask by default)
  * vrDlssObjMotion <on|off>             (compare the picture with and without the recovery of moving objects in the second
                                          eye of Sequential Dual-Pass under DLSS/DLAA or FSR3, which needs vrDlssMvFix on;
                                          on by default; not saved, it is on again at the next start)

Settings are automatically saved in:
Documents\My Games\FarmingSimulator2025\modSettings\FS25_VRCompanion\settings.xml


IF A WARNING SAYS THE INJECTOR AND THE COMPANION MOD ARE FROM DIFFERENT VERSIONS
--------------------------------------------------------------------------------
When a savegame loads, a blinking warning says the Companion Mod is one version
and the Injector another, and ends with "Install both files from the same
release." FS25 VR is two files that belong together: version.dll (the Injector)
and FS25_VRCompanion.zip (the Companion Mod). If you updated one and not the
other, features can be missing or behave oddly, with no other message. VR keeps
running as well as it can.

Copy both files from the same release: version.dll into the game's x64 folder and
FS25_VRCompanion.zip into Documents\My Games\FarmingSimulator2025\mods\ (see
MANUAL INSTALLATION INSTRUCTIONS), replacing the old ones. Do not unzip the mod.
The Installer always places both.

If the warning says the Injector is "an older version", it is from FS25 VR
1.2.0-pre.1 or an earlier release, which did not report which release it was.
FS25 VR 1.2.0 and later do, and the warning then names the version. Install
version.dll from the same release as the mod.

Both logs name the two versions every time a savegame loads, matching or not: the
game's log.txt (in Documents\My Games\FarmingSimulator2025) and fs25_vr.log.
Include them in a bug report.

IF THE GAME CRASHES
--------------------------------------------------------------------------------
The log and the crash dumps show where the game crashed, so attach them to your
bug report. Zip the dumps first: a dump can contain file paths and your Windows
user name.

- fs25_vr.log: the Injector's log, in the game's x64 folder (next to
  FarmingSimulator2025Game.exe). A crash finishes it, and its last line says what
  crashed.
- fs25_vr_crash.dmp: the Injector's own crash dump, in the same folder, written by
  the crash. The next crash replaces it. If the last line of the log says "no dump
  written", it also says why there is none.
- Windows' crash dump for the game: the newest
  FarmingSimulator2025Game.exe.<number>.dmp in %LOCALAPPDATA%\CrashDumps (paste
  that into the Explorer address bar). Windows keeps the last three.

The Installer turns on Windows' crash dump for FarmingSimulator2025Game.exe,
unless you unticked the box on its "Crash Dumps" page, ran it with
/FS25VR_NOCRASHDUMPS, or Windows already had a setting for the game, which the
Installer leaves as it is. If you installed by hand, turn it on yourself: open a
Command Prompt as administrator and run

powershell -NoProfile -Command "`$k = 'HKLM:\SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps\FarmingSimulator2025Game.exe'; New-Item `$k -Force | Out-Null; @{DumpType=0; CustomDumpFlags=0x1060; DumpCount=3}.GetEnumerator() | ForEach-Object { New-ItemProperty `$k -Name `$_.Key -Value `$_.Value -PropertyType DWord -Force | Out-Null }"

To turn it off again, open a Command Prompt as administrator and run

powershell -NoProfile -Command "`$p = 'HKLM:\SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps'; Remove-Item (`$p + '\FarmingSimulator2025Game.exe') -Recurse -ErrorAction SilentlyContinue; if ((Test-Path `$p) -and -not (Get-Item `$p).ValueCount -and -not (Get-ChildItem `$p)) { Remove-Item `$p }"

That removes the game's key, and the LocalDumps key above it too when nothing else
is left in it. The Installer's uninstall does the same, except that it removes
LocalDumps only when the Installer created it.

Windows writes no dump if automatic debugging for application crashes is set up on
your machine, that is, a debugger that Windows starts when an application crashes.


UNINSTALLATION
--------------------------------------------------------------------------------
- Installed with the Installer: run FS25_VR_v${publishedVersion}_Setup.exe again and choose
  "Uninstall" (the other choices are "Upgrade or reinstall" and "Cancel"), or
  uninstall "FS25 VR" from Add/Remove Programs. For scripts,
  FS25_VR_v${publishedVersion}_Setup.exe /FS25VR_UNINSTALL runs the uninstaller unattended
  and exits with its exit code (non-zero if FS25 VR is not installed or the game
  is running).
  Uninstalling removes version.dll, FS25_VRCompanion.zip, fs25_vr.log and the
  Injector's crash dump, and keeps your VR settings in modSettings. It puts back the version.dll it moved
  aside (or keeps a version.dll you installed over FS25 VR's since), leaves a
  dxgi.dll such as ReShade's alone, and
  restores your original Render Resolution unless you changed the width, height
  or fullscreen mode in the game since. game.xml.fs25vr-backup stays. It also
  removes the crash dump setting the Installer made, unless you changed it since.
- Installed manually:
  Delete 'version.dll' from the game's 'x64' folder, and
  delete 'FS25_VRCompanion.zip' from your 'mods' folder.

LICENSE
--------------------------------------------------------------------------------
Copyright (C) 2026 spectral-byte.
FS25 VR is free software licensed under the GNU General Public License v3.0;
see LICENSE. Bundled third-party library licenses are in THIRD_PARTY_NOTICES.txt.

For full documentation and source code, visit:
https://github.com/spectral-byte/FarmingSimVr
"@

Set-Content -Path "$bundleDir\README.txt" -Value $readmeContent -Encoding utf8

$zipBundle = Join-Path $releaseDir "$bundleName.zip"
Push-Location $bundleDir
try {
    Invoke-Tar $zipBundle @("x64/version.dll", "mods/FS25_VRCompanion.zip", "README.txt", "LICENSE", "THIRD_PARTY_NOTICES.txt")
    Write-Host "[Package] Created $zipBundle"
} finally {
    Pop-Location
}

$symbolsZip = Join-Path $releaseDir "${bundleName}_Symbols.zip"
Invoke-Tar $symbolsZip @("-C", $releaseDir, "version.pdb")
Write-Host "[Package] Created $symbolsZip"

$iscc = @(
    (Get-Command ISCC.exe -ErrorAction SilentlyContinue | ForEach-Object { $_.Source }),
    "${env:ProgramFiles(x86)}\Inno Setup 6\ISCC.exe",
    "$env:ProgramFiles\Inno Setup 6\ISCC.exe"
) | Where-Object { $_ -and (Test-Path $_) } | Select-Object -First 1
if (-not $iscc) {
    Write-Error "Inno Setup compiler (ISCC.exe) not found. Install Inno Setup 6 (choco install innosetup)."
}
$previous = $ErrorActionPreference
$ErrorActionPreference = "Continue"
try {
    & $iscc "/DAppVersion=$version" "/DAssetVersion=$assetVersion" "/DStageDir=$bundleDir" "/DOutputDir=$releaseDir" (Join-Path $repoRoot "installer\fs25_vr.iss")
} finally {
    $ErrorActionPreference = $previous
}
if ($LASTEXITCODE -ne 0) {
    Write-Error "Inno Setup failed to build the Installer (exit code $LASTEXITCODE)."
}
$setupExe = Join-Path $releaseDir "${bundleName}_Setup.exe"
if (-not (Test-Path $setupExe)) {
    Write-Error "Expected $setupExe was not produced."
}
Write-Host "[Package] Built $setupExe"

Write-Host "Release packaging complete! Files located in: $releaseDir"
