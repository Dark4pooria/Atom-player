# Shared by signing-key.ps1 and sign-update.ps1. ECDSA P-256; the private key is stored encrypted for this Windows account.
$ErrorActionPreference = 'Stop'
Add-Type -AssemblyName System.Core, System.Security
$KeyFolder = Join-Path $env:USERPROFILE 'Atom Player signing key'
$KeyFile = Join-Path $KeyFolder 'signing-key.dpapi'
$PublicKeyHeader = Join-Path (Split-Path $PSScriptRoot -Parent) 'src\core\update_keys.h'

function Read-PrivateBlob {
    if (-not (Test-Path $KeyFile)) { throw "No signing key in '$KeyFolder'. Restore your backup: scripts\signing-key.ps1 -Restore <backup file>" }
    [Security.Cryptography.ProtectedData]::Unprotect([IO.File]::ReadAllBytes($KeyFile), $null, 'CurrentUser')
}
function Save-PrivateBlob([byte[]]$Blob) {
    if (Test-Path $KeyFile) { throw "'$KeyFile' already exists and is never overwritten." }
    New-Item -ItemType Directory $KeyFolder -Force | Out-Null
    $me = [Security.Principal.WindowsIdentity]::GetCurrent().User.Value
    icacls $KeyFolder /inheritance:r /grant:r "*${me}:(OI)(CI)F" "*S-1-5-18:(OI)(CI)F" | Out-Null
    if ($LASTEXITCODE) { throw 'Could not protect the key folder' }
    [IO.File]::WriteAllBytes($KeyFile, [Security.Cryptography.ProtectedData]::Protect($Blob, $null, 'CurrentUser'))
}
function Open-SigningKey([byte[]]$Blob) {
    $key = [Security.Cryptography.CngKey]::Import($Blob, [Security.Cryptography.CngKeyBlobFormat]::EccPrivateBlob)
    $ecdsa = New-Object Security.Cryptography.ECDsaCng $key
    $ecdsa.HashAlgorithm = [Security.Cryptography.CngAlgorithm]::Sha256
    $ecdsa
}
# BCRYPT_ECCKEY_BLOB: 8 bytes header, then X, Y (public) and d (private), 32 bytes each.
function Get-PublicHex([byte[]]$Blob) { -join ($Blob[8..71] | ForEach-Object { $_.ToString('x2') }) }
function Get-HeaderKeys { @([regex]::Matches((Get-Content $PublicKeyHeader -Raw), '// ([0-9a-f]{128})') | ForEach-Object { $_.Groups[1].Value }) }
