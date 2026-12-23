# Downloads the pinned build tools into the project folder. Nothing is installed in Windows.
$ErrorActionPreference = 'Stop'
$ProgressPreference = 'SilentlyContinue'
$root = Split-Path $PSScriptRoot
$node = '24.24.0'
$webview = '1.0.3485.44'

New-Item -ItemType Directory -Force "$root/.tools/nuget", "$root/.cache", "$root/userdata" | Out-Null

function Get-Checked([string]$Url, [string]$File, [string]$Sha256) {
    Invoke-WebRequest $Url -OutFile $File
    $actual = (Get-FileHash $File -Algorithm SHA256).Hash
    if ($actual -ne $Sha256) { Remove-Item $File; throw "Wrong checksum for $Url" }
}

if (-not (Test-Path "$root/.tools/node/node.exe")) {
    $zip = "$root/.cache/node.zip"
    Get-Checked "https://nodejs.org/dist/v$node/node-v$node-win-x64.zip" $zip '97cde0e6f2bfc44422cdb37ea507ca06f257b8bd70852ee532d44684e46561fc'
    & "$env:SystemRoot\System32\tar.exe" -xf $zip -C "$root/.tools"
    Rename-Item "$root/.tools/node-v$node-win-x64" 'node'
    Remove-Item $zip
}

$package = "$root/.tools/nuget/Microsoft.Web.WebView2.$webview"
if (-not (Test-Path "$package/build/native/x64/WebView2LoaderStatic.lib")) {
    $zip = "$root/.cache/webview2.zip"
    Get-Checked "https://api.nuget.org/v3-flatcontainer/microsoft.web.webview2/$webview/microsoft.web.webview2.$webview.nupkg" $zip 'bc09150b179246ac90189649b13be8e6b11b3ac200e817e18df106e1f3cf489e'
    New-Item -ItemType Directory -Force $package | Out-Null
    & "$env:SystemRoot\System32\tar.exe" -xf $zip -C $package
    Remove-Item $zip
}

git -C $root config --local core.hooksPath scripts/hooks
git -C $root submodule update --init --depth 1
if ($LASTEXITCODE) { throw 'The JUCE submodule did not update.' }
Write-Host 'Setup is complete.'
