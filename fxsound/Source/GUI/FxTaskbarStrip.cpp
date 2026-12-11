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

#include "FxTaskbarStrip.h"
#include "FxController.h"

#include <windows.h>
#include <windowsx.h>

namespace
{
    constexpr wchar_t STRIP_CLASS[] = L"FxSoundTaskbarStrip";
    constexpr wchar_t MENU_OWNER_CLASS[] = L"FxSoundTaskbarStripMenuOwner";

    const String& iconFace()
    {
        static const String face = Font::findAllTypefaceNames().contains("Segoe Fluent Icons") ? "Segoe Fluent Icons" : "Segoe MDL2 Assets";
        return face;
    }

    const String& textFace()
    {
        static const String face = Font::findAllTypefaceNames().contains("Segoe UI Variable Text") ? "Segoe UI Variable Text" : "Segoe UI";
        return face;
    }

    String glyph(juce_wchar c) { return String::charToString(c); }

    // FRAGILE-OK: uxtheme ordinals 135 (SetPreferredAppMode) and 136 (FlushMenuThemes) are undocumented. They make the
    // native popup menus follow the taskbar's light/dark theme; if they are missing we get the default (light) menu.
    void applyMenuTheme(bool light)
    {
        static HMODULE ux = LoadLibraryW(L"uxtheme.dll");
        if (ux == nullptr)
        {
            return;
        }
        using SetPreferredAppMode = int(WINAPI*)(int);
        using FlushMenuThemes = void(WINAPI*)();
        auto set_mode = reinterpret_cast<SetPreferredAppMode>(GetProcAddress(ux, MAKEINTRESOURCEA(135)));
        auto flush = reinterpret_cast<FlushMenuThemes>(GetProcAddress(ux, MAKEINTRESOURCEA(136)));
        if (set_mode != nullptr)
        {
            set_mode(light ? 3 : 2); // ForceLight : ForceDark
        }
        if (flush != nullptr)
        {
            flush();
        }
    }

    HWND taskbarWindow() { return FindWindowW(L"Shell_TrayWnd", nullptr); }

    void log(const String& message)
    {
        FxController::getInstance().logMessage("Taskbar controls: " + message);
    }
}

//==============================================================================
struct FxTaskbarStripWin32
{
    static LRESULT CALLBACK windowProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
    {
        auto* strip = reinterpret_cast<FxTaskbarStrip*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (strip == nullptr)
        {
            return DefWindowProcW(hwnd, msg, wparam, lparam);
        }

        switch (msg)
        {
        case WM_MOUSEACTIVATE:
            return MA_NOACTIVATE;
        case WM_MOUSEMOVE:
            strip->onMouseMove(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
            return 0;
        case WM_MOUSELEAVE:
            strip->onMouseLeave();
            return 0;
        case WM_LBUTTONDOWN:
            strip->onMouseDown(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
            return 0;
        case WM_LBUTTONUP:
            strip->onMouseUp(GET_X_LPARAM(lparam), GET_Y_LPARAM(lparam));
            return 0;
        case WM_RBUTTONUP:
            strip->showContextMenu();
            return 0;
        case WM_DESTROY:
            // Also reached when Explorer restarts and destroys the taskbar we live in: forget the handle so the
            // timer creates and embeds a new window.
            if (strip->hwnd_ == hwnd)
            {
                strip->hwnd_ = nullptr;
                strip->parent_ = nullptr;
                strip->shown_ = false;
                strip->width_ = 0;
            }
            SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
            return 0;
        default:
            break;
        }
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }

    // Hidden top-level window: owns the popup menus (a child window cannot be foreground) and receives
    // theme / display broadcasts, which only top-level windows get.
    static LRESULT CALLBACK menuOwnerProc(HWND hwnd, UINT msg, WPARAM wparam, LPARAM lparam)
    {
        auto* strip = reinterpret_cast<FxTaskbarStrip*>(GetWindowLongPtrW(hwnd, GWLP_USERDATA));
        if (strip != nullptr && (msg == WM_SETTINGCHANGE || msg == WM_DISPLAYCHANGE || msg == WM_DPICHANGED))
        {
            strip->light_ = FxTaskbarStrip::isSystemLightTheme();
            strip->width_ = 0; // force a re-render at the new size / theme
            strip->update();
            return 0;
        }
        return DefWindowProcW(hwnd, msg, wparam, lparam);
    }

    static void registerClasses()
    {
        static bool registered = false;
        if (registered)
        {
            return;
        }
        WNDCLASSEXW strip { sizeof(strip) };
        strip.lpfnWndProc = windowProc;
        strip.hInstance = GetModuleHandleW(nullptr);
        strip.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        strip.lpszClassName = STRIP_CLASS;
        WNDCLASSEXW owner { sizeof(owner) };
        owner.lpfnWndProc = menuOwnerProc;
        owner.hInstance = GetModuleHandleW(nullptr);
        owner.lpszClassName = MENU_OWNER_CLASS;
        registered = RegisterClassExW(&strip) != 0 && RegisterClassExW(&owner) != 0;
    }
};

//==============================================================================
FxTaskbarStrip::FxTaskbarStrip()
{
    light_ = isSystemLightTheme();
    FxTaskbarStripWin32::registerClasses();

    auto owner = CreateWindowExW(WS_EX_TOOLWINDOW, MENU_OWNER_CLASS, L"FxSound taskbar controls menu", WS_POPUP,
                                 0, 0, 0, 0, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    menu_owner_ = owner;
    if (owner != nullptr)
    {
        SetWindowLongPtrW(owner, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    }

    FxModel::getModel().addListener(this);
    update();
    startTimer(1000);
}

FxTaskbarStrip::~FxTaskbarStrip()
{
    stopTimer();
    FxModel::getModel().removeListener(this);
    destroyStripWindow();
    if (menu_owner_ != nullptr)
    {
        SetWindowLongPtrW(static_cast<HWND>(menu_owner_), GWLP_USERDATA, 0);
        DestroyWindow(static_cast<HWND>(menu_owner_));
    }
}

bool FxTaskbarStrip::createStripWindow()
{
    auto tray = taskbarWindow();

    // Created as a popup, then re-parented: CreateWindowEx with a parent from another process is refused.
    auto hwnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, STRIP_CLASS,
                                L"FxSound taskbar controls", WS_POPUP, 0, 0, 1, 1, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    if (hwnd == nullptr)
    {
        log("could not create window, error " + String((int)GetLastError()));
        return false;
    }
    SetWindowLongPtrW(hwnd, GWLP_USERDATA, reinterpret_cast<LONG_PTR>(this));
    hwnd_ = hwnd;
    width_ = 0;
    shown_ = false;
    embedded_ = false;

    // FRAGILE-OK: making our window a child of Explorer's taskbar (cross-process SetParent) is not an official API.
    // It is the only way to sit *in* the Windows 11 taskbar; if it stops working we fall back to a floating window.
    if (tray != nullptr)
    {
        auto style = GetWindowLongPtrW(hwnd, GWL_STYLE);
        SetWindowLongPtrW(hwnd, GWL_STYLE, (style & ~static_cast<LONG_PTR>(WS_POPUP)) | WS_CHILD | WS_CLIPSIBLINGS);
        if (SetParent(hwnd, tray) != nullptr || GetParent(hwnd) == tray)
        {
            embedded_ = true;
            parent_ = tray;
            log("embedded in the taskbar");
        }
        else
        {
            log("could not embed in the taskbar, error " + String((int)GetLastError()) + "; using a floating window");
            SetWindowLongPtrW(hwnd, GWL_STYLE, style);
        }
    }

    if (!embedded_)
    {
        SetWindowLongPtrW(hwnd, GWL_EXSTYLE, GetWindowLongPtrW(hwnd, GWL_EXSTYLE) | WS_EX_TOPMOST);
    }
    SetWindowPos(hwnd, nullptr, 0, 0, 0, 0, SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER | SWP_NOACTIVATE | SWP_FRAMECHANGED);
    return true;
}

void FxTaskbarStrip::destroyStripWindow()
{
    if (hwnd_ != nullptr)
    {
        auto hwnd = static_cast<HWND>(hwnd_);
        SetWindowLongPtrW(hwnd, GWLP_USERDATA, 0);
        if (IsWindow(hwnd))
        {
            DestroyWindow(hwnd);
        }
    }
    hwnd_ = nullptr;
    parent_ = nullptr;
    shown_ = false;
    embedded_ = false;
}

bool FxTaskbarStrip::isSystemLightTheme()
{
    DWORD value = 0;
    DWORD size = sizeof(value);
    auto result = RegGetValueW(HKEY_CURRENT_USER, L"Software\\Microsoft\\Windows\\CurrentVersion\\Themes\\Personalize",
                               L"SystemUsesLightTheme", RRF_RT_REG_DWORD, nullptr, &value, &size);
    return result == ERROR_SUCCESS && value != 0;
}

// Floating fallback only (when embedding fails): hide while a fullscreen app on the main monitor has focus.
bool FxTaskbarStrip::isFocusedFullscreenOnMainMonitor() const
{
    auto tray = taskbarWindow();
    auto foreground = GetForegroundWindow();
    if (tray == nullptr || foreground == nullptr)
    {
        return false;
    }
    DWORD pid = 0;
    GetWindowThreadProcessId(foreground, &pid);
    if (pid == GetCurrentProcessId())
    {
        return false;
    }
    wchar_t class_name[64] = {};
    GetClassNameW(foreground, class_name, 64);
    for (auto* shell_class : { L"WorkerW", L"Progman", L"Shell_TrayWnd", L"Shell_SecondaryTrayWnd" })
    {
        if (wcscmp(class_name, shell_class) == 0)
        {
            return false;
        }
    }
    auto monitor = MonitorFromWindow(foreground, MONITOR_DEFAULTTONULL);
    if (monitor == nullptr || monitor != MonitorFromWindow(tray, MONITOR_DEFAULTTOPRIMARY))
    {
        return false;
    }
    MONITORINFO info { sizeof(info) };
    RECT window {};
    if (!GetMonitorInfoW(monitor, &info) || !GetWindowRect(foreground, &window))
    {
        return false;
    }
    return window.left <= info.rcMonitor.left && window.top <= info.rcMonitor.top
        && window.right >= info.rcMonitor.right && window.bottom >= info.rcMonitor.bottom;
}

float FxTaskbarStrip::getScale() const
{
    auto tray = taskbarWindow();
    UINT dpi = tray != nullptr ? GetDpiForWindow(tray) : 0;
    if (dpi == 0 && hwnd_ != nullptr)
    {
        dpi = GetDpiForWindow(static_cast<HWND>(hwnd_));
    }
    return dpi > 0 ? dpi / 96.0f : 1.0f;
}

void FxTaskbarStrip::timerCallback()
{
    bool light = isSystemLightTheme();
    if (light != light_)
    {
        light_ = light;
        render();
    }
    update();
}

void FxTaskbarStrip::update()
{
    if (in_menu_)
    {
        return;
    }

    // (Re)create and (re)embed: first run, after Explorer restarted, or when the taskbar window was replaced.
    auto tray = taskbarWindow();
    bool stale = hwnd_ != nullptr && (!IsWindow(static_cast<HWND>(hwnd_)) || (embedded_ && (tray == nullptr || parent_ != tray)));
    bool retry_embed = hwnd_ != nullptr && !embedded_ && tray != nullptr;
    if (stale || retry_embed)
    {
        destroyStripWindow();
    }
    if (hwnd_ == nullptr && !createStripWindow())
    {
        return;
    }
    auto hwnd = static_cast<HWND>(hwnd_);

    if (!embedded_ && isFocusedFullscreenOnMainMonitor())
    {
        if (shown_)
        {
            ShowWindow(hwnd, SW_HIDE);
            shown_ = false;
        }
        return;
    }

    place();
    if (!shown_)
    {
        ShowWindow(hwnd, SW_SHOWNA);
        shown_ = true;
    }
}

void FxTaskbarStrip::place()
{
    auto tray = taskbarWindow();
    RECT taskbar {};
    if (tray == nullptr || !GetWindowRect(tray, &taskbar))
    {
        return;
    }

    float scale = getScale();
    int width = roundToInt(TOTAL_WIDTH * scale);

    // Keep clear of the notification area (clock, tray icons) on the right.
    int reserve = roundToInt(220 * scale);
    auto notify = FindWindowExW(tray, nullptr, L"TrayNotifyWnd", nullptr);
    RECT notify_rect {};
    if (notify != nullptr && GetWindowRect(notify, &notify_rect) && (notify_rect.right - notify_rect.left) > 40)
    {
        reserve = taskbar.right - notify_rect.left + roundToInt(4 * scale);
    }

    int x, y, height;
    if ((taskbar.right - taskbar.left) >= (taskbar.bottom - taskbar.top))
    {
        height = taskbar.bottom - taskbar.top;
        x = taskbar.right - reserve - width;
        y = taskbar.top;
    }
    else // vertical taskbar: sit near the bottom of it
    {
        height = roundToInt(48 * scale);
        x = (taskbar.left + taskbar.right - width) / 2;
        y = taskbar.bottom - reserve - height;
    }

    if (width != width_ || height != height_)
    {
        width_ = width;
        height_ = height;
        render();
    }

    auto hwnd = static_cast<HWND>(hwnd_);
    if (embedded_)
    {
        POINT position { x, y };
        ScreenToClient(tray, &position);
        // HWND_TOP among the taskbar's own children, so the taskbar content does not draw over us.
        SetWindowPos(hwnd, HWND_TOP, position.x, position.y, width, height, SWP_NOACTIVATE);
    }
    else
    {
        SetWindowPos(hwnd, HWND_TOPMOST, x, y, width, height, SWP_NOACTIVATE);
    }
}

juce::Rectangle<int> FxTaskbarStrip::getPillBounds(int pill, int logical_height) const
{
    int widths[NumPills] = { PRESET_WIDTH, OUTPUT_WIDTH, WINDOW_WIDTH };
    int x = PAD;
    for (int i = 0; i < pill; i++)
    {
        x += widths[i] + GAP;
    }
    return { x, (logical_height - PILL_HEIGHT) / 2, widths[pill], PILL_HEIGHT };
}

int FxTaskbarStrip::pillAt(int physical_x, int physical_y) const
{
    float scale = getScale();
    int logical_height = roundToInt(height_ / scale);
    juce::Point<int> p(roundToInt(physical_x / scale), roundToInt(physical_y / scale));
    for (int i = 0; i < NumPills; i++)
    {
        if (getPillBounds(i, logical_height).contains(p))
        {
            return i;
        }
    }
    return None;
}

void FxTaskbarStrip::render()
{
    if (hwnd_ == nullptr || width_ <= 0 || height_ <= 0)
    {
        return;
    }

    float scale = getScale();
    Image image(Image::ARGB, width_, height_, true, SoftwareImageType());
    {
        Graphics g(image);
        g.addTransform(AffineTransform::scale(scale));
        paintPills(g, roundToInt(height_ / scale));
    }

    // JUCE ARGB images are premultiplied BGRA in memory, which is what UpdateLayeredWindow expects.
    BITMAPINFO info {};
    info.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    info.bmiHeader.biWidth = width_;
    info.bmiHeader.biHeight = -height_; // top-down
    info.bmiHeader.biPlanes = 1;
    info.bmiHeader.biBitCount = 32;
    info.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC screen = GetDC(nullptr);
    HDC memory = CreateCompatibleDC(screen);
    HBITMAP bitmap = CreateDIBSection(screen, &info, DIB_RGB_COLORS, &bits, nullptr, 0);
    if (bitmap != nullptr && bits != nullptr)
    {
        {
            Image::BitmapData data(image, Image::BitmapData::readOnly);
            for (int row = 0; row < height_; row++)
            {
                memcpy(static_cast<uint8*>(bits) + static_cast<size_t>(row) * width_ * 4, data.getLinePointer(row), static_cast<size_t>(width_) * 4);
            }
        }
        auto old = SelectObject(memory, bitmap);
        POINT source { 0, 0 };
        SIZE size { width_, height_ };
        BLENDFUNCTION blend { AC_SRC_OVER, 0, 255, AC_SRC_ALPHA };
        if (!UpdateLayeredWindow(static_cast<HWND>(hwnd_), screen, nullptr, &size, memory, &source, 0, &blend, ULW_ALPHA)
            && !logged_render_failure_)
        {
            logged_render_failure_ = true;
            log("UpdateLayeredWindow failed, error " + String((int)GetLastError()) + (embedded_ ? " (embedded)" : " (floating)"));
        }
        SelectObject(memory, old);
    }
    if (bitmap != nullptr)
    {
        DeleteObject(bitmap);
    }
    DeleteDC(memory);
    ReleaseDC(nullptr, screen);
}

void FxTaskbarStrip::paintPills(Graphics& g, int logical_height)
{
    auto& model = FxModel::getModel();

    String preset_name = String(CharPointer_UTF8("\xe2\x80\x94"));
    auto preset_index = model.getSelectedPreset();
    if (preset_index >= 0 && preset_index < model.getPresetCount())
    {
        preset_name = model.getPreset(preset_index).name;
        if (model.isPresetModified(preset_index))
        {
            preset_name += "*";
        }
    }

    String output_name = String(model.getSelectedOutput().deviceFriendlyName.c_str());
    if (output_name.isEmpty())
    {
        output_name = String(CharPointer_UTF8("\xe2\x80\x94"));
    }

    bool power = model.getPowerState();
    auto ink = light_ ? Colour(0xff1b1b1b) : Colours::white;
    auto text_colour = ink.withAlpha(light_ ? 0.92f : 0.94f);
    auto dim_colour = ink.withAlpha(light_ ? 0.62f : 0.65f);

    Font text_font(FontOptions(textFace(), 12.0f, Font::plain));
    Font icon_font(FontOptions(iconFace(), 13.0f, Font::plain));
    Font chevron_font(FontOptions(iconFace(), 9.0f, Font::plain));

    for (int i = 0; i < NumPills; i++)
    {
        auto r = getPillBounds(i, logical_height).toFloat().reduced(0.5f);
        bool hot = (hover_ == i);
        bool pressed = (down_ == i && hot);

        float fill_alpha = light_ ? (pressed ? 0.92f : hot ? 0.78f : 0.53f) : (pressed ? 0.24f : hot ? 0.165f : 0.086f);
        g.setColour(Colours::white.withAlpha(fill_alpha));
        g.fillRoundedRectangle(r, 6.0f);
        g.setColour((light_ ? Colours::black : Colours::white).withAlpha(hot ? 0.16f : 0.09f));
        g.drawRoundedRectangle(r, 6.0f, 1.0f);

        if (i == WindowPill)
        {
            g.setColour(text_colour);
            g.setFont(icon_font);
            g.drawText(glyph(0xE713), r, Justification::centred, false); // settings gear
            continue;
        }

        auto content = r.reduced(8.0f, 0.0f);
        auto icon_area = content.removeFromLeft(18.0f);
        auto chevron_area = content.removeFromRight(14.0f);
        content.removeFromLeft(3.0f);

        g.setColour(dim_colour);
        g.setFont(icon_font);
        g.drawText(glyph(i == PresetPill ? 0xE9E9 : 0xE767), icon_area, Justification::centred, false); // equalizer / speaker

        g.setColour(i == PresetPill && !power ? dim_colour : text_colour);
        g.setFont(text_font);
        g.drawText(i == PresetPill ? preset_name : output_name, content, Justification::centredLeft, true);

        g.setColour(dim_colour);
        g.setFont(chevron_font);
        g.drawText(glyph(0xE70D), chevron_area, Justification::centred, false); // chevron down
    }
}

void FxTaskbarStrip::onMouseMove(int x, int y)
{
    if (!tracking_)
    {
        TRACKMOUSEEVENT track { sizeof(track), TME_LEAVE, static_cast<HWND>(hwnd_), 0 };
        TrackMouseEvent(&track);
        tracking_ = true;
    }
    auto hit = pillAt(x, y);
    if (hit != hover_)
    {
        hover_ = hit;
        render();
    }
}

void FxTaskbarStrip::onMouseLeave()
{
    tracking_ = false;
    if (hover_ != None)
    {
        hover_ = None;
        render();
    }
}

void FxTaskbarStrip::onMouseDown(int x, int y)
{
    down_ = pillAt(x, y);
    SetCapture(static_cast<HWND>(hwnd_));
    render();
}

void FxTaskbarStrip::onMouseUp(int x, int y)
{
    auto was_down = down_;
    down_ = None;
    ReleaseCapture();
    render();

    if (was_down == None || pillAt(x, y) != was_down)
    {
        return;
    }

    if (was_down == WindowPill)
    {
        auto& controller = FxController::getInstance();
        if (controller.isMainWindowVisible())
        {
            controller.hideMainWindow();
        }
        else
        {
            controller.showMainWindow();
        }
        return;
    }

    showList(was_down);
}

void FxTaskbarStrip::showList(int pill)
{
    auto& model = FxModel::getModel();
    auto owner = static_cast<HWND>(menu_owner_);
    if (owner == nullptr || hwnd_ == nullptr)
    {
        return;
    }

    HMENU menu = CreatePopupMenu();
    int count = 0;
    if (pill == PresetPill)
    {
        count = model.getPresetCount();
        auto selected = model.getSelectedPreset();
        for (int i = 0; i < count; i++)
        {
            auto preset = model.getPreset(i);
            if (i > 0 && preset.type == FxModel::PresetType::UserPreset && model.getPreset(i - 1).type != FxModel::PresetType::UserPreset)
            {
                AppendMenuW(menu, MF_SEPARATOR, 0, nullptr);
            }
            AppendMenuW(menu, MF_STRING | (i == selected ? MF_CHECKED : 0), static_cast<UINT_PTR>(i + 1), preset.name.toWideCharPointer());
        }
    }
    else
    {
        auto& names = model.getOutputNames();
        count = names.size();
        auto selected = model.getSelectedOutputIndex();
        for (int i = 0; i < count; i++)
        {
            AppendMenuW(menu, MF_STRING | (i == selected ? MF_CHECKED : 0), static_cast<UINT_PTR>(i + 1), names[i].toWideCharPointer());
        }
    }

    if (count == 0)
    {
        DestroyMenu(menu);
        return;
    }

    float scale = getScale();
    auto bounds = getPillBounds(pill, roundToInt(height_ / scale));
    POINT anchor { roundToInt(bounds.getX() * scale), roundToInt(bounds.getY() * scale) };
    ClientToScreen(static_cast<HWND>(hwnd_), &anchor);

    applyMenuTheme(light_);
    in_menu_ = true;
    SetForegroundWindow(owner); // required for the menu to close when the user clicks elsewhere
    int command = TrackPopupMenu(menu, TPM_LEFTALIGN | TPM_BOTTOMALIGN | TPM_RETURNCMD | TPM_NONOTIFY, anchor.x, anchor.y - roundToInt(6 * scale), 0, owner, nullptr);
    PostMessageW(owner, WM_NULL, 0, 0);
    in_menu_ = false;
    DestroyMenu(menu);

    if (command > 0 && command <= count)
    {
        if (pill == PresetPill)
        {
            FxController::getInstance().setPreset(command - 1);
        }
        else
        {
            FxController::getInstance().setOutput(command - 1);
        }
    }
    render();
}

void FxTaskbarStrip::showContextMenu()
{
    auto owner = static_cast<HWND>(menu_owner_);
    if (owner == nullptr)
    {
        return;
    }
    enum { OpenWindow = 1, HideStrip };
    bool visible = FxController::getInstance().isMainWindowVisible();
    HMENU menu = CreatePopupMenu();
    AppendMenuW(menu, MF_STRING, OpenWindow, visible ? TRANS("Close FxSound").toWideCharPointer() : TRANS("Open FxSound").toWideCharPointer());
    AppendMenuW(menu, MF_STRING, HideStrip, TRANS("Hide taskbar controls").toWideCharPointer());

    applyMenuTheme(light_);
    POINT cursor_pos;
    GetCursorPos(&cursor_pos);
    in_menu_ = true;
    SetForegroundWindow(owner);
    int command = TrackPopupMenu(menu, TPM_RIGHTBUTTON | TPM_BOTTOMALIGN | TPM_RETURNCMD | TPM_NONOTIFY, cursor_pos.x, cursor_pos.y, 0, owner, nullptr);
    PostMessageW(owner, WM_NULL, 0, 0);
    in_menu_ = false;
    DestroyMenu(menu);

    if (command == OpenWindow)
    {
        if (visible)
        {
            FxController::getInstance().hideMainWindow();
        }
        else
        {
            FxController::getInstance().showMainWindow();
        }
    }
    else if (command == HideStrip)
    {
        // We are inside our own window procedure: let the controller delete us afterwards.
        MessageManager::callAsync([]() { FxController::getInstance().setTaskbarStripEnabled(false); });
    }
}

void FxTaskbarStrip::modelChanged(FxModel::Event model_event)
{
    if (model_event != FxModel::Event::Notification)
    {
        render();
    }
}
