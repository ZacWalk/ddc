param(
    [Parameter(Mandatory = $true)][string] $Generator,
    [Parameter(Mandatory = $true)][string] $WorkDir,
    [Parameter(Mandatory = $true)][string] $Harness,
    [Parameter(Mandatory = $true)][string] $Assembler,
    [Parameter(Mandatory = $true)][string] $Linker,
    [Parameter(Mandatory = $true)][string] $LibraryPaths
)

$ErrorActionPreference = 'Stop'
New-Item -ItemType Directory -Force -Path $WorkDir | Out-Null
$linkArgs = @('/nologo', '/subsystem:console', '/defaultlib:libcmt', '/defaultlib:libucrt',
              '/defaultlib:libvcruntime', '/defaultlib:kernel32', '/defaultlib:legacy_stdio_definitions')
foreach ($path in $LibraryPaths.Split(';')) {
    if ($path) { $linkArgs += "/LIBPATH:$path" }
}

function Run-Harness {
    param([string] $Executable)
    $info = New-Object System.Diagnostics.ProcessStartInfo
    $info.FileName = $Executable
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
            throw "Synthetic IR harness timed out: $Executable"
        }
        $result = @{
            Output = ($stdout.Result -replace "`r`n", "`n")
            Error = ($stderr.Result -replace "`r`n", "`n")
        }
        if ($process.ExitCode -ne 0) {
            throw "$Executable exited with $($process.ExitCode)`n$($result.Output)$($result.Error)"
        }
        Write-Host $result.Output -NoNewline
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

function Assert-PressureSpills {
    param([string] $Assembly)
    $text = Get-Content -Raw -LiteralPath $Assembly
    foreach ($tag in @('i8', 'i16', 'i32', 'i64', 'f32', 'f64')) {
        $size = switch ($tag) { 'i8' { 'BYTE' } 'i16' { 'WORD' } { $_ -in 'i32', 'f32' } { 'DWORD' } default { 'QWORD' } }
        $register = switch ($tag) { 'i8' { 'r10b' } 'i16' { 'r10w' } 'i32' { 'r10d' } 'i64' { 'r10' } default { 'xmm4' } }
        $reg11 = switch ($tag) { 'i8' { 'r11b' } 'i16' { 'r11w' } 'i32' { 'r11d' } 'i64' { 'r11' } default { 'xmm5' } }
        $wreg10 = if ($tag -eq 'i64') { 'r10' } else { 'r10d' }
        $wreg11 = if ($tag -eq 'i64') { 'r11' } else { 'r11d' }
        $move = switch ($tag) { 'f32' { 'movss' } 'f64' { 'movsd' } default { 'mov' } }
        $body = [regex]::Match($text, "(?ms)^ir_pressure_$tag PROC\r?\n(?<body>.*?)^ir_pressure_$tag ENDP")
        # Check the shared emitter's complete select sequence, not merely that
        # this large function has some unrelated spills elsewhere.
        if ($tag -in 'f32', 'f64') {
            $pattern = '(?m)^[ \t]*mov r10, QWORD PTR \[rbp-\d+\]\r?\n' +
                       '[ \t]*test r10, r10\r?\n[ \t]*je (?<false>__ddc_local\d+)\r?\n' +
                       "[ \t]*$move $register, $size PTR \[rbp-\d+\]\r?\n" +
                       '[ \t]*jmp (?<end>__ddc_local\d+)\r?\n\k<false>:\r?\n' +
                       "[ \t]*$move $register, $size PTR \[rbp-\d+\]\r?\n" +
                       '\k<end>:\r?\n' +
                       "[ \t]*$move $size PTR \[rbp-\d+\], $register\r?\n"
        } else {
            $pattern = '(?m)^[ \t]*mov r10, QWORD PTR \[rbp-\d+\]\r?\n' +
                       '[ \t]*test r10, r10\r?\n' +
                       "[ \t]*mov $reg11, $size PTR \[rbp-\d+\]\r?\n" +
                       "[ \t]*mov $register, $size PTR \[rbp-\d+\]\r?\n" +
                       "[ \t]*cmovne $wreg10, $wreg11\r?\n" +
                       "[ \t]*mov $size PTR \[rbp-\d+\], $register\r?\n"
        }
        if (-not $body.Success -or -not [regex]::IsMatch($body.Groups['body'].Value, $pattern)) {
            throw "ir_pressure_$tag no longer exercises spilled condition/true/false/result: $Assembly"
        }
    }
}

$runs = @{}
foreach ($level in @('-O0', '-O2')) {
    foreach ($backend in @('masm', 'direct')) {
        $key = "$backend$level"
        $object = Join-Path $WorkDir "synthetic-$key.obj"
        $executable = Join-Path $WorkDir "synthetic-$key.exe"
        $artifact = if ($backend -eq 'masm') { Join-Path $WorkDir "synthetic-$key.asm" } else { $object }
        & $Generator $level $backend $artifact
        if ($LASTEXITCODE -ne 0) { throw "$key IR fixture generation failed" }
        if ($backend -eq 'masm') {
            Assert-PressureSpills $artifact
            & $Assembler /nologo /c "/Fo$object" $artifact
            if ($LASTEXITCODE -ne 0) { throw "$key IR fixture assembly failed" }
        } else {
            $repeat = Join-Path $WorkDir "synthetic-$key-repeat.obj"
            & $Generator $level $backend $repeat
            if ($LASTEXITCODE -ne 0) { throw "$key repeated IR fixture generation failed" }
            if ((Get-FileHash $object).Hash -ne (Get-FileHash $repeat).Hash) {
                throw "$key synthetic COFF emission is not deterministic"
            }
        }
        & $Linker @linkArgs "/out:$executable" $Harness $object
        if ($LASTEXITCODE -ne 0) { throw "$key IR harness link failed" }
        $runs[$key] = Run-Harness $executable
    }
    Assert-Parity $runs["masm$level"] $runs["direct$level"] "Synthetic IR $level backend parity"
    Write-Host "pass synthetic IR $level (scalar SELECT, spills/liveness, bit-exact BITCAST, nonexecuted UNREACHABLE)"
}
foreach ($backend in @('masm', 'direct')) {
    Assert-Parity $runs["$backend-O0"] $runs["$backend-O2"] "Synthetic IR $backend optimization parity"
}
