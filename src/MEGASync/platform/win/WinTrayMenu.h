#ifndef WINTRAYMENU_H
#define WINTRAYMENU_H

#include <QList>
#include <QObject>
#include <QRect>

class QAction;
class MegaApplication;

// Owns the Windows tray context-menu actions (text, icon, theme token), wired
// to MegaApplication, and shows them as a native Win32 popup (WinNativeMenu).
// The actions are created once and kept, so their enabled state survives across
// rebuilds. Windows-only.
class WinTrayMenu: public QObject
{
    Q_OBJECT

public:
    explicit WinTrayMenu(MegaApplication* app, QObject* parent = nullptr);

    // Refreshes translations and adds/removes the "Install update" entry.
    void rebuild(bool updateAvailable);

    // Enables/disables the transfer-related entries (mirrors
    // MegaApplication::enableTransferActions).
    void setTransferActionsEnabled(bool enabled);

    // Shows the menu as a native Win32 popup (see WinNativeMenu::popup() for
    // trayIconGeometry).
    void popup(const QRect& trayIconGeometry);

private:
    QAction* createAction(const QString& iconFileName);

    MegaApplication* mApp = nullptr;

    QAction* mFiles = nullptr;
    QAction* mOpenLinks = nullptr;
    QAction* mUpload = nullptr;
    QAction* mDownload = nullptr;
    QAction* mStream = nullptr;
    QAction* mTransferManager = nullptr;
    QAction* mSettings = nullptr;
    QAction* mExit = nullptr;
    QAction* mUpdate = nullptr; // only present when an update is available
    QAction* mSeparatorAfterUpdate = nullptr;
    QAction* mSeparatorBeforeExit = nullptr;

    QList<QAction*> mActions; // ordered list shown by the native menu
};

#endif // WINTRAYMENU_H
