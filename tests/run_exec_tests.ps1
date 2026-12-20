# Compiles, links and runs every C program under tests/exec and the README example.
#
# A test passes when the produced executable exits with status 0. When a file
# NAME.expected sits next to NAME.c its contents must match the program's
# standard output exactly.
#
# Every program is compiled at -O0, -O2 and -O3 and the runs are
# compared. Differential testing like this is the most effective way to catch an
# optimiser that changes observable behaviour.
# -DirectCoff also runs MASM at each level and compares both output streams.

param(
    [Parameter(Mandatory = $true)][string] $Ddc,
    [string] $SourceDir = (Split-Path -Parent $PSScriptRoot),
    [string] $WorkDir = (Join-Path ([System.IO.Path]::GetTempPath()) 'ddc-exec'),
    [int] $TimeoutSeconds = 20,
    [switch] $DirectCoff,
    [string] $Programs = ''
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
        Error    = ($stderr.Result -replace "`r`n", "`n")
    }
}

$passed = 0
$failed = 0
$failures = New-Object System.Collections.Generic.List[string]
$sources = @(Get-ChildItem -Path (Join-Path $SourceDir 'tests\exec\*.c') | Sort-Object Name)
$sources += Get-Item -LiteralPath (Join-Path $SourceDir 'examples\hello.c')
$backends = @('masm')
if ($DirectCoff) { $backends += 'direct' }
if ($Programs) {
    $names = $Programs.Split(',')
    foreach ($name in $names) {
        if ($name -notin $sources.BaseName) { throw "Unknown execution test: $name" }
    }
    $sources = @($sources | Where-Object { $_.BaseName -in $names })
}

foreach ($source in $sources) {
    $name = $source.BaseName
    $results = @{}
    $broken = $false
    $expectedFile = Join-Path $source.DirectoryName "$name.expected"
    $hasExpected = Test-Path $expectedFile
    $expected = if ($hasExpected) { (Get-Content -Raw $expectedFile) -replace "`r`n", "`n" } else { '' }

    # An optional NAME.flags file supplies extra compiler arguments, one per
    # line, for programs that need a non-default dialect such as -fdefer.
    $flagsFile = Join-Path $source.DirectoryName "$name.flags"
    $extraArgs = @()
    if (Test-Path $flagsFile) {
        $extraArgs = @(Get-Content $flagsFile | ForEach-Object { $_.Trim() } | Where-Object { $_ -ne '' })
    }

    foreach ($level in @('-O0', '-O2', '-O3')) {
        foreach ($backend in $backends) {
            $key = "$backend$level"
            $executable = Join-Path $WorkDir "$name-$key.exe"
            if (Test-Path $executable) { Remove-Item $executable -Force }
            $compilerArgs = @()
            if ($backend -eq 'direct') { $compilerArgs += '--direct-coff' }
            $compilerArgs += $extraArgs

            $compileOutput = & $Ddc @compilerArgs $level $source.FullName -o $executable 2>&1
            if ($LASTEXITCODE -ne 0) {
                $failures.Add("${name} ${key}: compilation failed with $LASTEXITCODE`n$($compileOutput -join "`n")")
                $broken = $true
                break
            }

            $run = Invoke-Program -Path $executable -Timeout $TimeoutSeconds
            if ($run.TimedOut) {
                $failures.Add("${name} ${key}: timed out after $TimeoutSeconds seconds")
                $broken = $true
                break
            }
            if ($run.ExitCode -ne 0) {
                $failures.Add("${name} ${key}: exited with $($run.ExitCode)`n$($run.Output)$($run.Error)")
                $broken = $true
                break
            }
            if ($hasExpected -and $run.Output -ne $expected) {
                $failures.Add("${name} ${key}: output mismatch`n--- expected ---`n$expected`n--- actual ---`n$($run.Output)")
                $broken = $true
                break
            }
            $results[$key] = $run
        }
        if ($broken) { break }

        if ($DirectCoff -and
            ($results["masm$level"].Output -ne $results["direct$level"].Output -or
             $results["masm$level"].Error -ne $results["direct$level"].Error)) {
            $failures.Add("${name} ${level}: MASM and direct COFF disagree`n--- MASM stdout ---`n$($results["masm$level"].Output)`n--- direct stdout ---`n$($results["direct$level"].Output)`n--- MASM stderr ---`n$($results["masm$level"].Error)`n--- direct stderr ---`n$($results["direct$level"].Error)")
            $broken = $true
            break
        }
    }
    if ($broken) { $failed++; continue }

    foreach ($backend in $backends) {
        $unoptimized = $results["$backend-O0"]
        foreach ($level in @('-O2', '-O3')) {
            $optimized = $results["$backend$level"]
            if ($unoptimized.Output -ne $optimized.Output -or $unoptimized.Error -ne $optimized.Error) {
                $failures.Add("${name} ${backend}: -O0 and $level disagree`n--- -O0 stdout ---`n$($unoptimized.Output)`n--- $level stdout ---`n$($optimized.Output)`n--- -O0 stderr ---`n$($unoptimized.Error)`n--- $level stderr ---`n$($optimized.Error)")
                $broken = $true
                break
            }
        }
        if ($broken) { break }
    }
    if ($broken) { $failed++; continue }

    $passed++
    Write-Host "pass $name"
}

Write-Host "$passed passed, $failed failed"
foreach ($failure in $failures) { Write-Host "FAIL $failure" }
if ($failed -gt 0) { exit 1 }
exit 0
