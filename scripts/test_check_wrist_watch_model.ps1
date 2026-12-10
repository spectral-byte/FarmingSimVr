param(
    [string]$Filter = ""
)
$ErrorActionPreference = "Stop"

. (Join-Path $PSScriptRoot "test_harness.ps1")
Initialize-TestSuite $Filter

$repoRoot = Split-Path -Parent $PSScriptRoot
$script = Join-Path $PSScriptRoot "check_wrist_watch_model.ps1"
$shippedModels = Join-Path $repoRoot "mods\FS25_VRCompanion\models"
$scratch = Join-Path ([IO.Path]::GetTempPath()) ("fs25vr-watch-test-" + [Guid]::NewGuid().ToString("N"))
New-Item -ItemType Directory -Path $scratch -Force | Out-Null

function New-ScratchModels {
    $dir = Join-Path $scratch ([Guid]::NewGuid().ToString("N"))
    New-Item -ItemType Directory -Path $dir -Force | Out-Null
    Copy-Item (Join-Path $shippedModels "WristWatch.i3d") $dir
    Copy-Item (Join-Path $shippedModels "WristWatch.i3d.shapes") $dir
    $dir
}

function Edit-Model([string]$dir, [string]$pattern, [string]$replacement) {
    $path = Join-Path $dir "WristWatch.i3d"
    $text = [IO.File]::ReadAllText($path, [Text.Encoding]::GetEncoding("iso-8859-1"))
    $regex = [regex]::new($pattern)
    if (-not $regex.IsMatch($text)) { throw "the pattern '$pattern' is not in $path" }
    [IO.File]::WriteAllText($path, $regex.Replace($text, $replacement, 1), [Text.Encoding]::GetEncoding("iso-8859-1"))
}

function Find-Blender {
    if ($env:BLENDER -and (Test-Path $env:BLENDER)) { return $env:BLENDER }
    $onPath = Get-Command blender -ErrorAction SilentlyContinue
    if ($onPath) { return $onPath.Source }
    foreach ($root in @($env:ProgramFiles, ${env:ProgramFiles(x86)})) {
        if (-not $root) { continue }
        $found = Get-ChildItem (Join-Path $root "Blender Foundation") -Filter blender.exe -Recurse -Depth 2 -ErrorAction SilentlyContinue |
            Sort-Object FullName -Descending | Select-Object -First 1
        if ($found) { return $found.FullName }
    }
    return $null
}

function Invoke-WatchCheck([string]$dir) {
    Invoke-ScriptInProcess -ScriptPath $script -Parameters @{ ModelsDirectory = $dir }
}

function Assert-Passed($result) {
    if ($result.ExitCode -ne 0) { throw "expected the check to pass, it exited $($result.ExitCode): $($result.Output)" }
}

function Assert-Rejected($result, [string[]]$mentioning) {
    if ($result.ExitCode -eq 0) { throw "expected the check to fail, it passed: $($result.Output)" }
    foreach ($text in $mentioning) {
        if ($result.Output -notlike "*$text*") { throw "expected the message to mention '$text', got: $($result.Output)" }
    }
}

try {
    Test-Case "the shipped watch model passes" {
        Assert-Passed (Invoke-WatchCheck $shippedModels)
    }

    Test-Case "an unchanged copy passes" {
        Assert-Passed (Invoke-WatchCheck (New-ScratchModels))
    }

    Test-Case "a scale on a text line fails and names the node" {
        $dir = New-ScratchModels
        Edit-Model $dir '(<TransformGroup name="textLine2"[^>]*?)(\s*/?>)' '$1 scale="1 1 1.5"$2'
        Assert-Rejected (Invoke-WatchCheck $dir) @("textLine2", "scale")
    }

    Test-Case "a scale on the root fails and names the node" {
        $dir = New-ScratchModels
        Edit-Model $dir '(<TransformGroup name="wristWatch")' '$1 scale="0.001 0.001 0.001"'
        Assert-Rejected (Invoke-WatchCheck $dir) @("wristWatch", "scale")
    }

    Test-Case "a missing text line fails and names it" {
        $dir = New-ScratchModels
        Edit-Model $dir '\s*<TransformGroup name="textLine3"[^>]*/>' ''
        Assert-Rejected (Invoke-WatchCheck $dir) @("textLine3")
    }

    Test-Case "a renamed text line fails and names the missing one" {
        $dir = New-ScratchModels
        Edit-Model $dir 'name="textLine1"' 'name="line1"'
        Assert-Rejected (Invoke-WatchCheck $dir) @("textLine1")
    }

    Test-Case "a missing face fails and names it" {
        $dir = New-ScratchModels
        Edit-Model $dir '\s*<Shape name="face"[^>]*/>' ''
        Assert-Rejected (Invoke-WatchCheck $dir) @("face")
    }

    Test-Case "a scene whose first node is not the watch root fails" {
        $dir = New-ScratchModels
        Edit-Model $dir 'name="wristWatch"' 'name="watch"'
        Assert-Rejected (Invoke-WatchCheck $dir) @("wristWatch")
    }

    Test-Case "a missing shapes file fails and names it" {
        $dir = New-ScratchModels
        Remove-Item (Join-Path $dir "WristWatch.i3d.shapes")
        Assert-Rejected (Invoke-WatchCheck $dir) @("WristWatch.i3d.shapes")
    }

    Test-Case "a shape that casts shadows fails and names it" {
        $dir = New-ScratchModels
        Edit-Model $dir '(<Shape name="strap"[^>]*?)castsShadows="false"' '$1castsShadows="true"'
        Assert-Rejected (Invoke-WatchCheck $dir) @("strap", "shadow")
    }

    Test-Case "a glowing material fails and names it" {
        $dir = New-ScratchModels
        Edit-Model $dir '(<Material name="watchCase")' '$1 emissiveColor="1 1 1 1"'
        Assert-Rejected (Invoke-WatchCheck $dir) @("watchCase", "emissive")
    }

    Test-Case "a face twice as wide fails and names its size" {
        $dir = New-ScratchModels
        Edit-Model $dir '(name="faceWidth" type="float" value=")[^"]*' '${1}0.08'
        Assert-Rejected (Invoke-WatchCheck $dir) @("faceWidth", "0.08")
    }

    Test-Case "a face a little off its size within the tolerance passes" {
        $dir = New-ScratchModels
        Edit-Model $dir '(name="faceHeight" type="float" value=")[^"]*' '${1}0.0355'
        Assert-Passed (Invoke-WatchCheck $dir)
    }

    Test-Case "a model in centimetres fails and names its size" {
        $dir = New-ScratchModels
        Edit-Model $dir '(name="sizeY" type="float" value=")[^"]*' '${1}8.3'
        Assert-Rejected (Invoke-WatchCheck $dir) @("sizeY")
    }

    Test-Case "a model without its measured size fails" {
        $dir = New-ScratchModels
        Edit-Model $dir '\s*<UserAttributes>[\s\S]*</UserAttributes>' ''
        Assert-Rejected (Invoke-WatchCheck $dir) @("faceWidth", "sizeX")
    }

    Test-Case "a text line off the face fails and names it" {
        $dir = New-ScratchModels
        Edit-Model $dir '(<TransformGroup name="textLine1" translation=")[^"]*' '${1}0 0.03 0.0418'
        Assert-Rejected (Invoke-WatchCheck $dir) @("textLine1", "face")
    }

    Test-Case "a text line sunk below the face surface fails and names it" {
        $dir = New-ScratchModels
        Edit-Model $dir '(<TransformGroup name="textLine2" translation=")[^"]*' '${1}0 0 0.03'
        Assert-Rejected (Invoke-WatchCheck $dir) @("textLine2", "surface")
    }

    Test-Case "text lines out of order top to bottom fail" {
        $dir = New-ScratchModels
        Edit-Model $dir '(<TransformGroup name="textLine1" translation=")[^"]*' '${1}0 -0.01 0.0418'
        Edit-Model $dir '(<TransformGroup name="textLine3" translation=")[^"]*' '${1}0 0.01 0.0418'
        Assert-Rejected (Invoke-WatchCheck $dir) @("textLine1", "textLine2", "above")
    }

    Test-Case "a turned text line fails and names it" {
        $dir = New-ScratchModels
        Edit-Model $dir '(<TransformGroup name="textLine3")' '$1 rotation="-90 0 0"'
        Assert-Rejected (Invoke-WatchCheck $dir) @("textLine3", "rotation")
    }

    Test-Case "a moved or turned watch root fails" {
        $dir = New-ScratchModels
        Edit-Model $dir '(<TransformGroup name="wristWatch")' '$1 translation="0 0.04 0" rotation="0 180 0"'
        Assert-Rejected (Invoke-WatchCheck $dir) @("wristWatch", "translation", "rotation")
    }
    $rebuildCase = "rebuilding the model with Blender passes the check and gives the shipped .i3d byte for byte, line endings aside"
    $blender = Find-Blender
    if ($null -eq $blender) {
        if (-not $Filter -or $rebuildCase -like $Filter) {
            Write-Host "SKIP  $rebuildCase -- Blender was not found (put blender on the PATH or set BLENDER to its path)"
        }
    } else {
        Test-Case $rebuildCase {
            $out = Join-Path $scratch "rebuilt"
            $log = Join-Path $scratch "blender.log"
            $process = Start-Process -FilePath $blender -Wait -PassThru -NoNewWindow -RedirectStandardOutput $log `
                -RedirectStandardError (Join-Path $scratch "blender-errors.log") `
                -ArgumentList @("-b", "--python", "`"$(Join-Path $PSScriptRoot "build_wrist_watch.py")`"", "--", "`"$out`"")
            if ($process.ExitCode -ne 0 -or -not (Test-Path (Join-Path $out "WristWatch.i3d"))) {
                throw "Blender did not build the model (exit $($process.ExitCode)): $(Get-Content $log -Raw) $(Get-Content (Join-Path $scratch 'blender-errors.log') -Raw)"
            }
            Assert-Passed (Invoke-WatchCheck $out)
            $latin1 = [Text.Encoding]::GetEncoding("iso-8859-1")
            $rebuilt = $latin1.GetString([IO.File]::ReadAllBytes((Join-Path $out "WristWatch.i3d"))).Replace("`r`n", "`n")
            $shipped = $latin1.GetString([IO.File]::ReadAllBytes((Join-Path $shippedModels "WristWatch.i3d"))).Replace("`r`n", "`n")
            if ($rebuilt -cne $shipped) {
                throw "the rebuilt WristWatch.i3d differs from the shipped one ($($rebuilt.Length) and $($shipped.Length) bytes): rebuild and copy both files, or fix the script"
            }
        }
    }
} finally {
    Remove-Item $scratch -Recurse -Force -ErrorAction SilentlyContinue
}

Complete-TestSuite "Wrist Watch model check tests"
