# Builds and tests dist\AtomPlayer-Setup-<version>.exe from scratch. publish.ps1 calls this, then signs and releases.
# Needs Visual Studio's C++ tools, CMake and Ninja. These only let more tests run; without them it names what it left out:
#   Python (python.org)      the updater's tests, and making the test clips
#   FFmpeg in tools\ffmpeg   the player's tests (tools\ffmpeg\bin\ffmpeg.exe and ffprobe.exe)
#   ATOM_MEDIA               a folder with the clips of tests\make_media.py; otherwise they are made once in build\media (several GB)
param([ValidatePattern('^build[\\/][\w-]+$')][string]$BuildDir = 'build/package', [switch]$SkipTests)   # the folder is emptied first
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
$version = (Get-Content VERSION -TotalCount 1).Trim()
if ($version -notmatch '^(0|[1-9]\d*)(\.(0|[1-9]\d*)){2}$') { throw "VERSION must look like 1.2.3, not '$version'" }

function Invoke-Build([string[]]$targets, [string]$payload) {
    $options = @('-BuildDir', $BuildDir, '-Target', ($targets -join ','))
    if ($payload) { $options += @('-Payload', $payload) }
    & powershell -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\build.ps1" @options
    if ($LASTEXITCODE) { throw "Build failed: $($targets -join ', ')" }
}
function Invoke-Checked([string]$exe, [string[]]$arguments) {
    & $exe @arguments | Out-Host   # waits for window programs too
    if ($LASTEXITCODE) { throw "$exe failed with exit code $LASTEXITCODE" }
}
# Python itself, not the placeholder that only opens the Microsoft Store.
function Test-Python { (Get-Command python -ErrorAction SilentlyContinue) -and "$(python -c 'print(42)')" -eq '42' }
function Get-TestClips {
    if ($env:ATOM_MEDIA) {
        if (-not (Test-Path "$env:ATOM_MEDIA\media.json")) { throw "ATOM_MEDIA is '$env:ATOM_MEDIA', but there is no media.json. Run: python tests\make_media.py `"$env:ATOM_MEDIA`"" }
        return $env:ATOM_MEDIA
    }
    if (-not ($ffmpeg -and $python)) { return }
    Invoke-Checked python @('tests\make_media.py', "$root\build\media")
    "$root\build\media"
}

$tests = [ordered]@{}   # name and arguments
$leftOut = @()
if ($SkipTests) { $leftOut += 'all of them, because of -SkipTests' }
else {
    $python = Test-Python
    $ffmpeg = (Test-Path tools\ffmpeg\bin\ffmpeg.exe) -and (Test-Path tools\ffmpeg\bin\ffprobe.exe)
    $clips = Get-TestClips
    foreach ($name in 'core_tests', 'setup_tests') { $tests[$name] = @() }
    foreach ($name in 'setup_preview', 'ui_gallery', 'window_preview') { $tests[$name] = @('--test') }
    if ($python) { $tests.updater_tests = @() } else { $leftOut += 'updater_tests (finding and checking updates): Python is missing' }
    if ($ffmpeg) { $tests.player_tests = @() } else { $leftOut += 'player_tests (playing, skipping): FFmpeg is missing in tools\ffmpeg' }
    if ($clips) { $tests.app_tests = @() } else { $leftOut += 'app_tests (the whole player, arrow keys): no clips. Set ATOM_MEDIA, or add FFmpeg and Python to make them' }
}

# From nothing: an engine that was changed after unpacking, or an old object file, never gets into a release.
foreach ($made in $BuildDir, 'third_party\mpv') { if (Test-Path $made) { Remove-Item $made -Recurse -Force } }
Invoke-Build (@('AtomPlayer', 'Uninstall', 'packer', 'updater_tests') + $tests.Keys | Select-Object -Unique)
$env:ATOM_AO = 'null'   # tests stay silent
if ($clips) { $env:ATOM_MEDIA = $clips }
if (-not $SkipTests) { Invoke-Checked powershell @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', 'tests\setup_scripts.ps1') }
foreach ($test in $tests.Keys) { "-- $test"; Invoke-Checked "$BuildDir\$test.exe" $tests[$test] }

# What gets installed.
$stage = "$BuildDir\stage"
New-Item -ItemType Directory "$stage\engine", "$stage\licenses" -Force | Out-Null
Copy-Item "$BuildDir\AtomPlayer.exe", "$BuildDir\Uninstall.exe", 'assets\atom-file.ico' $stage
Copy-Item 'third_party\mpv\libmpv-2.dll', 'third_party\mpv\version.txt' "$stage\engine"
Copy-Item 'THIRD-PARTY-NOTICES.txt', 'licenses\*' "$stage\licenses"
Invoke-Checked "$BuildDir\packer.exe" @($stage, "$BuildDir\payload.bin")
Invoke-Build AtomPlayerSetup "$root\$BuildDir\payload.bin"

New-Item -ItemType Directory dist -Force | Out-Null
$out = "dist\AtomPlayer-Setup-$version.exe"
Copy-Item "$BuildDir\AtomPlayerSetup.exe" $out -Force
$hash = (Get-FileHash $out -Algorithm SHA256).Hash.ToLower()
'{0}  {1:N1} MB  sha256 {2}' -f $out, ((Get-Item $out).Length / 1MB), $hash
if ($leftOut) { Write-Warning ("These tests were left out:`n  " + ($leftOut -join "`n  ")) } else { "All tests ran: $($tests.Keys -join ', ')" }
