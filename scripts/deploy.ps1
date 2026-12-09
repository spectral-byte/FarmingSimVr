param(
    [string]$GameDir = "C:\Program Files (x86)\Steam\steamapps\common\Farming Simulator 25",
    [string]$DocumentsDir = [Environment]::GetFolderPath("MyDocuments")
)

$ErrorActionPreference = "Stop"

$repoRoot = Split-Path -Parent $PSScriptRoot
$builtDll = Join-Path $repoRoot "build\version.dll"
$gameX64Dir = Join-Path $GameDir "x64"
$myGamesDir = Join-Path $DocumentsDir "My Games\FarmingSimulator2025"

function Get-ModsDirectory([string]$myGamesDir) {
    $default = Join-Path $myGamesDir "mods"
    $settingsPath = Join-Path $myGamesDir "gameSettings.xml"
    if (-not (Test-Path -LiteralPath $settingsPath -PathType Leaf)) { return $default }
    try {
        $settings = New-Object System.Xml.XmlDocument
        $settings.Load((Resolve-Path -LiteralPath $settingsPath).ProviderPath)
    } catch {
        Write-Warning "Could not read $settingsPath ($($_.Exception.Message)); using $default."
        return $default
    }
    $node = $settings.SelectSingleNode("//modsDirectoryOverride")
    if (-not $node -or $node.GetAttribute("active").Trim() -ne "true") { return $default }
    $directory = $node.GetAttribute("directory").Trim().Replace("/", "\")
    if (-not $directory) { return $default }
    if ($directory.Length -gt 3) { $directory = $directory.TrimEnd("\") }
    Write-Host "[Deploy] The mods directory override is active; deploying the Companion Mod to $directory"
    $directory
}

function Assert-TarSucceeded([string]$zipPath) {
    if ($LASTEXITCODE -ne 0) {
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

if (-not (Test-Path -LiteralPath $builtDll -PathType Leaf)) {
    Write-Error "build\version.dll not found. Build project first (cmake --build build --target injector)."
}
if (-not (Test-Path -LiteralPath $GameDir -PathType Container)) {
    Write-Error "The game folder $GameDir does not exist. Pass the Farming Simulator 25 install folder with -GameDir."
}
if (-not (Test-Path -LiteralPath $gameX64Dir -PathType Container)) {
    Write-Error "$GameDir has no x64 folder, so it is not a Farming Simulator 25 install. Pass the install folder with -GameDir."
}
if (-not (Test-Path -LiteralPath $myGamesDir -PathType Container)) {
    Write-Error "$myGamesDir does not exist. Start Farming Simulator 25 once so it creates its user folder, or pass -DocumentsDir."
}
$modsDir = Get-ModsDirectory $myGamesDir
if (-not (Test-Path -LiteralPath $modsDir -PathType Container)) {
    try {
        New-Item -ItemType Directory -Path $modsDir -Force | Out-Null
    } catch {
        Write-Error "Could not create the mods folder $modsDir ($($_.Exception.Message))."
    }
}

Write-Host "Deploying FS25 VR artifacts..."

Copy-Item $builtDll (Join-Path $gameX64Dir "version.dll") -Force
Write-Host "[Deploy] Deployed version.dll to $gameX64Dir"

$oldInjector = Join-Path $gameX64Dir "dxgi.dll"
if ((Test-Path $oldInjector) -and ([Diagnostics.FileVersionInfo]::GetVersionInfo($oldInjector).ProductName -eq "FS25 VR")) {
    Remove-Item $oldInjector -Force
    Write-Host "[Deploy] Removed the earlier FS25 VR dxgi.dll"
    $backup = "$oldInjector.fs25vr-backup"
    if (Test-Path $backup) {
        Move-Item $backup $oldInjector
        Write-Host "[Deploy] Put back the dxgi.dll that was moved aside for it"
    }
}

$companionDir = Join-Path $repoRoot "mods\FS25_VRCompanion"
$destZip = Join-Path $modsDir "FS25_VRCompanion.zip"

Push-Location $companionDir
try {
    Invoke-Tar $destZip @("modDesc.xml", "icon_vr.png", "src/*.lua", "models/*")
    Write-Host "[Deploy] Packaged and deployed FS25_VRCompanion.zip to $modsDir"
} finally {
    Pop-Location
}
