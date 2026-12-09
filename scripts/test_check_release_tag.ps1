param(
    [string]$Filter = ""
)
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "test_harness.ps1")
Initialize-TestSuite -Filter $Filter

$script = Join-Path $PSScriptRoot "check_release_tag.ps1"
$scratch = Join-Path ([IO.Path]::GetTempPath()) ("fs25vr-tag-test-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $scratch -Force | Out-Null

function New-ModDesc([AllowNull()][string]$version) {
    $path = Join-Path $scratch ([Guid]::NewGuid().ToString("N") + "-modDesc.xml")
    $versionElement = if ($null -ne $version) { "<version>$version</version>" } else { "" }
    Set-Content -Path $path -Value "<?xml version=`"1.0`" encoding=`"utf-8`" standalone=`"no`"?><modDesc descVersion=`"96`">$versionElement</modDesc>" -Encoding utf8
    $path
}

function Invoke-TagCheck([string]$tag, [string]$modDescPath) {
    $outputFile = Join-Path $scratch ([Guid]::NewGuid().ToString("N") + ".out")
    $result = Invoke-ScriptInProcess -ScriptPath $script -Parameters @{ Tag = $tag; ModDescPath = $modDescPath } -Environment @{ GITHUB_OUTPUT = $outputFile }
    $outputs = @{}
    if (Test-Path $outputFile) {
        foreach ($line in Get-Content $outputFile) {
            if ($line -match '^([^=]+)=(.*)$') { $outputs[$Matches[1]] = $Matches[2] }
        }
    }
    [pscustomobject]@{
        ExitCode = $result.ExitCode
        Output   = $result.Output
        Outputs  = $outputs
    }
}

function Assert-Passed($result) {
    if ($result.ExitCode -ne 0) { throw "expected the check to pass, it exited $($result.ExitCode): $($result.Output)" }
}

function Assert-Rejected($result, [string[]]$mentioning) {
    if ($result.ExitCode -eq 0) { throw "expected the check to fail, it passed" }
    foreach ($text in $mentioning) {
        if ($result.Output -notlike "*$text*") { throw "expected the message to mention '$text', got: $($result.Output)" }
    }
    if ($result.Outputs.Count -ne 0) { throw "a failed check must write no outputs, it wrote: $($result.Outputs.Keys -join ', ')" }
}

function Assert-Output($result, [string]$name, [string]$expected) {
    $actual = $result.Outputs[$name]
    if ($actual -ne $expected) { throw "output '$name' is '$actual', expected '$expected'" }
}

function Assert-Reports($result, [string]$assetName) {
    if ($result.Output -notlike "*assets are named $assetName*") { throw "expected the message to say the assets are named $assetName, got: $($result.Output)" }
}

try {
    Test-Case "a tag equal to the mod version without its last .0 passes" {
        $r = Invoke-TagCheck "v1.2.0" (New-ModDesc "1.2.0.0")
        Assert-Passed $r
        Assert-Output $r "prerelease" "false"
        Assert-Output $r "release_version" "1.2.0"
        Assert-Reports $r "FS25_VR_v1.2.0*"
    }

    Test-Case "a tag with a pre-release suffix passes and marks a pre-release" {
        $r = Invoke-TagCheck "v1.2.0-pre.1" (New-ModDesc "1.2.0.0")
        Assert-Passed $r
        Assert-Output $r "prerelease" "true"
        Assert-Output $r "release_version" "1.2.0-pre.1"
        Assert-Reports $r "FS25_VR_v1.2.0-pre.1*"
    }

    Test-Case "a tag whose version differs from the mod version fails and names both" {
        $r = Invoke-TagCheck "v1.3.0" (New-ModDesc "1.2.0.0")
        Assert-Rejected $r @("v1.3.0", "1.2.0.0", "1.2.0")
    }

    Test-Case "a pre-release suffix does not hide a version mismatch" {
        $r = Invoke-TagCheck "v1.3.0-pre.1" (New-ModDesc "1.2.0.0")
        Assert-Rejected $r @("1.3.0", "1.2.0.0")
    }

    Test-Case "a mod version that does not end in .0 cannot be released" {
        $r = Invoke-TagCheck "v1.2.0" (New-ModDesc "1.2.0.1")
        Assert-Rejected $r @("1.2.0.1")
    }

    Test-Case "a mod version that is not four numbers fails" {
        $r = Invoke-TagCheck "v1.2.0" (New-ModDesc "1.2.0")
        Assert-Rejected $r @("1.2.0")
    }

    Test-Case "a modDesc without a version fails" {
        $r = Invoke-TagCheck "v1.2.0" (New-ModDesc $null)
        Assert-Rejected $r @("version")
    }

    foreach ($tag in "1.2.0", "v1.2", "v1.2.0.0", "v1.2.0-", "v1.2.0-Pre", "vX.Y.Z", "latest", "v01.2.0") {
        Test-Case "the tag '$tag' is not a version tag" {
            $r = Invoke-TagCheck $tag (New-ModDesc "1.2.0.0")
            Assert-Rejected $r @($tag)
        }
    }
} finally {
    Remove-Item $scratch -Recurse -Force -ErrorAction SilentlyContinue
}

Complete-TestSuite
