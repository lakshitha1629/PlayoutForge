<#
.SYNOPSIS
Creates the release package from a finished build.

.DESCRIPTION
Installs the build into a staging folder and writes these files to release\:
  playoutforge-<version>-windows-x64.zip          the plugin
  playoutforge-<version>-windows-x64.zip.sha256   its checksum
  playoutforge-<version>-windows-x64-symbols.zip  debug symbols for crash reports

.EXAMPLE
.\scripts\package.ps1 -BuildDir build_x64
#>
param(
    [string]$BuildDir = 'build_x64'
)

$ErrorActionPreference = 'Stop'
Set-StrictMode -Version Latest

$root = Split-Path $PSScriptRoot
$spec = Get-Content (Join-Path $root 'buildspec.json') -Raw | ConvertFrom-Json
$name = "$($spec.name)-$($spec.version)-windows-x64"
$release = Join-Path $root 'release'
$staging = Join-Path $release 'staging'
$plugin = Join-Path $staging $spec.name

if (Test-Path $staging) { Remove-Item $staging -Recurse -Force }
New-Item -ItemType Directory -Force $staging | Out-Null

cmake --install (Join-Path $root $BuildDir) --config RelWithDebInfo --prefix $staging
if ($LASTEXITCODE -ne 0) { throw "cmake --install failed with exit code $LASTEXITCODE" }

$dll = Join-Path $plugin 'bin\64bit\playoutforge.dll'
$manifest = Join-Path $plugin 'data\manifest.json'
$locale = Join-Path $plugin 'data\locale\en-US.ini'
foreach ($file in $dll, $manifest, $locale) {
    if (-not (Test-Path $file)) { throw "Missing from the package: $file" }
}
$built = (Get-Content $manifest -Raw | ConvertFrom-Json).version
if ($built -ne $spec.version) {
    throw "The build is version $built but buildspec.json says $($spec.version). Configure and build again."
}
Copy-Item (Join-Path $root 'LICENSE') $plugin

$symbols = Join-Path $plugin 'bin\64bit\playoutforge.pdb'
Compress-Archive $symbols (Join-Path $release "$name-symbols.zip") -Force
Remove-Item $symbols

$zip = Join-Path $release "$name.zip"
Compress-Archive $plugin $zip -Force
$hash = (Get-FileHash $zip -Algorithm SHA256).Hash.ToLower()
[IO.File]::WriteAllText("$zip.sha256", "$hash  $name.zip`n")
Remove-Item $staging -Recurse -Force

Get-ChildItem $release -Filter "$name*" | Select-Object Name, Length
