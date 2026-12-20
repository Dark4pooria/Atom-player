# Releases a new version to everyone who has Atom Player:
#   powershell -ExecutionPolicy Bypass -File scripts\publish.ps1 -Version 1.0.1 [-UpdateEngine]
# Builds, tests and signs on this PC, then publishes on GitHub after you confirm.
param([Parameter(Mandatory)][ValidatePattern('^\d+\.\d+\.\d+$')][string]$Version, [switch]$UpdateEngine)
$ErrorActionPreference = 'Stop'
$repo = 'Dark4pooria/atomplayer'
Set-Location (Split-Path $PSScriptRoot -Parent)
& "$PSScriptRoot\signing-key.ps1"      # stops here if the key is missing or wrong
$previous = (Get-Content VERSION -TotalCount 1).Trim()
if ([version]$Version -lt [version]$previous) { throw "Version $Version is older than $previous. Players never go back." }

if ($UpdateEngine) { & "$PSScriptRoot\update-engine.ps1" }
Set-Content VERSION $Version -Encoding ascii
& "$PSScriptRoot\package.ps1"
$setup = "dist\AtomPlayer-Setup-$Version.exe"
& "$PSScriptRoot\sign-update.ps1" -Setup $setup
$files = @($setup, "dist\AtomPlayer-$Version.update")

''
"Ready to publish Atom Player $Version. Every installed player will update to it."
$gh = Get-Command gh -ErrorAction SilentlyContinue
if ($gh) {
    if ((Read-Host "Type $Version to publish it on GitHub") -cne $Version) { 'Not published. The files are in dist.'; return }
    gh release create "v$Version" @files --repo $repo --title "Atom Player $Version" --generate-notes
    if ($LASTEXITCODE) { throw 'Publishing failed. The files are in dist.' }
    "Published: https://github.com/$repo/releases/tag/v$Version"
}
else {
    "Without the GitHub CLI, finish by hand: the release page opens now. Add both files from the dist folder and press Publish release."
    Start-Process explorer.exe (Resolve-Path dist)
    Start-Process "https://github.com/$repo/releases/new?tag=v$Version&title=Atom+Player+$Version"
}
'Also commit and push the source (VERSION and, if it changed, the engine archive in third_party).'
