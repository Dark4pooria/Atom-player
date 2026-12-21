# Builds and tests dist\AtomPlayer-Setup-<version>.exe from scratch. publish.ps1 calls this, then signs and releases.
# Everything that gets installed is built twice and must come out the same, byte for byte.
# Needs Visual Studio's C++ tools, CMake and Ninja. These only let more tests run; without them it names what it left out:
#   Python (python.org)      the updater's tests, and making the test clips
#   FFmpeg in tools\ffmpeg   the player's tests (tools\ffmpeg\bin\ffmpeg.exe and ffprobe.exe)
#   ATOM_MEDIA               a folder with the clips of tests\make_media.py; otherwise they are made once in build\media (several GB)
param([ValidatePattern('^build[\\/][\w-]+$')][string]$BuildDir = 'build/package',      # emptied first, like <BuildDir>-again
      [switch]$SkipTests, [switch]$AllTests)                                              # AllTests: stop if any would be left out
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
. "$PSScriptRoot\release-checks.ps1"
$version = (Get-Content VERSION -TotalCount 1).Trim()
if ($version -notmatch '^(0|[1-9]\d*)(\.(0|[1-9]\d*)){2}$') { throw "VERSION must look like 1.2.3, not '$version'" }

function Invoke-Build([string]$folder, [string[]]$targets, [string]$payload) {
    $options = @('-BuildDir', $folder, '-Target', ($targets -join ','))
    if ($payload) { $options += @('-Payload', $payload) }
    & powershell -NoProfile -ExecutionPolicy Bypass -File "$PSScriptRoot\build.ps1" @options
    if ($LASTEXITCODE) { throw "Build failed: $($targets -join ', ')" }
}
$skipped = New-Object Collections.Generic.List[string]      # tests that lack something on this PC, such as the right to make symbolic links
function Invoke-Checked([string]$exe, [string[]]$arguments, [int]$alsoFine = 0) {
    & $exe @arguments | ForEach-Object { if ($_ -match '^skip (\w+)$') { $skipped.Add($matches[1]) }; $_ } | Out-Host   # waits for window programs too
    if ($LASTEXITCODE -notin 0, $alsoFine) { throw "$exe failed with exit code $LASTEXITCODE" }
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

if ($SkipTests) { $plan = @{ Tests = @{}; LeftOut = @('all of them, because of -SkipTests') } }
else {
    $python = Test-Python
    $ffmpeg = (Test-Path tools\ffmpeg\bin\ffmpeg.exe) -and (Test-Path tools\ffmpeg\bin\ffprobe.exe)
    $clips = Get-TestClips
    $plan = Get-TestPlan $python $ffmpeg ([bool]$clips)
}
$leftOut = $plan.LeftOut -join "`n  "
if ($AllTests -and $leftOut) { throw "A release needs every test, but these would be left out:`n  $leftOut" }

# From nothing: an engine that was changed after unpacking, or an old object file, never gets into a release.
function New-Setup([string]$folder, [string[]]$tests) {
    foreach ($made in $folder, 'third_party\mpv') { if (Test-Path $made) { Remove-Item $made -Recurse -Force } }
    Invoke-Build $folder (@('AtomPlayer', 'Uninstall', 'packer') + $tests | Select-Object -Unique)
    $stage = "$folder\stage"      # what gets installed
    New-Item -ItemType Directory "$stage\engine", "$stage\licenses" -Force | Out-Null
    Copy-Item "$folder\AtomPlayer.exe", "$folder\Uninstall.exe", 'assets\atom-file.ico' $stage
    Copy-Item 'third_party\mpv\libmpv-2.dll', 'third_party\mpv\version.txt' "$stage\engine"
    Copy-Item 'THIRD-PARTY-NOTICES.txt', 'licenses\*', 'third_party\ENGINE.txt' "$stage\licenses"
    Invoke-Checked "$folder\packer.exe" @($stage, "$folder\payload.bin")
    Invoke-Build $folder AtomPlayerSetup "$root\$folder\payload.bin"
}
$again = "$BuildDir-again"
New-Setup $BuildDir (@('updater_tests') + $plan.Tests.Keys)      # publish.ps1 needs updater_tests in any case
New-Setup $again
foreach ($name in 'AtomPlayer.exe', 'AtomPlayerSetup.exe') { Assert-SameFile "$BuildDir\$name" "$again\$name" }

$env:ATOM_AO = 'null'   # tests stay silent
if ($clips) { $env:ATOM_MEDIA = $clips }
if (-not $SkipTests) { Invoke-Checked powershell @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', 'tests\setup_scripts.ps1') }
foreach ($test in $plan.Tests.Keys) {
    "-- $test"
    $partly = if ($test -eq 'app_tests' -and -not $clips) { 77 } else { 0 }
    Invoke-Checked "$BuildDir\$test.exe" $plan.Tests[$test] $partly
}

New-Item -ItemType Directory dist -Force | Out-Null
$out = "dist\AtomPlayer-Setup-$version.exe"
Copy-Item "$BuildDir\AtomPlayerSetup.exe" $out -Force
try { Assert-SameFile $out "$again\AtomPlayerSetup.exe" } catch { Remove-Item $out; throw }
Remove-Item $again -Recurse -Force
$hash = (Get-FileHash $out -Algorithm SHA256).Hash.ToLower()
'{0}  {1:N1} MB  sha256 {2}' -f $out, ((Get-Item $out).Length / 1MB), $hash
if ($leftOut) { Write-Warning "These tests were left out:`n  $leftOut" } else { "All test programs ran: $($plan.Tests.Keys -join ', ')" }
"Tests that skipped themselves: $($skipped.Count)$(if ($skipped.Count) { " ($($skipped -join ', '))" })"
