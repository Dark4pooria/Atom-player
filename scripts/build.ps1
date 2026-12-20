# Configures and builds. Example: powershell -File scripts/build.ps1 -BuildDir build/release -Target AtomPlayer
param([string]$BuildDir = 'build/release', [string[]]$Target = @(), [string]$Config = 'Release')
$Target = @($Target | ForEach-Object { $_ -split "," } | Where-Object { $_ })   # -File passes "a,b" as one string
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
Set-Location $root
& "$PSScriptRoot\unpack-engine.ps1"
if (-not $env:VSCMD_VER) {
    $vswhere = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
    $vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
    if (-not $vs) { throw 'Visual Studio C++ Build Tools not found' }
    cmd /c "`"$vs\VC\Auxiliary\Build\vcvars64.bat`" >nul && set" | ForEach-Object {
        if ($_ -match '^([^=]+)=(.*)$') { Set-Item -Path "env:$($matches[1])" -Value $matches[2] }
    }
}
if (-not (Test-Path "$BuildDir/build.ninja")) {
    cmake -S . -B $BuildDir -G Ninja "-DCMAKE_BUILD_TYPE=$Config" "-DCMAKE_CXX_COMPILER=cl"
    if ($LASTEXITCODE) { exit $LASTEXITCODE }
}
$cmakeArgs = @('--build', $BuildDir); foreach ($t in $Target) { $cmakeArgs += @('--target', $t) }
cmake @cmakeArgs
exit $LASTEXITCODE
