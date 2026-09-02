#ifndef CONNECTIVITY_MONITOR_H
#define CONNECTIVITY_MONITOR_H

#include <QNetworkInformation>
#include <QObject>
#include <QtGlobal>

class ConnectivityMonitor: public QObject
{
    Q_OBJECT

public:
    explicit ConnectivityMonitor(QObject* parent = nullptr);
    ~ConnectivityMonitor() override = default;

    // Loads the platform-default backend. If no backend is available the
    // monitor stays in its default (online) state.
    void start();

    // Current cached state. Defaults to true (online) until the backend reports
    // otherwise, matching the old `networkConnectivity = true` initial value.
    bool isOnline() const
    {
        return mOnline;
    }

signals:
    // Emitted only on an actual transition, never on every backend tick.
    void connectivityChanged(bool online);

private slots:
    void onReachabilityChanged(QNetworkInformation::Reachability reachability);

private:
    static bool reachabilityIsOnline(QNetworkInformation::Reachability reachability);

private:
    bool mOnline = true;
};

#endif // CONNECTIVITY_MONITOR_H
