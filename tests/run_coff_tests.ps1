param(
    [Parameter(Mandatory = $true)][string] $Ddc,
    [Parameter(Mandatory = $true)][string] $SourceDir,
    [Parameter(Mandatory = $true)][string] $WorkDir,
    [Parameter(Mandatory = $true)][string] $Harness,
    [Parameter(Mandatory = $true)][string] $Linker,
    [Parameter(Mandatory = $true)][string] $LibraryPaths
)

$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null
$sources = Join-Path $SourceDir 'tests\coff'
$linkArgs = @('/nologo', '/subsystem:console', '/defaultlib:libcmt', '/defaultlib:libucrt',
              '/defaultlib:libvcruntime', '/defaultlib:kernel32', '/defaultlib:legacy_stdio_definitions')
foreach ($path in $LibraryPaths.Split(';')) {
    if ($path) { $linkArgs += "/LIBPATH:$path" }
}

function Run-Checked {
    param([string] $Executable, [string] $Arguments = '')
    $info = New-Object System.Diagnostics.ProcessStartInfo
    $info.FileName = $Executable
    $info.Arguments = $Arguments
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $process = [System.Diagnostics.Process]::Start($info)
    $stdout = $process.StandardOutput.ReadToEndAsync()
    $stderr = $process.StandardError.ReadToEndAsync()
    try {
        if (-not $process.WaitForExit(20000)) {
            Stop-Process -Id $process.Id -Force
            $process.WaitForExit()
            throw "Timed out: $Executable"
        }
        $result = @{
            Output = ($stdout.Result -replace "`r`n", "`n")
            Error = ($stderr.Result -replace "`r`n", "`n")
        }
        if ($process.ExitCode -ne 0) {
            throw "$Executable exited with $($process.ExitCode)`n$($result.Output)$($result.Error)"
        }
        if ($result.Output) { Write-Host $result.Output -NoNewline }
        return $result
    } finally {
        $process.Dispose()
    }
}

function Assert-Parity {
    param($Left, $Right, [string] $Context)
    if ($Left.Output -ne $Right.Output -or $Left.Error -ne $Right.Error) {
        throw "${Context}: stdout/stderr disagree`n--- left stdout ---`n$($Left.Output)`n--- right stdout ---`n$($Right.Output)`n--- left stderr ---`n$($Left.Error)`n--- right stderr ---`n$($Right.Error)"
    }
}

$runs = @{}
foreach ($level in @('-O0', '-O2')) {
    foreach ($backend in @('masm', 'direct')) {
        $compilerArgs = @()
        $aliases = @()
        if ($backend -eq 'direct') {
            $compilerArgs += '--direct-coff'
        } else {
            # Keep the same MSVC harness: MASM escapes these fixture identifiers.
            foreach ($symbol in @('add', 'name', 'record', 'size')) {
                $aliases += "/alternatename:${symbol}=__ddc_k_$symbol"
            }
        }
        $executable = Join-Path $WorkDir "native-$backend$level.exe"
        $objects = @()
        foreach ($fixture in @('leaf', 'flow', 'integer', 'floating', 'memory')) {
            $object = Join-Path $WorkDir "$fixture-$backend$level.obj"
            $output = & $Ddc @compilerArgs $level -c -v (Join-Path $sources "$fixture.c") -o $object 2>&1
            if ($LASTEXITCODE -ne 0) { throw "$backend $fixture $level compilation failed:`n$($output -join "`n")" }
            if ($backend -eq 'direct') {
                if (($output -join "`n") -match 'ml64|assembler') { throw 'Direct compilation invoked an assembler' }
                $repeat = Join-Path $WorkDir "$fixture-$backend-repeat$level.obj"
                & $Ddc @compilerArgs $level -c (Join-Path $sources "$fixture.c") -o $repeat
                if ($LASTEXITCODE -ne 0) { throw 'Repeated object compilation failed' }
                if ((Get-FileHash $object).Hash -ne (Get-FileHash $repeat).Hash) {
                    throw "COFF emission is not deterministic: $fixture $level"
                }
            }
            $objects += $object
        }
        & $Linker @linkArgs @aliases "/out:$executable" $Harness @objects
        if ($LASTEXITCODE -ne 0) { throw "$backend $level native harness link failed" }
        $harnessArguments = if ($backend -eq 'masm') { '--skip-unwind' } else { '' }
        $runs["native-$backend$level"] = Run-Checked $executable $harnessArguments

        $standalone = Join-Path $WorkDir "main-$backend$level.exe"
        & $Ddc @compilerArgs $level (Join-Path $sources 'main.c') -o $standalone
        if ($LASTEXITCODE -ne 0) { throw "$backend $level executable pipeline failed" }
        $runs["main-$backend$level"] = Run-Checked $standalone
    }
    foreach ($kind in @('native', 'main')) {
        Assert-Parity $runs["$kind-masm$level"] $runs["$kind-direct$level"] "$kind $level backend parity"
    }
    Write-Host "pass COFF/MASM $level parity (native ABI, relocations, direct-only unwind, deterministic direct objects, executable)"
}
foreach ($backend in @('masm', 'direct')) {
    foreach ($kind in @('native', 'main')) {
        Assert-Parity $runs["$kind-$backend-O0"] $runs["$kind-$backend-O2"] "$kind $backend optimization parity"
    }
}

$rejected = Join-Path $WorkDir 'rejected.obj'
Set-Content -LiteralPath $rejected -Value 'keep existing output' -Encoding ascii
$hash = (Get-FileHash $rejected).Hash
$output = & $Ddc --direct-coff -c (Join-Path $sources 'unsupported.c') -o $rejected 2>&1
if ($LASTEXITCODE -eq 0 -or ($output -join "`n") -notmatch "direct COFF:.*unsupported signature") {
    throw "Missing explicit unsupported-instruction failure:`n$($output -join "`n")"
}
# The failure names the function where it is defined, not the start of the file.
if (($output -join "`n") -notmatch 'unsupported\.c\(1,5\): error: direct COFF') {
    throw "Unsupported signature is not located at its function:`n$($output -join "`n")"
}
if ((Get-FileHash $rejected).Hash -ne $hash) { throw 'Failed compilation overwrote existing output' }
$output = & $Ddc --direct-coff -S (Join-Path $sources 'main.c') -o $rejected 2>&1
if ($LASTEXITCODE -eq 0 -or ($output -join "`n") -notmatch 'cannot be combined') {
    throw 'Missing incompatible-option failure'
}
if ((Get-FileHash $rejected).Hash -ne $hash) { throw 'Rejected option overwrote existing output' }
Write-Host 'pass direct COFF diagnostics and output preservation'
