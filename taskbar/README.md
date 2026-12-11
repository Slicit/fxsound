# FxSound taskbar mode

An unofficial fork of [FxSound](https://github.com/fxsound2/fxsound-app) (AGPL-3.0) that adds compact controls
to the Windows taskbar: a preset dropdown, an output device dropdown, and a button that opens the full FxSound window.
The full UI is unchanged and opens only when you ask for it.

The fork's changes are on the `taskbar-mode` branch. The audio driver, `audiopassthru/` and `dsp/` are not modified.

## What it adds

Both settings are under Settings → General, and both are **off by default**:

- **Start minimized to the system tray.** FxSound starts in the tray without opening its window.
- **Show preset and output controls on the taskbar.** Three small pills appear left of the notification area on the
  main monitor's taskbar:
  - Left-click the preset or output pill to open a list.
  - Click the gear pill to open or close the full window.
  - Right-click any pill to open FxSound or hide the controls.

Also changed:

- **Launch on startup** is shown on every Windows version, not only Windows 7.
- **Second launches:** starting FxSound again with `--preset` or `--output` no longer pops the main window open. A plain
  second launch still opens it.

## How the taskbar embedding works

Windows 11 removed taskbar toolbars (deskbands) and offers no API for third-party taskbar content. The controls are a
layered window made a child of the taskbar window (`Shell_TrayWnd`), the approach TrafficMonitor uses. This has three
effects:

- **Visibility:** the controls show, hide and move with the taskbar. Fullscreen games, auto-hide and DPI changes are
  handled by Windows.
- **Explorer restarts:** the controls re-attach within a second.
- **Fallback:** if attaching ever fails, the controls fall back to a floating window that hides while a fullscreen app
  on the main monitor has focus.

This relies on Windows internals, not a documented API, so a future Windows update could break it.

## Build

Requirements:

- Visual Studio 2026 Build Tools (toolset v145).
- [JUCE](https://github.com/juce-framework/JUCE) **9.0.6**, cloned to `deps/JUCE` next to this checkout:

```
<parent>/
  fxsound/        this repository
  deps/JUCE/      JUCE 9.0.6
```

Build command:

```powershell
MSBuild.exe fxsound\Project\FxSound_App.vcxproj -p:Configuration=Release -p:Platform=x64 -p:SolutionDir="<full path>\fxsound\Project\"
```

The build copies `FxSound.exe` to `bin\x64`.

## Install (current user)

FxSound itself, with its virtual audio driver, must be installed first from [fxsound.com](https://www.fxsound.com).

```powershell
powershell -NoProfile -ExecutionPolicy Bypass -File taskbar\install.ps1
```

The script:

- Closes FxSound.
- Backs up `%APPDATA%\FxSound\FxSound.settings`.
- Copies the build to `%LOCALAPPDATA%\Programs\FxSoundTaskbar`.
- Turns on start minimized, the taskbar controls and launch on startup.
- Starts FxSound.

The stock install in Program Files is left alone. `taskbar\uninstall.ps1` removes the fork again.
