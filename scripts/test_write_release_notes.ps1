param(
    [string]$Filter = ""
)
$ErrorActionPreference = "Stop"

$script = Join-Path $PSScriptRoot "write_release_notes.ps1"
$scratch = Join-Path ([IO.Path]::GetTempPath()) ("fs25vr-notes-test-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $scratch -Force | Out-Null

$failures = New-Object System.Collections.Generic.List[string]

$sumsText = "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad  FS25_VR_v1.1.0.zip`n" +
    "0000000000000000000000000000000000000000000000000000000000000001  FS25_VR_v1.1.0_Setup.exe`n" +
    "0000000000000000000000000000000000000000000000000000000000000002  FS25_VR_v1.1.0_Symbols.zip`n"

function Invoke-Git([string]$repo, [string[]]$arguments) {
    $previous = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        $output = & git -C $repo -c user.name=Test -c user.email=test@example.invalid -c commit.gpgsign=false -c tag.gpgsign=false @arguments 2>&1
        if ($LASTEXITCODE -ne 0) { throw "git $($arguments -join ' ') failed ($LASTEXITCODE): $output" }
    } finally {
        $ErrorActionPreference = $previous
    }
}

function New-History([object[]]$steps) {
    $repo = Join-Path $scratch ([Guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Path $repo | Out-Null
    Invoke-Git $repo @("init", "--quiet")
    $counter = 0
    foreach ($step in $steps) {
        if ($step.StartsWith("tag ")) {
            Invoke-Git $repo @("tag", $step.Substring(4))
        } elseif ($step.StartsWith("atag ")) {
            Invoke-Git $repo @("tag", "-a", $step.Substring(5), "-m", "release")
        } else {
            $counter++
            Set-Content -Path (Join-Path $repo "file$counter.txt") -Value $step
            Invoke-Git $repo @("add", "-A")
            Invoke-Git $repo @("commit", "--quiet", "-m", $step)
        }
    }
    $repo
}

function New-Sums([string]$text = $sumsText) {
    $path = Join-Path $scratch ([Guid]::NewGuid().ToString("N") + ".SHA256SUMS.txt")
    [IO.File]::WriteAllText($path, $text, (New-Object Text.UTF8Encoding($false)))
    $path
}

function Invoke-Notes([string]$repo, [string]$tag, [string]$sums) {
    $out = Join-Path $scratch ([Guid]::NewGuid().ToString("N") + ".notes.md")
    $stdout = "$out.stdout"
    $stderr = "$out.stderr"
    $shell = (Get-Process -Id $PID).Path
    $process = Start-Process -FilePath $shell -PassThru -Wait -NoNewWindow `
        -ArgumentList @("-NoProfile", "-NonInteractive", "-File", "`"$script`"", "-Tag", "`"$tag`"", "-ChecksumsFile", "`"$sums`"", "-OutFile", "`"$out`"", "-Repository", "`"$repo`"") `
        -RedirectStandardOutput $stdout -RedirectStandardError $stderr
    $body = $null
    if (Test-Path $out) {
        $bytes = [IO.File]::ReadAllBytes($out)
        if ($bytes.Length -ge 3 -and $bytes[0] -eq 0xEF -and $bytes[1] -eq 0xBB -and $bytes[2] -eq 0xBF) { throw "the notes start with a byte order mark" }
        $body = [Text.Encoding]::UTF8.GetString($bytes)
    }
    [pscustomobject]@{
        ExitCode = $process.ExitCode
        Message  = ((Get-Content $stdout -Raw) + (Get-Content $stderr -Raw))
        Body     = $body
    }
}

function Assert-Passed($result) {
    if ($result.ExitCode -ne 0) { throw "expected the script to pass, it exited $($result.ExitCode): $($result.Message)" }
    if (-not $result.Body) { throw "no notes were written" }
}

function Get-CommitLines([string]$body) {
    $lines = @($body -split "`n" | Where-Object { $_ -match '^- ' })
    ,$lines
}

function Assert-Commits($result, [string[]]$included, [string[]]$excluded) {
    $lines = Get-CommitLines $result.Body
    foreach ($subject in $included) {
        $hits = @($lines | Where-Object { $_.StartsWith("- $subject (") })
        if ($hits.Count -ne 1) { throw "expected one list line for '$subject', found $($hits.Count)" }
    }
    foreach ($subject in $excluded) {
        $hits = @($lines | Where-Object { $_.StartsWith("- $subject (") })
        if ($hits.Count -ne 0) { throw "'$subject' must not be listed" }
    }
    if ($lines.Count -ne $included.Count) { throw "expected $($included.Count) commit lines, found $($lines.Count): $($lines -join ' | ')" }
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
    $history = @("one", "two", "tag v1.0.0", "three", "tag v1.1.0-pre.1", "four", "five", "tag v1.1.0-pre.2", "six", "tag v1.1.0")

    Test-Case "a pre-release lists the commits since the previous tag of any kind" {
        $repo = New-History $history
        $r = Invoke-Notes $repo "v1.1.0-pre.2" (New-Sums)
        Assert-Passed $r
        Assert-Commits $r @("four", "five") @("one", "two", "three", "six")
        if ($r.Body -notlike "*v1.1.0-pre.1*") { throw "the notes must name the tag they compare with" }
    }

    Test-Case "the first pre-release after a final release compares with that final release" {
        $repo = New-History @("one", "tag v1.0.0", "two", "three", "tag v1.1.0-pre.1")
        $r = Invoke-Notes $repo "v1.1.0-pre.1" (New-Sums)
        Assert-Passed $r
        Assert-Commits $r @("two", "three") @("one")
        if ($r.Body -notlike "*v1.0.0*") { throw "the notes must name the tag they compare with" }
    }

    Test-Case "a final release lists the commits since the previous final release, skipping pre-releases" {
        $repo = New-History $history
        $r = Invoke-Notes $repo "v1.1.0" (New-Sums)
        Assert-Passed $r
        Assert-Commits $r @("three", "four", "five", "six") @("one", "two")
        if ($r.Body -notlike "*v1.0.0*") { throw "the notes must name the tag they compare with" }
        if ($r.Body -like "*pre.1*" -or $r.Body -like "*pre.2*") { throw "a final release must not compare with a pre-release" }
    }

    Test-Case "annotated tags are compared the same way" {
        $repo = New-History @("one", "atag v1.0.0", "two", "three", "atag v1.1.0-pre.1")
        $r = Invoke-Notes $repo "v1.1.0-pre.1" (New-Sums)
        Assert-Passed $r
        Assert-Commits $r @("two", "three") @("one")
    }

    Test-Case "tags that are not release tags are not compared with" {
        $repo = New-History @("one", "tag v1.0.0", "two", "tag nightly", "three", "tag latest-build", "four", "tag v1.1.0-pre.1")
        $r = Invoke-Notes $repo "v1.1.0-pre.1" (New-Sums)
        Assert-Passed $r
        Assert-Commits $r @("two", "three", "four") @("one")
    }

    Test-Case "the very first tag lists every commit and says there is no earlier release" {
        $repo = New-History @("one", "two", "tag v1.0.0-pre.1")
        $r = Invoke-Notes $repo "v1.0.0-pre.1" (New-Sums)
        Assert-Passed $r
        Assert-Commits $r @("one", "two") @()
        if ($r.Body -notlike "*first release*") { throw "the notes must say this is the first release" }
    }

    Test-Case "the first final release after only pre-releases lists every commit" {
        $repo = New-History @("one", "tag v1.0.0-pre.1", "two", "tag v1.0.0")
        $r = Invoke-Notes $repo "v1.0.0" (New-Sums)
        Assert-Passed $r
        Assert-Commits $r @("one", "two") @()
    }

    Test-Case "a tag on the first commit still produces a body" {
        $repo = New-History @("one", "tag v1.0.0")
        $r = Invoke-Notes $repo "v1.0.0" (New-Sums)
        Assert-Passed $r
        Assert-Commits $r @("one") @()
    }

    Test-Case "the checksum block holds SHA256SUMS.txt exactly, in a fenced block, with a line on how to verify" {
        $repo = New-History $history
        $r = Invoke-Notes $repo "v1.1.0" (New-Sums)
        Assert-Passed $r
        $fence = '```'
        $expectedBlock = "$fence`n$sumsText$fence`n"
        if (-not $r.Body.Contains($expectedBlock)) { throw "the fenced checksum block is missing or differs from SHA256SUMS.txt" }
        if ($r.Body -cnotlike "*sha256sum -c*" -or $r.Body -cnotlike "*Get-FileHash*") { throw "the notes must say how to verify a download" }
    }

    Test-Case "the verify line names the Setup that is published for the tag" {
        $repo = New-History $history
        $r = Invoke-Notes $repo "v1.1.0" (New-Sums)
        Assert-Passed $r
        if ($r.Body -cnotlike "*Get-FileHash .\FS25_VR_v1.1.0_Setup.exe -Algorithm SHA256*") { throw "the verify line does not name FS25_VR_v1.1.0_Setup.exe" }
        if ($r.Body -clike "*<version>*") { throw "the verify line still holds a placeholder" }
        $pre = Invoke-Notes $repo "v1.1.0-pre.2" (New-Sums)
        Assert-Passed $pre
        if ($pre.Body -cnotlike "*Get-FileHash .\FS25_VR_v1.1.0-pre.2_Setup.exe -Algorithm SHA256*") { throw "a pre-release's verify line does not name FS25_VR_v1.1.0-pre.2_Setup.exe" }
    }

    Test-Case "the checksum block follows a changed SHA256SUMS.txt" {
        $repo = New-History $history
        $changed = "1111111111111111111111111111111111111111111111111111111111111111  FS25_VR_v9.9.9.zip`n"
        $r = Invoke-Notes $repo "v1.1.0" (New-Sums $changed)
        Assert-Passed $r
        if (-not $r.Body.Contains('```' + "`n$changed" + '```')) { throw "the notes do not hold the changed checksum line" }
        if ($r.Body.Contains("ba7816bf")) { throw "the notes hold a checksum that is not in the file" }
    }

    Test-Case "the notes remind the maintainer of the release checklist and that they are a draft to rewrite" {
        $repo = New-History $history
        $r = Invoke-Notes $repo "v1.1.0" (New-Sums)
        Assert-Passed $r
        if ($r.Body -notlike "*docs/installer-release-checklist.md*") { throw "the notes must point at the release checklist" }
        if ($r.Body -notlike "*draft*" -or $r.Body -notlike "*rewrite*") { throw "the notes must say they are a draft to rewrite" }
    }

    Test-Case "the notes use LF line endings" {
        $repo = New-History $history
        $r = Invoke-Notes $repo "v1.1.0" (New-Sums)
        Assert-Passed $r
        if ($r.Body.Contains("`r")) { throw "the notes must use LF line endings" }
    }

    Test-Case "commit subjects with non-ASCII characters survive" {
        $subject = "Fix the H" + [char]0x00E4 + "nde bug " + [char]0x2014 + " grip"
        $repo = New-History @("one", "tag v1.0.0", $subject, "tag v1.1.0")
        $r = Invoke-Notes $repo "v1.1.0" (New-Sums)
        Assert-Passed $r
        Assert-Commits $r @($subject) @("one")
    }

    Test-Case "a missing SHA256SUMS.txt fails and writes nothing" {
        $repo = New-History $history
        $r = Invoke-Notes $repo "v1.1.0" (Join-Path $scratch "absent.txt")
        if ($r.ExitCode -eq 0) { throw "expected a failure" }
        if ($null -ne $r.Body) { throw "no notes may be written without the checksums" }
    }

    Test-Case "an empty SHA256SUMS.txt fails and writes nothing" {
        $repo = New-History $history
        $r = Invoke-Notes $repo "v1.1.0" (New-Sums "")
        if ($r.ExitCode -eq 0) { throw "expected a failure" }
        if ($null -ne $r.Body) { throw "no notes may be written without the checksums" }
    }

    Test-Case "a tag the repository does not have fails and writes nothing" {
        $repo = New-History $history
        $r = Invoke-Notes $repo "v2.0.0" (New-Sums)
        if ($r.ExitCode -eq 0) { throw "expected a failure" }
        if ($null -ne $r.Body) { throw "no notes may be written for a missing tag" }
    }

    foreach ($bad in @("1.1.0", "v1.1", "release-1")) {
        Test-Case "the tag '$bad' is rejected" {
            $repo = New-History $history
            $r = Invoke-Notes $repo $bad (New-Sums)
            if ($r.ExitCode -eq 0) { throw "expected a failure" }
            if ($null -ne $r.Body) { throw "no notes may be written for a bad tag" }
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
