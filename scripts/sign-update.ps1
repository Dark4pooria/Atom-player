# Writes the signed AtomPlayer-<version>.update next to AtomPlayer-Setup-<version>.exe.
param([Parameter(Mandatory)][string]$Setup)
. "$PSScriptRoot\signing-common.ps1"
$file = Get-Item $Setup
if ($file.Name -notmatch '^AtomPlayer-Setup-((?:0|[1-9]\d*)(?:\.(?:0|[1-9]\d*)){2})\.exe$') { throw "Unexpected file name '$($file.Name)'" }
$version = $matches[1]
$blob = Read-PrivateBlob
if ((Get-HeaderKeys) -notcontains (Get-PublicHex $blob)) { throw 'This key does not match src\core\update_keys.h: players would refuse the update.' }
$hash = (Get-FileHash $file.FullName -Algorithm SHA256).Hash.ToLower()
$text = "atom-player-update 1`nversion=$version`nfile=$($file.Name)`nsize=$($file.Length)`nsha256=$hash`n"
$bytes = [Text.Encoding]::ASCII.GetBytes($text)
$ecdsa = Open-SigningKey $blob
$signature = $ecdsa.SignData($bytes)
if (-not $ecdsa.VerifyData($bytes, $signature)) { throw 'The new signature does not verify' }
$out = Join-Path $file.DirectoryName "AtomPlayer-$version.update"
[IO.File]::WriteAllText($out, $text + 'signature=' + [Convert]::ToBase64String($signature) + "`n")
"Signed: $out"
