# Compares ddc against the system C compiler on the programs in bench/.
#
# Every benchmark is built with ddc, with cl and, given -Baseline, with a
# second ddc. The executables run in turn, rotating which goes first, so
# run-order effects even out, and each one's median wall clock time is
# reported. The programs print a checksum, and every run's output must match
# the first, so a compiler that produced wrong code is caught on any run.
# The defaults follow docs/performance.md#methodology.

param(
    [Parameter(Mandatory = $true)][string] $Ddc,
    [string] $Baseline,
    [string] $SourceDir = (Split-Path -Parent $PSScriptRoot),
    [string] $WorkDir = (Join-Path ([System.IO.Path]::GetTempPath()) 'ddc-bench'),
    [string] $DdcFlags = '-O2',
    [string] $ReferenceFlags = '/O2',
    [string[]] $Name,
    [int] $Runs = 15
)

$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null
$WorkDir = (Resolve-Path $WorkDir).Path

function Find-Cl {
    # cl.exe needs the MSVC environment for library paths, so it is invoked
    # through a small batch wrapper that sources vcvars64.bat first.
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    if (-not (Test-Path $vswhere)) { return $null }
    $root = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $root) { return $null }
    $vcvars = Join-Path $root 'VC\Auxiliary\Build\vcvars64.bat'
    if (-not (Test-Path $vcvars)) { return $null }
    $wrapper = Join-Path $WorkDir 'cl-wrapper.bat'
    Set-Content -Path $wrapper -Encoding ascii -Value @(
        '@echo off',
        "call `"$vcvars`" >nul",
        'cl %*'
    )
    return $wrapper
}

function Build-WithDdc {
    param([string] $Compiler, [string] $Source, [string] $Output)
    $arguments = @()
    foreach ($flag in $DdcFlags.Split(' ')) { if ($flag) { $arguments += $flag } }
    $arguments += @($Source, '-o', $Output)
    $log = & $Compiler $arguments 2>&1
    if ($LASTEXITCODE -ne 0) {
        Write-Host "FAIL: $Compiler could not compile $Source"
        Write-Host ($log -join "`n")
        return $false
    }
    return $true
}

function Build-WithCl {
    param([string] $Source, [string] $Output, [string] $Stem)
    Push-Location $WorkDir
    $arguments = @('/nologo')
    foreach ($flag in $ReferenceFlags.Split(' ')) { if ($flag) { $arguments += $flag } }
    $arguments += @($Source, ('/Fe:' + $Output), ('/Fo:' + (Join-Path $WorkDir "$Stem.cl.obj")))
    & $script:cl $arguments | Out-Null
    $status = $LASTEXITCODE
    Pop-Location
    return $status -eq 0
}

function Invoke-Once {
    param([string] $Path)
    $info = New-Object System.Diagnostics.ProcessStartInfo
    $info.FileName = $Path
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $watch = [System.Diagnostics.Stopwatch]::StartNew()
    $process = [System.Diagnostics.Process]::Start($info)
    $stdout = $process.StandardOutput.ReadToEndAsync()
    $process.WaitForExit()
    $watch.Stop()
    return @{ ExitCode = $process.ExitCode; Milliseconds = $watch.Elapsed.TotalMilliseconds; Output = $stdout.Result.Trim() }
}

function Get-Median {
    param([double[]] $Values)
    $sorted = $Values | Sort-Object
    $middle = [int][math]::Floor($sorted.Count / 2)
    if ($sorted.Count % 2 -eq 1) { return $sorted[$middle] }
    return ($sorted[$middle - 1] + $sorted[$middle]) / 2
}

$script:cl = Find-Cl
if (-not $script:cl) { Write-Host 'note: cl.exe was not found, so ddc is not compared with it' }

$rows = @()
foreach ($source in Get-ChildItem -Path (Join-Path $SourceDir 'bench/*.c') | Sort-Object Name) {
    $stem = $source.BaseName
    if ($Name -and $Name -notcontains $stem) { continue }

    # Each entry is one executable under test; the first is the ddc being measured.
    $entries = @()
    $ddcExe = Join-Path $WorkDir "$stem.ddc.exe"
    if (-not (Build-WithDdc -Compiler $Ddc -Source $source.FullName -Output $ddcExe)) { continue }
    $entries += [pscustomobject]@{ Key = 'ddc'; Path = $ddcExe; Times = [System.Collections.Generic.List[double]]::new() }
    if ($script:cl) {
        $clExe = Join-Path $WorkDir "$stem.cl.exe"
        if (Build-WithCl -Source $source.FullName -Output $clExe -Stem $stem) {
            $entries += [pscustomobject]@{ Key = 'cl'; Path = $clExe; Times = [System.Collections.Generic.List[double]]::new() }
        } else {
            Write-Host "note: cl could not compile $stem"
        }
    }
    if ($Baseline) {
        $baseExe = Join-Path $WorkDir "$stem.base.exe"
        if (Build-WithDdc -Compiler $Baseline -Source $source.FullName -Output $baseExe) {
            $entries += [pscustomobject]@{ Key = 'base'; Path = $baseExe; Times = [System.Collections.Generic.List[double]]::new() }
        }
    }

    $expected = $null
    $status = 'ok'
    for ($run = 0; $run -lt $Runs -and $status -eq 'ok'; $run++) {
        for ($turn = 0; $turn -lt $entries.Count; $turn++) {
            $entry = $entries[($run + $turn) % $entries.Count]
            $result = Invoke-Once -Path $entry.Path
            if ($result.ExitCode -ne 0) { $status = "$($entry.Key) EXITED $($result.ExitCode)"; break }
            if ($null -eq $expected) { $expected = $result.Output }
            elseif ($result.Output -ne $expected) { $status = "$($entry.Key) OUTPUT MISMATCH"; break }
            $entry.Times.Add($result.Milliseconds)
        }
    }

    $medians = @{}
    foreach ($entry in $entries) {
        if ($entry.Times.Count -gt 0) { $medians[$entry.Key] = Get-Median -Values $entry.Times.ToArray() }
    }
    $row = [ordered]@{ Benchmark = $stem; ddc_ms = [math]::Round($medians['ddc'], 1) }
    if ($medians.ContainsKey('cl')) {
        $row['cl_ms'] = [math]::Round($medians['cl'], 1)
        $row['vs_cl'] = [math]::Round($medians['ddc'] / $medians['cl'], 2)
    }
    if ($medians.ContainsKey('base')) {
        $row['base_ms'] = [math]::Round($medians['base'], 1)
        $row['vs_base'] = [math]::Round($medians['ddc'] / $medians['base'], 2)
    }
    $row['Status'] = $status
    $rows += [pscustomobject]$row
    Write-Host "$stem -> $expected"
}

$rows | Format-Table -AutoSize
Write-Host "Medians of $Runs runs. vs_cl is ddc's time divided by cl's, vs_base by the baseline ddc's; below 1.0 means ddc is faster."
