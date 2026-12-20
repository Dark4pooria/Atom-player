# Unpacks the pinned mpv engine into third_party/mpv after checking its SHA-256.
$ErrorActionPreference = 'Stop'
$tp = Join-Path (Split-Path $PSScriptRoot -Parent) 'third_party'
$pin = @{}; Get-Content "$tp\ENGINE.txt" | ForEach-Object { $k, $v = $_ -split '=', 2; $pin[$k] = $v }
$out = "$tp\mpv"
if ((Test-Path "$out\libmpv-2.dll") -and (Test-Path "$out\version.txt") -and ((Get-Content "$out\version.txt" -Raw).Trim() -eq $pin.id)) { return }
$archive = Join-Path $tp $pin.file
if (-not (Test-Path $archive)) { throw "The engine archive third_party\$($pin.file) is missing. It belongs to the source." }
$hash = (Get-FileHash $archive -Algorithm SHA256).Hash.ToLower()
if ($hash -ne $pin.sha256) { throw "Engine archive has the wrong SHA-256: $hash" }
if (Test-Path $out) { Remove-Item $out -Recurse -Force }
New-Item -ItemType Directory $out | Out-Null
$seven = Get-Command 7z -ErrorAction SilentlyContinue
if ($seven) { & $seven.Source x $archive "-o$out" -y | Out-Null } else { & "$env:SystemRoot\System32\tar.exe" -xf $archive -C $out }
if (-not (Test-Path "$out\libmpv-2.dll")) { throw 'Unpacking the engine failed' }
Set-Content "$out\version.txt" $pin.id -NoNewline -Encoding ascii
