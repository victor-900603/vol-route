param(
    [ValidateSet('Release', 'Debug')]
    [string]$Configuration = 'Release',
    [string]$Target = ''
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')

$cmake = Find-CMakeTool cmake
$root = Split-Path -Parent $PSScriptRoot
$buildDir = Join-Path $root "build\vs2022"

if (-not (Test-Path (Join-Path $buildDir 'CMakeCache.txt'))) {
    & $cmake --preset vs2022
    if ($LASTEXITCODE -ne 0) { throw "CMake configure failed ($LASTEXITCODE)" }
}

$args = @('--build', $buildDir, '--config', $Configuration, '--parallel')
if ($Target -ne '') {
    $args += @('--target', $Target)
}
& $cmake @args
if ($LASTEXITCODE -ne 0) { throw "CMake build failed ($LASTEXITCODE)" }
