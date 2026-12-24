# Copies the tested app to bin/ and adds it to the Start menu, so Windows Search finds it.
# The copy in bin/ stays the same while a new version is built. Run it again to update.
param([switch]$NoShortcut)
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot
$from = "$root/build/app/moodfield_artefacts/Release"
$bin = "$root/bin"
New-Item -ItemType Directory -Force $bin | Out-Null

# Windows can rename a program that runs, but not overwrite it. The open app stays as it is until it closes.
Get-ChildItem $bin -Filter '*.old-*' | ForEach-Object { try { Remove-Item $_ -Force -ErrorAction Stop } catch { } }
foreach ($name in 'moodfield-scanner.exe', 'Moodfield.exe') {
    Copy-Item "$from/$name" "$bin/$name.new" -Force
    if (Test-Path "$bin/$name") { Rename-Item "$bin/$name" "$name.old-$(Get-Date -Format yyyyMMddHHmmss)" }
    Rename-Item "$bin/$name.new" $name
}
Write-Output 'The app is in bin.'

if (-not $NoShortcut) {
    $file = Join-Path ([Environment]::GetFolderPath('Programs')) 'Moodfield.lnk'
    $link = (New-Object -ComObject WScript.Shell).CreateShortcut($file)
    $link.TargetPath = (Resolve-Path "$bin/Moodfield.exe").Path
    $link.WorkingDirectory = (Resolve-Path $root).Path
    $link.Description = 'Ambient instrument'
    $link.Save()
    Write-Output 'Moodfield is in the Start menu.'
}
