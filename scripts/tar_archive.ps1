function Invoke-NativeCommand([scriptblock]$Command) {
    $previous = $ErrorActionPreference
    $ErrorActionPreference = "Continue"
    try {
        & $Command
    } finally {
        $ErrorActionPreference = $previous
    }
}

function Assert-TarSucceeded([string]$ZipPath) {
    if ($LASTEXITCODE -ne 0 -or -not (Test-Path -LiteralPath $ZipPath)) {
        $exitCode = $LASTEXITCODE
        Remove-Item -LiteralPath $ZipPath -Force -ErrorAction SilentlyContinue
        Write-Error "tar.exe failed to create $ZipPath (exit code $exitCode)."
    }
}
