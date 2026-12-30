param(
    [ValidateSet('Release', 'Debug')]
    [string]$Configuration = 'Release',
    [switch]$AllowAudioChanges
)

$ErrorActionPreference = 'Stop'
$root = Split-Path -Parent $PSScriptRoot
$runner = Join-Path $root "build\vs2022\tests\e2e\$Configuration\VolRoute.E2E.exe"

if (-not (Test-Path $runner)) {
    throw "VolRoute.E2E.exe was not found. Run scripts\build.ps1 first."
}

$testArgs = @()
if ($AllowAudioChanges) {
    $testArgs += '--allow-audio-changes'
}

& $runner @testArgs
if ($LASTEXITCODE -ne 0) {
    exit $LASTEXITCODE
}
