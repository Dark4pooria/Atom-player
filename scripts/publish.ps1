# Releases a new version to everyone who has Atom Player:
#   powershell -ExecutionPolicy Bypass -File scripts\publish.ps1 -Version 1.0.1 [-UpdateEngine]
# Builds, tests and signs on this PC. After you confirm, it puts the source and the release on GitHub.
param([Parameter(Mandatory)][ValidatePattern('^(0|[1-9]\d*)(\.(0|[1-9]\d*)){2}$')][string]$Version, [switch]$UpdateEngine)
$ErrorActionPreference = 'Stop'
$page = 'https://github.com/Dark4pooria/Atom-player'
Set-Location (Split-Path $PSScriptRoot -Parent)
. "$PSScriptRoot\release-source.ps1"
& "$PSScriptRoot\signing-key.ps1"      # stops here if the key is missing or wrong
$previous = (Get-Content VERSION -TotalCount 1).Trim()
if ([version]$Version -lt [version]$previous) { throw "Version $Version is older than $previous. Players never go back." }
if ($UpdateEngine -and -not (Test-Path tools\ffmpeg\bin\ffmpeg.exe)) { throw 'A new engine is only released after the player tests, and they need FFmpeg in tools\ffmpeg.' }
if (Get-Command gh -ErrorAction SilentlyContinue) {      # better now than after the long build, with the source already public
    cmd /c 'gh auth status --hostname github.com >nul 2>nul'
    if ($LASTEXITCODE) { throw 'The GitHub CLI is not signed in, or GitHub cannot be reached. Run: gh auth login' }
}
$source = Assert-Source $Version "$page.git"

if ($UpdateEngine) { & "$PSScriptRoot\update-engine.ps1" }
Set-Content VERSION "$Version`n" -NoNewline -Encoding ascii
& "$PSScriptRoot\package.ps1" -AllTests      # stops here if this PC cannot run all of them
$setup = "dist\AtomPlayer-Setup-$Version.exe"
& "$PSScriptRoot\sign-update.ps1" -Setup $setup
& build\package\updater_tests.exe --check-release dist
if ($LASTEXITCODE) { throw 'Players would refuse this release. Nothing was published.' }
$files = @($setup, "dist\AtomPlayer-$Version.update")

''
"Ready to publish Atom Player $Version. Every installed player will update to it, and the source on this PC becomes public at $page."
if ((Read-Host "Type $Version to publish it") -cne $Version) { 'Not published. The files are in dist.'; return }
$commit = Publish-Source $Version "$page.git" $source
if (Get-Command gh -ErrorAction SilentlyContinue) {
    gh release create "v$Version" @files --repo $page --target $commit --title "Atom Player $Version" --generate-notes
    if ($LASTEXITCODE) { throw 'The source is on GitHub, but the release failed. The files are in dist.' }
    "Published: $page/releases/tag/v$Version"
}
else {
    "Without the GitHub CLI, finish by hand: the release page opens now. Add both files for $Version from the dist folder and press Publish release."
    Start-Process explorer.exe (Resolve-Path dist)
    Start-Process "$page/releases/new?tag=v$Version&target=$commit&title=Atom+Player+$Version"
}
