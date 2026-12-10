param(
    [string]$ModelsDirectory = "mods/FS25_VRCompanion/models",
    [double]$FaceWidth = 0.040,
    [double]$FaceHeight = 0.034,
    [double]$Tolerance = 0.002,
    [double]$MaxSize = 0.12,
    [double]$LineHeight = 0.006,
    [double]$MaxLift = 0.001,
    [switch]$Quiet
)

$ErrorActionPreference = "Stop"

$failures = New-Object System.Collections.Generic.List[string]
function Check([bool]$ok, [string]$message) { if (-not $ok) { $failures.Add($message) } }

$path = Join-Path $ModelsDirectory "WristWatch.i3d"
if (-not (Test-Path $path)) { throw "model not found: $path" }
[xml]$doc = [IO.File]::ReadAllText($path, [Text.Encoding]::GetEncoding("iso-8859-1"))

function Numbers([string]$text, [string]$fallback) {
    if ([string]::IsNullOrEmpty($text)) { $text = $fallback }
    return , @($text.Trim() -split "\s+" | ForEach-Object { [double]::Parse($_, [Globalization.CultureInfo]::InvariantCulture) })
}

$nodes = @($doc.SelectNodes("/i3D/Scene//*[self::TransformGroup or self::Shape]"))
foreach ($node in $nodes) {
    $scale = Numbers $node.GetAttribute("scale") "1 1 1"
    Check (@($scale | Where-Object { [Math]::Abs($_ - 1) -gt 1e-6 }).Count -eq 0) "node '$($node.name)' has a scale ($($node.GetAttribute("scale"))): the watch carries its size in its vertices, no node may"
}

foreach ($shape in @($doc.SelectNodes("/i3D/Scene//Shape"))) {
    Check ($shape.GetAttribute("castsShadows") -ne "true") "shape '$($shape.name)' casts shadows: no shape of the watch may"
}

foreach ($material in @($doc.SelectNodes("/i3D/Materials/Material"))) {
    $emissive = Numbers $material.GetAttribute("emissiveColor") "0 0 0 1"
    Check ($emissive[0] -le 0 -and $emissive[1] -le 0 -and $emissive[2] -le 0) "material '$($material.name)' is emissive ($($material.GetAttribute("emissiveColor"))): only the text on the face is lit"
}

$shapesName = $doc.i3D.Shapes.GetAttribute("externalShapesFile")
$shapesPath = Join-Path $ModelsDirectory $shapesName
Check (-not [string]::IsNullOrEmpty($shapesName) -and (Test-Path $shapesPath -PathType Leaf) -and (Get-Item $shapesPath).Length -gt 0) "the shapes file '$shapesName' is missing or empty next to $path (expected WristWatch.i3d.shapes)"

$root = $doc.SelectSingleNode("/i3D/Scene/*[1]")
Check ($null -ne $root -and $root.LocalName -eq "TransformGroup" -and $root.GetAttribute("name") -eq "wristWatch") "the scene's first node must be the TransformGroup 'wristWatch', it is '$($root.name)'"

$children = @{}
if ($null -ne $root) {
    foreach ($child in $root.ChildNodes) {
        if ($child.NodeType -eq "Element") { $children[$child.GetAttribute("name")] = $child }
    }
}
$required = [ordered]@{ case = "Shape"; face = "Shape"; strap = "Shape"; textLine1 = "TransformGroup"; textLine2 = "TransformGroup"; textLine3 = "TransformGroup" }
foreach ($name in $required.Keys) {
    $ok = $children.ContainsKey($name) -and $children[$name].LocalName -eq $required[$name]
    Check $ok "the watch root has no $($required[$name]) '$name' as a direct child"
}

$size = @{}
if ($null -ne $root) {
    $rootId = $root.GetAttribute("nodeId")
    foreach ($attribute in @($doc.SelectNodes("/i3D/UserAttributes/UserAttribute[@nodeId='$rootId']/Attribute"))) {
        $size[$attribute.GetAttribute("name")] = [double]::Parse($attribute.GetAttribute("value"), [Globalization.CultureInfo]::InvariantCulture)
    }
}
foreach ($name in "faceWidth", "faceHeight", "faceSurface", "sizeX", "sizeY", "sizeZ") {
    Check ($size.ContainsKey($name)) "the watch root has no float user attribute '$name': the build script writes the size it measured on the mesh"
}
$expectedFace = @{ faceWidth = $FaceWidth; faceHeight = $FaceHeight }
foreach ($name in $expectedFace.Keys) {
    if (-not $size.ContainsKey($name)) { continue }
    Check ([Math]::Abs($size[$name] - $expectedFace[$name]) -le $Tolerance) ("{0} is {1} m, expected {2} m within {3} m" -f $name, $size[$name], $expectedFace[$name], $Tolerance)
}
foreach ($pair in @(@("sizeX", "faceWidth"), @("sizeY", "faceHeight"), @("sizeZ", "faceSurface"))) {
    if (-not $size.ContainsKey($pair[0])) { continue }
    $least = if ($size.ContainsKey($pair[1])) { $size[$pair[1]] } else { 0 }
    Check ($size[$pair[0]] -ge $least -and $size[$pair[0]] -le $MaxSize) ("{0} is {1} m: the whole watch must be at least its face ({2} m) and at most {3} m" -f $pair[0], $size[$pair[0]], $least, $MaxSize)
}
if ($size.ContainsKey("faceSurface")) {
    Check ($size["faceSurface"] -gt 0 -and $size["faceSurface"] -le $MaxSize) "faceSurface is $($size["faceSurface"]) m: the face must be above the wrist axis"
}

function IsZero([double[]]$values) { return @($values | Where-Object { [Math]::Abs($_) -gt 1e-6 }).Count -eq 0 }

if ($null -ne $root) {
    Check (IsZero (Numbers $root.GetAttribute("translation") "0 0 0")) "the watch root 'wristWatch' has a translation: the root is the model's frame"
    Check (IsZero (Numbers $root.GetAttribute("rotation") "0 0 0")) "the watch root 'wristWatch' has a rotation: the root is the model's frame"
}

$lines = @(@("textLine1", "textLine2", "textLine3") | Where-Object { $children.ContainsKey($_) -and $children[$_].LocalName -eq "TransformGroup" })
$halfWidth = $FaceWidth / 2
$halfHeight = $FaceHeight / 2
if ($size.ContainsKey("faceWidth")) { $halfWidth = $size["faceWidth"] / 2 }
if ($size.ContainsKey("faceHeight")) { $halfHeight = $size["faceHeight"] / 2 }
$positions = @{}
foreach ($name in $lines) {
    $node = $children[$name]
    $t = Numbers $node.GetAttribute("translation") "0 0 0"
    $positions[$name] = $t
    Check (IsZero (Numbers $node.GetAttribute("rotation") "0 0 0")) "text line '$name' has a rotation: its text runs along the watch's +X, up along +Y and faces +Z"
    Check ([Math]::Abs($t[0]) -le $halfWidth -and [Math]::Abs($t[1]) + $LineHeight / 2 -le $halfHeight) ("text line '{0}' at ({1}, {2}) m does not fit a {3} m high line on the face ({4} x {5} m)" -f $name, $t[0], $t[1], $LineHeight, (2 * $halfWidth), (2 * $halfHeight))
    if ($size.ContainsKey("faceSurface")) {
        $lift = $t[2] - $size["faceSurface"]
        Check ($lift -gt 0 -and $lift -le $MaxLift) ("text line '{0}' is {1} m off the face surface (z {2} m): it must sit just above it, by at most {3} m" -f $name, $lift, $size["faceSurface"], $MaxLift)
    }
}
for ($i = 1; $i -lt $lines.Count; $i++) {
    $upper = $lines[$i - 1]; $lower = $lines[$i]
    Check (($positions[$upper][1] - $positions[$lower][1]) -ge $LineHeight) ("text line '{0}' (y {1} m) must be above '{2}' (y {3} m) by at least a line, {4} m" -f $upper, $positions[$upper][1], $lower, $positions[$lower][1], $LineHeight)
}

if (-not $Quiet -and $lines.Count -gt 0) {
    foreach ($name in $lines) { Write-Output ("{0}: ({1}, {2}, {3}) m" -f $name, $positions[$name][0], $positions[$name][1], $positions[$name][2]) }
    foreach ($name in ($size.Keys | Sort-Object)) { Write-Output ("{0}: {1} m" -f $name, $size[$name]) }
}

if ($failures.Count -gt 0) {
    Write-Output "FAILED:"
    $failures | ForEach-Object { Write-Output "  $_" }
    exit 1
}
Write-Output "OK: $path"
