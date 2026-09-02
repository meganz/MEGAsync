#include "ConnectivityMonitor.h"

#include "megaapi.h"

using namespace mega;

ConnectivityMonitor::ConnectivityMonitor(QObject* parent):
    QObject(parent)
{}

void ConnectivityMonitor::start()
{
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

    // When the platform plugin is missing, Qt still loads a "dummy" backend whose
    // reachability() is permanently Unknown. Seeding from it would pin the app
    // offline, so only trust a backend that actually reports reachability;
    // otherwise stay online by default.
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

bool ConnectivityMonitor::reachabilityIsOnline(QNetworkInformation::Reachability reachability)
{
    return reachability == QNetworkInformation::Reachability::Online;
}

void ConnectivityMonitor::onReachabilityChanged(QNetworkInformation::Reachability reachability)
{
    const bool online = reachabilityIsOnline(reachability);
    if (online == mOnline)
    {
        return;
    }

    mOnline = online;
    MegaApi::log(MegaApi::LOG_LEVEL_INFO,
                 online ? "ConnectivityMonitor: network reachable" :
                          "ConnectivityMonitor: network disconnected");
    emit connectivityChanged(mOnline);
}
