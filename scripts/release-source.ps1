# The source of a release: what players get is built from exactly the commit that is public on GitHub. Used by publish.ps1.
$SourceRoot = (Split-Path $PSScriptRoot -Parent) -replace '\\', '/'
$ReleaseFiles = 'VERSION', 'third_party'   # what publish.ps1 itself changes; everything else must be committed

function Invoke-Git([string[]]$command) {
    $answer = git -c "safe.directory=$SourceRoot" -C $SourceRoot @command
    if ($LASTEXITCODE) { throw "git $($command[0]) failed" }
    if ($answer) { $answer }
}

# Stops unless this version can be released from this folder. Returns the commit it would be built from.
function Assert-Source([string]$version, [string]$url) {
    if ("$(Invoke-Git branch, --show-current)" -ne 'main') { throw 'Releases are made from the branch main.' }
    $open = @(Invoke-Git (@('status', '--porcelain', '--', '.') + ($ReleaseFiles | ForEach-Object { ":(exclude)$_" })))
    if ($open) { throw "Commit or remove these changes first, so that the release and the public source are the same:`n$($open -join "`n")" }
    $public = @{}
    foreach ($line in Invoke-Git ls-remote, $url, 'refs/heads/main', 'refs/tags/v*') { $hash, $name = $line -split "`t"; $public[$name] = $hash }
    foreach ($name in $public.Keys) {
        if ($name -match '^refs/tags/v(\d+\.\d+\.\d+)$' -and [version]$matches[1] -ge [version]$version) { throw "Version $($matches[1]) is already on GitHub. Players only take a higher one." }
    }
    $main = $public['refs/heads/main']
    if ($main -and $main -notin (Invoke-Git rev-list, HEAD)) { throw 'GitHub has commits that are not in this folder. Get them first: git pull' }
    Invoke-Git rev-parse, HEAD
}

# Commits the new version number and engine, puts main on GitHub and returns the public commit.
function Publish-Source([string]$version, [string]$url, [string]$builtFrom) {
    if ((Assert-Source $version $url) -ne $builtFrom) { throw 'The source was changed during the build. Start again.' }
    if (Invoke-Git (@('status', '--porcelain', '--') + $ReleaseFiles)) {
        Invoke-Git (@('add', '--all', '--') + $ReleaseFiles)
        Invoke-Git (@('commit', '--quiet', '-m', "Atom Player $version", '--') + $ReleaseFiles) | Out-Host
    }
    Invoke-Git push, --quiet, $url, 'HEAD:refs/heads/main' | Out-Host
    $commit = Invoke-Git rev-parse, HEAD
    if ("$(Invoke-Git ls-remote, $url, 'refs/heads/main')" -notlike "$commit*") { throw 'GitHub does not show the new commit. Nothing was released.' }
    $commit
}
