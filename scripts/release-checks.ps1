# What package.ps1 decides: which tests this PC can run, and whether two builds are the same.

# Tests: name and arguments. LeftOut: what cannot run here, and why.
function Get-TestPlan([bool]$python, [bool]$ffmpeg, [bool]$clips) {
    $tests = [ordered]@{}
    $leftOut = @()
    foreach ($name in 'core_tests', 'setup_tests', 'app_tests', 'glass_tests') { $tests[$name] = @() }
    foreach ($name in 'setup_preview', 'ui_gallery', 'window_preview', 'app_preview', 'bars_preview') { $tests[$name] = @('--test') }
    if ($python) { $tests.updater_tests = @() } else { $leftOut += 'updater_tests (finding and checking updates): Python is missing' }
    if ($ffmpeg) { $tests.player_tests = @() } else { $leftOut += 'player_tests (playing, skipping): FFmpeg is missing in tools\ffmpeg' }
    if (-not $clips) { $leftOut += 'most of app_tests (the whole player, arrow keys): no clips. Set ATOM_MEDIA, or add FFmpeg and Python to make them' }
    @{ Tests = $tests; LeftOut = $leftOut }
}

# The same source always gives the same bytes. If it does not, the processor or the memory of this PC made a mistake.
function Assert-SameFile([string]$first, [string]$second) {
    $one, $other = $first, $second | ForEach-Object { (Get-FileHash $_ -Algorithm SHA256).Hash }
    if ($one -ne $other) { throw "Two builds of the same source gave different files, so one of them is damaged. Nothing was packaged. Start again; if this comes back, do not release from this PC.`n  $first`n  $second" }
}
