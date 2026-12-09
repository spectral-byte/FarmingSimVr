param(
    [Parameter(Mandatory = $true)]
    [string]$Tag,
    [Parameter(Mandatory = $true)]
    [string]$ChecksumsFile,
    [Parameter(Mandatory = $true)]
    [string]$OutFile,
    [string]$Repository = (Split-Path -Parent $PSScriptRoot)
)
$ErrorActionPreference = "Stop"

$number = '(0|[1-9][0-9]*)'
$tagPattern = "^v$number\.$number\.$number(-[a-z0-9]+(\.[a-z0-9]+)*)?$"
if ($Tag -cnotmatch $tagPattern) {
    Write-Error "The tag '$Tag' is not a version tag. Expected vMAJOR.MINOR.PATCH, optionally followed by a pre-release suffix (v1.2.0, v1.2.0-pre.1)."
}
$prerelease = [bool]$Matches[4]

if (-not (Test-Path -LiteralPath $ChecksumsFile -PathType Leaf)) {
    Write-Error "$ChecksumsFile not found. Write it with scripts\write_release_checksums.ps1 first."
}
$sums = [IO.File]::ReadAllText($ChecksumsFile, [Text.Encoding]::UTF8).Replace("`r`n", "`n")
if ([string]::IsNullOrWhiteSpace($sums)) {
    Write-Error "$ChecksumsFile is empty."
}
if (-not $sums.EndsWith("`n")) { $sums += "`n" }

[Console]::OutputEncoding = New-Object Text.UTF8Encoding($false)

function Invoke-Git([string[]]$arguments) {
    $previous = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $output = & git -C $Repository -c core.quotepath=off @arguments 2>$null
        [pscustomobject]@{ ExitCode = $LASTEXITCODE; Lines = @($output | Where-Object { $_ }) }
    } finally {
        $ErrorActionPreference = $previous
    }
}

$exists = Invoke-Git @("rev-parse", "--verify", "--quiet", "refs/tags/$Tag^{commit}")
if ($exists.ExitCode -ne 0) {
    Write-Error "The tag $Tag does not exist in $Repository. A checkout needs its tags and history (fetch-depth: 0)."
}

$describe = @("describe", "--tags", "--abbrev=0", "--match", "v[0-9]*")
if (-not $prerelease) { $describe += @("--exclude", "v*-*") }
$describe += "refs/tags/$Tag^"
$previousTag = $null
$found = Invoke-Git $describe
if ($found.ExitCode -eq 0 -and $found.Lines.Count -eq 1) { $previousTag = $found.Lines[0] }

if ($previousTag) {
    $range = "refs/tags/$previousTag..refs/tags/$Tag"
} else {
    $range = "refs/tags/$Tag"
}
$log = Invoke-Git @("log", "--format=- %s (%h)", $range)
if ($log.ExitCode -ne 0) {
    Write-Error "git log $range failed in $Repository."
}

$fence = '```'
$body = New-Object System.Text.StringBuilder
[void]$body.Append("> **Draft notes.** Rewrite this text before publishing: replace the commit list with notes a player can read, and work through docs/installer-release-checklist.md. The release workflow never publishes; you do.`n`n")
[void]$body.Append("## Checksums`n`n")
[void]$body.Append("The Installer is unsigned, so Windows SmartScreen warns on it. Check a download against these SHA-256 hashes before running it: ``Get-FileHash .\FS25_VR_v<version>_Setup.exe -Algorithm SHA256`` in PowerShell, or put the downloads and ``SHA256SUMS.txt`` in one folder and run ``sha256sum -c SHA256SUMS.txt --ignore-missing``.`n`n")
[void]$body.Append("$fence`n$sums$fence`n`n")
[void]$body.Append("## Changes`n`n")
if ($previousTag) {
    [void]$body.Append("Commits since ${previousTag}:`n`n")
} else {
    [void]$body.Append("This is the first release, so every commit up to $Tag is listed:`n`n")
}
foreach ($line in $log.Lines) { [void]$body.Append("$line`n") }

$directory = Split-Path -Parent $OutFile
if ($directory -and -not (Test-Path -LiteralPath $directory)) { New-Item -ItemType Directory -Path $directory | Out-Null }
[IO.File]::WriteAllText($OutFile, $body.ToString(), (New-Object Text.UTF8Encoding($false)))
Write-Host "[ReleaseNotes] Wrote $OutFile for $Tag (compared with $(if ($previousTag) { $previousTag } else { 'nothing: first release' }), $($log.Lines.Count) commits)"
