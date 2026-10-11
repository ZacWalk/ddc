# Builds ddc with ddc, and checks that the result is the same compiler: for
# each of ddc's own sources it writes, byte for byte, what the compiler that
# built it wrote.
#
#   -Emitter coff    ddc writes the objects itself (--direct-coff)
#   -Emitter masm    through the assembler, comparing the assembly: ml64 puts
#                    a time stamp and the source's path in an object
[CmdletBinding()]
param(
	[Parameter(Mandatory = $true)][string] $Ddc,
	[Parameter(Mandatory = $true)][string] $SourceDir,
	[Parameter(Mandatory = $true)][string] $GeneratedDir,
	[Parameter(Mandatory = $true)][string] $WorkDir,
	[ValidateSet('coff', 'masm')][string] $Emitter = 'coff',
	[ValidateSet('0', '1', '2', '3')][string] $Level = '2'
)

$ErrorActionPreference = 'Stop'
$sources = @(Get-ChildItem (Join-Path $SourceDir 'src') -Filter '*.c' | ForEach-Object { $_.FullName })
$sources += (Join-Path $GeneratedDir 'crt_headers.c')
$includes = @('-I', (Join-Path $SourceDir 'include'), '-I', (Join-Path $SourceDir 'src'), '-I', $GeneratedDir)

function Invoke-Build([string] $Compiler, [string] $Directory, [string[]] $Options, [string] $Suffix) {
	if (Test-Path $Directory) { Remove-Item $Directory -Recurse -Force }
	New-Item -ItemType Directory -Force $Directory | Out-Null
	$outputs = @()
	foreach ($source in $sources) {
		$target = Join-Path $Directory ([IO.Path]::GetFileNameWithoutExtension($source) + $Suffix)
		$output = & $Compiler @Options @includes $source -o $target 2>&1
		if ($LASTEXITCODE -ne 0 -or $output) {
			throw "$Compiler $Options failed on ${source} ($LASTEXITCODE):`n$($output -join "`n")"
		}
		$outputs += $target
	}
	return $outputs
}

$options = @("-O$Level", '-c')
if ($Emitter -eq 'coff') { $options += '--direct-coff' }
$compiler = Join-Path $WorkDir 'ddc.exe'
$objects = Invoke-Build $Ddc (Join-Path $WorkDir 'objects') $options '.obj'
$output = & $Ddc @objects -o $compiler 2>&1
if ($LASTEXITCODE -ne 0 -or $output) { throw "linking $compiler failed:`n$($output -join "`n")" }
$suffix = '.obj'
$expected = $objects
if ($Emitter -eq 'masm') {
	$suffix = '.asm'
	$options = @("-O$Level", '-S')
	$expected = Invoke-Build $Ddc (Join-Path $WorkDir 'expected') $options $suffix
}
$actual = Invoke-Build $compiler (Join-Path $WorkDir 'actual') $options $suffix
for ($index = 0; $index -lt $expected.Count; $index += 1) {
	$left = (Get-FileHash $expected[$index]).Hash
	$right = (Get-FileHash $actual[$index]).Hash
	if ($left -ne $right) { throw "$compiler wrote a different $(Split-Path $actual[$index] -Leaf)" }
}
Write-Host "$Emitter -O${Level}: ddc built with ddc writes the same $($expected.Count) $suffix files"
exit 0
