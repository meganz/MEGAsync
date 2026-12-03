#include "WinNativeMenu.h"

#include "IconTokenizer.h"
#include "Platform.h"
#include "ScaleFactorMonitor.h"
#include "ThemeManager.h"
#include "TokenParserWidgetManager.h"
#include <VersionHelpers.h>

#include <QAction>
#include <QColor>
#include <QGuiApplication>
#include <QIcon>
#include <QImage>
#include <QList>
#include <QMenu>
#include <QPixmap>
#include <QPointer>
#include <QScreen>
#include <QtGui/private/qhighdpiscaling_p.h>

#include <string>
#include <vector>
#include <windows.h>

// clang-format off
// <windows.h> must precede <VersionHelpers.h>, which depends on its types.
#include <windows.h>
#include <VersionHelpers.h>
// clang-format on

namespace
{

// ---------------------------------------------------------------------------
// Dark-mode (undocumented uxtheme ordinals, the same ones Explorer uses). This
// lets the SYSTEM draw our native menu dark (and, on Win11, rounded) by itself
// — no owner-draw needed. Loaded lazily; degrades to light if unavailable.
// ---------------------------------------------------------------------------
enum class PreferredAppMode
{
    Default = 0,
    AllowDark = 1
};

using SetPreferredAppModeFn = PreferredAppMode(WINAPI*)(PreferredAppMode);
using RefreshImmersiveColorPolicyStateFn = void(WINAPI*)();
using FlushMenuThemesFn = void(WINAPI*)();

FlushMenuThemesFn pFlushMenuThemes = nullptr;

// Opt the whole process into dark menus (ordinal 135 SetPreferredAppMode +
// 104 RefreshImmersiveColorPolicyState). The system then draws our native menu
// dark when the OS is dark; pFlushMenuThemes (136) applies live theme changes.
void initDarkMode()
{
    static bool initialized = false;
    if (initialized)
    {
        return;
    }
    initialized = true;

    if (!IsWindows10OrGreater())
    {
        return;
    }

    HMODULE ux = LoadLibraryExW(L"uxtheme.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!ux)
    {
        return;
    }

    auto setPreferredAppMode =
        reinterpret_cast<SetPreferredAppModeFn>(GetProcAddress(ux, MAKEINTRESOURCEA(135)));
    auto refreshPolicy = reinterpret_cast<RefreshImmersiveColorPolicyStateFn>(
        GetProcAddress(ux, MAKEINTRESOURCEA(104)));
    pFlushMenuThemes =
        reinterpret_cast<FlushMenuThemesFn>(GetProcAddress(ux, MAKEINTRESOURCEA(136)));

    if (setPreferredAppMode)
    {
        setPreferredAppMode(PreferredAppMode::AllowDark);
    }
    if (refreshPolicy)
    {
        refreshPolicy();
    }
}

// ---------------------------------------------------------------------------
// DPI handling: size the menu icons for the DPI of the monitor under the cursor
// (ScaleFactorManager may reduce Qt's scale factor below the monitor's, so Qt's
// devicePixelRatio can't be trusted for native menus; we ask Windows directly).
// ---------------------------------------------------------------------------
UINT cursorMonitorDpi()
{
    const auto dpi = ScaleFactorMonitor::effectiveDpi(ScaleFactorMonitor::cursorMonitor());
    return dpi ? dpi : 96;
}

int menuIconSidePx()
{
    // 16 logical px is the conventional small-menu-icon size, scaled to the DPI
    // of the monitor under the cursor (Qt's devicePixelRatio is unreliable here
    // because ScaleFactorManager may reduce Qt's scale factor).
    return MulDiv(16, static_cast<int>(cursorMonitorDpi()), 96);
}

// ---------------------------------------------------------------------------
// Icon: render the action's icon at menu size and recolor it to its design
// token so it's visible in both light and dark menus. Rebuilt each popup, so
// it follows the OS theme automatically.
// ---------------------------------------------------------------------------
QPixmap themedIcon(const QAction* action, int side)
{
    if (!action || action->icon().isNull() || side <= 0)
    {
        return QPixmap();
    }

    QPixmap pixmap = action->icon().pixmap(QSize(side, side));

    const QString token = action->property("icon-token").toString();
    if (!token.isEmpty())
    {
        // The menu is drawn in the apps mode (the AllowDark opt-in follows
        // AppsUseLightTheme), which can differ from the Windows mode used for
        // the taskbar, so the icons must use the same scheme.
        const QColor color = TokenParserWidgetManager::instance()->getColor(
            token,
            ThemeManager::instance()->getColorSchemaString(
                Platform::getInstance()->getCurrentThemeAppearance().appsScheme));
        if (auto recolored = IconTokenizer::changePixmapColor(pixmap, color))
        {
            pixmap = *recolored;
        }
    }

    QImage img = pixmap.toImage();
    img.setDevicePixelRatio(1.0);
    if (img.width() != side || img.height() != side)
    {
        img = img.scaled(side, side, Qt::KeepAspectRatio, Qt::SmoothTransformation);
    }
    return QPixmap::fromImage(img);
}

// Converts a pixmap to a 32bpp top-down DIB section for use as a menu item
// bitmap (Win32 honors the alpha channel of 32bpp ARGB menu bitmaps).
HBITMAP toMenuBitmap(const QPixmap& pixmap)
{
    if (pixmap.isNull())
    {
        return nullptr;
    }

    QImage img = pixmap.toImage();
    if (img.isNull())
    {
        return nullptr;
    }
    img = img.convertToFormat(QImage::Format_ARGB32_Premultiplied);

    BITMAPINFO bi = {};
    bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
    bi.bmiHeader.biWidth = img.width();
    bi.bmiHeader.biHeight = -img.height(); // negative => top-down
    bi.bmiHeader.biPlanes = 1;
    bi.bmiHeader.biBitCount = 32;
    bi.bmiHeader.biCompression = BI_RGB;

    void* bits = nullptr;
    HDC screenDc = GetDC(nullptr);
    HBITMAP bmp = CreateDIBSection(screenDc, &bi, DIB_RGB_COLORS, &bits, nullptr, 0);
    ReleaseDC(nullptr, screenDc);

    if (bmp && bits)
    {
        const int rowBytes = img.width() * 4;
        for (int y = 0; y < img.height(); ++y)
        {
            memcpy(static_cast<uchar*>(bits) + y * rowBytes, img.scanLine(y), rowBytes);
        }
    }
    return bmp;
}

// Hidden, foreground-capable owner window. TrackPopupMenuEx needs a real HWND
// so the menu can take focus and dismiss on outside clicks.
HWND ownerWindow()
{
    static HWND hwnd = nullptr;
    if (hwnd)
    {
        return hwnd;
    }

    static const wchar_t* kClassName = L"MEGAsyncNativeTrayMenuOwner";
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(wc);
    wc.lpfnWndProc = DefWindowProcW;
    wc.hInstance = GetModuleHandleW(nullptr);
    wc.lpszClassName = kClassName;
    RegisterClassExW(&wc);

    hwnd = CreateWindowExW(0,
                           kClassName,
                           L"",
                           WS_POPUP,
                           0,
                           0,
                           0,
                           0,
                           nullptr,
                           nullptr,
                           wc.hInstance,
                           nullptr);
    return hwnd;
}

// Builds a plain, system-drawn HMENU from `actions`. `actionsById` maps each
// command id (id = index + 1) to its QAction; `bitmaps` holds the icon DIBs to
// free after the menu closes.
HMENU buildMenu(const QList<QAction*>& actions,
                std::vector<QPointer<QAction>>& actionsById,
                std::vector<HBITMAP>& bitmaps,
                int iconSide)
{
    HMENU hmenu = CreatePopupMenu();
    if (!hmenu)
    {
        return nullptr;
    }

    for (QAction* action: actions)
    {
        if (!action || !action->isVisible())
        {
            continue;
        }

        MENUITEMINFOW mii = {};
        mii.cbSize = sizeof(mii);

        if (action->isSeparator())
        {
            mii.fMask = MIIM_FTYPE;
            mii.fType = MFT_SEPARATOR;
            InsertMenuItemW(hmenu, static_cast<UINT>(GetMenuItemCount(hmenu)), TRUE, &mii);
            continue;
        }

        std::wstring text = action->text().toStdWString();

        mii.fMask = MIIM_STRING | MIIM_STATE | MIIM_FTYPE;
        mii.fType = MFT_STRING;
        mii.fState = action->isEnabled() ? MFS_ENABLED : MFS_GRAYED;
        mii.dwTypeData = text.data();

        if (action->menu())
        {
            mii.fMask |= MIIM_SUBMENU;
            mii.hSubMenu = buildMenu(action->menu()->actions(), actionsById, bitmaps, iconSide);
        }
        else
        {
            actionsById.push_back(action);
            mii.fMask |= MIIM_ID;
            mii.wID = static_cast<UINT>(actionsById.size()); // 1-based
        }

        if (HBITMAP bmp = toMenuBitmap(themedIcon(action, iconSide)))
        {
            mii.fMask |= MIIM_BITMAP;
            mii.hbmpItem = bmp;
            bitmaps.push_back(bmp);
        }

        InsertMenuItemW(hmenu, static_cast<UINT>(GetMenuItemCount(hmenu)), TRUE, &mii);
    }

    return hmenu;
}

} // namespace

bool WinNativeMenu::popup(const QList<QAction*>& actions, const QRect& trayIconGeometry)
{
    initDarkMode();

    HWND owner = ownerWindow();
    if (!owner)
    {
        return false;
    }

    if (pFlushMenuThemes)
    {
        pFlushMenuThemes(); // pick up live OS light/dark changes
    }

    POINT cursor;
    GetCursorPos(&cursor);

    const int iconSide = menuIconSidePx();
    // Guarded: TrackPopupMenuEx runs a modal loop in which Qt keeps processing events, so an
    // action may be deleted while the menu is open (e.g. "Install update" once it no longer
    // applies).
    std::vector<QPointer<QAction>> actionsById;
    std::vector<HBITMAP> bitmaps;
    HMENU hmenu = buildMenu(actions, actionsById, bitmaps, iconSide);
    if (!hmenu)
    {
        return false;
    }

    // A menu opened from the keyboard (Shift+F10, the Menu key) opens at the tray icon, as
    // Windows reports it for WM_CONTEXTMENU, since the cursor can be anywhere, even on another
    // screen. Qt maps the icon's native rect to QSystemTrayIcon::geometry() through the
    // primary screen (QSystemTrayIconPrivate::geometry_sys(), no menu set), so map it back
    // the same way.
    UINT flags = TPM_RIGHTBUTTON | TPM_RETURNCMD | TPM_NONOTIFY;
    POINT position = cursor;
    TPMPARAMS params = {};
    params.cbSize = sizeof(params);
    LPTPMPARAMS paramsPtr = nullptr;
    if (trayIconGeometry.isValid())
    {
        const QRect icon =
            QHighDpi::toNativePixels(trayIconGeometry, QGuiApplication::primaryScreen());
        const RECT iconRect = {icon.left(),
                               icon.top(),
                               icon.left() + icon.width(),
                               icon.top() + icon.height()};
        if (!PtInRect(&iconRect, cursor))
        {
            position = {iconRect.left, iconRect.bottom};
            // Keep the icon visible: the menu goes above or below it.
            params.rcExclude = iconRect;
            paramsPtr = &params;
            flags |= TPM_VERTICAL;
        }
    }

    SetForegroundWindow(owner);

    const UINT command = TrackPopupMenuEx(hmenu, flags, position.x, position.y, owner, paramsPtr);

    PostMessageW(owner, WM_NULL, 0, 0);

    DestroyMenu(hmenu);
    for (HBITMAP bmp: bitmaps)
    {
        DeleteObject(bmp);
    }

    if (command >= 1 && command <= static_cast<UINT>(actionsById.size()))
    {
        if (QAction* chosen = actionsById[command - 1].data())
        {
            chosen->trigger();
        }
    }

    return true;
}

void WinNativeMenu::closeActive()
{
    // TrackPopupMenuEx's modal loop dispatches Qt timers and posted events, so
    // code running inside it (e.g. the app's aboutToQuit cleanup) can reach
    // here; the menu then closes as soon as that code returns to the loop.
    EndMenu();
}
