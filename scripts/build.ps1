# Configures and builds. Example: powershell -File scripts/build.ps1 -BuildDir build/release -Target AtomPlayer
# -Payload <file made by packer> goes into AtomPlayerSetup; package.ps1 does that.
param([string]$BuildDir = 'build/release', [string[]]$Target = @(), [string]$Config = 'Release', [string]$Payload = '')
$Target = @($Target | ForEach-Object { $_ -split "," } | Where-Object { $_ })   # -File passes "a,b" as one string
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
& "$PSScriptRoot\unpack-engine.ps1"
if (-not $env:VSCMD_VER) {
    $installer = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer"
    $vs = if (Test-Path "$installer\vswhere.exe") { & "$installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath }
    if (-not $vs) { throw 'Visual Studio 2022 or its Build Tools with "Desktop development with C++" is needed.' }
    $env:PATH += ";$installer"   # vcvars64.bat looks for vswhere there
    cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($matches[1])" -Value $matches[2] }
    }
}
foreach ($tool in 'cmake', 'ninja') {
    if (-not (Get-Command $tool -ErrorAction SilentlyContinue)) { throw "$tool is needed: install it, or add `"C++ CMake tools for Windows`" to Visual Studio." }
}
if ($Payload -or -not (Test-Path "$BuildDir/build.ninja")) {
    cmake -S . -B $BuildDir -G Ninja "-DCMAKE_BUILD_TYPE=$Config" "-DCMAKE_CXX_COMPILER=cl" "-DATOM_PAYLOAD=$Payload"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
$cmakeArgs = @('--build', $BuildDir); foreach ($t in $Target) { $cmakeArgs += @('--target', $t) }
cmake @cmakeArgs
exit $LASTEXITCODE
