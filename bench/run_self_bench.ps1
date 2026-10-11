# Compares ddc with cl on ddc's own source, in two ways: how long each takes to
# compile it, and how fast the ddc that each one builds then compiles it.
#
# A run is one process, on one thread, that compiles every file to an object.
# The commands run in turn, rotating which goes first, and each one's median
# wall clock time is reported. Every ddc in the second table must write the
# same objects, byte for byte, on every run, so wrong code is caught.
# See docs/performance.md#compiling-ddc.
[CmdletBinding()]
param(
    [Parameter(Mandatory = $true)][string] $Ddc,
    [Parameter(Mandatory = $true)][string] $GeneratedDir,
    [string] $SourceDir = (Split-Path -Parent $PSScriptRoot),
    [string] $WorkDir = (Join-Path ([System.IO.Path]::GetTempPath()) 'ddc-self-bench'),
    [int] $Runs = 15
)

$ErrorActionPreference = 'Stop'
$Ddc = (Resolve-Path $Ddc).Path
$SourceDir = (Resolve-Path $SourceDir).Path
$GeneratedDir = (Resolve-Path $GeneratedDir).Path
New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null
$WorkDir = (Resolve-Path $WorkDir).Path

# The MSVC environment is imported once, so that no run pays for vcvars64.bat.
function Import-Msvc {
    $vswhere = Join-Path ${env:ProgramFiles(x86)} 'Microsoft Visual Studio\Installer\vswhere.exe'
    $root = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    $wrapper = Join-Path $WorkDir 'environment.bat'
    Set-Content -Path $wrapper -Encoding ascii -Value @('@echo off', "call `"$root\VC\Auxiliary\Build\vcvars64.bat`" >nul", 'set')
    foreach ($line in & $wrapper) {
        $name, $value = $line -split '=', 2
        if ($name -and $null -ne $value) { Set-Item -Path "env:$name" -Value $value }
    }
    return (Get-Command cl.exe).Source
}

function Invoke-Timed([string] $Path, [string[]] $Arguments, [string] $Directory) {
    $info = New-Object System.Diagnostics.ProcessStartInfo
    $info.FileName = $Path
    $info.Arguments = ($Arguments | ForEach-Object { if ($_ -match '\s') { "`"$_`"" } else { $_ } }) -join ' '
    $info.WorkingDirectory = $Directory
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $watch = [System.Diagnostics.Stopwatch]::StartNew()
    $process = [System.Diagnostics.Process]::Start($info)
    $stdout = $process.StandardOutput.ReadToEndAsync()
    $stderr = $process.StandardError.ReadToEndAsync()
    $process.WaitForExit()
    $watch.Stop()
    if ($process.ExitCode -ne 0) { throw "$Path $($info.Arguments) failed ($($process.ExitCode)):`n$($stdout.Result)$($stderr.Result)" }
    return $watch.Elapsed.TotalMilliseconds
}

function Get-Median([double[]] $Values) {
    $sorted = @($Values | Sort-Object)
    $middle = [int][math]::Floor($sorted.Count / 2)
    if ($sorted.Count % 2 -eq 1) { return $sorted[$middle] }
    return ($sorted[$middle - 1] + $sorted[$middle]) / 2
}

function Get-ObjectHash([string] $Directory) {
    return (Get-ChildItem $Directory -Filter '*.obj' | Sort-Object Name | ForEach-Object { "$($_.Name) $((Get-FileHash $_.FullName).Hash)" }) -join "`n"
}

# Times each entry's command -Runs times, after one run that is not counted.
function Measure-Entries($Entries, [bool] $SameObjects) {
    $expected = $null
    for ($run = -1; $run -lt $Runs; $run++) {
        for ($turn = 0; $turn -lt $Entries.Count; $turn++) {
            $entry = $Entries[($run + 1 + $turn) % $Entries.Count]
            Get-ChildItem $entry.Directory -Include '*.obj', '*.asm' -Recurse | Remove-Item -Force
            $elapsed = Invoke-Timed $entry.Path $entry.Arguments $entry.Directory
            $count = @(Get-ChildItem $entry.Directory -Filter '*.obj').Count
            if ($count -ne $sources.Count) { throw "$($entry.Name) wrote $count objects, not $($sources.Count)" }
            if ($SameObjects) {
                $hash = Get-ObjectHash $entry.Directory
                if ($null -eq $expected) { $expected = $hash }
                elseif ($hash -ne $expected) { throw "$($entry.Name) wrote different objects" }
            }
            if ($run -ge 0) { $entry.Times.Add($elapsed) }
        }
    }
}

# ddc writes an object beside its source and cl in the working directory, so each
# entry compiles its own copy of the sources, by name, from the folder it is in.
function New-Entry([string] $Name, [string] $Path, [string[]] $Arguments) {
    $directory = Join-Path $WorkDir ($Name -replace '[^\w]+', '_')
    New-Item -ItemType Directory -Force -Path $directory | Out-Null
    Copy-Item $sources $directory
    return [pscustomobject]@{
        Name = $Name; Path = $Path; Arguments = $Arguments; Directory = $directory
        Times = [System.Collections.Generic.List[double]]::new()
    }
}

function Show-Entries($Entries, [string] $Title) {
    $reference = Get-Median $Entries[0].Times.ToArray()
    Write-Host "`n$Title"
    $Entries | ForEach-Object {
        $median = Get-Median $_.Times.ToArray()
        $sorted = @($_.Times | Sort-Object)
        $row = [ordered]@{
            Name = $_.Name; median_ms = [math]::Round($median); min_ms = [math]::Round($sorted[0])
            max_ms = [math]::Round($sorted[-1]); ratio = [math]::Round($median / $reference, 2)
        }
        if ($_.PSObject.Properties['ExeBytes']) { $row['exe_kb'] = [math]::Round($_.ExeBytes / 1KB) }
        [pscustomobject]$row
    } | Format-Table -AutoSize | Out-Host
}

$cl = Import-Msvc
$sources = @(Get-ChildItem (Join-Path $SourceDir 'src') -Filter '*.c' | ForEach-Object { $_.FullName })
$sources += (Join-Path $GeneratedDir 'crt_headers.c')
$names = @($sources | ForEach-Object { Split-Path $_ -Leaf })
$folders = @((Join-Path $SourceDir 'include'), (Join-Path $SourceDir 'src'), $GeneratedDir)
$clInputs = @('/DNDEBUG') + @($folders | ForEach-Object { "/I$_" }) + $names
$ddcInputs = @('-D', 'NDEBUG') + @($folders | ForEach-Object { '-I'; $_ }) + $names
$clFlags = @('/nologo', '/c', '/std:c11', '/MT', '/utf-8')

$compilers = @(
    (New-Entry 'cl /O2' $cl ($clFlags + '/O2' + $clInputs)),
    (New-Entry 'cl /Od' $cl ($clFlags + '/Od' + $clInputs)),
    (New-Entry 'ddc -O2 --direct-coff' $Ddc (@('-c', '-O2', '--direct-coff') + $ddcInputs)),
    (New-Entry 'ddc -O0 --direct-coff' $Ddc (@('-c', '-O0', '--direct-coff') + $ddcInputs)),
    (New-Entry 'ddc -O2' $Ddc (@('-c', '-O2') + $ddcInputs))
)
Measure-Entries $compilers $false
Show-Entries $compilers "Compiling ddc's $($sources.Count) files, with the ddc given"

# The same linker and options link each compiler's objects from its last run.
$self = @()
foreach ($entry in $compilers | Select-Object -First 4) {
    $exe = Join-Path $WorkDir "ddc-$((Split-Path $entry.Directory -Leaf)).exe"
    $objects = @(Get-ChildItem $entry.Directory -Filter '*.obj' | ForEach-Object { $_.FullName })
    $null = Invoke-Timed (Get-Command link.exe).Source (@('/nologo', '/subsystem:console', '/incremental:no', '/opt:ref', '/opt:icf',
            "/out:$exe", 'libcmt.lib', 'libucrt.lib', 'libvcruntime.lib',
            'legacy_stdio_definitions.lib', 'kernel32.lib') + $objects) $WorkDir
    $built = New-Entry "built by $($entry.Name)" $exe (@('-c', '-O2', '--direct-coff') + $ddcInputs)
    $built | Add-Member -NotePropertyName ExeBytes -NotePropertyValue (Get-Item $exe).Length
    $self += $built
}
Measure-Entries $self $true
Show-Entries $self 'The ddc each one built, compiling the same files at -O2 --direct-coff'
Write-Host "Medians of $Runs runs. ratio is the time divided by the first row's; below 1.0 is faster."
