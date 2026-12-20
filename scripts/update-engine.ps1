# Replaces the pinned mpv engine with the newest build that is at least 7 days old. Needs the GitHub CLI (gh), because
# the build's origin is proven with GitHub's signed attestation, not only with a checksum.
param([int]$MinimumAgeDays = 7)
$ErrorActionPreference = 'Stop'
[Net.ServicePointManager]::SecurityProtocol = [Net.SecurityProtocolType]::Tls12
$repo = 'zhongfly/mpv-winbuild'
$tp = Join-Path (Split-Path $PSScriptRoot -Parent) 'third_party'
if (-not (Get-Command gh -ErrorAction SilentlyContinue)) { throw 'The GitHub CLI is needed: winget install GitHub.cli, then gh auth login' }
$pin = @{}; Get-Content "$tp\ENGINE.txt" | ForEach-Object { $k, $v = $_ -split '=', 2; $pin[$k] = $v }

$releases = Invoke-RestMethod "https://api.github.com/repos/$repo/releases?per_page=100" -UserAgent 'AtomPlayer'
$limit = (Get-Date).ToUniversalTime().AddDays(-$MinimumAgeDays)
$best = $releases | Where-Object { -not $_.draft -and -not $_.prerelease -and ([datetime]$_.published_at).ToUniversalTime() -le $limit } |
    ForEach-Object { $_.assets } | Where-Object { $_.name -match '^mpv-dev-lgpl-x86_64-(\d{8})-git-([0-9a-f]+)\.7z$' } |
    Sort-Object name -Descending | Select-Object -First 1
if (-not $best) { throw 'No suitable engine build found' }
$null = $best.name -match '^mpv-dev-lgpl-x86_64-(\d{8})-git-([0-9a-f]+)\.7z$'
$id = "$($matches[1])-$($matches[2])"
if ($id.Substring(0, 8) -le $pin.id.Substring(0, 8)) { "The engine is up to date ($($pin.id))."; return }
if ($best.digest -notmatch '^sha256:([0-9a-f]{64})$') { throw 'The release has no SHA-256' }
$sha = $matches[1]

$file = Join-Path $tp $best.name
try {
    Invoke-WebRequest $best.browser_download_url -OutFile $file -UseBasicParsing -UserAgent 'AtomPlayer'
    if ((Get-Item $file).Length -ne $best.size -or (Get-FileHash $file -Algorithm SHA256).Hash.ToLower() -ne $sha) { throw 'The download does not match its SHA-256' }
    gh attestation verify $file --repo $repo
    if ($LASTEXITCODE) { throw "GitHub does not confirm that this file was built by $repo" }
}
catch { Remove-Item $file -ErrorAction SilentlyContinue; throw }
$old = Join-Path $tp $pin.file
Set-Content "$tp\ENGINE.txt" "file=$($best.name)`nid=$id`nsha256=$sha`nsource=https://github.com/$repo`n" -NoNewline -Encoding ascii
if ($old -ne $file) { Remove-Item $old -ErrorAction SilentlyContinue }
& "$PSScriptRoot\unpack-engine.ps1"
"Engine updated: $($pin.id) -> $id"
