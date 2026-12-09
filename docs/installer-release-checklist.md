# Installer release checklist (manual)

CI builds the Installer and runs it silently against a fake game folder (`scripts\test_installer.ps1`). It cannot check **game installation detection**, because that reads the real machine: the Steam registry entry and `libraryfolders.vdf`, the Epic Games Launcher manifests, and the GIANTS registry entry. Run this checklist by hand before each release, with the `FS25_VR_v<version>_Setup.exe` from `scripts\package_release.ps1`.

The detection code is `installer\game_detection.iss`, included by `installer\fs25_vr.iss`. Setup writes what it found to its log, so every check below can be confirmed with `/LOG`:

```powershell
.\FS25_VR_v<version>_Setup.exe /LOG="$env:TEMP\fs25vr-setup.log"
# afterwards, in the log:
Select-String "$env:TEMP\fs25vr-setup.log" -Pattern "Detected Farming Simulator 25|Upgrade:"
```

A line `Detected Farming Simulator 25 (Steam|Epic Games|GIANTS): <folder>` is logged for every installation found. To check detection without installing anything, run the wizard and cancel on the folder page.

Use a machine or VM where you can install the game from each store, and uninstall FS25 VR between items (Settings > Apps > FS25 VR) so a previous install does not pre-select its own folder (item 7 covers that on purpose). Cancel the wizard once you have seen the page; you only need to finish an install where the item says so.

## 1. Steam, default library

- [ ] FS25 installed through Steam in the default library (`...\Steam\steamapps\common\Farming Simulator 25`).
- [ ] Run the Installer. The folder page is pre-filled with that folder and no installation picker is shown.
- [ ] The log has `Detected Farming Simulator 25 (Steam): ...`.

## 2. Steam library on a second drive

- [ ] In Steam: Settings > Storage, add a library on another drive, then move FS25 there (right-click the game > Properties > Installed Files > Move install folder). The default library must no longer hold the game.
- [ ] `<Steam>\steamapps\libraryfolders.vdf` lists the second drive (`"path"` entry).
- [ ] Run the Installer. The folder page is pre-filled with the folder on the second drive.
- [ ] Finish the install and confirm `version.dll` landed in that folder's `x64`, then uninstall.

## 3. Epic Games

- [ ] FS25 installed through the Epic Games Launcher; `C:\ProgramData\Epic\EpicGamesLauncher\Data\Manifests\*.item` contains a manifest whose `InstallLocation` is the game folder.
- [ ] Run the Installer. The folder page is pre-filled with the Epic folder. The log has `Detected Farming Simulator 25 (Epic Games): ...`.
- [ ] Note: the Epic `InstallLocation` is assumed to be the folder that contains `x64\FarmingSimulator2025Game.exe`. If the log shows nothing for Epic, compare the manifest's `InstallLocation` with where the exe really is and fix `DetectEpicManifests`.

## 4. GIANTS standalone

- [ ] FS25 installed from the GIANTS installer (no Steam or Epic copy on the machine).
- [ ] Run the Installer. The folder page is pre-filled with the GIANTS folder. The log has `Detected Farming Simulator 25 (GIANTS): ...`.
- [ ] Note which of the two sources found it: the registry value `InstallDir` under `HKLM\SOFTWARE\WOW6432Node\GIANTS Software\FarmingSimulator2025`, or the default folder `C:\Program Files\Farming Simulator 2025`. If the real registry key or value name differs, fix `DetectGiantsStandalone` and record the real names here.

## 5. Two installations at once

- [ ] With two of the above on one machine (for example Steam and GIANTS standalone), run the Installer.
- [ ] After the license page a **Choose Installation** page lists both folders with their source in brackets, the first one selected.
- [ ] Picking the second one puts that folder on the folder page. Back, then picking the first one, changes it again.
- [ ] The same folder is never listed twice (for example a Steam library that `libraryfolders.vdf` lists more than once).

## 6. Browse to an invalid folder

- [ ] On the folder page click **Browse...** and choose a folder that is not a game folder (for example `C:\Windows`), then **Next**. An error says the folder is not a Farming Simulator 25 installation, and the wizard stays on the page.
- [ ] Browse to the real game folder: **Next** is accepted. Browse still works when an installation was pre-selected or picked.

## 7. Upgrade keeps the previous folder

- [ ] Install FS25 VR into installation A. With a second detected installation B on the machine, run the Installer again without `/DIR`: the folder page shows A (the previous folder), not B, and no picker is shown. The log has `Upgrade: keeping the previous game folder ...`.

## 8. Game Pass / Microsoft Store folder

- [ ] Browse to a Game Pass copy of the game (`C:\XboxGames\Farming Simulator 25\Content`, or a folder under `WindowsApps`) and click **Next**: a message says Microsoft Store / Game Pass installations are not supported. The wizard stays on the page.
- [ ] A silent run against the same folder (`/VERYSILENT /DIR="..."`) exits with a non-zero code, shows no message box, and the log contains the same message. (`scripts\test_installer.ps1` automates this with fake folders; this item checks it against a real Game Pass install.)

## 9. Setup offers to uninstall

`scripts\test_installer.ps1` automates `/FS25VR_UNINSTALL` and the silent upgrade; the question itself needs a person.

- [ ] With FS25 VR installed, run the Installer (double-click). Before any wizard page, a dialog says FS25 VR is already installed and offers **Upgrade or reinstall**, **Uninstall** and **Cancel**.
- [ ] **Cancel** (and the window's close button) ends Setup; FS25 VR is still installed and nothing changed.
- [ ] **Upgrade or reinstall** continues with the normal wizard (item 7: the previous folder is pre-selected).
- [ ] **Uninstall** opens the normal uninstaller (its own confirmation and "uninstall complete" message), and Setup shows no wizard. Afterwards `version.dll` and the Companion Mod zip are gone. With the game running, the uninstaller asks you to close it.
- [ ] With FS25 VR not installed, the dialog does not appear.
- [ ] `FS25_VR_v<version>_Setup.exe /VERYSILENT` over an existing install upgrades without any dialog.

## 10. Game running, interactive

- [ ] Start the game, then run the Installer and go through the wizard. At **Install** a box asks you to close the game. Choose **Cancel**: the wizard stops on the Preparing to Install page showing "Close Farming Simulator 25 to continue." with **Back** and **Cancel** available, and nothing was installed.
- [ ] Close the game, click **Back** and **Install** again: the install goes through.

## 11. Standard user elevating with another account

`scripts\test_installer.ps1` replaces the Documents folder with a fake one, so it never asks the player's own process where Documents is.

- [ ] On a Windows account that is not an administrator, launch the game once so `Documents\My Games\FarmingSimulator2025\game.xml` exists, then run the Installer with `/LOG` and enter an administrator's credentials at the UAC prompt.
- [ ] The log has `Documents folder: <the standard user's Documents>`, not the administrator's.
- [ ] Finish the install with the Render Resolution ticked: `FS25_VRCompanion.zip` is in the standard user's `mods` folder and their `game.xml` has the new width and height. Nothing was added to the administrator's `Documents\My Games`.
- [ ] Uninstall: the zip is gone from the standard user's `mods` folder and their `game.xml` has its original values again.

## 12. Upgrade from the dxgi.dll Injector with ReShade

FS25 VR up to 1.1.9 was `dxgi.dll` (ADR-0038). `scripts\test_installer.ps1` fakes the files such an install leaves, but not its uninstall log, which still names `x64\dxgi.dll`.

- [ ] Install ReShade for the game (it writes `x64\dxgi.dll`), then install FS25 VR 1.1.9 with its Setup: ReShade is moved to `dxgi.dll.fs25vr-backup`.
- [ ] Run this Installer over it. Afterwards `x64\version.dll` is ours, `x64\dxgi.dll` is ReShade's again (its file properties name ReShade), and there is no `dxgi.dll.fs25vr-backup`.
- [ ] Launch the game with the headset: `fs25_vr.log` has `Hooked the system's dxgi.dll as it loaded`, ReShade's effects show in the headset, and its overlay opens with Home.
- [ ] The menu shows in the headset and the game keeps running. Under SteamVR, `fs25_vr.log` has `D3D11On12CreateDevice with device ... (dxgi.dll) -> real ... (D3D12Core.dll)`, and `ReShade.log` has no `Device was lost`.
- [ ] Uninstall FS25 VR: `version.dll` is gone and ReShade's `dxgi.dll` is still there.

## 13. Crash Dumps checkbox in the wizard

`scripts\test_installer.ps1` runs Setup silently and cannot see the wizard's pages; it checks the setting itself (the key, the record, the switch) when it runs elevated. The checkbox needs a person. Use an administrator account that has no key for the game yet (`reg query "HKLM\SOFTWARE\Microsoft\Windows\Windows Error Reporting\LocalDumps\FarmingSimulator2025Game.exe" /reg:64` says it cannot find it), and uninstall FS25 VR between the runs below.

- [ ] Run the Installer and accept the UAC prompt. After the **Render Resolution** page there is a **Crash Dumps** page with one checkbox, **ticked**, and a short text that says Windows keeps the last 3 dumps in the `CrashDumps` folder in your local application data (`%LOCALAPPDATA%\CrashDumps`) and that a dump can contain file paths and your Windows user name. The text fits the page, nothing is cut off.
- [ ] Finish the install with it ticked. The `reg query` above now shows `DumpType` 0, `CustomDumpFlags` 0x1060 and `DumpCount` 3, and `C:\ProgramData\FS25 VR\crash-dumps.ini` exists. Uninstall FS25 VR: the key and `crash-dumps.ini` are gone.
- [ ] Run the Installer again, untick the box and finish. The `reg query` finds no key and there is no `crash-dumps.ini`. The log (run with `/LOG`) has `left alone because the Crash Dumps checkbox was unticked`.
- [ ] Run `FS25_VR_v<version>_Setup.exe /FS25VR_NOCRASHDUMPS` (no `/VERYSILENT`): the **Crash Dumps** page shows the checkbox **unticked**. Ticking it by hand and finishing writes the key.
- [ ] Run `FS25_VR_v<version>_Setup.exe /CURRENTUSER` (a per-user run): there is no **Crash Dumps** page, the install succeeds, and the log has `Skipped the Windows crash dump setting`.

## After the checklist

Record the Installer version and the date you ran it in the release notes draft, together with any item you could not run (for example "no Epic machine available").

Pushing a version tag (`v1.2.0`, or `v1.2.0-pre.1` for a pre-release) runs `.github/workflows/release.yml`, which builds and tests as CI does and creates a **draft** GitHub release with the three files below already named for release (the tag without its `v`, suffix included: `FS25_VR_v1.2.0-pre.2.zip` for `v1.2.0-pre.2`, so betas never overwrite each other) and a `SHA256SUMS.txt` beside them (below). The draft's body is not empty: it starts from a template (`scripts\write_release_notes.ps1`) holding the checksums with one line on how to verify, the commits since the previous release tag (a pre-release compares with the previous tag of any kind, a final release with the previous final release) and a reminder to rewrite it. It fails before building when the tag and the Companion Mod's version disagree (`scripts\check_release_tag.ps1`). Read the draft, rewrite the notes and publish it yourself; the workflow never publishes.

To attach the files by hand instead, take the three files that `scripts\package_release.ps1` leaves in `build\release` (`gh release create` takes them as arguments, `gh release upload <tag>` adds them to a release that exists). Run `scripts\package_release.ps1 -ReleaseVersion 1.2.0` (or `-ReleaseVersion 1.2.0-pre.2` for a pre-release; the tag without its `v`) and the files come out under their published names, with `README.txt` in the zip naming the same Setup exe. Without `-ReleaseVersion` they carry the four-part version and must be renamed by dropping the last `.0`:

| In `build\release` | Attach as |
|---|---|
| `FS25_VR_v1.2.0.0.zip`, the zip bundle | `FS25_VR_v1.2.0.zip` (`FS25_VR_v1.2.0-pre.2.zip` for a pre-release) |
| `FS25_VR_v1.2.0.0_Setup.exe`, the Installer | `FS25_VR_v1.2.0_Setup.exe` (`FS25_VR_v1.2.0-pre.2_Setup.exe`) |
| `FS25_VR_v1.2.0.0_Symbols.zip`, the Injector's PDB | `FS25_VR_v1.2.0_Symbols.zip` (`FS25_VR_v1.2.0-pre.2_Symbols.zip`) |

Every release, pre-release or final, also carries `SHA256SUMS.txt`: one line per shipped asset, `<hash>  <file name>`, computed over the files under the names above (ADR-0059). The workflow writes it itself. When attaching by hand, run `scripts\write_release_checksums.ps1 -Directory <folder with the three files, under their published names> -ReleaseVersion 1.2.0` (or `1.2.0-pre.2`) after any renaming, and attach the `SHA256SUMS.txt` it writes beside them. It stops when one of the three is missing, so the list cannot leave a file out.

## Verifying a download

The Installer is unsigned (ADR-0024), so Windows SmartScreen warns on it. A player (or the maintainer, checking the draft before publishing) compares the download with the release's `SHA256SUMS.txt`:

```powershell
Get-FileHash .\FS25_VR_v1.2.0_Setup.exe -Algorithm SHA256
Select-String -Path .\SHA256SUMS.txt -Pattern 'FS25_VR_v1.2.0_Setup.exe'
```

The two hashes must be identical (case does not matter). Where `sha256sum` is installed, put `SHA256SUMS.txt` in the folder with the downloads and run `sha256sum -c SHA256SUMS.txt --ignore-missing`. A mismatch means the download is damaged or is not the release's file: do not run it, and download it again.

- [ ] The draft release lists `SHA256SUMS.txt` beside the zip, the Setup exe and the symbols zip, and its three lines name exactly those files.
- [ ] The hash of the downloaded Setup exe equals its line in `SHA256SUMS.txt`.
- [ ] The draft's notes were rewritten: the reminder at the top is gone, the commit list is turned into notes a player can read, the checksum block is still there and equals `SHA256SUMS.txt`.

The symbols zip is easy to leave out because players never need it. It is what opens a crash dump from this release with full symbols, and it cannot be fetched later: the next local build overwrites the PDB. `scripts\package_release.ps1` stops when `build\version.pdb` is missing or does not belong to `build\version.dll` (the GUID and age the linker stamped in both), so a release without matching symbols cannot be packaged by accident.
