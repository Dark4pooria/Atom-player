# Builds and tests dist\AtomPlayer-Setup-<version>.exe from scratch. publish.ps1 calls this, then signs and releases.
param([string]$BuildDir = 'build/package', [switch]$SkipTests)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
$version = (Get-Content VERSION -TotalCount 1).Trim()
if ($version -notmatch '^\d+\.\d+\.\d+$') { throw "VERSION must look like 1.2.3, not '$version'" }
$ps = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File')
function Invoke-Build([string[]]$targets) {
    & powershell @ps "$PSScriptRoot\build.ps1" -BuildDir $BuildDir -Target ($targets -join ',')
    if ($LASTEXITCODE) { throw "Build failed: $($targets -join ', ')" }
}
function Invoke-Checked([string]$exe, [string[]]$arguments) {
    & $exe @arguments
    if ($LASTEXITCODE) { throw "$exe failed with exit code $LASTEXITCODE" }
}

if (Test-Path $BuildDir) { Remove-Item $BuildDir -Recurse -Force }
Invoke-Build AtomPlayer, Uninstall, packer, core_tests, setup_tests, updater_tests, player_tests, app_tests
if (-not $SkipTests) {
    $env:ATOM_AO = 'null'   # tests stay silent
    foreach ($test in 'core_tests', 'setup_tests', 'updater_tests', 'player_tests', 'app_tests') { Invoke-Checked "$BuildDir\$test.exe" }
}

# What gets installed.
$stage = "$BuildDir\stage"
New-Item -ItemType Directory "$stage\engine", "$stage\licenses" -Force | Out-Null
Copy-Item "$BuildDir\AtomPlayer.exe", "$BuildDir\Uninstall.exe", 'assets\atom-file.ico' $stage
Copy-Item 'third_party\mpv\libmpv-2.dll', 'third_party\mpv\version.txt' "$stage\engine"
Copy-Item 'THIRD-PARTY-NOTICES.txt', 'licenses\*' "$stage\licenses"
Invoke-Checked "$BuildDir\packer.exe" @($stage, "$BuildDir\payload.bin")

cmake -S . -B $BuildDir "-DATOM_PAYLOAD=$root\$BuildDir\payload.bin" | Out-Null
if ($LASTEXITCODE) { throw 'Configuring the installer failed' }
Invoke-Build AtomPlayerSetup
New-Item -ItemType Directory dist -Force | Out-Null
$out = "dist\AtomPlayer-Setup-$version.exe"
Copy-Item "$BuildDir\AtomPlayerSetup.exe" $out -Force
$hash = (Get-FileHash $out -Algorithm SHA256).Hash.ToLower()
'{0}  {1:N1} MB  sha256 {2}' -f $out, ((Get-Item $out).Length / 1MB), $hash
