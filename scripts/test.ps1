param(
    [ValidateSet('Release', 'Debug')]
    [string]$Configuration = 'Release'
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')

$ctest = Find-CMakeTool ctest
$root = Split-Path -Parent $PSScriptRoot
$buildDir = Join-Path $root "build\vs2022"

& $ctest --test-dir $buildDir -C $Configuration --output-on-failure
if ($LASTEXITCODE -ne 0) { throw "Unit tests failed ($LASTEXITCODE)" }
