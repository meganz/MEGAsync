#ifndef TRAYGUESTMENU_H
#define TRAYGUESTMENU_H

#include "Preferences.h"

#include <QObject>
#include <QRect>

class QAction;
class QMenu;
class MegaApplication;

// Builds the guest / "initial" tray-menu actions (Settings, Exit, and
// "Show status" on Linux), wired to MegaApplication. Cross-platform: on Windows
// it is shown as a native Win32 popup (popup()); on macOS/Linux it exposes a
// QMenu (menu()) that Qt uses as the tray context menu.
class TrayGuestMenu: public QObject
{
    Q_OBJECT

public:
    explicit TrayGuestMenu(MegaApplication* app, QObject* parent = nullptr);
    ~TrayGuestMenu() override;

    // Re-assembles the menu for the current state (translations, and whether the
    // Settings entry applies).
    void rebuild();

    // Enables/disables the Settings entry (mirrors enableTransferActions).
    void setSettingsEnabled(bool enabled);

    QMenu* menu() const
    {
        return mMenu;
    }

#ifdef Q_OS_WINDOWS
    // Native Win32 popup (see WinNativeMenu::popup() for trayIconGeometry).
    void popup(const QRect& trayIconGeometry);
#endif

#ifdef Q_OS_LINUX
    // Recolors the action icons for the given theme (Linux icon tokenization).
    void applyThemeIcons(const Preferences::SystemColorScheme& theme);

    bool hasShowStatusAction() const
    {
        return mShowStatus != nullptr;
    }
#endif

private:
    QAction* createAction(const QString& iconFileName);

    MegaApplication* mApp = nullptr;
    QMenu* mMenu = nullptr;
    QAction* mSettings = nullptr;
    QAction* mExit = nullptr;
#ifdef Q_OS_LINUX
    QAction* mShowStatus = nullptr;
#endif
};

#endif // TRAYGUESTMENU_H
