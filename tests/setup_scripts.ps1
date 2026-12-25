# Tests the decisions of the publishing scripts, without network, key, build or any change to a repository:
#   powershell -NoProfile -ExecutionPolicy Bypass -File tests\setup_scripts.ps1
$ErrorActionPreference = 'Stop'
$scripts = Join-Path (Split-Path $PSScriptRoot -Parent) 'scripts'
. "$scripts\engine-choice.ps1"
. "$scripts\release-source.ps1"
. "$scripts\release-checks.ps1"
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

# --- Which tests run, and what is left out ---
$all = Get-TestPlan $true $true $true
Check 'with everything there, nothing is left out' $all.LeftOut.Count 0
Check 'every test program runs' (($all.Tests.Keys | Sort-Object) -join ' ') `
    'app_preview app_tests bars_preview core_tests glass_tests player_tests setup_preview setup_tests ui_gallery updater_tests window_preview'
$bare = Get-TestPlan $false $false $false
Check 'without Python, FFmpeg and clips three are named' (($bare.LeftOut | ForEach-Object { $_ -replace '^(most of )?(\w+).*$', '$2' }) -join ' ') 'updater_tests player_tests app_tests'
Check 'and the rest still runs' (($bare.Tests.Keys | Sort-Object) -join ' ') 'app_preview app_tests bars_preview core_tests glass_tests setup_preview setup_tests ui_gallery window_preview'

# publish.ps1 is only read here: it would ask for the key. What it calls, in its order:
$calls = [Management.Automation.Language.Parser]::ParseFile("$scripts\publish.ps1", [ref]$null, [ref]$null).FindAll({ $args[0] -is [Management.Automation.Language.CommandAst] }, $true) |
    ForEach-Object { $_.Extent.Text } | Where-Object { $_ -match 'package\.ps1|sign-update\.ps1' }
Check 'a release is packaged with all tests, and signed after that' (@($calls)[0] -like '*package.ps1" -AllTests' -and @($calls)[1] -like '*sign-update.ps1"*' -and @($calls).Count -eq 2) $true

# --- package.ps1 in a pretend project: a pretend build.ps1 copies one small program under every name it is asked for ---
$place = Join-Path ([IO.Path]::GetTempPath()) "atom-setup-scripts-$PID"
function Invoke-Package([string[]]$options, [string]$damaged, [string]$tools) {      # tools: a folder with a pretend Python and clips
    foreach ($old in 'dist', 'build', 'third_party', 'damaged.txt', 'built.txt') { if (Test-Path "$place\$old") { Remove-Item "$place\$old" -Recurse -Force } }
    if ($damaged) { Set-Content "$place\damaged.txt" $damaged -NoNewline }
    $before = $env:PATH, $env:ATOM_MEDIA
    $env:PATH = "$tools;$env:SystemRoot\System32;$env:SystemRoot\System32\WindowsPowerShell\v1.0"      # no real Python
    $env:ATOM_MEDIA = if ($tools) { $tools }
    $ErrorActionPreference = 'Continue'
    try { $text = (& powershell -NoProfile -ExecutionPolicy Bypass -File "$place\scripts\package.ps1" @options 2>&1 | Out-String) -replace '\s+', ' ' }
    finally { $env:PATH, $env:ATOM_MEDIA = $before }
    @{ Failed = $LASTEXITCODE -ne 0; Text = $text; Setups = @(Get-ChildItem "$place\dist" -ErrorAction SilentlyContinue).Count; Built = Test-Path "$place\built.txt" }
}
try {
    foreach ($folder in 'scripts', 'tests', 'assets', 'licenses') { $null = New-Item -ItemType Directory "$place\$folder" -Force }
    Copy-Item "$scripts\package.ps1", "$scripts\release-checks.ps1" "$place\scripts"
    foreach ($file in 'assets\atom-file.ico', 'licenses\one.txt', 'THIRD-PARTY-NOTICES.txt', 'tests\setup_scripts.ps1') { Set-Content "$place\$file" '' }
    Set-Content "$place\VERSION" '1.2.3'
    Add-Type -OutputAssembly "$place\any.exe" -OutputType ConsoleApplication -TypeDefinition @'
class Any {
    static int Main(string[] rest) {
        string name = System.IO.Path.GetFileNameWithoutExtension(System.Environment.GetCommandLineArgs()[0]);
        if (name == "packer") System.IO.File.Copy(rest[0] + "\\AtomPlayer.exe", rest[1]);
        else if (name == "python") System.Console.WriteLine("42");
        else System.Console.WriteLine("ran " + name);
        if (name == "core_tests") System.Console.WriteLine("skip a_link_is_refused\nok   skip_works\n2 tests, 0 failed, 1 skipped");
        if (name == "updater_tests") return System.IO.File.Exists("no-server.txt") ? 77 : 0;
        return name == "app_tests" && System.Environment.GetEnvironmentVariable("ATOM_MEDIA") == null ? 77 : 0;
    }
}
'@
    Set-Content "$place\scripts\build.ps1" @'
param([string]$BuildDir, [string]$Target, [string]$Payload)
$null = New-Item -ItemType Directory $BuildDir, third_party\mpv -Force
Set-Content built.txt, third_party\ENGINE.txt, third_party\mpv\libmpv-2.dll, third_party\mpv\version.txt 'x'
foreach ($name in $Target -split ',') {
    $bytes = [IO.File]::ReadAllBytes("$PWD\any.exe")
    if ($BuildDir -like '*-again' -and (Test-Path damaged.txt) -and (Get-Content damaged.txt) -eq $name) { $bytes[-1] = $bytes[-1] -bxor 4 }
    [IO.File]::WriteAllBytes("$PWD\$BuildDir\$name.exe", $bytes)
}
exit 0
'@
    $run = Invoke-Package
    Check 'packaging works without Python, FFmpeg and clips' "$($run.Failed) $($run.Setups)" 'False 1'
    Check 'it runs what it can' ($run.Text -like '*ran core_tests*ran app_tests*ran app_preview*') $true
    Check 'and names the rest' ($run.Text -like '*These tests were left out:*updater_tests*player_tests*most of app_tests*') $true
    Check 'the second build is gone' (Test-Path "$place\build\package-again") $false
    $run = Invoke-Package '-AllTests'
    Check 'a release stops before the build if tests would be left out' "$($run.Failed) $($run.Built) $($run.Setups)" 'True False 0'
    Check 'and says which' ($run.Text -like '*A release needs every test*updater_tests*player_tests*most of app_tests*') $true
    $run = Invoke-Package '-AllTests', '-SkipTests'
    Check 'nor can they be skipped' "$($run.Failed) $($run.Built) $($run.Setups)" 'True False 0'
    Check 'tests that skip themselves are counted' ($(Invoke-Package).Text -like '*Tests that skipped themselves: 1 (a_link_is_refused)*') $true

    $null = New-Item -ItemType Directory "$place\tools\ffmpeg\bin", "$place\have" -Force
    foreach ($program in 'tools\ffmpeg\bin\ffmpeg.exe', 'tools\ffmpeg\bin\ffprobe.exe', 'have\python.exe') { Copy-Item "$place\any.exe" "$place\$program" }
    Set-Content "$place\have\media.json" ''
    $run = Invoke-Package '-AllTests' '' "$place\have"
    Check 'a release runs every test program' "$($run.Failed) $($run.Setups) $($run.Text -like '*ran updater_tests*' -and $run.Text -like '*ran player_tests*All test programs ran*')" 'False 1 True'
    Check 'a test that skips itself does not stop it, but is named' ($run.Text -like '*Tests that skipped themselves: 1 (a_link_is_refused)*') $true
    Set-Content "$place\no-server.txt" ''
    $run = Invoke-Package '-AllTests' '' "$place\have"
    Check 'a release stops if the updater tests could not run' "$($run.Failed) $($run.Setups) $($run.Text -like '*updater_tests.exe failed with exit code 77*')" 'True 0 True'

    foreach ($name in 'AtomPlayer', 'AtomPlayerSetup') {
        $run = Invoke-Package '-SkipTests' $name
        Check "one wrong bit in $name.exe stops everything" "$($run.Failed) $($run.Built) $($run.Setups)" 'True True 0'
        Check 'with a clear message' ($run.Text -like '*Two builds of the same source gave different files*') $true
    }
}
finally { if (Test-Path $place) { Remove-Item $place -Recurse -Force } }

"$script:failures failed"
exit [int]($script:failures -gt 0)
