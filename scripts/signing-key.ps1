# Your update signing key. Players only install updates signed with it.
#   -New               creates the key (once) and writes the public half to src\core\update_keys.h
#   -Backup <file>     writes a copy protected by a password you choose; keep it off this PC
#   -Restore <file>    brings the key back on this or another PC
#   (nothing)          shows whether the key is here and matches the program
param([switch]$New, [string]$Backup, [string]$Restore, [Security.SecureString]$Password)
. "$PSScriptRoot\signing-common.ps1"
$Iterations = 600000

function Read-Password([switch]$Twice) {
    if ($Password) { return $Password }
    $first = Read-Host 'Password for the backup (at least 12 characters)' -AsSecureString
    if ($Twice) {
        if ($first.Length -lt 12) { throw 'Please use at least 12 characters.' }
        $second = Read-Host 'Same password again' -AsSecureString
        if ((ConvertTo-Plain $first) -cne (ConvertTo-Plain $second)) { throw 'The two passwords are different.' }
    }
    $first
}
function ConvertTo-Plain([Security.SecureString]$Secure) { (New-Object Net.NetworkCredential '', $Secure).Password }
function Get-BackupKeys([Security.SecureString]$Secure, [byte[]]$Salt, [int]$Rounds) {
    $kdf = New-Object Security.Cryptography.Rfc2898DeriveBytes (ConvertTo-Plain $Secure), $Salt, $Rounds, ([Security.Cryptography.HashAlgorithmName]::SHA256)
    @{ Aes = $kdf.GetBytes(32); Mac = $kdf.GetBytes(32) }
}
function Get-Mac([byte[]]$Key, [byte[]]$Salt, [byte[]]$Iv, [byte[]]$Data) {
    $hmac = New-Object Security.Cryptography.HMACSHA256 (, $Key)
    [Convert]::ToBase64String($hmac.ComputeHash([byte[]]($Salt + $Iv + $Data)))
}

if ($New) {
    if (Test-Path $KeyFile) { throw "A key already exists in '$KeyFolder'. A new one would lock out all installed players." }
    if ((Test-Path $PublicKeyHeader) -and (Get-HeaderKeys)) { throw 'The program already has a public key. Restore your backup with -Restore instead.' }
    $parameters = New-Object Security.Cryptography.CngKeyCreationParameters
    $parameters.ExportPolicy = [Security.Cryptography.CngExportPolicies]::AllowPlaintextExport
    $key = [Security.Cryptography.CngKey]::Create([Security.Cryptography.CngAlgorithm]::ECDsaP256, [NullString]::Value, $parameters)   # no name: never kept in the Windows key store
    $blob = $key.Export([Security.Cryptography.CngKeyBlobFormat]::EccPrivateBlob)
    Save-PrivateBlob $blob
    $hex = Get-PublicHex $blob
    $rows = for ($i = 0; $i -lt 128; $i += 32) { '    ' + ((0..15 | ForEach-Object { '0x' + $hex.Substring($i + 2 * $_, 2) }) -join ', ') + ',' }
    $text = @('// Public keys that may sign updates. Written by scripts/signing-key.ps1. To replace a key, add the new one here,',
        '// publish that version with the old key, and only then retire the old one.', '#pragma once', '#include "core/update_manifest.h"', '',
        'namespace atom {', 'inline constexpr PublicKey kUpdateKeys[] = {{', "    // $hex") + $rows + @('}};', '}  // namespace atom', '')
    [IO.File]::WriteAllText($PublicKeyHeader, ($text -join "`n"))
    "Key created in '$KeyFolder'. Public key written to src\core\update_keys.h."
}
elseif ($Backup) {
    $folder = Split-Path $Backup -Parent
    if ($folder -and -not (Test-Path -LiteralPath $folder -PathType Container)) { throw "The folder '$folder' does not exist. Nothing was written; please choose another one." }
    if (Test-Path -LiteralPath $Backup) { throw "'$Backup' already exists." }
    $blob = Read-PrivateBlob
    $random = [Security.Cryptography.RandomNumberGenerator]::Create()
    $salt = New-Object byte[] 32; $random.GetBytes($salt); $iv = New-Object byte[] 16; $random.GetBytes($iv)
    $keys = Get-BackupKeys (Read-Password -Twice) $salt $Iterations
    $aes = [Security.Cryptography.Aes]::Create(); $aes.Key = $keys.Aes; $aes.IV = $iv
    $data = $aes.CreateEncryptor().TransformFinalBlock($blob, 0, $blob.Length)
    [ordered]@{ what = 'Atom Player signing key backup'; kdf = 'PBKDF2-SHA256'; iterations = $Iterations; cipher = 'AES-256-CBC, HMAC-SHA256'
        salt = [Convert]::ToBase64String($salt); iv = [Convert]::ToBase64String($iv); data = [Convert]::ToBase64String($data)
        mac = Get-Mac $keys.Mac $salt $iv $data } | ConvertTo-Json | Set-Content -LiteralPath $Backup -Encoding ascii
    $written = Get-Content -LiteralPath $Backup -Raw | ConvertFrom-Json
    $readBack = $aes.CreateDecryptor().TransformFinalBlock([Convert]::FromBase64String($written.data), 0, $data.Length)
    if ((Get-PublicHex $readBack) -ne (Get-PublicHex $blob)) { throw "The backup could not be read back. Do not rely on '$Backup'." }
    "Backup written to '$Backup' and checked. Keep it and its password somewhere safe, not only on this PC."
}
elseif ($Restore) {
    $file = Get-Content $Restore -Raw | ConvertFrom-Json
    $salt = [Convert]::FromBase64String($file.salt); $iv = [Convert]::FromBase64String($file.iv); $data = [Convert]::FromBase64String($file.data)
    $keys = Get-BackupKeys (Read-Password) $salt $file.iterations
    if ((Get-Mac $keys.Mac $salt $iv $data) -cne $file.mac) { throw 'Wrong password, or the backup is damaged.' }
    $aes = [Security.Cryptography.Aes]::Create(); $aes.Key = $keys.Aes; $aes.IV = $iv
    Save-PrivateBlob ($aes.CreateDecryptor().TransformFinalBlock($data, 0, $data.Length))
    "Key restored to '$KeyFolder'."
}
else {
    $hex = Get-PublicHex (Read-PrivateBlob)
    if ((Get-HeaderKeys) -contains $hex) { 'Signing key found. It matches the public key in the program.' }
    else { throw 'The signing key on this PC does not match src\core\update_keys.h: players would refuse its updates.' }
}
