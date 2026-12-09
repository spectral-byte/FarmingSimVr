param(
    [Parameter(Mandatory = $true)]
    [string]$Directory,
    [Parameter(Mandatory = $true)]
    [string]$ReleaseVersion
)
$ErrorActionPreference = "Stop"

if ($ReleaseVersion -cnotmatch '^(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)\.(0|[1-9][0-9]*)(-[a-z0-9]+(\.[a-z0-9]+)*)?$') {
    Write-Error "The release version '$ReleaseVersion' is not a version. Expected MAJOR.MINOR.PATCH, optionally followed by a pre-release suffix (1.2.0, 1.2.0-pre.1), without the leading v."
}
if (-not (Test-Path -LiteralPath $Directory -PathType Container)) {
    Write-Error "$Directory is not a folder."
}

$names = @("FS25_VR_v$ReleaseVersion.zip", "FS25_VR_v${ReleaseVersion}_Setup.exe", "FS25_VR_v${ReleaseVersion}_Symbols.zip")
$missing = @($names | Where-Object { -not (Test-Path -LiteralPath (Join-Path $Directory $_) -PathType Leaf) })
if ($missing.Count -gt 0) {
    Write-Error "Cannot write SHA256SUMS.txt: $($missing -join ', ') not found in $Directory."
}

$sums = Join-Path $Directory "SHA256SUMS.txt"
$text = ""
foreach ($name in $names) {
    $hash = (Get-FileHash -LiteralPath (Join-Path $Directory $name) -Algorithm SHA256).Hash.ToLowerInvariant()
    $text += "$hash  $name`n"
}
[IO.File]::WriteAllText($sums, $text, (New-Object Text.UTF8Encoding($false)))
Write-Host "[Checksums] Wrote $sums"
Write-Host $text.TrimEnd("`n")
