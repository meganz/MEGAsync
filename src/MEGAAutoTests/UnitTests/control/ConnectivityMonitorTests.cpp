#include "ConnectivityMonitor.h"
#include <catch.hpp>

#include <QHostAddress>

/**
 * Tests for ConnectivityMonitor's state and change detection.
 *
 * start() is not called: it loads the real platform backend and starts the periodic check.
 * The reachability slot and the address check are driven directly instead, with a fake
 * address source, so no event loop is needed.
 */

namespace
{
using Reachability = QNetworkInformation::Reachability;

struct MonitorFixture
{
    MonitorFixture()
    {
        monitor.setAddressSnapshotProvider(
            [this]()
            {
                return addresses;
            });
        QObject::connect(&monitor,
                         &ConnectivityMonitor::connectivityChanged,
                         [this](bool online)
                         {
                             connectivityChanges.append(online);
                         });
        QObject::connect(&monitor,
                         &ConnectivityMonitor::networkChanged,
                         [this]()
                         {
                             ++networkChanges;
                         });
    }

    QStringList addresses{QStringLiteral("eth0|192.168.1.10")};
    ConnectivityMonitor monitor;
    QList<bool> connectivityChanges;
    int networkChanges = 0;
};
}

TEST_CASE("Only a disconnected network counts as offline", "[connectivity]")
{
    CHECK_FALSE(ConnectivityMonitor::reachabilityIsOnline(Reachability::Disconnected));
    CHECK(ConnectivityMonitor::reachabilityIsOnline(Reachability::Online));
    // The OS' own internet probe failed (e.g. behind a proxy), MEGA may still be reachable.
    CHECK(ConnectivityMonitor::reachabilityIsOnline(Reachability::Local));
    CHECK(ConnectivityMonitor::reachabilityIsOnline(Reachability::Site));
    CHECK(ConnectivityMonitor::reachabilityIsOnline(Reachability::Unknown));
}

TEST_CASE("Loopback, link-local and Teredo addresses are not relevant", "[connectivity]")
{
    const auto isRelevant = [](const char* address)
    {
        return ConnectivityMonitor::isRelevantAddress(QHostAddress(QString::fromLatin1(address)));
    };

    CHECK_FALSE(ConnectivityMonitor::isRelevantAddress(QHostAddress()));
    CHECK_FALSE(isRelevant("127.0.0.1"));
    CHECK_FALSE(isRelevant("::1"));
    CHECK_FALSE(isRelevant("169.254.10.20"));
    CHECK_FALSE(isRelevant("fe80::1c2d:3e4f:5a6b:7c8d"));
    CHECK_FALSE(isRelevant("2001:0:4136:e378:8000:63bf:3fff:fdd2"));

    CHECK(isRelevant("192.168.1.10"));
    CHECK(isRelevant("10.8.0.2"));
    CHECK(isRelevant("100.101.102.103"));
    CHECK(isRelevant("2a02:1234:5678::1"));
    // Unique local addresses are stable and used by VPNs, so their changes matter.
    CHECK(isRelevant("fd7a:115c:a1e0::1"));
}

TEST_CASE_METHOD(MonitorFixture,
                 "Unchanged addresses do not report a network change",
                 "[connectivity]")
{
    monitor.checkNetworkAddresses();
    monitor.checkNetworkAddresses();

    CHECK(networkChanges == 0);
    CHECK(connectivityChanges.isEmpty());
}

TEST_CASE_METHOD(MonitorFixture,
                 "Changed addresses while online report one network change",
                 "[connectivity]")
{
    SECTION("Another network")
    {
        addresses = {QStringLiteral("wlan0|10.0.0.5")};
    }
    SECTION("A VPN coming up")
    {
        addresses.append(QStringLiteral("tun0|10.8.0.2"));
    }
    SECTION("A VPN going down")
    {
        addresses.append(QStringLiteral("tun0|10.8.0.2"));
        monitor.checkNetworkAddresses();
        REQUIRE(networkChanges == 1);
        networkChanges = 0;

        addresses.removeLast();
    }

    monitor.checkNetworkAddresses();
    CHECK(networkChanges == 1);

    // The new addresses are the baseline from now on.
    monitor.checkNetworkAddresses();
    CHECK(networkChanges == 1);
    CHECK(connectivityChanges.isEmpty());
}

TEST_CASE_METHOD(MonitorFixture,
                 "Going offline and back online reports one network change",
                 "[connectivity]")
{
    monitor.onReachabilityChanged(Reachability::Disconnected);
    CHECK(connectivityChanges == QList<bool>{false});
    CHECK_FALSE(monitor.isOnline());

    // Address changes while offline are not reported.
    addresses = {QStringLiteral("wlan0|10.0.0.5")};
    monitor.checkNetworkAddresses();
    CHECK(networkChanges == 0);

    monitor.onReachabilityChanged(Reachability::Online);
    CHECK(connectivityChanges == QList<bool>{false, true});
    CHECK(monitor.isOnline());
    CHECK(networkChanges == 1);

    // Addresses taken when coming back online are the baseline.
    monitor.checkNetworkAddresses();
    CHECK(networkChanges == 1);
}

TEST_CASE_METHOD(MonitorFixture,
                 "Reachability changes that stay online report nothing",
                 "[connectivity]")
{
    monitor.onReachabilityChanged(Reachability::Local);
    monitor.onReachabilityChanged(Reachability::Site);
    monitor.onReachabilityChanged(Reachability::Unknown);
    monitor.onReachabilityChanged(Reachability::Online);

    CHECK(monitor.isOnline());
    CHECK(connectivityChanges.isEmpty());
    CHECK(networkChanges == 0);
}
