#ifndef WINNATIVEMENU_H
#define WINNATIVEMENU_H

#include <QList>
#include <QRect>

class QAction;

// Renders a list of QActions as a native Win32 popup menu (TrackPopupMenuEx),
// drawn by the system, so it follows the OS per-monitor DPI and the dark/light
// theme automatically (via the uxtheme dark-mode opt-in). Maps text, icon,
// enabled state, separators and one level of submenus.
class WinNativeMenu
{
public:
    // Builds a native menu from `actions`, shows it modally and triggers the
    // QAction the user picked. Returns true if a menu was shown (even if
    // dismissed without a selection).
    // The menu opens at the cursor. trayIconGeometry is the tray icon's
    // QSystemTrayIcon::geometry(): when it is valid and the cursor is not on the
    // icon (the menu was opened from the keyboard), the menu opens at the icon
    // instead, without covering it.
    static bool popup(const QList<QAction*>& actions, const QRect& trayIconGeometry = QRect());

    // Dismisses the native menu popup() is showing on this thread, if any, so
    // it returns without triggering an action. Call it before deleting the
    // actions an open menu may still trigger.
    static void closeActive();
};

#endif // WINNATIVEMENU_H
