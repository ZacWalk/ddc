# Compiles, links and runs every C program under tests/exec with ddc.
#
# A test passes when the produced executable exits with status 0. When a file
# NAME.expected sits next to NAME.c its contents must match the program's
# standard output exactly.
#
# Every program is additionally compiled at -O0 and at -O2 and the two runs are
# compared. Differential testing like this is the most effective way to catch an
# optimiser that changes observable behaviour.

param(
    [Parameter(Mandatory = $true)][string] $Ddc,
    [string] $SourceDir = (Split-Path -Parent $PSScriptRoot),
    [string] $WorkDir = (Join-Path ([System.IO.Path]::GetTempPath()) 'ddc-exec'),
    [int] $TimeoutSeconds = 20
)

$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null

function Invoke-Program {
    param([string] $Path, [int] $Timeout)

    $info = New-Object System.Diagnostics.ProcessStartInfo
    $info.FileName = $Path
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $process = [System.Diagnostics.Process]::Start($info)
    $stdout = $process.StandardOutput.ReadToEndAsync()
    $stderr = $process.StandardError.ReadToEndAsync()
    if (-not $process.WaitForExit($Timeout * 1000)) {
        $process.Kill()
        $process.WaitForExit()
        return @{ TimedOut = $true; ExitCode = -1; Output = ''; Error = '' }
    }
    return @{
        TimedOut = $false
        ExitCode = $process.ExitCode
        Output   = ($stdout.Result -replace "`r`n", "`n")
        Error    = $stderr.Result
    }
}

$passed = 0
$failed = 0
$failures = New-Object System.Collections.Generic.List[string]

foreach ($source in Get-ChildItem -Path (Join-Path $SourceDir 'tests/exec/*.c') | Sort-Object Name) {
    $name = $source.BaseName
    $results = @{}
    $broken = $false

    foreach ($level in @('-O0', '-O2')) {
        $executable = Join-Path $WorkDir "$name$level.exe"
        if (Test-Path $executable) { Remove-Item $executable -Force }

        $compileOutput = & $Ddc $level $source.FullName -o $executable 2>&1
        if ($LASTEXITCODE -ne 0) {
            $failed++
            $failures.Add("${name} ${level}: compilation failed with $LASTEXITCODE`n$($compileOutput -join "`n")")
            $broken = $true
            break
        }

        $run = Invoke-Program -Path $executable -Timeout $TimeoutSeconds
        if ($run.TimedOut) {
            $failed++
            $failures.Add("${name} ${level}: timed out after $TimeoutSeconds seconds")
            $broken = $true
            break
        }
        if ($run.ExitCode -ne 0) {
            $failed++
            $failures.Add("${name} ${level}: exited with $($run.ExitCode)`n$($run.Output)$($run.Error)")
            $broken = $true
            break
        }
        $results[$level] = $run
    }
    if ($broken) { continue }

    if ($results['-O0'].Output -ne $results['-O2'].Output) {
        $failed++
        $failures.Add("${name}: -O0 and -O2 disagree`n--- -O0 ---`n$($results['-O0'].Output)`n--- -O2 ---`n$($results['-O2'].Output)")
        continue
    }

    $expectedFile = Join-Path $SourceDir "tests/exec/$name.expected"
    if (Test-Path $expectedFile) {
        $expected = (Get-Content -Raw $expectedFile) -replace "`r`n", "`n"
        if ($results['-O2'].Output -ne $expected) {
            $failed++
            $failures.Add("${name}: output mismatch`n--- expected ---`n$expected`n--- actual ---`n$($results['-O2'].Output)")
            continue
        }
    }

    $passed++
    Write-Host "pass $name"
}

Write-Host "$passed passed, $failed failed"
foreach ($failure in $failures) { Write-Host "FAIL $failure" }
if ($failed -gt 0) { exit 1 }
exit 0
