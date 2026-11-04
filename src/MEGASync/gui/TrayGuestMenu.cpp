#include "TrayGuestMenu.h"

#include "MegaApplication.h"
#include "Platform.h"
#include "PlatformStrings.h"

#include <QAction>
#include <QCoreApplication>
#include <QIcon>
#include <QMenu>

#ifdef Q_OS_WINDOWS
#include "WinNativeMenu.h"
#endif

#ifdef Q_OS_LINUX
#include "IconTokenizer.h"
#include "ThemeManager.h"
#include "TokenParserWidgetManager.h"
#endif

namespace
{
// Strings are translated with an explicit "MegaApplication" context (not tr(),
// which would use this class's name) to reuse existing translations. They must
// be direct QCoreApplication::translate calls with literals — a wrapper would
// hide them from lupdate and drop them from the .ts files.

QString trayIconPath(const QString& fileName)
{
#ifdef Q_OS_MACOS
    return QLatin1String(":/images/icons/tray/macos/") + fileName;
#elif defined(Q_OS_LINUX)
    return QLatin1String(":/images/icons/tray/linux/") + fileName;
#else
    return QLatin1String(":/images/icons/tray/windows/") + fileName;
#endif
}
}

TrayGuestMenu::TrayGuestMenu(MegaApplication* app, QObject* parent):
    QObject(parent),
    mApp(app)
{
    // No QWidget parent: a tray context menu is a top-level popup.
    mMenu = new QMenu();
    mMenu->setObjectName("TrayMenu");

    mSettings = createAction(QLatin1String("settings.svg"));
    // Not logged in, so Settings only exposes proxy settings.
    connect(mSettings, &QAction::triggered, mApp, &MegaApplication::openSettings);

    mExit = createAction(QLatin1String("exit.svg"));
    connect(mExit, &QAction::triggered, mApp, &MegaApplication::tryExitApplication);

#ifdef Q_OS_LINUX
    mShowStatus = createAction(QLatin1String("status.svg"));
    connect(mShowStatus, &QAction::triggered, mApp, &MegaApplication::onTrayShowStatusTriggered);
#endif
}

TrayGuestMenu::~TrayGuestMenu()
{
    delete mMenu; // not parented to a QWidget; actions are children of `this`
}

QAction* TrayGuestMenu::createAction(const QString& iconFileName)
{
    auto* action = new QAction(this);
    action->setIcon(QIcon(trayIconPath(iconFileName)));
    // Lets the native Win32 menu recolor the icon to the current OS theme.
    action->setProperty("icon-token", QLatin1String("icon-primary"));
    return action;
}

void TrayGuestMenu::rebuild()
{
    mMenu->clear(); // actions are owned by `this`, so they are not deleted

    mSettings->setText(QCoreApplication::translate("MegaApplication", "Settings"));
    mExit->setText(PlatformStrings::exit());
#ifdef Q_OS_LINUX
    mShowStatus->setText(QCoreApplication::translate("MegaApplication", "Show status"));
#endif

#ifdef USE_BREAKPAD
    const bool crashed = Preferences::instance()->isCrashed();
#else
    const bool crashed = false;
#endif

    if (!crashed && AppState::instance()->getAppState() != AppState::INIT)
    {
        mMenu->addAction(mSettings);
    }
    mMenu->addAction(mExit);

#ifdef Q_OS_LINUX
    // Show status goes before Settings (appended if Settings isn't present).
    mMenu->insertAction(mSettings, mShowStatus);
#endif
}

void TrayGuestMenu::setSettingsEnabled(bool enabled)
{
    mSettings->setEnabled(enabled);
}

#ifdef Q_OS_WINDOWS
void TrayGuestMenu::popup(const QRect& trayIconGeometry)
{
    WinNativeMenu::popup(mMenu->actions(), trayIconGeometry);
}
#endif

#ifdef Q_OS_LINUX
void TrayGuestMenu::applyThemeIcons(const Preferences::SystemColorScheme& theme)
{
    constexpr QSize iconSize(256, 256);
    const QString schema = ThemeManager::instance()->getColorSchemaString(theme.systemScheme);

    const auto actions = mMenu->actions();
    for (QAction* action: actions)
    {
        auto coloredPixmap = IconTokenizer::changePixmapColor(
            action->icon().pixmap(iconSize),
            TokenParserWidgetManager::instance()->getColor(QStringLiteral("icon-primary"), schema));
        if (coloredPixmap.has_value())
        {
            action->setIcon(coloredPixmap.value());
        }
    }
}
#endif
