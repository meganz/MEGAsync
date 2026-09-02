#ifndef WINNATIVEMENU_H
#define WINNATIVEMENU_H

#include <QList>

class QAction;

// Renders a list of QActions as a native Win32 popup menu (TrackPopupMenuEx),
// drawn by the system, so it follows the OS per-monitor DPI and the dark/light
// theme automatically (via the uxtheme dark-mode opt-in). Maps text, icon,
// enabled state, separators and one level of submenus.
class WinNativeMenu
{
public:
    // Builds a native menu from `actions`, shows it modally at the current
    // cursor position and triggers the QAction the user picked. Returns true if
    // a menu was shown (even if dismissed without a selection).
    static bool popup(const QList<QAction*>& actions);
};

#endif // WINNATIVEMENU_H
