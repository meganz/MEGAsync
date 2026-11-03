#include "WinTrayMenu.h"

#include "MegaApplication.h"
#include "PlatformStrings.h"
#include "WinNativeMenu.h"

#include <QAction>
#include <QCoreApplication>
#include <QIcon>

// NOTE: the menu strings are translated with an explicit "MegaApplication"
// context (not tr(), which would use this class's name) so existing
// translations keep working. They MUST be direct QCoreApplication::translate
// calls with literal arguments — a wrapper function would hide the strings from
// lupdate and they'd be dropped from the .ts files.

WinTrayMenu::WinTrayMenu(MegaApplication* app, QObject* parent):
    QObject(parent),
    mApp(app)
{
    mFiles = createAction(QLatin1String("drive.svg"));
    connect(mFiles, &QAction::triggered, mApp, &MegaApplication::goToFiles);

    mOpenLinks = createAction(QLatin1String("open_links.svg"));
    connect(mOpenLinks,
            &QAction::triggered,
            mApp,
            [app = mApp]()
            {
                app->importLinks();
            });

    mUpload = createAction(QLatin1String("upload.svg"));
    connect(mUpload,
            &QAction::triggered,
            mApp,
            [app = mApp]()
            {
                app->uploadActionClicked(AppStatsEvents::EventType::MENU_UPLOAD_CLICKED);
            });

    mDownload = createAction(QLatin1String("download.svg"));
    connect(mDownload, &QAction::triggered, mApp, &MegaApplication::downloadActionClicked);

    mStream = createAction(QLatin1String("stream.svg"));
    connect(mStream, &QAction::triggered, mApp, &MegaApplication::streamActionClicked);

    mTransferManager = createAction(QLatin1String("transfer_manager.svg"));
    connect(mTransferManager,
            &QAction::triggered,
            mApp,
            &MegaApplication::transferManagerActionClicked);

    mSettings = createAction(QLatin1String("settings.svg"));
    connect(mSettings, &QAction::triggered, mApp, &MegaApplication::openSettings);

    mExit = createAction(QLatin1String("exit.svg"));
    connect(mExit, &QAction::triggered, mApp, &MegaApplication::tryExitApplication);

    mSeparatorAfterUpdate = new QAction(this);
    mSeparatorAfterUpdate->setSeparator(true);
    mSeparatorBeforeExit = new QAction(this);
    mSeparatorBeforeExit->setSeparator(true);
}

QAction* WinTrayMenu::createAction(const QString& iconFileName)
{
    auto* action = new QAction(this);
    action->setIcon(QIcon(QLatin1String(":/images/icons/tray/windows/") + iconFileName));
    // Lets the native menu recolor the icon to the current OS theme.
    action->setProperty("icon-token", QLatin1String("icon-primary"));
    return action;
}

void WinTrayMenu::rebuild(bool updateAvailable)
{
    mFiles->setText(QCoreApplication::translate("MegaApplication", "Files"));
    mOpenLinks->setText(QCoreApplication::translate("MegaApplication", "Open links"));
    mUpload->setText(QCoreApplication::translate("MegaApplication", "Upload"));
    mDownload->setText(QCoreApplication::translate("MegaApplication", "Download"));
    mStream->setText(QCoreApplication::translate("MegaApplication", "Stream"));
    mTransferManager->setText(QCoreApplication::translate("MegaApplication", "Transfer manager"));
    mSettings->setText(QCoreApplication::translate("MegaApplication", "Settings"));
    mExit->setText(PlatformStrings::exit());

    if (updateAvailable && !mUpdate)
    {
        mUpdate = new QAction(this);
        mUpdate->setEnabled(mSettings->isEnabled()); // track the transfer-actions state
        connect(mUpdate, &QAction::triggered, mApp, &MegaApplication::onInstallUpdateClicked);
    }
    else if (!updateAvailable && mUpdate)
    {
        // Deferred: this can run while the native menu is open (WinNativeMenu::popup).
        mUpdate->deleteLater();
        mUpdate = nullptr;
    }
    if (mUpdate)
    {
        mUpdate->setText(QCoreApplication::translate("MegaApplication", "Install update"));
    }

    mActions.clear();
    if (mUpdate)
    {
        mActions << mUpdate << mSeparatorAfterUpdate;
    }
    mActions << mFiles << mOpenLinks << mUpload << mDownload << mStream << mTransferManager
             << mSettings << mSeparatorBeforeExit << mExit;
}

void WinTrayMenu::setTransferActionsEnabled(bool enabled)
{
    mSettings->setEnabled(enabled);
    mOpenLinks->setEnabled(enabled);
    mFiles->setEnabled(enabled);
    mUpload->setEnabled(enabled);
    mDownload->setEnabled(enabled);
    mStream->setEnabled(enabled);
    if (mUpdate)
    {
        mUpdate->setEnabled(enabled);
    }
}

void WinTrayMenu::popup(const QRect& trayIconGeometry)
{
    WinNativeMenu::popup(mActions, trayIconGeometry);
}
