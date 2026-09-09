# Compares ddc against the system C compiler on the programs in bench/.
#
# Every benchmark is built with both compilers, run repeatedly, and the best
# wall clock time of each is reported. The programs print a checksum so a
# mismatch immediately shows that one of the compilers produced wrong code.

param(
    [Parameter(Mandatory = $true)][string] $Ddc,
    [string] $SourceDir = (Split-Path -Parent $PSScriptRoot),
    [string] $WorkDir = (Join-Path ([System.IO.Path]::GetTempPath()) 'ddc-bench'),
    [string] $DdcFlags = '-O2',
    [string] $ReferenceFlags = '/O2',
    [int] $Runs = 3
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

function Measure-Program {
    param([string] $Path, [int] $Runs)

    $best = [double]::MaxValue
    $output = ''
    for ($run = 0; $run -lt $Runs; $run++) {
        $info = New-Object System.Diagnostics.ProcessStartInfo
        $info.FileName = $Path
        $info.UseShellExecute = $false
        $info.RedirectStandardOutput = $true
        $watch = [System.Diagnostics.Stopwatch]::StartNew()
        $process = [System.Diagnostics.Process]::Start($info)
        $stdout = $process.StandardOutput.ReadToEndAsync()
        $process.WaitForExit()
        $watch.Stop()
        $output = $stdout.Result.Trim()
        if ($process.ExitCode -ne 0) { return @{ Failed = $true } }
        if ($watch.Elapsed.TotalMilliseconds -lt $best) { $best = $watch.Elapsed.TotalMilliseconds }
    }
    return @{ Failed = $false; Milliseconds = $best; Output = $output }
}

$cl = Find-Cl
if (-not $cl) { Write-Host 'note: cl.exe was not found, reporting ddc timings only' }

$rows = @()
foreach ($source in Get-ChildItem -Path (Join-Path $SourceDir 'bench/*.c') | Sort-Object Name) {
    $name = $source.BaseName
    $ddcExe = Join-Path $WorkDir "$name.ddc.exe"
    $refExe = Join-Path $WorkDir "$name.cl.exe"

    $arguments = @()
    foreach ($flag in $DdcFlags.Split(' ')) { if ($flag) { $arguments += $flag } }
    $arguments += $source.FullName
    $arguments += '-o'
    $arguments += $ddcExe
    $compile = & $Ddc $arguments 2>&1
    if ($LASTEXITCODE -ne 0) {
        Write-Host "FAIL ${name}: ddc could not compile it"
        Write-Host ($compile -join "`n")
        continue
    }
    $ddcResult = Measure-Program -Path $ddcExe -Runs $Runs
    if ($ddcResult.Failed) { Write-Host "FAIL ${name}: the ddc build exited non-zero"; continue }

    $refResult = $null
    if ($cl) {
        Push-Location $WorkDir
        $refArguments = @('/nologo')
        foreach ($flag in $ReferenceFlags.Split(' ')) { if ($flag) { $refArguments += $flag } }
        $refArguments += $source.FullName
        $refArguments += ('/Fe:' + $refExe)
        $refArguments += ('/Fo:' + (Join-Path $WorkDir "$name.cl.obj"))
        & $cl $refArguments | Out-Null
        $refStatus = $LASTEXITCODE
        Pop-Location
        if ($refStatus -eq 0) { $refResult = Measure-Program -Path $refExe -Runs $Runs }
    }

    $status = 'ok'
    if ($refResult -and -not $refResult.Failed -and $refResult.Output -ne $ddcResult.Output) {
        $status = 'OUTPUT MISMATCH'
    }

    $rows += [pscustomobject]@{
        Benchmark = $name
        ddc_ms    = [math]::Round($ddcResult.Milliseconds, 1)
        cl_ms     = if ($refResult -and -not $refResult.Failed) { [math]::Round($refResult.Milliseconds, 1) } else { $null }
        Ratio     = if ($refResult -and -not $refResult.Failed -and $refResult.Milliseconds -gt 0) {
                        [math]::Round($ddcResult.Milliseconds / $refResult.Milliseconds, 2)
                    } else { $null }
        Status    = $status
    }
    Write-Host "$name -> $($ddcResult.Output)"
}

$rows | Format-Table -AutoSize
Write-Host 'Ratio is ddc time divided by cl time; below 1.0 means ddc is faster.'
