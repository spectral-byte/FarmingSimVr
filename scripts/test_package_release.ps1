param(
    [string]$Filter = ""
)
$ErrorActionPreference = "Stop"
Add-Type -AssemblyName System.IO.Compression.FileSystem

. (Join-Path $PSScriptRoot "test_harness.ps1")
Initialize-TestSuite -Filter $Filter

$repoRoot = Split-Path -Parent $PSScriptRoot
$buildDir = Join-Path $repoRoot "build"
foreach ($file in "version.dll", "version.pdb", "CMakeCache.txt") {
    if (-not (Test-Path (Join-Path $buildDir $file))) {
        Write-Error "build\$file not found. Build the Injector first (cmake --preset local; cmake --build build --target injector)."
    }
}

function New-ScratchRepo {
    $root = Join-Path ([IO.Path]::GetTempPath()) ("fs25vr-package-test-" + [Guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Path "$root\build" -Force | Out-Null
    foreach ($dir in "scripts", "mods") {
        Copy-Item (Join-Path $repoRoot $dir) (Join-Path $root $dir) -Recurse
    }
    New-Item -ItemType Directory -Path "$root\installer" -Force | Out-Null
    Copy-Item (Join-Path $repoRoot "installer\*.iss") "$root\installer"
    Copy-Item (Join-Path $repoRoot "LICENSE") $root
    foreach ($file in "version.dll", "version.pdb", "CMakeCache.txt") {
        Copy-Item (Join-Path $buildDir $file) "$root\build\$file"
    }
    $root
}

function Remove-ScratchRepo([string]$root) {
    if ($root -and (Test-Path $root)) { Remove-Item $root -Recurse -Force -ErrorAction SilentlyContinue }
}

function Invoke-ScratchScript([string]$root, [string]$script, [hashtable]$parameters = @{}) {
    Invoke-ScriptInProcess -ScriptPath (Join-Path $root "scripts\$script.ps1") -Parameters $parameters
}

function Invoke-Packaging([string]$root, [hashtable]$parameters = @{}) { Invoke-ScratchScript $root "package_release" $parameters }

function Invoke-SymbolsCheck([string]$root) { Invoke-ScratchScript $root "check_release_symbols" }

function Set-SymbolsZip([string]$root, [hashtable]$files) {
    $release = Join-Path $root "build\release"
    $zipPath = (Get-ChildItem $release -File -Filter "FS25_VR_v*_Symbols.zip" | Select-Object -First 1).FullName
    Remove-Item $zipPath
    $zip = [IO.Compression.ZipFile]::Open($zipPath, [IO.Compression.ZipArchiveMode]::Create)
    try {
        foreach ($name in $files.Keys) {
            $stream = $zip.CreateEntry($name).Open()
            try { $stream.Write($files[$name], 0, $files[$name].Length) } finally { $stream.Dispose() }
        }
    } finally { $zip.Dispose() }
}

function Get-ReleaseVersion([string]$root) {
    [xml]$modDesc = Get-Content (Join-Path $root "mods\FS25_VRCompanion\modDesc.xml") -Raw
    $modDesc.modDesc.version
}

function Get-ZipEntryNames([string]$zipPath) {
    $zip = [IO.Compression.ZipFile]::OpenRead($zipPath)
    try { @($zip.Entries | ForEach-Object { $_.FullName }) } finally { $zip.Dispose() }
}

function Get-ZipEntryHash([string]$zipPath, [string]$entryName) {
    $zip = [IO.Compression.ZipFile]::OpenRead($zipPath)
    try {
        $stream = $zip.GetEntry($entryName).Open()
        try { [BitConverter]::ToString([Security.Cryptography.SHA256]::Create().ComputeHash($stream)) } finally { $stream.Dispose() }
    } finally { $zip.Dispose() }
}

function Get-ZipEntryText([string]$zipPath, [string]$entryName) {
    $zip = [IO.Compression.ZipFile]::OpenRead($zipPath)
    try {
        $reader = New-Object IO.StreamReader($zip.GetEntry($entryName).Open(), [Text.Encoding]::UTF8)
        try { $reader.ReadToEnd() } finally { $reader.Dispose() }
    } finally { $zip.Dispose() }
}

function Assert-True([bool]$condition, [string]$message) { if (-not $condition) { throw $message } }

function Get-BundledReadme([string]$root) {
    $packaging = Invoke-Packaging $root
    Assert-True ($packaging.ExitCode -eq 0) "Packaging exited with $($packaging.ExitCode):`n$($packaging.Output)"
    $version = Get-ReleaseVersion $root
    Get-ZipEntryText (Join-Path $root "build\release\FS25_VR_v$version.zip") "README.txt"
}

function Get-PublishedVersion([string]$root) { (Get-ReleaseVersion $root) -replace '\.0$', '' }
function Assert-Exists([string]$path, [string]$what) { Assert-True (Test-Path $path) "$what should exist: $path" }

function Test-ScratchCase([string]$caseName, [scriptblock]$action) {
    Test-Case $caseName {
        $root = New-ScratchRepo
        try {
            & $action $root
        } finally {
            Remove-ScratchRepo $root
        }
    }
}

Test-ScratchCase "Packaging produces a symbols zip next to the zip bundle and the Setup exe, holding the linker's PDB" {
    param($root)
    $result = Invoke-Packaging $root
    Assert-True ($result.ExitCode -eq 0) "Packaging exited with $($result.ExitCode):`n$($result.Output)"

    $release = Join-Path $root "build\release"
    $version = Get-ReleaseVersion $root
    Assert-Exists (Join-Path $release "FS25_VR_v$version.zip") "The zip bundle"
    Assert-Exists (Join-Path $release "FS25_VR_v${version}_Setup.exe") "The Installer"
    $symbolsZip = Join-Path $release "FS25_VR_v${version}_Symbols.zip"
    Assert-Exists $symbolsZip "The symbols zip"

    $entries = Get-ZipEntryNames $symbolsZip
    Assert-True ($entries -contains "version.pdb") "The symbols zip should hold version.pdb, it holds: $($entries -join ', ')"
    $linkerPdb = (Get-FileHash (Join-Path $buildDir "version.pdb") -Algorithm SHA256).Hash
    $zippedPdb = (Get-ZipEntryHash $symbolsZip "version.pdb") -replace "-", ""
    Assert-True ($zippedPdb -eq $linkerPdb) "version.pdb in the symbols zip is not the PDB the linker wrote."

    $stagingFolders = @(Get-ChildItem $release -Directory -Filter "FS25_VR_v*")
    Assert-True ($stagingFolders.Count -eq 1) "build\release should hold exactly one FS25_VR_v* folder, it holds $($stagingFolders.Count)."
}

function Get-NestedZipEntryNames([string]$zipPath, [string]$entryName) {
    $outer = [IO.Compression.ZipFile]::OpenRead($zipPath)
    try {
        $buffer = New-Object IO.MemoryStream
        $stream = $outer.GetEntry($entryName).Open()
        try { $stream.CopyTo($buffer) } finally { $stream.Dispose() }
        $buffer.Position = 0
        $inner = New-Object IO.Compression.ZipArchive($buffer, [IO.Compression.ZipArchiveMode]::Read)
        try { @($inner.Entries | ForEach-Object { $_.FullName }) } finally { $inner.Dispose() }
    } finally { $outer.Dispose() }
}

Test-ScratchCase "The Companion Mod in the zip bundle ships the Wrist Watch model and its shapes file" {
    param($root)
    $result = Invoke-Packaging $root
    Assert-True ($result.ExitCode -eq 0) "Packaging exited with $($result.ExitCode):`n$($result.Output)"
    $bundle = Join-Path $root "build\release\FS25_VR_v$(Get-ReleaseVersion $root).zip"
    $entries = Get-NestedZipEntryNames $bundle "mods/FS25_VRCompanion.zip"
    foreach ($file in "models/WristWatch.i3d", "models/WristWatch.i3d.shapes") {
        Assert-True ($entries -contains $file) "The Companion Mod zip should hold $file, it holds: $($entries -join ', ')"
    }
}

Test-ScratchCase "Packaging without the Injector's PDB fails, says what is missing and why, and produces no release files" {
    param($root)
    Remove-Item (Join-Path $root "build\version.pdb")
    $result = Invoke-Packaging $root
    Assert-True ($result.ExitCode -ne 0) "Packaging succeeded without build\version.pdb:`n$($result.Output)"
    Assert-True ($result.Output -match "version\.pdb") "The message should name the missing build\version.pdb:`n$($result.Output)"
    Assert-True ($result.Output -match "(?i)symbols") "The message should say the release needs the Injector's symbols:`n$($result.Output)"

    $release = Join-Path $root "build\release"
    $produced = @(Get-ChildItem $release -File -Filter "FS25_VR_v*" -ErrorAction SilentlyContinue)
    Assert-True ($produced.Count -eq 0) "Nothing should be packaged, but found: $($produced.Name -join ', ')"
}

Test-ScratchCase "The symbols check accepts a packaged release and rejects one whose symbols zip is missing, has no PDB or holds another PDB" {
    param($root)
    $packaging = Invoke-Packaging $root
    Assert-True ($packaging.ExitCode -eq 0) "Packaging exited with $($packaging.ExitCode):`n$($packaging.Output)"

    $check = Invoke-SymbolsCheck $root
    Assert-True ($check.ExitCode -eq 0) "The check rejected a freshly packaged release:`n$($check.Output)"

    Set-SymbolsZip $root @{ "readme.txt" = [Text.Encoding]::ASCII.GetBytes("no symbols here") }
    $check = Invoke-SymbolsCheck $root
    Assert-True ($check.ExitCode -ne 0) "The check accepted a symbols zip without version.pdb."
    Assert-True ($check.Output -match "version\.pdb") "The message should name the missing version.pdb:`n$($check.Output)"

    Set-SymbolsZip $root @{ "version.pdb" = [Text.Encoding]::ASCII.GetBytes("not the linker's PDB") }
    $check = Invoke-SymbolsCheck $root
    Assert-True ($check.ExitCode -ne 0) "The check accepted a version.pdb that is not the one the linker wrote."

    Get-ChildItem (Join-Path $root "build\release") -File -Filter "FS25_VR_v*_Symbols.zip" | Remove-Item
    $check = Invoke-SymbolsCheck $root
    Assert-True ($check.ExitCode -ne 0) "The check accepted a release without a symbols zip."
    Assert-True ($check.Output -match "Symbols\.zip") "The message should name the missing symbols zip:`n$($check.Output)"
}

. (Join-Path $PSScriptRoot "symbols_identity.ps1")
function Set-DllPdbIdentity([string]$dllPath, [ValidateSet("GUID", "age")][string]$Change) {
    $offset = (Get-DllPdbIdentity $dllPath).Offset
    $bytes = [IO.File]::ReadAllBytes($dllPath)
    if ($Change -eq "GUID") { $bytes[$offset + 4] = $bytes[$offset + 4] -bxor 0xFF } else { $bytes[$offset + 20] = $bytes[$offset + 20] + 1 }
    [IO.File]::WriteAllBytes($dllPath, $bytes)
}

function Get-OneLine([string]$text) { $text -replace '\s+', ' ' }

foreach ($change in "GUID", "age") {
    Test-ScratchCase "Packaging refuses an Injector whose PDB has another $change, says so, and produces no release files" {
        param($root)
        Set-DllPdbIdentity (Join-Path $root "build\version.dll") $change
        $result = Invoke-Packaging $root
        Assert-True ($result.ExitCode -ne 0) "Packaging succeeded with a version.pdb that has another ${change}:`n$($result.Output)"
        Assert-True ((Get-OneLine $result.Output) -match "does not belong") "The message should say the PDB does not belong to the DLL:`n$($result.Output)"
        Assert-True ((Get-OneLine $result.Output) -match "PDB of $change|PDB with $change") "The message should name the $change that differs:`n$($result.Output)"
        $produced = @(Get-ChildItem (Join-Path $root "build\release") -File -Filter "FS25_VR_v*" -ErrorAction SilentlyContinue)
        Assert-True ($produced.Count -eq 0) "Nothing should be packaged, but found: $($produced.Name -join ', ')"
    }
}

Test-ScratchCase "Packaging refuses a version.pdb that is not a PDB the linker writes, and says so" {
    param($root)
    [IO.File]::WriteAllBytes((Join-Path $root "build\version.pdb"), [Text.Encoding]::ASCII.GetBytes("this is not a PDB, only text of the same name"))
    $result = Invoke-Packaging $root
    Assert-True ($result.ExitCode -ne 0) "Packaging succeeded with a version.pdb that is not a PDB:`n$($result.Output)"
    Assert-True ((Get-OneLine $result.Output) -match "not an MSF 7\.00 PDB") "The message should say what is wrong with the file:`n$($result.Output)"
}

foreach ($change in "GUID", "age") {
    Test-ScratchCase "The symbols check rejects a release whose Injector was linked with a PDB of another $change than the symbols zip holds" {
        param($root)
        $packaging = Invoke-Packaging $root
        Assert-True ($packaging.ExitCode -eq 0) "Packaging exited with $($packaging.ExitCode):`n$($packaging.Output)"

        $shipped = Get-ChildItem (Join-Path $root "build\release") -Directory -Filter "FS25_VR_v*" | ForEach-Object { Join-Path $_.FullName "x64\version.dll" }
        Set-DllPdbIdentity $shipped $change
        $check = Invoke-SymbolsCheck $root
        Assert-True ($check.ExitCode -ne 0) "The check accepted a symbols zip whose PDB has another $change than the shipped Injector."
        Assert-True ((Get-OneLine $check.Output) -match "does not belong") "The message should say the PDB does not belong to the Injector:`n$($check.Output)"
    }
}

Test-ScratchCase "The bundled README.txt names the Setup exe by its published 3-part version" {
    param($root)
    Assert-True ((Get-ReleaseVersion $root) -match '^\d+\.\d+\.\d+\.0$') "The test expects a modDesc version of four numbers ending in .0."
    $readme = Get-BundledReadme $root
    $published = Get-PublishedVersion $root
    Assert-True ($readme.Contains("FS25_VR_v${published}_Setup.exe")) "README.txt should name FS25_VR_v${published}_Setup.exe."
    $named = @([regex]::Matches($readme, 'FS25_VR_v[0-9.]+_Setup\.exe') | ForEach-Object { $_.Value } | Select-Object -Unique)
    Assert-True ($named.Count -eq 1) "README.txt should name only the published Setup exe, it names: $($named -join ', ')"
}

function Get-ReleaseAssetNames([string]$root) {
    @(Get-ChildItem (Join-Path $root "build\release") -File -Filter "FS25_VR_v*" -ErrorAction SilentlyContinue | ForEach-Object { $_.Name } | Sort-Object)
}

Test-ScratchCase "A pre-release name gives suffixed asset names and a README.txt naming the suffixed Setup exe" {
    param($root)
    $name = "$(Get-PublishedVersion $root)-pre.2"
    $result = Invoke-Packaging $root @{ ReleaseVersion = $name }
    Assert-True ($result.ExitCode -eq 0) "Packaging exited with $($result.ExitCode):`n$($result.Output)"

    $expected = @("FS25_VR_v$name.zip", "FS25_VR_v${name}_Setup.exe", "FS25_VR_v${name}_Symbols.zip") | Sort-Object
    $actual = Get-ReleaseAssetNames $root
    Assert-True (($actual -join ",") -eq ($expected -join ",")) "The assets should be named $($expected -join ', '), they are: $($actual -join ', ')"

    $readme = Get-ZipEntryText (Join-Path $root "build\release\FS25_VR_v$name.zip") "README.txt"
    Assert-True ($readme.Contains("FS25_VR_v${name}_Setup.exe")) "README.txt should name FS25_VR_v${name}_Setup.exe."
    $named = @([regex]::Matches($readme, 'FS25_VR_v[0-9a-z.\-]+_Setup\.exe') | ForEach-Object { $_.Value } | Select-Object -Unique)
    Assert-True ($named.Count -eq 1) "README.txt should name only the suffixed Setup exe, it names: $($named -join ', ')"

    $check = Invoke-SymbolsCheck $root
    Assert-True ($check.ExitCode -eq 0) "The symbols check rejected a pre-release packaging:`n$($check.Output)"
}

Test-ScratchCase "A final release name still gives three-part asset names" {
    param($root)
    $published = Get-PublishedVersion $root
    $result = Invoke-Packaging $root @{ ReleaseVersion = $published }
    Assert-True ($result.ExitCode -eq 0) "Packaging exited with $($result.ExitCode):`n$($result.Output)"

    $expected = @("FS25_VR_v$published.zip", "FS25_VR_v${published}_Setup.exe", "FS25_VR_v${published}_Symbols.zip") | Sort-Object
    $actual = Get-ReleaseAssetNames $root
    Assert-True (($actual -join ",") -eq ($expected -join ",")) "The assets should be named $($expected -join ', '), they are: $($actual -join ', ')"

    $readme = Get-ZipEntryText (Join-Path $root "build\release\FS25_VR_v$published.zip") "README.txt"
    Assert-True ($readme.Contains("FS25_VR_v${published}_Setup.exe")) "README.txt should name FS25_VR_v${published}_Setup.exe."
}

Test-ScratchCase "A release name for another version than modDesc's is refused, says so, and produces no release files" {
    param($root)
    $result = Invoke-Packaging $root @{ ReleaseVersion = "9.9.9-pre.1" }
    Assert-True ($result.ExitCode -ne 0) "Packaging succeeded with a release name for another version:`n$($result.Output)"
    Assert-True ($result.Output -match "9\.9\.9-pre\.1") "The message should name the release version:`n$($result.Output)"
    Assert-True ($result.Output -match [regex]::Escape((Get-PublishedVersion $root))) "The message should name modDesc's version:`n$($result.Output)"
    Assert-True ((Get-ReleaseAssetNames $root).Count -eq 0) "Nothing should be packaged."
}

Test-ScratchCase "A release name that is not a version is refused" {
    param($root)
    $result = Invoke-Packaging $root @{ ReleaseVersion = "v1.2.0" }
    Assert-True ($result.ExitCode -ne 0) "Packaging succeeded with the release name v1.2.0:`n$($result.Output)"
    Assert-True ((Get-ReleaseAssetNames $root).Count -eq 0) "Nothing should be packaged."
}

function Get-KeyLabel([string]$keys) {
    $labels = foreach ($key in $keys -split ' ') {
        switch -Regex ($key) {
            '^KEY_rctrl$' { "Right Ctrl" }
            '^KEY_numPad(\d)$' { "NumPad $($Matches[1])" }
            '^KEY_([a-z])$' { $Matches[1].ToUpper() }
            default { throw "The test has no label for the key $key." }
        }
    }
    $labels -join ' + '
}

$gamepadButtonLabels = @{ "BUTTON_5" = "LB"; "BUTTON_6" = "RB"; "BUTTON_9" = "Back"; "BUTTON_10" = "Start"; "BUTTON_11" = "L3" }

Test-ScratchCase "The bundled README.txt lists every modDesc.xml binding by its action name, keys and gamepad button" {
    param($root)
    $readme = Get-BundledReadme $root
    [xml]$modDesc = Get-Content (Join-Path $root "mods\FS25_VRCompanion\modDesc.xml") -Raw
    $actionNames = @{}
    foreach ($text in $modDesc.modDesc.l10n.text) {
        if ($text.name -like "input_*") { $actionNames[$text.name.Substring(6)] = $text.en }
    }
    $bound = @($modDesc.modDesc.inputBinding.actionBinding)
    Assert-True ($bound.Count -ge 6) "modDesc.xml should bind at least the six VR actions, it binds $($bound.Count)."
    foreach ($actionBinding in $bound) {
        $name = $actionNames[$actionBinding.action]
        Assert-True ($null -ne $name) "modDesc.xml has no input_$($actionBinding.action) text."
        $line = @($readme -split "`r?`n" | Where-Object { $_ -match "^- $([regex]::Escape($name)):" })
        Assert-True ($line.Count -eq 1) "README.txt should have exactly one controls line for '$name', it has $($line.Count)."
        foreach ($binding in $actionBinding.binding) {
            if ($binding.device -eq "KB_MOUSE_DEFAULT") {
                $label = Get-KeyLabel $binding.input
                Assert-True ($line[0].Contains($label)) "The '$name' line should list the key '$label' (modDesc.xml $($binding.input)): $($line[0])"
            } elseif ($binding.device -eq "GAMEPAD_DEFAULT") {
                $number = $binding.input -replace '^BUTTON_', ''
                Assert-True ($line[0] -match "Button $number\b") "The '$name' line should list Button $number (modDesc.xml $($binding.input)): $($line[0])"
                Assert-True ($line[0].Contains($gamepadButtonLabels[$binding.input])) "The '$name' line should name the pad button $($gamepadButtonLabels[$binding.input]): $($line[0])"
            } else {
                throw "The test does not know the device $($binding.device)."
            }
        }
    }
    Assert-True ($readme -notmatch '\bR3\b') "README.txt should not mention R3: no VR action is bound to it."
}

Test-ScratchCase "The bundled README.txt warns against the in-engine TAA like README.md and promises no TAA fix" {
    param($root)
    $readme = Get-OneLine (Get-BundledReadme $root)
    Assert-True ($readme -match "DLSS/DLAA") "README.txt should recommend DLSS/DLAA."
    Assert-True ($readme -match "FSR3") "README.txt should recommend FSR3."
    Assert-True ($readme -match "(?i)(don't|do not) use (the )?in-engine TAA") "README.txt should tell players not to use the in-engine TAA."
    Assert-True ($readme -notmatch "(?i)eliminat\w* TAA") "README.txt should not claim Sequential Dual-Pass eliminates TAA double vision."
}

$commandsLeftOutOfReadme = @(
    "vrHudTrace", "vrHudEyeTest", "vrEyeSnapshot", "vrDialogDiagnostics", "vrDualPassPhysicsPause", "vrEyePairTrace",
    "vrHandToolsDiagnostics", "vrPointerDiagnostics", "vrMotionControllerStatus",
    "vrObjectGrabDiagnostics", "vrPerfTrace", "vrVirtualHandsDiagnostics", "vrVirtualHandsGeometry",
    "vrVirtualHandsTrace", "vrWheelGrabDiagnostics", "vrCabControlsDiagnostics", "vr2DView", "vrToggleView",
    "vrDlssMvScale", "vrDlssSharpness", "vrDlssPreset", "vrDlssSdpMvScale", "vrDlssMvFix", "vrDlssDepthModel",
    "vrDlssNearClip", "vrDlssNearClipCab", "vrDlssNearClipOutside", "vrDlssNearClipOnFoot", "vrDlssDiag"
)

function Get-RegisteredConsoleCommands([string]$root) {
    $source = (Get-ChildItem (Join-Path $root "mods\FS25_VRCompanion\src") -Filter "*.lua" | ForEach-Object { Get-Content $_.FullName -Raw }) -join "`n"
    $methodsSeen = @{}
    foreach ($entry in [regex]::Matches($source, 'name = "(vr\w+)"[^\r\n]*?method = "(\w+)"')) {
        $name = $entry.Groups[1].Value
        $method = $entry.Groups[2].Value
        if ($methodsSeen.ContainsKey($method)) { continue }
        $methodsSeen[$method] = $true
        $name
    }
}

Test-ScratchCase "The bundled README.txt documents every console command the Companion Mod registers except the diagnostic and session-only ones, and nothing else" {
    param($root)
    $readme = Get-BundledReadme $root
    $registered = @(Get-RegisteredConsoleCommands $root)
    Assert-True ($registered.Count -ge 40) "Only $($registered.Count) console commands were found in the Companion Mod source; the test's pattern no longer matches how they are registered."
    foreach ($command in $commandsLeftOutOfReadme) {
        Assert-True ($registered -contains $command) "The Companion Mod registers no console command $command, so the test's list of commands left out of README.txt is stale."
    }
    $documented = @($registered | Where-Object { $commandsLeftOutOfReadme -notcontains $_ })
    foreach ($command in $documented) {
        Assert-True ($readme -match "(?m)^\s+\* $command\b") "README.txt should list the console command $command, or the test should name it among the commands left out of it."
    }
    foreach ($listed in [regex]::Matches($readme, '(?m)^\s+\* (vr\w+)') | ForEach-Object { $_.Groups[1].Value }) {
        Assert-True ($documented -contains $listed) "README.txt lists $listed, which the Companion Mod does not register or the test leaves out of README.txt."
    }
}

Test-ScratchCase "The bundled README.txt explains the older-version warning for 1.2.0-pre.1 and earlier releases" {
    param($root)
    $readme = Get-OneLine (Get-BundledReadme $root)
    Assert-True ($readme -notmatch "1\.2 or earlier") "README.txt should not say the Injector of FS25 VR 1.2 or earlier is an older version: 1.2.0 reports its release."
    Assert-True ($readme -match "an older version.{0,40}1\.2\.0-pre\.1") "README.txt should say the older-version warning comes from 1.2.0-pre.1 or earlier releases."
}

function Invoke-Deploy([string]$root, [string]$gameDir, [string]$documentsDir) {
    Invoke-ScratchScript $root "deploy" @{ GameDir = $gameDir; DocumentsDir = $documentsDir }
}

function New-DeployTarget([string]$root) {
    $gameDir = Join-Path $root "target\game"
    $documentsDir = Join-Path $root "target\documents"
    New-Item -ItemType Directory -Path "$gameDir\x64" -Force | Out-Null
    New-Item -ItemType Directory -Path "$documentsDir\My Games\FarmingSimulator2025" -Force | Out-Null
    [pscustomobject]@{
        GameDir      = $gameDir
        DocumentsDir = $documentsDir
        GameSettings = "$documentsDir\My Games\FarmingSimulator2025\gameSettings.xml"
        DefaultMods  = "$documentsDir\My Games\FarmingSimulator2025\mods"
    }
}

function Set-ModsDirectoryOverride([string]$gameSettingsPath, [string]$active, [string]$directory, [switch]$NoByteOrderMark) {
    $xml = "<?xml version=`"1.0`" encoding=`"utf-8`" standalone=`"no`"?>`r`n<gameSettings>`r`n    <modsDirectoryOverride active=`"$active`" directory=`"$directory`"/>`r`n</gameSettings>"
    [IO.File]::WriteAllText($gameSettingsPath, $xml, (New-Object Text.UTF8Encoding(-not $NoByteOrderMark)))
}

function Remove-CompanionIcon([string]$root) {
    Remove-Item (Join-Path $root "mods\FS25_VRCompanion\icon_vr.png")
}

Test-ScratchCase "Packaging fails when tar cannot archive the Companion Mod and leaves no release zip" {
    param($root)
    Remove-CompanionIcon $root
    $result = Invoke-Packaging $root
    Assert-True ($result.ExitCode -ne 0) "Packaging succeeded although tar could not archive the Companion Mod:`n$($result.Output)"
    Assert-True ((Get-OneLine $result.Output) -match "tar") "The message should say tar failed:`n$($result.Output)"
    $produced = @(Get-ChildItem (Join-Path $root "build\release") -File -Filter "FS25_VR*" -ErrorAction SilentlyContinue)
    Assert-True ($produced.Count -eq 0) "Nothing should be published, but found: $($produced.Name -join ', ')"
    $partial = @(Get-ChildItem (Join-Path $root "build\release") -Recurse -File -Filter "*.zip" -ErrorAction SilentlyContinue)
    Assert-True ($partial.Count -eq 0) "No partial zip should be left behind, but found: $($partial.FullName -join ', ')"
}

Test-ScratchCase "Deploy installs the Injector and the Companion Mod into the default mods folder" {
    param($root)
    $target = New-DeployTarget $root
    $result = Invoke-Deploy $root $target.GameDir $target.DocumentsDir
    Assert-True ($result.ExitCode -eq 0) "Deploy exited with $($result.ExitCode):`n$($result.Output)"
    Assert-Exists "$($target.GameDir)\x64\version.dll" "The deployed Injector"
    Assert-Exists "$($target.DefaultMods)\FS25_VRCompanion.zip" "The deployed Companion Mod"
}

Test-ScratchCase "Deploy honors an active modsDirectoryOverride and leaves the default mods folder alone" {
    param($root)
    $target = New-DeployTarget $root
    $override = Join-Path $root "target\elsewhere\mods"
    Set-ModsDirectoryOverride $target.GameSettings "true" ($override -replace "\\", "/")
    $result = Invoke-Deploy $root $target.GameDir $target.DocumentsDir
    Assert-True ($result.ExitCode -eq 0) "Deploy exited with $($result.ExitCode):`n$($result.Output)"
    Assert-Exists "$override\FS25_VRCompanion.zip" "The Companion Mod in the override folder"
    Assert-True (-not (Test-Path "$($target.DefaultMods)\FS25_VRCompanion.zip")) "The default mods folder should not get the Companion Mod while the override is active."
}

Test-ScratchCase "Deploy ignores an inactive modsDirectoryOverride" {
    param($root)
    $target = New-DeployTarget $root
    $override = Join-Path $root "target\elsewhere\mods"
    Set-ModsDirectoryOverride $target.GameSettings "false" ($override -replace "\\", "/")
    $result = Invoke-Deploy $root $target.GameDir $target.DocumentsDir
    Assert-True ($result.ExitCode -eq 0) "Deploy exited with $($result.ExitCode):`n$($result.Output)"
    Assert-Exists "$($target.DefaultMods)\FS25_VRCompanion.zip" "The Companion Mod in the default mods folder"
    Assert-True (-not (Test-Path "$override\FS25_VRCompanion.zip")) "The inactive override folder should not get the Companion Mod."
}

Test-ScratchCase "Deploy without a game folder says which folder is missing and deploys nothing" {
    param($root)
    $target = New-DeployTarget $root
    $missing = Join-Path $root "target\no-such-game"
    $result = Invoke-Deploy $root $missing $target.DocumentsDir
    Assert-True ($result.ExitCode -ne 0) "Deploy succeeded without a game folder:`n$($result.Output)"
    Assert-True ((Get-OneLine $result.Output).Contains("no-such-game")) "The message should name the missing game folder:`n$($result.Output)"
    Assert-True (-not (Test-Path "$($target.DefaultMods)\FS25_VRCompanion.zip")) "Nothing should be deployed."
}

Test-ScratchCase "Deploy without the game's x64 folder says so and deploys nothing" {
    param($root)
    $target = New-DeployTarget $root
    Remove-Item "$($target.GameDir)\x64"
    $result = Invoke-Deploy $root $target.GameDir $target.DocumentsDir
    Assert-True ($result.ExitCode -ne 0) "Deploy succeeded without the x64 folder:`n$($result.Output)"
    Assert-True ($result.Output.Contains("x64")) "The message should name the missing x64 folder:`n$($result.Output)"
    Assert-True (-not (Test-Path "$($target.DefaultMods)\FS25_VRCompanion.zip")) "Nothing should be deployed."
}

Test-ScratchCase "Deploy without the FS25 user folder says so and deploys nothing" {
    param($root)
    $target = New-DeployTarget $root
    Remove-Item "$($target.DocumentsDir)\My Games" -Recurse
    $result = Invoke-Deploy $root $target.GameDir $target.DocumentsDir
    Assert-True ($result.ExitCode -ne 0) "Deploy succeeded without the FS25 user folder:`n$($result.Output)"
    Assert-True ($result.Output.Contains("FarmingSimulator2025")) "The message should name the missing FS25 user folder:`n$($result.Output)"
    Assert-True (-not (Test-Path "$($target.GameDir)\x64\version.dll")) "Nothing should be deployed."
}

Test-ScratchCase "Deploy fails when tar cannot archive the Companion Mod" {
    param($root)
    $target = New-DeployTarget $root
    Remove-CompanionIcon $root
    $result = Invoke-Deploy $root $target.GameDir $target.DocumentsDir
    Assert-True ($result.ExitCode -ne 0) "Deploy succeeded although tar could not archive the Companion Mod:`n$($result.Output)"
    Assert-True ((Get-OneLine $result.Output) -match "tar") "The message should say tar failed:`n$($result.Output)"
    Assert-True ($result.Output -notmatch "Packaged and deployed") "Deploy must not report success:`n$($result.Output)"
    Assert-True (-not (Test-Path "$($target.DefaultMods)\FS25_VRCompanion.zip")) "No partial Companion Mod zip should be left in the mods folder."
}

Test-ScratchCase "Deploy reads a UTF-8 gameSettings.xml without a byte order mark the way the game does" {
    param($root)
    $target = New-DeployTarget $root
    $folder = "elsewhere " + [char]0xF6 + [char]0xDF + [char]0x20AC
    $override = Join-Path (Join-Path $root "target") "$folder\mods"
    Set-ModsDirectoryOverride $target.GameSettings "true" ($override -replace "\\", "/") -NoByteOrderMark
    $result = Invoke-Deploy $root $target.GameDir $target.DocumentsDir
    Assert-True ($result.ExitCode -eq 0) "Deploy exited with $($result.ExitCode):`n$($result.Output)"
    Assert-Exists "$override\FS25_VRCompanion.zip" "The Companion Mod in the non-ASCII override folder"
    Assert-True (-not (Test-Path "$($target.DefaultMods)\FS25_VRCompanion.zip")) "The default mods folder should not get the Companion Mod while the override is active."
}

Complete-TestSuite -Label "release packaging test(s)"
