# Builds the vector-experiments repository beside this one with ddc and runs its
# tests: SSE, AVX2 and AVX-512 intrinsics, atomics, and cpuid in a real program.
[CmdletBinding()]
param(
	[Parameter(Mandatory = $true)][string] $Ddc,
	[Parameter(Mandatory = $true)][string] $VectorDir,
	[Parameter(Mandatory = $true)][string] $WorkDir,
	[string] $CMake = 'cmake',
	[ValidateSet('coff', 'masm')][string] $Emitter = 'coff',
	[ValidateSet('0', '1', '2', '3')][string] $Level = '2'
)

$ErrorActionPreference = 'Stop'
$src = Join-Path $VectorDir 'src'
$tests = Join-Path $VectorDir 'tests'
$options = @('--std=c17', "-O$Level", '-c', '-I', $src, '-I', (Join-Path $VectorDir 'include'), '-I',
             (Join-Path $src 'barrier_msvc'), '-I', $tests)
if ($Emitter -eq 'coff') { $options += '--direct-coff' }
if (Test-Path $WorkDir) { Remove-Item $WorkDir -Recurse -Force }
New-Item -ItemType Directory -Force $WorkDir | Out-Null

function Invoke-Checked([string] $Command, [string[]] $Arguments) {
	$output = & $Command @Arguments 2>&1
	if ($LASTEXITCODE -ne 0) { throw "$Command $Arguments failed ($LASTEXITCODE):`n$($output -join "`n")" }
	return $output
}

function Invoke-Compile([IO.FileInfo[]] $Files) {
	foreach ($file in $Files) {
		$object = Join-Path $WorkDir ($file.BaseName + '.obj')
		$output = Invoke-Checked $Ddc ($options + @($file.FullName, '-o', $object))
		if ($output) { throw "compiling $file printed:`n$($output -join "`n")" }
		$object
	}
}

# The other platforms' files, as vector-experiments' CMakeLists.txt chooses them for MSVC on x64.
$others = '^(main|vx_platform_posix|vx_distance_vext|vx_arch_arm64|vx_arch_other|vx_distance_neon|vx_crc32c_arm)$'
$core = @(Invoke-Compile (Get-ChildItem $src -Filter '*.c' | Where-Object BaseName -NotMatch $others))
$main = @(Invoke-Compile (Get-Item (Join-Path $src 'main.c')))
$suites = @(Invoke-Compile (Get-ChildItem $tests -Filter '*.c'))
$program = Join-Path $WorkDir 'vector-experiments.exe'
$runner = Join-Path $WorkDir 'vector_experiments_tests.exe'
Invoke-Checked $Ddc ($core + $main + @('-o', $program)) | Out-Null
Invoke-Checked $Ddc ($core + $suites + @('-o', $runner)) | Out-Null
foreach ($suite in 'base', 'harness', 'distance', 'crc', 'sort') { Invoke-Checked $runner "$suite.*" | Out-Null }
Invoke-Checked $CMake @("-DEXE=$program", '-P', (Join-Path $tests 'cli_tests.cmake')) | Out-Null
Write-Host "$Emitter -O${Level}: vector-experiments built with ddc passes its tests"
exit 0
