# Which engine build update-engine.ps1 takes, from GitHub's list of releases.
$EngineFile = '^mpv-dev-lgpl-x86_64-(\d{8})-git-([0-9a-f]+)\.7z$'

function Test-OlderThan([datetime]$limit, [object[]]$times) {
    foreach ($time in $times) { if (-not $time -or ([datetime]$time).ToUniversalTime() -gt $limit) { return $false } }
    $true
}

# The newest build that was finished before the limit. The file's own times count as well as the release's:
# whoever takes over that project could add or replace a file in an old release. GitHub sets all these times.
function Select-EngineBuild($releases, [datetime]$limit) {
    $releases | Where-Object { -not $_.draft -and -not $_.prerelease -and (Test-OlderThan $limit $_.published_at) } |
        ForEach-Object { $_.assets } | Where-Object { $_.name -match $EngineFile -and (Test-OlderThan $limit $_.created_at, $_.updated_at) } |
        Sort-Object name -Descending | Select-Object -First 1
}
