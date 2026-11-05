#include "ConnectivityMonitor.h"

#include "megaapi.h"

#include <QHostAddress>
#include <QNetworkInterface>

#include <chrono>
#include <utility>

using namespace mega;

namespace
{
// Same period as the QNetworkInterface poll this complements used to run at.
constexpr std::chrono::seconds ADDRESS_CHECK_INTERVAL{30};

// Teredo (Windows' IPv6-over-UDP tunnel) addresses follow the NAT mapping, not the network.
const QHostAddress TEREDO_PREFIX(QStringLiteral("2001::"));
constexpr int TEREDO_PREFIX_LENGTH = 32;
}

ConnectivityMonitor::ConnectivityMonitor(QObject* parent):
    QObject(parent),
    mAddressSnapshotProvider(&ConnectivityMonitor::activeAddresses)
{
    mAddressCheckTimer.setInterval(ADDRESS_CHECK_INTERVAL);
    connect(&mAddressCheckTimer,
            &QTimer::timeout,
            this,
            &ConnectivityMonitor::checkNetworkAddresses);
}

void ConnectivityMonitor::start()
{
    // Runs whatever the backend supports: it is the only change detection without one.
    mAddresses = mAddressSnapshotProvider();
    mAddressCheckTimer.start();

    if (!QNetworkInformation::loadDefaultBackend())
    {
        // No backend available: keep the default online state rather than showing
        // a false "offline".
        MegaApi::log(MegaApi::LOG_LEVEL_WARNING,
                     "ConnectivityMonitor: no QNetworkInformation backend available, "
                     "defaulting to online");
        return;
    }

    QNetworkInformation* info = QNetworkInformation::instance();
    if (!info)
    {
        return;
    }

    // A new medium (e.g. Ethernet to Wi-Fi) usually means new addresses: check right away
    // instead of waiting for the next periodic check.
    connect(info,
            &QNetworkInformation::transportMediumChanged,
            this,
            &ConnectivityMonitor::checkNetworkAddresses);

    // When the platform plugin is missing, Qt still loads a "dummy" backend whose
    // reachability() is permanently Unknown, so only listen to a backend that
    // actually reports reachability; otherwise stay online by default.
    if (!info->supports(QNetworkInformation::Feature::Reachability))
    {
        MegaApi::log(MegaApi::LOG_LEVEL_WARNING,
                     QString::fromUtf8("ConnectivityMonitor: backend '%1' has no reachability "
                                       "support, defaulting to online")
                         .arg(info->backendName())
                         .toUtf8()
                         .constData());
        return;
    }

    connect(info,
            &QNetworkInformation::reachabilityChanged,
            this,
            &ConnectivityMonitor::onReachabilityChanged);

    mOnline = reachabilityIsOnline(info->reachability());

    MegaApi::log(MegaApi::LOG_LEVEL_INFO,
                 QString::fromUtf8("ConnectivityMonitor: backend '%1', online=%2")
                     .arg(info->backendName())
                     .arg(mOnline)
                     .toUtf8()
                     .constData());
}

void ConnectivityMonitor::stop()
{
    mAddressCheckTimer.stop();

    if (QNetworkInformation* info = QNetworkInformation::instance())
    {
        disconnect(info, nullptr, this, nullptr);
    }
}

void ConnectivityMonitor::setAddressSnapshotProvider(AddressSnapshotProvider provider)
{
    mAddressSnapshotProvider = std::move(provider);
    mAddresses = mAddressSnapshotProvider();
}

bool ConnectivityMonitor::reachabilityIsOnline(QNetworkInformation::Reachability reachability)
{
    // Only a definite "no network" counts as offline. Local and Site mean the OS' own internet
    // probe failed, which is common behind corporate proxies and firewalls even though MEGA is
    // reachable; Unknown means the backend cannot tell.
    return reachability != QNetworkInformation::Reachability::Disconnected;
}

bool ConnectivityMonitor::isRelevantAddress(const QHostAddress& address)
{
    return !address.isNull() && !address.isLoopback() && !address.isLinkLocal() &&
           !address.isInSubnet(TEREDO_PREFIX, TEREDO_PREFIX_LENGTH);
}

QStringList ConnectivityMonitor::activeAddresses()
{
    QStringList addresses;

    const QList<QNetworkInterface> interfaces = QNetworkInterface::allInterfaces();
    for (const QNetworkInterface& networkInterface: interfaces)
    {
        const QNetworkInterface::InterfaceFlags flags = networkInterface.flags();
        if (!flags.testFlag(QNetworkInterface::IsUp) ||
            !flags.testFlag(QNetworkInterface::IsRunning) ||
            flags.testFlag(QNetworkInterface::IsLoopBack))
        {
            continue;
        }

        const QList<QNetworkAddressEntry> entries = networkInterface.addressEntries();
        for (const QNetworkAddressEntry& entry: entries)
        {
            if (isRelevantAddress(entry.ip()))
            {
                addresses.append(networkInterface.name() + QLatin1Char('|') +
                                 entry.ip().toString());
            }
        }
    }

    addresses.sort();
    return addresses;
}

void ConnectivityMonitor::onReachabilityChanged(QNetworkInformation::Reachability reachability)
{
    const bool online = reachabilityIsOnline(reachability);
    if (online == mOnline)
    {
        return;
    }

    mOnline = online;
    // Any address change up to now is covered by this transition (and the reconnect it
    // triggers when coming back online), so compare against the current addresses from now on.
    mAddresses = mAddressSnapshotProvider();

    MegaApi::log(MegaApi::LOG_LEVEL_INFO,
                 online ? "ConnectivityMonitor: network reachable" :
                          "ConnectivityMonitor: network disconnected");
    emit connectivityChanged(mOnline);

    if (mOnline)
    {
        emit networkChanged();
    }
}

void ConnectivityMonitor::checkNetworkAddresses()
{
    QStringList addresses = mAddressSnapshotProvider();
    if (addresses == mAddresses)
    {
        return;
    }

    mAddresses = std::move(addresses);

    // Reconnecting is pointless while offline; coming back online triggers it anyway.
    if (!mOnline)
    {
        return;
    }

    MegaApi::log(MegaApi::LOG_LEVEL_INFO, "ConnectivityMonitor: local network change detected");
    emit networkChanged();
}
