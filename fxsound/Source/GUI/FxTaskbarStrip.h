/*
FxSound
Copyright (C) 2025  FxSound LLC

This program is free software: you can redistribute it and/or modify
it under the terms of the GNU Affero General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU Affero General Public License for more details.

You should have received a copy of the GNU Affero General Public License
along with this program.  If not, see <http://www.gnu.org/licenses/>.
*/

#ifndef FXTASKBARSTRIP_H
#define FXTASKBARSTRIP_H

#include <JuceHeader.h>
#include "FxModel.h"

//==============================================================================
/*
    Compact Preset / Output / window controls embedded in the Windows taskbar (main monitor), left of the
    notification area.

    Windows 11 has no API for taskbar toolbars (deskbands were removed), so the strip is a layered Win32
    window made a *child* of the taskbar window (Shell_TrayWnd), the approach TrafficMonitor uses. As a child
    it shows, hides and moves exactly with the taskbar: fullscreen apps, auto-hide and multiple monitors are
    handled by Windows. If Explorer restarts, the taskbar (and with it our child) is destroyed; the timer
    re-embeds into the new taskbar. If embedding fails, it falls back to a floating topmost window.

    Drawn with JUCE Graphics into an ARGB image and pushed with UpdateLayeredWindow, so only the pills are
    visible. Lists open as native Windows menus.
    Enabled with the "Show preset and output controls on the taskbar" setting (off by default).
*/
class FxTaskbarStrip : public FxModel::Listener, private Timer
{
public:
    FxTaskbarStrip();
    ~FxTaskbarStrip() override;

    void modelChanged(FxModel::Event model_event) override;

private:
    enum Pill { None = -1, PresetPill = 0, OutputPill = 1, WindowPill = 2, NumPills = 3 };

    // Logical (96 dpi) sizes; scaled by the taskbar's DPI.
    static constexpr int PILL_HEIGHT = 30;
    static constexpr int PRESET_WIDTH = 104;
    static constexpr int OUTPUT_WIDTH = 140;
    static constexpr int WINDOW_WIDTH = 30;
    static constexpr int GAP = 4;
    static constexpr int PAD = 4;
    static constexpr int TOTAL_WIDTH = PAD + PRESET_WIDTH + GAP + OUTPUT_WIDTH + GAP + WINDOW_WIDTH + PAD;

    void timerCallback() override;
    void update();
    bool createStripWindow();
    void destroyStripWindow();
    void place();
    void render();
    void paintPills(Graphics& g, int logical_height);
    juce::Rectangle<int> getPillBounds(int pill, int logical_height) const;
    int pillAt(int physical_x, int physical_y) const;
    float getScale() const;
    void showList(int pill);
    void showContextMenu();
    bool isFocusedFullscreenOnMainMonitor() const;  // only used by the floating fallback
    static bool isSystemLightTheme();

    void onMouseMove(int x, int y);
    void onMouseLeave();
    void onMouseDown(int x, int y);
    void onMouseUp(int x, int y);

    friend struct FxTaskbarStripWin32;  // window procedure lives in the .cpp (keeps windows.h out of here)

    void* hwnd_ = nullptr;          // HWND of the strip (child of the taskbar when embedded_)
    void* menu_owner_ = nullptr;    // HWND: hidden top-level window that owns our popup menus
    void* parent_ = nullptr;        // HWND of the taskbar we are embedded in
    bool embedded_ = false;
    int width_ = 0;
    int height_ = 0;
    int hover_ = None;
    int down_ = None;
    bool tracking_ = false;
    bool light_ = false;
    bool shown_ = false;
    bool in_menu_ = false;
    bool logged_render_failure_ = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(FxTaskbarStrip)
};

#endif
