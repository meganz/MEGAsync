#ifndef MEGA_SYNC_PLUGIN_COMMON_H
#define MEGA_SYNC_PLUGIN_COMMON_H

#include <QByteArray>
#include <QDeadlineTimer>
#include <QDir>
#include <QLocalSocket>
#include <QLoggingCategory>
#include <QStandardPaths>
#include <QString>

// Code shared by the action plugin and the overlay plugin: protocol of the Desktop App
// extension server, and a client to send requests to it.
namespace MegaExt
{
enum FileState
{
    RESPONSE_SYNCED = 0,
    RESPONSE_PENDING = 1,
    RESPONSE_SYNCING = 2,
    RESPONSE_IGNORED = 3,
    RESPONSE_PAUSED = 4,
    RESPONSE_DEFAULT = 9,
    RESPONSE_ERROR = 10,
};

enum StringID
{
    STRING_UPLOAD = 0,
    STRING_GETLINK = 1,
    STRING_VIEW_ON_MEGA = 5,
    STRING_VIEW_VERSIONS = 6,
    STRING_BACKUP = 7,
    STRING_SYNC = 8
};

// Requests to the extension server
constexpr char OP_PATH_STATE = 'P'; // Path state
constexpr char OP_END = 'E'; // End operation
constexpr char OP_UPLOAD = 'F'; // File-Folder upload
constexpr char OP_LINK = 'L'; // paste Link
constexpr char OP_STRING = 'T'; // Get Translated String
constexpr char OP_VIEW = 'V'; // View on MEGA
constexpr char OP_PREVIOUS = 'R'; // View previous versions
constexpr char OP_BACKUP = 'B'; // Backup folder
constexpr char OP_SYNC = 'Y'; // Sync folder

// Separates the path from the "force get state" flag in a path state request
constexpr char PATH_STATE_FLAG_SEPARATOR = 0x1C;

// Notifications from the notify server
constexpr char NOTIFY_ITEM_CHANGED = 'P';
constexpr char NOTIFY_SYNC_ADDED = 'A';
constexpr char NOTIFY_SYNC_DELETED = 'D';

// Debug messages are disabled by default, enable them with:
// QT_LOGGING_RULES="io.mega.dolphin.debug=true"
inline const QLoggingCategory& log()
{
    static const QLoggingCategory category("io.mega.dolphin", QtInfoMsg);
    return category;
}

// Path of a socket of the Desktop App
inline QString socketPath(const QString& fileName)
{
    return QStandardPaths::writableLocation(QStandardPaths::GenericDataLocation) +
           QDir::separator() + QLatin1String("data/Mega Limited/MEGAsync/") + fileName;
}

inline bool isSyncedState(int state)
{
    return state == RESPONSE_SYNCED || state == RESPONSE_SYNCING || state == RESPONSE_PENDING;
}

// Client of the extension server.
// Requests are synchronous and are made from the UI thread of the file manager, so every wait
// is bounded, and requests are skipped for a while after a failure.
class Client
{
public:
    Client():
        mSocketPath(socketPath(QLatin1String("mega.socket")))
    {}

    // Send a request and return the answer, or an empty string on failure.
    QString sendRequest(char type, const QString& command)
    {
        if (!mBackOff.hasExpired())
        {
            return {};
        }

        // The server may have closed the connection without us noticing it yet. In that case
        // the request fails at once: try it again on a new connection.
        for (int attempt = 0; attempt < 2; ++attempt)
        {
            const bool reusedConnection = mSocket.state() == QLocalSocket::ConnectedState;
            if (!reusedConnection && !connectToServer())
            {
                return {};
            }

            QString answer;
            const Result result = exchange(type, command, answer);
            if (result == Result::OK)
            {
                return answer;
            }

            // A late answer would be taken for the answer to the next request
            mSocket.abort();

            if (result == Result::TIMED_OUT)
            {
                qCDebug(log) << "MEGA: no answer from the Desktop App to request" << type;
                mBackOff.setRemainingTime(REPLY_BACK_OFF_MS);
                return {};
            }

            if (!reusedConnection)
            {
                break;
            }
        }

        return {};
    }

private:
    enum class Result
    {
        OK,
        FAILED,
        TIMED_OUT,
    };

    bool connectToServer()
    {
        mSocket.abort();
        mSocket.connectToServer(mSocketPath);
        if (!mSocket.waitForConnected(CONNECT_TIMEOUT_MS))
        {
            qCDebug(log) << "MEGA: unable to connect to the Desktop App:" << mSocket.errorString();
            mSocket.abort();
            mBackOff.setRemainingTime(CONNECT_BACK_OFF_MS);
            return false;
        }
        return true;
    }

    Result exchange(char type, const QString& command, QString& answer)
    {
        // Nothing is expected from the server before the request
        mSocket.readAll();

        QByteArray request;
        request.append(type);
        request.append(':');
        request.append(command.toUtf8());

        if (mSocket.write(request) != request.size())
        {
            return Result::FAILED;
        }
        mSocket.flush();

        // The answer is one line, utf-8 encoded
        const QDeadlineTimer deadline(REPLY_TIMEOUT_MS);
        while (!mSocket.canReadLine())
        {
            if (!mSocket.waitForReadyRead(static_cast<int>(deadline.remainingTime())))
            {
                return mSocket.state() == QLocalSocket::ConnectedState ? Result::TIMED_OUT :
                                                                         Result::FAILED;
            }
        }

        answer = QString::fromUtf8(mSocket.readLine().trimmed());
        return Result::OK;
    }

    static constexpr int CONNECT_TIMEOUT_MS = 500;
    static constexpr int REPLY_TIMEOUT_MS = 3000;
    // Time during which requests are skipped after a failure
    static constexpr int CONNECT_BACK_OFF_MS = 1000;
    static constexpr int REPLY_BACK_OFF_MS = 5000;

    QLocalSocket mSocket;
    QString mSocketPath;
    QDeadlineTimer mBackOff;
};
}

#endif
