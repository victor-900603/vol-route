param(
    [string]$Version = 'v1.0.0',
    [switch]$SkipBuild
)

$ErrorActionPreference = 'Stop'
. (Join-Path $PSScriptRoot 'common.ps1')

if ($Version -notmatch '^[A-Za-z0-9._-]+$') {
    throw "Version '$Version' contains characters that are not allowed in a file name."
}

$root = Split-Path -Parent $PSScriptRoot
if (-not $SkipBuild) {
    & (Join-Path $PSScriptRoot 'build.ps1') -Configuration Release -Target VolRoute
    if ($LASTEXITCODE -ne 0) { throw "Release build failed ($LASTEXITCODE)" }
}

$exe = Join-Path $root 'build\vs2022\Release\VolRoute.exe'
if (-not (Test-Path $exe)) {
    throw "Release executable not found: $exe"
}

$packageName = "VolRoute-$Version-win-x64"
$distDir = Join-Path $root 'dist'
$stageDir = Join-Path $distDir $packageName
$zipPath = Join-Path $distDir "$packageName.zip"
$hashPath = Join-Path $distDir "$packageName.zip.sha256"

if (Test-Path $stageDir) { Remove-Item -Recurse -Force $stageDir }
if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
if (Test-Path $hashPath) { Remove-Item -Force $hashPath }
New-Item -ItemType Directory -Force -Path $stageDir | Out-Null

Copy-Item $exe (Join-Path $stageDir 'VolRoute.exe')
foreach ($file in @('README.md', 'README.zh-TW.md', 'LICENSE')) {
    $source = Join-Path $root $file
    if (Test-Path $source) {
        Copy-Item $source (Join-Path $stageDir $file)
    }
}
$docsDir = Join-Path $root 'docs'
if (Test-Path $docsDir) {
    Copy-Item $docsDir (Join-Path $stageDir 'docs') -Recurse
}

Compress-Archive -Path $stageDir -DestinationPath $zipPath -CompressionLevel Optimal
$hash = (Get-FileHash -Algorithm SHA256 -Path $zipPath).Hash.ToLowerInvariant()
$zipName = Split-Path -Leaf $zipPath
Set-Content -Path $hashPath -Value "$hash  $zipName" -Encoding ASCII

Write-Host "Package: $zipPath"
Write-Host "SHA256:  $hash"
