# Install the taskbar-mode FxSound fork for the current user, next to (not over) the stock install.
#  - closes any running FxSound (stock or fork)
#  - backs up %APPDATA%\FxSound\FxSound.settings to FxSound.settings.bak-<timestamp>
#  - copies the fork build + factory presets to %LOCALAPPDATA%\Programs\FxSoundTaskbar
#  - turns on: start minimized, taskbar controls, launch on startup (pointing at the fork)
#  - starts the fork
# The stock FxSound in Program Files and its audio driver are left untouched. Undo: taskbar\uninstall.ps1
$ErrorActionPreference = 'Stop'
$root = Split-Path $PSScriptRoot -Parent
$build = Join-Path $root 'bin\x64'
if (-not (Test-Path (Join-Path $build 'FxSound.exe'))) { throw "Build the fork first: $build\FxSound.exe not found" }

$dest = Join-Path $env:LOCALAPPDATA 'Programs\FxSoundTaskbar'
$exe = Join-Path $dest 'FxSound.exe'

Get-Process FxSound -ErrorAction SilentlyContinue | Stop-Process -Force
Start-Sleep -Seconds 1

New-Item -ItemType Directory -Force $dest | Out-Null
Copy-Item (Join-Path $build 'FxSound.exe') $exe -Force
Copy-Item (Join-Path $build 'Factsoft') $dest -Recurse -Force

$settings = Join-Path $env:APPDATA 'FxSound\FxSound.settings'
if (Test-Path $settings) {
    $backup = "$settings.bak-$(Get-Date -Format yyyyMMdd-HHmmss)"
    Copy-Item $settings $backup
    Write-Host "Backed up settings to $backup"
    [xml]$xml = Get-Content $settings -Raw
    foreach ($pair in @(@('start_minimized', '1'), @('taskbar_strip', '1'), @('run_minimized', '1'))) {
        $node = $xml.PROPERTIES.VALUE | Where-Object { $_.name -eq $pair[0] }
        if ($null -eq $node) {
            $node = $xml.CreateElement('VALUE')
            $node.SetAttribute('name', $pair[0])
            [void]$xml.PROPERTIES.AppendChild($node)
        }
        $node.SetAttribute('val', $pair[1])
    }
    $xml.Save($settings)
}

Set-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -Name 'FxSound' -Value $exe

# Factsoft presets are found relative to the working directory.
Start-Process -FilePath $exe -WorkingDirectory $dest
Write-Host "FxSound (taskbar fork) installed to $exe, set to start with Windows, minimized, with taskbar controls."
