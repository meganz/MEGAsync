#include "megasync-plugin.h"

#include <KFileItem>
#include <KPluginFactory>

#include <QAction>
#include <QFileInfo>
#include <QIcon>

using namespace MegaExt;

K_PLUGIN_CLASS_WITH_JSON(MEGASyncPlugin, "megasync-plugin.json")

MEGASyncPlugin::MEGASyncPlugin(QObject* parent, const QList<QVariant>& args):
    KAbstractFileItemActionPlugin(parent)
{
    Q_UNUSED(args);
    qCDebug(MegaExt::log) << "MEGASYNCPLUGIN : Started";
}

MEGASyncPlugin::~MEGASyncPlugin()
{
    qCDebug(MegaExt::log) << "MEGASYNCPLUGIN : Closing";
}

QList<QAction*> MEGASyncPlugin::actions(const KFileItemListProperties& fileItemInfos,
                                        QWidget* parentWidget)
{
    Q_UNUSED(parentWidget);

    int syncedFiles, syncedFolders, unsyncedFiles, unsyncedFolders;
    syncedFiles = syncedFolders = unsyncedFiles = unsyncedFolders = 0;

    // Make sure we only capture what the user has selected.
    mSelection.clear();

    const auto items = fileItemInfos.items();
    for (const auto& item: items)
    {
        const auto path = QFileInfo(item.localPath()).canonicalFilePath();
        if (path.isEmpty())
        {
            continue;
        }

        // get the state of selected file
        const int state = getState(path);
        if (state == RESPONSE_ERROR)
        {
            // The state is forced: an error means that the Desktop App did not answer
            qCDebug(MegaExt::log) << "MEGASYNCPLUGIN : Desktop App not running";
            mSelection.clear();
            return {};
        }

        const bool isDir = item.isDir();
        mSelection.append({path, state, isDir});

        // count the number of synced / unsynced files and folders
        if (isSyncedState(state))
        {
            if (isDir)
            {
                syncedFolders++;
            }
            else
            {
                syncedFiles++;
            }
        }
        else
        {
            if (isDir)
            {
                unsyncedFolders++;
            }
            else
            {
                unsyncedFiles++;
            }
        }
    }

    if (mSelection.isEmpty())
    {
        return {};
    }

    // populate Menu
    auto* menuAction = new KActionMenu(this);
    menuAction->setIcon(QIcon::fromTheme(QStringLiteral("mega")));
    menuAction->setText(QStringLiteral("MEGA"));
    bool hasActions = false;

    auto addAction = [this, menuAction, &hasActions](int type,
                                                     int numFiles,
                                                     int numFolders,
                                                     void (MEGASyncPlugin::*slot)())
    {
        QAction* act = createChildAction(menuAction, type, numFiles, numFolders);
        if (act)
        {
            connect(act, &QAction::triggered, this, slot);
            hasActions = true;
        }
    };

    // if there any unsynced files / folders selected
    if (unsyncedFiles || unsyncedFolders)
    {
        addAction(STRING_UPLOAD, unsyncedFiles, unsyncedFolders, &MEGASyncPlugin::uploadFiles);
    }

    // if there are any unsynced folders selected
    if (unsyncedFolders)
    {
        // Backup option
        addAction(STRING_BACKUP, 0, unsyncedFolders, &MEGASyncPlugin::backupFolders);

        // Sync option (only for single folder)
        if (unsyncedFolders == 1 && unsyncedFiles == 0)
        {
            addAction(STRING_SYNC, 0, 0, &MEGASyncPlugin::syncFolder);
        }
    }

    // if there any synced files / folders selected
    if (syncedFiles || syncedFolders)
    {
        addAction(STRING_GETLINK, syncedFiles, syncedFolders, &MEGASyncPlugin::getLinks);
    }

    if (!unsyncedFiles && !unsyncedFolders && (syncedFiles + syncedFolders) == 1)
    {
        if (syncedFolders)
        {
            addAction(STRING_VIEW_ON_MEGA, 0, 0, &MEGASyncPlugin::viewOnMega);
        }
        else
        {
            addAction(STRING_VIEW_VERSIONS, 0, 0, &MEGASyncPlugin::viewPreviousVersions);
        }
    }

    if (!hasActions)
    {
        // Do not show an empty menu
        delete menuAction;
        return {};
    }

    qCDebug(MegaExt::log) << "MEGASYNCPLUGIN : Created actions";

    return {menuAction};
}

int MEGASyncPlugin::getState(const QString& canonicalPath)
{
    // Force getting the state, even if the overlay icons are disabled in the Desktop App
    const QString command =
        canonicalPath + QLatin1Char(PATH_STATE_FLAG_SEPARATOR) + QLatin1Char('1');

    bool ok = false;
    const int state = mClient.sendRequest(OP_PATH_STATE, command).toInt(&ok);

    return ok ? state : RESPONSE_ERROR;
}

bool MEGASyncPlugin::sendPathRequest(char type, const QString& canonicalPath)
{
    return !mClient.sendRequest(type, canonicalPath).isEmpty();
}

void MEGASyncPlugin::endRequest()
{
    mClient.sendRequest(OP_END, QLatin1String(" "));
}

void MEGASyncPlugin::getLinks()
{
    bool sent = false;
    for (const auto& item: selection())
    {
        if (item.state == RESPONSE_SYNCED && sendPathRequest(OP_LINK, item.path))
        {
            sent = true;
        }
    }

    if (sent)
    {
        endRequest();
    }
}

void MEGASyncPlugin::uploadFiles()
{
    bool sent = false;
    for (const auto& item: selection())
    {
        if (!isSyncedState(item.state) && sendPathRequest(OP_UPLOAD, item.path))
        {
            sent = true;
        }
    }

    if (sent)
    {
        endRequest();
    }
}

void MEGASyncPlugin::viewOnMega()
{
    // Only offered when a single synced folder is selected
    if (mSelection.size() == 1 && sendPathRequest(OP_VIEW, mSelection.first().path))
    {
        endRequest();
    }
}

void MEGASyncPlugin::viewPreviousVersions()
{
    // Only offered when a single synced file is selected
    if (mSelection.size() == 1 && sendPathRequest(OP_PREVIOUS, mSelection.first().path))
    {
        endRequest();
    }
}

void MEGASyncPlugin::backupFolders()
{
    bool sent = false;
    for (const auto& item: selection())
    {
        if (item.isDir && !isSyncedState(item.state) && sendPathRequest(OP_BACKUP, item.path))
        {
            sent = true;
        }
    }

    if (sent)
    {
        endRequest();
    }
}

void MEGASyncPlugin::syncFolder()
{
    // Only offered when a single unsynced folder is selected
    for (const auto& item: selection())
    {
        if (item.isDir && !isSyncedState(item.state))
        {
            if (sendPathRequest(OP_SYNC, item.path))
            {
                endRequest();
            }
            break;
        }
    }
}

QString MEGASyncPlugin::getString(int type, int numFiles, int numFolders)
{
    const auto queryString =
        QString::fromLatin1("%1:%2:%3").arg(type).arg(numFiles).arg(numFolders);
    auto res = mClient.sendRequest(OP_STRING, queryString);

    // The answer is the translated string, or the "default" code if there is none
    bool isCode = false;
    const int responseCode = res.toInt(&isCode);
    if (isCode && (responseCode == RESPONSE_ERROR || responseCode == RESPONSE_DEFAULT))
    {
        res.clear();
    }

    return res;
}

QAction*
    MEGASyncPlugin::createChildAction(KActionMenu* menu, int type, int numFiles, int numFolders)
{
    QString actionText = getString(type, numFiles, numFolders);
    if (!actionText.isEmpty())
    {
        auto* act = new QAction(actionText, menu);
        act->setIcon(QIcon::fromTheme(QStringLiteral("mega")));
        menu->addAction(act);
        return act;
    }
    return nullptr;
}

#include "megasync-plugin.moc"
