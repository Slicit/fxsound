# Remove the taskbar-mode fork: stop it, drop its startup entry and installed copy. The stock FxSound is untouched;
# restore settings from %APPDATA%\FxSound\FxSound.settings.bak-* if wanted.
Get-Process FxSound -ErrorAction SilentlyContinue | Where-Object { $_.Path -like '*FxSoundTaskbar*' } | Stop-Process -Force
$run = (Get-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -ErrorAction SilentlyContinue).FxSound
if ($run -like '*FxSoundTaskbar*') { Remove-ItemProperty 'HKCU:\Software\Microsoft\Windows\CurrentVersion\Run' -Name 'FxSound' }
Remove-Item (Join-Path $env:LOCALAPPDATA 'Programs\FxSoundTaskbar') -Recurse -Force -ErrorAction SilentlyContinue
Write-Host 'FxSound taskbar fork removed.'
