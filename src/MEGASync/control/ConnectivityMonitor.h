#ifndef CONNECTIVITY_MONITOR_H
#define CONNECTIVITY_MONITOR_H

#include <QNetworkInformation>
#include <QObject>
#include <QStringList>
#include <QtGlobal>
#include <QTimer>

#include <functional>

class QHostAddress;

// Tracks whether the machine is online (QNetworkInformation reachability) and detects network
// changes that keep it online but leave existing connections stale, such as switching Wi-Fi
// networks or a VPN going up or down. The OS backends do not report those, so the active
// addresses are also compared periodically.
class ConnectivityMonitor: public QObject
{
    Q_OBJECT

public:
    // Returns a sorted, comparable snapshot of the active addresses (see activeAddresses()).
    using AddressSnapshotProvider = std::function<QStringList()>;

    explicit ConnectivityMonitor(QObject* parent = nullptr);
    ~ConnectivityMonitor() override = default;

    // Loads the platform-default backend and starts the periodic address check. If no
    // backend is available the monitor stays in its default (online) state.
    void start();

    // Stops reporting changes (used at shutdown).
    void stop();

    // Current cached state. Defaults to true (online) until the backend reports
    // otherwise, matching the old `networkConnectivity = true` initial value.
    bool isOnline() const
    {
        return mOnline;
    }

    // Replaces the address source (tests) and takes a new baseline from it.
    void setAddressSnapshotProvider(AddressSnapshotProvider provider);

    static bool reachabilityIsOnline(QNetworkInformation::Reachability reachability);

    // Whether an address can carry the app's traffic, i.e. its change matters: loopback,
    // link-local and Teredo addresses are ignored.
    static bool isRelevantAddress(const QHostAddress& address);

    // Relevant addresses of the interfaces that are up and running, as sorted
    // "interface|address" entries.
    static QStringList activeAddresses();

signals:
    // Emitted only on an actual transition, never on every backend tick.
    void connectivityChanged(bool online);

    // The network changed while online: connectivity was restored, or the active
    // interfaces/addresses changed. Connections opened on the previous network may be stale.
    void networkChanged();

public slots:
    void onReachabilityChanged(QNetworkInformation::Reachability reachability);

    // Compares the active addresses with the last snapshot (run by the timer and on
    // transport medium changes).
    void checkNetworkAddresses();

private:
    bool mOnline = true;
    AddressSnapshotProvider mAddressSnapshotProvider;
    QStringList mAddresses;
    QTimer mAddressCheckTimer;
};

#endif // CONNECTIVITY_MONITOR_H
