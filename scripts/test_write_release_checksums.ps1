param(
    [string]$Filter = ""
)
$ErrorActionPreference = "Stop"

$script = Join-Path $PSScriptRoot "write_release_checksums.ps1"
$scratch = Join-Path ([IO.Path]::GetTempPath()) ("fs25vr-checksums-test-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $scratch -Force | Out-Null

$failures = New-Object System.Collections.Generic.List[string]

$abcSha256 = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"

function New-AssetFolder([string]$releaseVersion, [string[]]$extraFiles = @()) {
    $dir = Join-Path $scratch ([Guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Path $dir | Out-Null
    [IO.File]::WriteAllBytes((Join-Path $dir "FS25_VR_v$releaseVersion.zip"), [Text.Encoding]::ASCII.GetBytes("abc"))
    [IO.File]::WriteAllBytes((Join-Path $dir "FS25_VR_v${releaseVersion}_Setup.exe"), [byte[]](0..255 | ForEach-Object { $_ }))
    [IO.File]::WriteAllBytes((Join-Path $dir "FS25_VR_v${releaseVersion}_Symbols.zip"), [byte[]](1, 2, 3, 4, 5))
    foreach ($name in $extraFiles) {
        [IO.File]::WriteAllBytes((Join-Path $dir $name), [Text.Encoding]::ASCII.GetBytes("extra $name"))
    }
    $dir
}

function Invoke-Checksums([string]$dir, [string]$releaseVersion) {
    $stdout = Join-Path $scratch ([Guid]::NewGuid().ToString("N") + ".stdout")
    $stderr = "$stdout.err"
    $shell = (Get-Process -Id $PID).Path
    $process = Start-Process -FilePath $shell -PassThru -Wait -NoNewWindow `
        -ArgumentList @("-NoProfile", "-NonInteractive", "-File", "`"$script`"", "-Directory", "`"$dir`"", "-ReleaseVersion", "`"$releaseVersion`"") `
        -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    [pscustomobject]@{
        ExitCode = $process.ExitCode
        Message  = ((Get-Content $stdout -Raw) + (Get-Content $stderr -Raw))
    }
}

function Assert-Passed($result) {
    if ($result.ExitCode -ne 0) { throw "expected the script to pass, it exited $($result.ExitCode): $($result.Message)" }
}

function Read-SumsLines([string]$dir) {
    $path = Join-Path $dir "SHA256SUMS.txt"
    if (-not (Test-Path $path)) { throw "SHA256SUMS.txt was not written to $dir" }
    $bytes = [IO.File]::ReadAllBytes($path)
    if ($bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF) { throw "SHA256SUMS.txt starts with a byte order mark" }
    $text = [Text.Encoding]::UTF8.GetString($bytes)
    if ($text.Contains("`r")) { throw "SHA256SUMS.txt must use LF line endings" }
    if (-not $text.EndsWith("`n")) { throw "SHA256SUMS.txt must end with a newline" }
    ,@($text.TrimEnd("`n").Split("`n"))
}

function Assert-ListsTheAssets([string]$dir, [string]$releaseVersion) {
    $expectedNames = @("FS25_VR_v$releaseVersion.zip", "FS25_VR_v${releaseVersion}_Setup.exe", "FS25_VR_v${releaseVersion}_Symbols.zip")
    $lines = Read-SumsLines $dir
    if ($lines.Count -ne 3) { throw "expected exactly 3 lines, got $($lines.Count): $($lines -join ' | ')" }
    $listed = @()
    foreach ($line in $lines) {
        if ($line -cnotmatch '^([0-9a-f]{64})  (\S+)$') { throw "line is not '<hash>  <file name>': '$line'" }
        $hash = $Matches[1]
        $name = $Matches[2]
        $file = Join-Path $dir $name
        if (-not (Test-Path -LiteralPath $file)) { throw "$name is not a file in the release folder" }
        $actual = (Get-FileHash -LiteralPath $file -Algorithm SHA256).Hash.ToLowerInvariant()
        if ($hash -ne $actual) { throw "$name is listed with $hash but hashes to $actual" }
        $listed += $name
    }
    if ((($listed | Sort-Object) -join ',') -ne (($expectedNames | Sort-Object) -join ',')) {
        throw "listed $($listed -join ', '), expected $($expectedNames -join ', ')"
    }
}

function Test-Case([string]$name, [scriptblock]$body) {
    if ($Filter -and $name -notlike $Filter) { return }
    try {
        & $body
        Write-Host "PASS  $name"
    } catch {
        Write-Host "FAIL  $name -- $($_.Exception.Message)"
        $failures.Add($name)
    }
}

try {
    Test-Case "a pre-release lists its three assets under their published names with matching hashes" {
        $dir = New-AssetFolder "1.2.0-pre.2"
        Assert-Passed (Invoke-Checksums $dir "1.2.0-pre.2")
        Assert-ListsTheAssets $dir "1.2.0-pre.2"
    }

    Test-Case "a final release lists its three assets under their published names with matching hashes" {
        $dir = New-AssetFolder "1.2.0"
        Assert-Passed (Invoke-Checksums $dir "1.2.0")
        Assert-ListsTheAssets $dir "1.2.0"
    }

    Test-Case "the hash is the lowercase SHA-256 of the file's bytes" {
        $dir = New-AssetFolder "1.2.0"
        Assert-Passed (Invoke-Checksums $dir "1.2.0")
        $expected = "$abcSha256  FS25_VR_v1.2.0.zip"
        if ((Read-SumsLines $dir) -notcontains $expected) { throw "expected the line '$expected'" }
    }

    Test-Case "other files in the folder are not listed" {
        $dir = New-AssetFolder "1.2.0-pre.2" @("version.dll", "FS25_VR_v1.2.0-pre.1.zip", "notes.txt")
        Assert-Passed (Invoke-Checksums $dir "1.2.0-pre.2")
        Assert-ListsTheAssets $dir "1.2.0-pre.2"
    }

    Test-Case "an earlier SHA256SUMS.txt is replaced, not extended" {
        $dir = New-AssetFolder "1.2.0"
        Set-Content -Path (Join-Path $dir "SHA256SUMS.txt") -Value "stale  line"
        Assert-Passed (Invoke-Checksums $dir "1.2.0")
        Assert-ListsTheAssets $dir "1.2.0"
    }

    Test-Case "sha256sum -c accepts the file when sha256sum is installed" {
        $tool = Get-Command sha256sum -ErrorAction SilentlyContinue
        if (-not $tool) { Write-Host "      (sha256sum not on PATH, skipped)"; return }
        $dir = New-AssetFolder "1.2.0-pre.2"
        Assert-Passed (Invoke-Checksums $dir "1.2.0-pre.2")
        Push-Location $dir
        try {
            & $tool.Source -c SHA256SUMS.txt | Out-Null
            if ($LASTEXITCODE -ne 0) { throw "sha256sum -c exited $LASTEXITCODE" }
        } finally {
            Pop-Location
        }
    }

    foreach ($missing in @(".zip", "_Setup.exe", "_Symbols.zip")) {
        Test-Case "a release folder without the $missing asset fails and writes nothing" {
            $dir = New-AssetFolder "1.2.0"
            Remove-Item (Join-Path $dir "FS25_VR_v1.2.0$missing")
            $r = Invoke-Checksums $dir "1.2.0"
            if ($r.ExitCode -eq 0) { throw "expected a failure" }
            if ($r.Message -notlike "*FS25_VR_v1.2.0$missing*") { throw "expected the message to name the missing file, got: $($r.Message)" }
            if (Test-Path (Join-Path $dir "SHA256SUMS.txt")) { throw "SHA256SUMS.txt must not be written when an asset is missing" }
        }
    }

    Test-Case "assets that carry another release's name are not accepted" {
        $dir = New-AssetFolder "1.2.0"
        $r = Invoke-Checksums $dir "1.2.0-pre.2"
        if ($r.ExitCode -eq 0) { throw "expected a failure" }
        if (Test-Path (Join-Path $dir "SHA256SUMS.txt")) { throw "SHA256SUMS.txt must not be written" }
    }

    foreach ($bad in @("v1.2.0", "1.2", "1.2.0 -pre", "")) {
        Test-Case "the release version '$bad' is rejected" {
            $dir = New-AssetFolder "1.2.0"
            $r = Invoke-Checksums $dir $bad
            if ($r.ExitCode -eq 0) { throw "expected a failure" }
            if (Test-Path (Join-Path $dir "SHA256SUMS.txt")) { throw "SHA256SUMS.txt must not be written" }
        }
    }
} finally {
    Remove-Item $scratch -Recurse -Force -ErrorAction SilentlyContinue
}

if ($failures.Count -gt 0) {
    Write-Host "$($failures.Count) test(s) failed."
    exit 1
}
Write-Host "All tests passed."
