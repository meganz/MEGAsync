#include "megasync-plugin-common.h"
#include <KConfigGroup>
#include <KDesktopFile>
#include <KOverlayIconPlugin>
#include <KPluginFactory>

#include <QFile>
#include <QFileInfo>
#include <QLocalSocket>
#include <QTimer>
#include <QUrl>

using namespace MegaExt;

class MegasyncDolphinOverlayPlugin: public KOverlayIconPlugin
{
    Q_PLUGIN_METADATA(IID "io.mega.megasync-plugin-overlay" FILE "megasync-plugin-overlay.json")

    Q_OBJECT

    static constexpr int NOTIFY_RECONNECT_INTERVAL_MS = 5000;

    QLocalSocket mNotifySocket;
    QString mNotifySocketPath;
    QTimer mNotifyReconnectTimer;

    Client mClient;

private Q_SLOTS:

    void onNotifySocketConnected()
    {
        qCDebug(MegaExt::log) << "MEGASYNCOVERLAYPLUGIN: connected to Notify Server";
        mNotifyReconnectTimer.stop();
    }

    void onNotifySocketDisconnected()
    {
        qCDebug(MegaExt::log) << "MEGASYNCOVERLAYPLUGIN: disconnected from Notify Server";
        mNotifyReconnectTimer.start();
    }

    void onNotifySocketError()
    {
        // This is the usual case when the Desktop App is not running
        qCDebug(MegaExt::log) << "MEGASYNCOVERLAYPLUGIN: error in connection to notify server:"
                              << mNotifySocket.errorString();
        if (mNotifySocket.state() != QLocalSocket::ConnectedState)
        {
            mNotifyReconnectTimer.start();
        }
    }

    void connectToNotifyServer()
    {
        if (mNotifySocket.state() == QLocalSocket::UnconnectedState)
        {
            mNotifySocket.connectToServer(mNotifySocketPath);
        }
    }

    void onNotification()
    {
        while (mNotifySocket.canReadLine())
        {
            // A notification is one line: its type followed by a path
            QByteArray line = mNotifySocket.readLine();
            if (line.endsWith('\n'))
            {
                line.chop(1);
            }
            if (line.size() < 2)
            {
                continue;
            }

            const char type = line.at(0);
            const auto path = QString::fromUtf8(line.mid(1));

            switch (type)
            {
                case NOTIFY_ITEM_CHANGED:
                    break;
                case NOTIFY_SYNC_ADDED:
                case NOTIFY_SYNC_DELETED:
                    // "." is sent when there are no syncs
                    if (path == QLatin1String("."))
                    {
                        continue;
                    }
                    // Refresh the sync folder itself
                    break;
                default:
                    qCDebug(MegaExt::log)
                        << "MEGASYNCOVERLAYPLUGIN: unexpected notification type" << type;
                    continue;
            }

            const auto url = QUrl::fromLocalFile(path);
            Q_EMIT overlaysChanged(url, getOverlays(url));
        }
    }

public:
    MegasyncDolphinOverlayPlugin():
        mNotifySocketPath(socketPath(QLatin1String("notify.socket")))
    {
        qCDebug(MegaExt::log) << "MEGASYNCOVERLAYPLUGIN: Loading plugin ... ";

        connect(&mNotifySocket,
                &QLocalSocket::connected,
                this,
                &MegasyncDolphinOverlayPlugin::onNotifySocketConnected);
        connect(&mNotifySocket,
                &QLocalSocket::disconnected,
                this,
                &MegasyncDolphinOverlayPlugin::onNotifySocketDisconnected);
        connect(&mNotifySocket,
                &QLocalSocket::readyRead,
                this,
                &MegasyncDolphinOverlayPlugin::onNotification);
        connect(&mNotifySocket,
                &QLocalSocket::errorOccurred,
                this,
                &MegasyncDolphinOverlayPlugin::onNotifySocketError);

        // The Desktop App may be started, or restarted, after the file manager
        mNotifyReconnectTimer.setInterval(NOTIFY_RECONNECT_INTERVAL_MS);
        connect(&mNotifyReconnectTimer,
                &QTimer::timeout,
                this,
                &MegasyncDolphinOverlayPlugin::connectToNotifyServer);

        connectToNotifyServer();
    }

    ~MegasyncDolphinOverlayPlugin() override
    {
        mNotifyReconnectTimer.stop();
        mNotifySocket.disconnect(this);
        mNotifySocket.abort();
    }

    QStringList getOverlays(const QUrl& url) override
    {
        if (!url.isLocalFile())
        {
            return {};
        }

        const QFileInfo fileInfo(url.toLocalFile());

        switch (getState(fileInfo))
        {
            case RESPONSE_SYNCED:
                return {QLatin1String("mega-dolphin-synced")};
            case RESPONSE_PENDING:
                return {QLatin1String("mega-dolphin-pending")};
            case RESPONSE_SYNCING:
                return {QLatin1String("mega-dolphin-syncing")};
            case RESPONSE_DEFAULT:
            case RESPONSE_IGNORED:
                if (fileInfo.isDir())
                {
                    restoreDefaultFolderIcon(fileInfo.filePath());
                }
                break;
            case RESPONSE_ERROR:
            default:
                // Don't change or remove the icon if MEGASync is not running
                break;
        }

        return {};
    }

private:
    int getState(const QFileInfo& fileInfo)
    {
        const auto canonicalPath = fileInfo.canonicalFilePath();
        if (canonicalPath.isEmpty())
        {
            return RESPONSE_ERROR;
        }

        bool ok = false;
        const int state = mClient.sendRequest(OP_PATH_STATE, canonicalPath).toInt(&ok);

        return ok ? state : RESPONSE_ERROR;
    }

    // Remove the MEGA icon from a folder which is not synced
    static void restoreDefaultFolderIcon(const QString& folderPath)
    {
        const QString desktopFilePath = folderPath + QLatin1String("/.directory");
        if (!QFile::exists(desktopFilePath))
        {
            return;
        }

        KDesktopFile desktopFile(desktopFilePath);
        if (!desktopFile.hasGroup(QLatin1String("Desktop Entry")))
        {
            return;
        }

        KConfigGroup group = desktopFile.group(QLatin1String("Desktop Entry"));
        const auto iconPath = group.readEntry(QLatin1String("Icon"), QString());
        const bool isMegaIcon = iconPath == QLatin1String("mega") ||
                                (iconPath.contains(QLatin1String("/usr/share/icons")) &&
                                 iconPath.contains(QLatin1String("apps/mega.png")));
        if (!isMegaIcon)
        {
            return;
        }

        group.deleteEntry(QLatin1String("Icon"));
        // Ensure changes are written to the file
        group.sync();

        // Remove the file if nothing is left in it
        QFile desktopFileHandle(desktopFilePath);
        if (desktopFileHandle.size() == 0)
        {
            desktopFileHandle.remove();
        }
    }
};

#include "megasync-plugin-overlay.moc"
