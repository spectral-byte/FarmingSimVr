function Initialize-TestSuite([string]$Filter = "") {
    $script:TestSuiteFilter = $Filter
    $script:TestSuiteFailures = New-Object System.Collections.Generic.List[string]
    $script:TestSuiteRan = 0
}

function Test-Case([string]$CaseName, [scriptblock]$CaseBody) {
    if ($script:TestSuiteFilter -and $CaseName -notlike $script:TestSuiteFilter) { return }
    $script:TestSuiteRan++
    try {
        & $CaseBody
        Write-Host "PASS  $CaseName"
    } catch {
        $script:TestSuiteFailures.Add($CaseName)
        Write-Host "FAIL  $CaseName -- $($_.Exception.Message)"
    }
}

function Complete-TestSuite([string]$Label = "tests") {
    if ($script:TestSuiteFailures.Count -gt 0) {
        Write-Host "$($script:TestSuiteFailures.Count) of $($script:TestSuiteRan) $Label failed."
        exit 1
    }
    Write-Host "All $($script:TestSuiteRan) $Label passed."
}

function Invoke-ScriptInProcess {
    param(
        [Parameter(Mandatory = $true)]
        [string]$ScriptPath,
        [hashtable]$Parameters = @{},
        [object[]]$Arguments = @(),
        [hashtable]$Environment = @{},
        [string]$WorkingDirectory = ""
    )

    if ($null -eq $Parameters) { $Parameters = @{} }
    if ($null -eq $Arguments) { $Arguments = @() }
    if ($null -eq $Environment) { $Environment = @{} }

    $resolvedScriptPath = (Resolve-Path -LiteralPath $ScriptPath -ErrorAction Stop).ProviderPath
    $workDir = if ($WorkingDirectory) { (Resolve-Path -LiteralPath $WorkingDirectory -ErrorAction Stop).ProviderPath } else { (Get-Location).ProviderPath }

    $savedEnv = New-Object System.Collections.Hashtable([StringComparer]::OrdinalIgnoreCase)
    foreach ($entry in [Environment]::GetEnvironmentVariables().GetEnumerator()) {
        $savedEnv[$entry.Key] = $entry.Value
    }
    $savedCurrentDir = [Environment]::CurrentDirectory
    $savedOutputEncoding = $null
    try { $savedOutputEncoding = [Console]::OutputEncoding } catch {}

    $runspace = $null
    $ps = $null
    try {
        foreach ($key in $Environment.Keys) {
            [Environment]::SetEnvironmentVariable($key, $Environment[$key])
        }

        $iss = [InitialSessionState]::CreateDefault2()
        $runspace = [RunspaceFactory]::CreateRunspace($iss)
        $runspace.Open()
        $runspace.SessionStateProxy.Path.SetLocation($workDir)

        $ps = [PowerShell]::Create()
        $ps.Runspace = $runspace
        $ps.AddScript({
            param([string]$__scriptPath, [hashtable]$__named, [object[]]$__positional)
            $global:LASTEXITCODE = 0
            if ($__named.Count -gt 0 -and $__positional.Count -gt 0) {
                & $__scriptPath @__named @__positional
            } elseif ($__named.Count -gt 0) {
                & $__scriptPath @__named
            } elseif ($__positional.Count -gt 0) {
                & $__scriptPath @__positional
            } else {
                & $__scriptPath
            }
            $__scriptOk = $?
        }).AddArgument($resolvedScriptPath).AddArgument($Parameters).AddArgument($Arguments) | Out-Null

        $outputRecords = $null
        $thrownMessage = $null
        $threw = $false
        try {
            $outputRecords = $ps.Invoke()
        } catch {
            $threw = $true
            $ex = $_.Exception
            while ($ex -is [System.Management.Automation.MethodInvocationException] -and $null -ne $ex.InnerException) {
                $ex = $ex.InnerException
            }
            $thrownMessage = $ex.Message
        }

        if ($threw) {
            $exitCode = 1
        } else {
            $scriptOk = [bool]$runspace.SessionStateProxy.GetVariable("__scriptOk")
            $lastExit = $runspace.SessionStateProxy.GetVariable("LASTEXITCODE")
            if (-not $scriptOk) {
                $exitCode = if ($null -ne $lastExit -and [int]$lastExit -ne 0) { [int]$lastExit } else { 1 }
            } else {
                $exitCode = 0
            }
        }

        $lines = New-Object System.Collections.Generic.List[string]
        foreach ($record in @($outputRecords)) {
            if ($null -ne $record) { $lines.Add("$record") }
        }
        foreach ($record in $ps.Streams.Information) {
            if ($null -ne $record) { $lines.Add("$record") }
        }
        foreach ($record in $ps.Streams.Warning) {
            if ($null -ne $record) { $lines.Add("$record") }
        }
        foreach ($record in $ps.Streams.Error) {
            if ($null -ne $record) { $lines.Add("$record") }
        }
        if ($thrownMessage -and -not ($lines -contains $thrownMessage)) {
            $lines.Add($thrownMessage)
        }

        [pscustomobject]@{
            ExitCode = $exitCode
            Output   = ($lines -join "`n")
        }
    } finally {
        if ($null -ne $ps) { $ps.Dispose() }
        if ($null -ne $runspace) { $runspace.Dispose() }
        $currentEnv = New-Object System.Collections.Hashtable([StringComparer]::OrdinalIgnoreCase)
        foreach ($entry in [Environment]::GetEnvironmentVariables().GetEnumerator()) {
            $currentEnv[$entry.Key] = $entry.Value
        }
        foreach ($key in @($currentEnv.Keys)) {
            if (-not $savedEnv.ContainsKey($key)) {
                [Environment]::SetEnvironmentVariable($key, $null)
            }
        }
        foreach ($key in $savedEnv.Keys) {
            if (-not $currentEnv.ContainsKey($key) -or $currentEnv[$key] -cne $savedEnv[$key]) {
                [Environment]::SetEnvironmentVariable($key, $savedEnv[$key])
            }
        }
        [Environment]::CurrentDirectory = $savedCurrentDir
        if ($null -ne $savedOutputEncoding) {
            try { [Console]::OutputEncoding = $savedOutputEncoding } catch {}
        }
    }
}

Initialize-TestSuite
