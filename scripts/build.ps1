# Builds the screen, the core tests and the app, then runs the core tests.
param([ValidateSet('Release', 'Debug')][string]$Config = 'Release', [switch]$CoreOnly)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$build = "$root/build"

# Temporary files and caches stay in the project folder.
New-Item -ItemType Directory -Force "$root/.cache/tmp" | Out-Null
$env:TEMP = $env:TMP = (Resolve-Path "$root/.cache/tmp").Path

$vswhere = Join-Path ([Environment]::GetFolderPath('ProgramFilesX86')) 'Microsoft Visual Studio/Installer/vswhere.exe'
$vs = & $vswhere -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
$cmake = "$vs/Common7/IDE/CommonExtensions/Microsoft/CMake/CMake/bin/cmake.exe"
if (-not (Test-Path $cmake)) { $cmake = (Get-Command cmake).Source }

if (-not $CoreOnly) {
    $env:Path = "$root/.tools/node;$env:Path"
    Push-Location "$root/ui"
    try {
        if (-not (Test-Path node_modules) -or (Get-Item package-lock.json).LastWriteTime -gt (Get-Item node_modules).LastWriteTime) {
            npm ci
            if ($LASTEXITCODE) { throw 'npm ci failed' }
            (Get-Item node_modules).LastWriteTime = Get-Date
        }
        npm run build
        if ($LASTEXITCODE) { throw 'The screen build failed' }
    } finally { Pop-Location }
}

$app = if ($CoreOnly) { 'OFF' } else { 'ON' }
& $cmake -S $root -B $build -A x64 "-DMOODFIELD_BUILD_APP=$app"
if ($LASTEXITCODE) { throw 'CMake failed' }
& $cmake --build $build --config $Config --parallel
if ($LASTEXITCODE) { throw 'The build failed' }
& (Join-Path (Split-Path $cmake) 'ctest.exe') --test-dir $build -C $Config --output-on-failure
if ($LASTEXITCODE) { throw 'The tests failed' }
