param(
    [Parameter(Mandatory = $true)][string] $Ddc,
    [Parameter(Mandatory = $true)][string] $SourceDir,
    [Parameter(Mandatory = $true)][string] $WorkDir,
    [int] $TimeoutSeconds = 30
)

$ErrorActionPreference = 'Stop'
$Ddc = (Resolve-Path -LiteralPath $Ddc).Path
$fixtures = Join-Path $SourceDir 'tests\link'
# A fresh, project-local directory prevents old executables from satisfying a test.
$runRoot = Join-Path $WorkDir ("link cases " + [guid]::NewGuid().ToString('N'))
New-Item -ItemType Directory -Path $runRoot -Force | Out-Null

function Invoke-Captured {
    param([string] $Executable, [string[]] $Arguments = @())
    $info = New-Object System.Diagnostics.ProcessStartInfo
    $info.FileName = $Executable
    $info.WorkingDirectory = $runRoot
    $quoted = foreach ($argument in $Arguments) {
        '"' + [regex]::Replace([regex]::Replace($argument, '(\\*)"', '$1$1\"'), '(\\+)$', '$1$1') + '"'
    }
    $info.Arguments = $quoted -join ' '
    $info.UseShellExecute = $false
    $info.RedirectStandardOutput = $true
    $info.RedirectStandardError = $true
    $process = [System.Diagnostics.Process]::Start($info)
    $stdout = $process.StandardOutput.ReadToEndAsync()
    $stderr = $process.StandardError.ReadToEndAsync()
    try {
        if (-not $process.WaitForExit($TimeoutSeconds * 1000)) {
            Stop-Process -Id $process.Id -Force
            $process.WaitForExit()
            throw "Timed out: $Executable $($info.Arguments)"
        }
        return @{
            ExitCode = $process.ExitCode
            Output = ($stdout.Result -replace "`r`n", "`n")
            Error = ($stderr.Result -replace "`r`n", "`n")
        }
    } finally {
        $process.Dispose()
    }
}

function Invoke-Ddc {
    param([string[]] $Arguments, [int] $Expected = 0, [string] $Match = '')
    $result = Invoke-Captured $Ddc $Arguments
    if ($result.ExitCode -ne $Expected) {
        throw "Expected ddc exit $Expected, got $($result.ExitCode): $($Arguments -join ' ')`n$($result.Output)$($result.Error)"
    }
    if ($Match -and ($result.Output + $result.Error) -notmatch $Match) {
        throw "Missing '$Match': $($Arguments -join ' ')`n$($result.Output)$($result.Error)"
    }
    if ($Expected -eq 0 -and '--direct-coff' -in $Arguments -and
        ($result.Output + $result.Error) -match 'ml64\.exe') {
        throw 'Direct COFF silently invoked MASM'
    }
    return $result
}

function Assert-Run {
    param([string] $Executable)
    if (-not (Test-Path -LiteralPath $Executable -PathType Leaf)) { throw "Missing output: $Executable" }
    $result = Invoke-Captured $Executable
    if ($result.ExitCode -ne 0 -or $result.Output -ne '' -or $result.Error -ne '') {
        throw "Program failed: $Executable ($($result.ExitCode))`n$($result.Output)$($result.Error)"
    }
}

function New-FixtureSet {
    param([string] $Directory)
    $left = Join-Path $Directory 'left dir'
    $right = Join-Path $Directory 'right dir'
    $include = Join-Path $Directory 'include dir'
    New-Item -ItemType Directory -Force -Path $Directory, $left, $right, $include | Out-Null
    $inputs = @((Join-Path $Directory 'main source.c'), (Join-Path $left 'unit.c'), (Join-Path $right 'unit.c'))
    Copy-Item -LiteralPath (Join-Path $fixtures 'main.c') -Destination $inputs[0]
    Copy-Item -LiteralPath (Join-Path $fixtures 'first.c') -Destination $inputs[1]
    Copy-Item -LiteralPath (Join-Path $fixtures 'second.c') -Destination $inputs[2]
    Copy-Item -LiteralPath (Join-Path $fixtures 'include\link_api.h') -Destination $include
    return @{ Inputs = $inputs; Include = $include; Directory = $Directory }
}

function Get-Snapshot {
    param([string] $Directory)
    $snapshot = @{}
    foreach ($file in Get-ChildItem -LiteralPath $Directory -Recurse -File) {
        $snapshot[$file.FullName] = (Get-FileHash -LiteralPath $file.FullName).Hash
    }
    return $snapshot
}

function Assert-Unchanged {
    param($Snapshot)
    foreach ($path in $Snapshot.Keys) {
        if (-not (Test-Path -LiteralPath $path -PathType Leaf) -or
            (Get-FileHash -LiteralPath $path).Hash -ne $Snapshot[$path]) {
            throw "Input or existing output changed: $path"
        }
    }
}

function Assert-NoExtras {
    param([string] $Directory, $Before, [string[]] $Allowed = @())
    Assert-Unchanged $Before
    foreach ($file in Get-ChildItem -LiteralPath $Directory -Recurse -File) {
        if (-not $Before.ContainsKey($file.FullName) -and $file.FullName -notin $Allowed) {
            throw "Unexpected leftover: $($file.FullName)"
        }
    }
}

foreach ($name in @('invalid', 'unresolved', 'warning', 'standard', 'line_error')) {
    Copy-Item -LiteralPath (Join-Path $fixtures "$name.c") -Destination $runRoot
}
$invalid = Join-Path $runRoot 'invalid.c'
$unresolved = Join-Path $runRoot 'unresolved.c'
$warning = Join-Path $runRoot 'warning.c'
$standard = Join-Path $runRoot 'standard.c'
$lineError = Join-Path $runRoot 'line_error.c'
$missing = Join-Path $runRoot 'missing.c'

foreach ($level in @('-O0', '-O2')) {
    foreach ($backend in @('masm', 'direct')) {
        $key = "$backend$level"
        $set = New-FixtureSet (Join-Path $runRoot "$key literal %PATH% & !")
        $flags = @($level, '-v', '-I', $set.Include, '--std=c23')
        if ($backend -eq 'direct') { $flags += '--direct-coff' }
        foreach ($input in $set.Inputs) {
            foreach ($extension in @('.obj', '.ddc.asm')) {
                Set-Content -LiteralPath ([IO.Path]::ChangeExtension($input, $extension)) `
                    -Value 'pre-existing unrelated intermediate: do not overwrite or remove' -Encoding ascii
            }
        }
        $before = Get-Snapshot $set.Directory
        $combined = Join-Path $set.Directory 'combined output.exe'
        Invoke-Ddc ($flags + $set.Inputs + @('-o', $combined)) | Out-Null
        Assert-Run $combined
        Assert-NoExtras $set.Directory $before @($combined)
        $defaultExe = [IO.Path]::ChangeExtension($set.Inputs[0], '.exe')
        Invoke-Ddc ($flags + $set.Inputs) | Out-Null
        Assert-Run $defaultExe

        $objects = @()
        for ($index = 0; $index -lt $set.Inputs.Count; $index++) {
            $extension = if ($index -eq 1) { '.OBJ' } elseif ($index -eq 2) { '.o' } else { '.obj' }
            $object = Join-Path $set.Directory "separate $index$extension"
            Invoke-Ddc ($flags + @('-c', $set.Inputs[$index], '-o', $object)) | Out-Null
            $objects += $object
        }
        $before = Get-Snapshot $set.Directory
        $objectLink = Join-Path $set.Directory 'objects only.exe'
        Invoke-Ddc ($flags + $objects + @('-o', $objectLink)) | Out-Null
        Assert-Run $objectLink
        $mixed = Join-Path $set.Directory 'mixed source and objects.exe'
        Invoke-Ddc ($flags + @($objects[1], $set.Inputs[0], $objects[2], '-o', $mixed)) | Out-Null
        Assert-Run $mixed
        Assert-NoExtras $set.Directory $before @($objectLink, $mixed)
        if ($backend -eq 'direct') {
            $masmObject = Join-Path $set.Directory 'MASM first.obj'
            $masmFlags = @($level, '-I', $set.Include)
            Invoke-Ddc ($masmFlags + @('-c', $set.Inputs[1], '-o', $masmObject)) | Out-Null
            $mixedBackend = Join-Path $set.Directory 'mixed backends.exe'
            Invoke-Ddc ($flags + @($objects[0], $masmObject, $objects[2], '-o', $mixedBackend)) | Out-Null
            Assert-Run $mixedBackend
            $masmMain = Join-Path $set.Directory 'MASM main.obj'
            Invoke-Ddc ($masmFlags + @('-c', $set.Inputs[0], '-o', $masmMain)) | Out-Null
            $mixedImports = Join-Path $set.Directory 'MASM imports direct symbols.exe'
            Invoke-Ddc ($flags + @($masmMain, $objects[1], $objects[2], '-o', $mixedImports)) | Out-Null
            Assert-Run $mixedImports
        }

        $before = Get-Snapshot $set.Directory
        $ir = Invoke-Ddc ($flags + @('--emit-ir') + $set.Inputs)
        foreach ($symbol in @('main', 'first_step', 'second_step')) {
            if ($ir.Output -notmatch $symbol) { throw "IR omitted $symbol in $key" }
        }
        Assert-NoExtras $set.Directory $before

        $separate = New-FixtureSet (Join-Path $runRoot "$key separate outputs")
        $separateFlags = @($level, '-I', $separate.Include)
        if ($backend -eq 'direct') { $separateFlags += '--direct-coff' }
        Invoke-Ddc ($separateFlags + @('-c') + $separate.Inputs) | Out-Null
        $separateObjects = @($separate.Inputs | ForEach-Object { [IO.Path]::ChangeExtension($_, '.obj') })
        $separateExe = Join-Path $separate.Directory 'separately compiled.exe'
        Invoke-Ddc ($separateFlags + $separateObjects + @('-o', $separateExe)) | Out-Null
        Assert-Run $separateExe
        if ($backend -eq 'masm') {
            Invoke-Ddc ($separateFlags + @('-S') + $separate.Inputs) | Out-Null
            foreach ($input in $separate.Inputs) {
                $assembly = [IO.Path]::ChangeExtension($input, '.asm')
                if (-not (Test-Path -LiteralPath $assembly) -or
                    (Get-Content -LiteralPath $assembly -Raw) -notmatch 'generated by ddc') {
                    throw "Missing assembly for $input"
                }
            }
        }

        $saved = New-FixtureSet (Join-Path $runRoot "$key saved intermediates")
        $savedFlags = @($level, '-v', '-I', $saved.Include, '--save-temps')
        if ($backend -eq 'direct') { $savedFlags += '--direct-coff' }
        foreach ($extension in @('.obj', '.ddc.asm')) {
            Set-Content -LiteralPath ([IO.Path]::ChangeExtension($saved.Inputs[1], $extension)) `
                -Value 'keep this existing intermediate even with --save-temps' -Encoding ascii
        }
        $savedBefore = Get-Snapshot $saved.Directory
        $savedExe = Join-Path $saved.Directory 'saved.exe'
        Invoke-Ddc ($savedFlags + $saved.Inputs + @('-o', $savedExe)) | Out-Null
        Assert-Run $savedExe
        Assert-Unchanged $savedBefore
        $savedObjects = @(Get-ChildItem -LiteralPath $saved.Directory -Recurse -Filter '*.obj' |
            Where-Object { -not $savedBefore.ContainsKey($_.FullName) })
        $savedAssembly = @(Get-ChildItem -LiteralPath $saved.Directory -Recurse -Filter '*.asm' |
            Where-Object { -not $savedBefore.ContainsKey($_.FullName) })
        $assemblyCount = if ($backend -eq 'masm') { 3 } else { 0 }
        if ($savedObjects.Count -ne 3 -or $savedAssembly.Count -ne $assemblyCount) {
            throw "--save-temps did not retain all per-TU artifacts in $key"
        }
        $savedRelink = Join-Path $saved.Directory 'saved objects relink.exe'
        Invoke-Ddc ($savedFlags + @($savedObjects.FullName) + @('-o', $savedRelink)) | Out-Null
        Assert-Run $savedRelink

        # Failures must neither publish a new executable nor mutate an old one.
        $before = Get-Snapshot $set.Directory
        $failuresBefore = Get-Snapshot $runRoot
        Invoke-Ddc ($flags + $set.Inputs + @($invalid, '-o', $combined)) 1 | Out-Null
        Invoke-Ddc ($flags + $set.Inputs + @($missing, '-o', $combined)) 2 'cannot open' | Out-Null
        Invoke-Ddc ($flags + @($unresolved, $set.Inputs[1], $set.Inputs[2], '-o', $combined)) 4 'linker failed' | Out-Null
        Invoke-Ddc ($flags + $set.Inputs + @($set.Inputs[1], '-o', $combined)) 4 'linker failed' | Out-Null
        $absentExe = Join-Path $set.Directory 'must not exist.exe'
        Invoke-Ddc ($flags + @($unresolved, '-o', $absentExe)) 4 'linker failed' | Out-Null
        Invoke-Ddc ($flags + @($invalid, '-o', $absentExe)) 1 | Out-Null
        Assert-NoExtras $set.Directory $before
        Assert-NoExtras $runRoot $failuresBefore

        foreach ($mode in @('-c', '-S', '--emit-ir', '--emit-ast')) {
            $rejectFlags = @($level, '-I', $set.Include, $mode)
            Invoke-Ddc ($rejectFlags + $set.Inputs + @('-o', $combined)) 2 'multiple inputs' | Out-Null
            Invoke-Ddc ($rejectFlags + @($objects[0])) 2 'requires linking' | Out-Null
        }
        Invoke-Ddc ($flags + @('-c', $set.Inputs[0], '-o', $set.Inputs[0])) 2 'overwrite input' | Out-Null
        Invoke-Ddc ($flags + $objects + @('-o', $objects[1])) 2 'overwrite input' | Out-Null
        Invoke-Ddc ($flags + @('-c', $set.Inputs[0], $set.Inputs[0])) 2 'share output' | Out-Null
        $alias = Join-Path (Split-Path $set.Inputs[0]) ('.\' + (Split-Path $set.Inputs[0] -Leaf))
        Invoke-Ddc ($flags + @('-c', $set.Inputs[0], '-o', $alias)) 2 'overwrite input' | Out-Null
        Invoke-Ddc ($flags + @('--direct-coff', '-S', $set.Inputs[0], '-o', $combined)) 2 'cannot be combined' | Out-Null
        Assert-NoExtras $set.Directory $before

        # The second TU must receive exactly the same warning and dialect options.
        Invoke-Ddc ($flags + @('--emit-ir', '-Werror=unused-parameter', $set.Inputs[0], $warning)) 1 'unused.parameter' | Out-Null
        Invoke-Ddc ($flags + @('--emit-ir', '-Werror=unused-parameter', '-w', $set.Inputs[0], $warning)) 1 'unused.parameter' | Out-Null
        Invoke-Ddc ($flags + @('--emit-ir', '-Wunused-parameter', '-w', $set.Inputs[0], $warning)) | Out-Null
        Invoke-Ddc ($flags + @('--emit-ir', '-Werror=unused-parameter', '-Wno-unused-parameter', '-w', $set.Inputs[0], $warning)) | Out-Null
        Invoke-Ddc ($flags + @('--emit-ir', '--std=c11', $set.Inputs[0], $standard)) 1 | Out-Null
        Invoke-Ddc ($flags + @('--emit-ir', '--std=c23', $set.Inputs[0], $standard)) | Out-Null
        $json = Invoke-Ddc ($flags + @('--emit-ir', '--diagnostics=json', $set.Inputs[0], $invalid)) 1
        $records = @($json.Error -split "`n" | Where-Object { $_.Trim() } | ForEach-Object { $_ | ConvertFrom-Json })
        if ($records.Count -eq 0 -or -not $records[0].code) { throw 'Second TU did not emit JSON diagnostics' }
        $json = Invoke-Ddc ($flags + @('--emit-ir', '--diagnostics=json', $set.Inputs[0], $lineError)) 1
        $records = @($json.Error -split "`n" | Where-Object { $_.Trim() } | ForEach-Object { $_ | ConvertFrom-Json })
        $lexical = @($records | Where-Object { $_.code -eq 'ddc.lex.unexpected-character' })
        if ($lexical.Count -ne 1 -or $lexical[0].primary.file -ne 'virtual link input.c' -or
            $lexical[0].primary.start.line -ne 70 -or $lexical[0].primary.physicalFile -ne $lineError) {
            throw 'Second TU lexical error did not use #line presumed/physical locations'
        }
        Write-Host "pass $key (cross-TU linkage, data/static isolation, objects, modes, paths, cleanup and failures)"
    }
}

$cliSource = Join-Path $runRoot 'unresolved.c'
foreach ($arguments in @(@('-o'), @('-I'), @('-O9', $cliSource), @('-O2junk', $cliSource),
                         @('--unknown', $cliSource), @('--std=c99', $cliSource),
                         @('--diagnostics=invalid', $cliSource), @('-Werror=', $cliSource),
                         @('-Wno-', $cliSource), @('-Wno-error=', $cliSource))) {
    Invoke-Ddc $arguments 2 | Out-Null
}
Invoke-Ddc @() 2 'Usage:' | Out-Null
$badObject = Join-Path $runRoot 'invalid object.obj'
Set-Content -LiteralPath $badObject -Value 'not a COFF object' -Encoding ascii
$badBefore = Get-Snapshot $runRoot
Invoke-Ddc @($badObject, '-o', (Join-Path $runRoot 'invalid object.exe')) 4 'linker failed' | Out-Null
Invoke-Ddc @((Join-Path $runRoot 'missing.obj')) 2 'cannot open' | Out-Null
Assert-NoExtras $runRoot $badBefore
Copy-Item -LiteralPath $cliSource -Destination (Join-Path $runRoot '-leading-dash.c')
Invoke-Ddc @('--emit-ir', '--', '-leading-dash.c') | Out-Null
Invoke-Ddc @('-Wunknown', '--emit-ir', $cliSource) | Out-Null
Invoke-Ddc @('-Werror=', $badObject) 2 'unknown warning' | Out-Null
Write-Host 'pass multi-input CLI validation and malformed/missing object failures'

$unicode = [string][char]0x6f22 + [char]0x5b57
$unicodeDir = Join-Path $runRoot $unicode
New-Item -ItemType Directory -Path $unicodeDir | Out-Null
$source = Join-Path $unicodeDir "$unicode.c"
$header = Join-Path $unicodeDir "$unicode.h"
$utf8 = New-Object System.Text.UTF8Encoding($false)
[IO.File]::WriteAllText($header, "#define RESULT 0`n", $utf8)
[IO.File]::WriteAllText($source, "#include `"$unicode.h`"`nint main(void) { return RESULT; }`n", $utf8)
$before = Get-Snapshot $unicodeDir
$masm = Join-Path $unicodeDir "$unicode-masm.exe"
$coff = Join-Path $unicodeDir "$unicode-coff.exe"
$dos = Join-Path $unicodeDir "$unicode.com"
Invoke-Ddc @($source, '-o', $masm) | Out-Null
Assert-Run $masm
Invoke-Ddc @('--direct-coff', $source, '-o', $coff) | Out-Null
Assert-Run $coff
Invoke-Ddc @('--target=dos', $source, '-o', $dos) | Out-Null
if ([IO.File]::ReadAllBytes($dos)[0] -ne 0xbc) { throw 'DOS output is not a COM image' }
Assert-NoExtras $unicodeDir $before @($masm, $coff, $dos)
Write-Host 'pass Unicode source, include and output paths on both Win64 backends and DOS'
