# Tests the decisions of the publishing scripts, without network, key or any change to a repository:
#   powershell -NoProfile -ExecutionPolicy Bypass -File tests\setup_scripts.ps1
$ErrorActionPreference = 'Stop'
$scripts = Join-Path (Split-Path $PSScriptRoot -Parent) 'scripts'
. "$scripts\engine-choice.ps1"
. "$scripts\release-source.ps1"
$script:failures = 0

function Check([string]$what, $actual, $expected) {
    if ("$actual" -ceq "$expected") { "ok   $what"; return }
    "FAIL $what`n  is       '$actual'`n  expected '$expected'"
    $script:failures++
}
function ErrorOf([scriptblock]$action) { try { $null = & $action; 'no error' } catch { $_.Exception.Message } }

# --- Every script can be read ---
foreach ($file in Get-ChildItem $scripts -Filter *.ps1) {
    $errors = $null
    $null = [Management.Automation.Language.Parser]::ParseFile($file.FullName, [ref]$null, [ref]$errors)
    Check "$($file.Name) has no syntax errors" $errors.Count 0
}

# --- Version numbers: what the player reads ---
$pattern = (Get-Command "$scripts\publish.ps1").Parameters['Version'].Attributes.Where({ $_ -is [ValidatePattern] }).RegexPattern
foreach ($good in '1.0.1', '0.0.1', '10.20.30') { Check "version $good" ($good -match $pattern) $true }
foreach ($bad in '1.0.01', '01.0.1', '1.0', '1.0.1.2', 'v1.0.1', '1.0.1-beta') { Check "version $bad is refused" ($bad -match $pattern) $false }

# --- Choosing an engine build ---
$limit = [datetime]'2026-12-13T00:00:00Z'
function Asset($day, $created = '2026-12-01T10:00:00Z', $updated = $created) { @{ name = "mpv-dev-lgpl-x86_64-$day-git-abcdef1234.7z"; created_at = $created; updated_at = $updated } }
function Choose($releases) { (Select-EngineBuild ($releases | ConvertTo-Json -Depth 5 | ConvertFrom-Json) $limit.ToUniversalTime()).name -replace '^.*64-(\d+)-.*$', '$1' }
$old = '2026-12-01T12:00:00Z'; $fresh = '2026-12-18T12:00:00Z'
function Release($assets, $published = $old, $draft = $false, $prerelease = $false) { @{ draft = $draft; prerelease = $prerelease; published_at = $published; assets = @($assets) } }
Check 'the newest old build' (Choose @((Release (Asset 20261130)), (Release (Asset 20261201)))) '20261201'
Check 'not a fresh release' (Choose @((Release (Asset 20261130)), (Release (Asset 20261218) $fresh))) '20261130'
Check 'not a fresh file in an old release' (Choose @(, (Release @((Asset 20261130), (Asset 20261231 $fresh))))) '20261130'
Check 'not an old file that was replaced' (Choose @(, (Release @((Asset 20261130), (Asset 20261201 $old $fresh))))) '20261130'
Check 'nothing if there are only fresh files' (Choose @(, (Release (Asset 20261231 $fresh)))) ''
Check 'no drafts and previews' (Choose @((Release (Asset 20261201) $old $true), (Release (Asset 20261201) $old $false $true))) ''

# --- The source of a release. A pretend git writes down what it is asked and answers from $answers. ---
$answers = @{}
$asked = New-Object Collections.Generic.List[string]
function git {
    $command = ($args | Select-Object -Skip 4) -join ' '   # without -c safe.directory=... -C <folder>
    $asked.Add($command)
    $global:LASTEXITCODE = 0
    foreach ($start in $answers.Keys) { if ($command.StartsWith($start)) { return $answers[$start] } }
}
function Reset-Git {
    $asked.Clear()
    $answers.Clear()
    $answers['branch'] = 'main'
    $answers['rev-parse HEAD'] = 'c3'
    $answers['rev-list HEAD'] = 'c3', 'c2', 'c1'
    $answers['ls-remote url refs/heads/main'] = "c2`trefs/heads/main", "a1`trefs/tags/v1.0.0", "a1`trefs/tags/v1.0.0^{}"
}
Reset-Git
Check 'a clean folder can be released' (Assert-Source '1.0.1' 'url') 'c3'
Check 'open changes are looked for outside the release files' $asked[1] 'status --porcelain -- . :(exclude)VERSION :(exclude)third_party'
$answers['branch'] = 'autosave'
Check 'only from main' (ErrorOf { Assert-Source '1.0.1' 'url' }) 'Releases are made from the branch main.'
Reset-Git; $answers['status'] = ' M src/app/app.cpp'
Check 'not with open changes' ((ErrorOf { Assert-Source '1.0.1' 'url' }) -like 'Commit or remove these changes*src/app/app.cpp') $true
Reset-Git
foreach ($version in '1.0.0', '0.9.9') { Check "not $version again or later" (ErrorOf { Assert-Source $version 'url' }) 'Version 1.0.0 is already on GitHub. Players only take a higher one.' }
$answers['ls-remote url refs/heads/main'] = "ff`trefs/heads/main"
Check 'not behind GitHub' ((ErrorOf { Assert-Source '1.0.1' 'url' }) -like 'GitHub has commits that are not in this folder*') $true
$answers['ls-remote url refs/heads/main'] = $null
Check 'the first release of an empty GitHub page' (Assert-Source '1.0.0' 'url') 'c3'

Reset-Git
Check 'not if the source changed during the build' (ErrorOf { Publish-Source '1.0.1' 'url' 'c2' }) 'The source was changed during the build. Start again.'
Check 'and then nothing is published' (@($asked) -match '^(add|commit|push)').Count 0
Reset-Git; $answers['ls-remote url refs/heads/main'] = "c3`trefs/heads/main"; $answers['status --porcelain -- VERSION'] = ' M VERSION'
Check 'publishing gives the public commit' (Publish-Source '1.0.1' 'url' 'c3') 'c3'
Check 'it commits the release files only and puts main on GitHub' ((@($asked) -match '^(add|commit|push)') -join '; ') `
    'add --all -- VERSION third_party; commit --quiet -m Atom Player 1.0.1 -- VERSION third_party; push --quiet url HEAD:refs/heads/main'
Reset-Git; $answers['ls-remote url refs/heads/main'] = "c2`trefs/heads/main"
Check 'no release if GitHub does not show the commit' (ErrorOf { Publish-Source '1.0.1' 'url' 'c3' }) 'GitHub does not show the new commit. Nothing was released.'

"$script:failures failed"
exit [int]($script:failures -gt 0)
