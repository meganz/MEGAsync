#include "ScaleFactorManager.h"
#include <catch.hpp>

#include <QCoreApplication>
#include <QEvent>
#include <QGuiApplication>
#include <QScreen>
#include <QtGui/private/qhighdpiscaling_p.h>
#include <QtGui/qpa/qplatformscreen.h>
#include <QtGui/qpa/qplatformwindow.h>
#include <QtGui/qpa/qwindowsysteminterface.h>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <memory>

#ifdef Q_OS_WIN
#include "platform/win/ScaleFactorMonitor.h"

#include <vector>
#endif

// Narrow access to the window-transition state; the production API remains unchanged.
class ScaleFactorManagerTestAccess
{
public:
    using WindowState = ScaleFactorManager::WatchedWindow;

    static void expectResize(WindowState& state,
                             const QSize& size,
                             const QSize& platformSize,
                             const QSize& previousPlatformSize,
                             qint64 timeout = 1000,
                             bool fixedSize = false)
    {
        state.invalidateResize();
        state.setSize = ScaleFactorManager::SetSize{size,
                                                    platformSize,
                                                    previousPlatformSize,
                                                    QDeadlineTimer(timeout),
                                                    fixedSize};
    }

    static bool compensates(bool nativeDpiChanged,
                            double previousFactor,
                            double factor,
                            bool managedMove = true)
    {
        return ScaleFactorManager::needsScreenChangeCompensation(nativeDpiChanged,
                                                                 previousFactor,
                                                                 factor,
                                                                 managedMove);
    }

    static void watchWaylandWindow(ScaleFactorManager& manager, QWindow* window)
    {
        manager.mIsWayland = true;
        manager.watchWindow(window);
        qGuiApp->installEventFilter(&manager);
    }

    static void expectResize(ScaleFactorManager& manager,
                             QWindow* window,
                             const QSize& previousPlatformSize)
    {
        manager.watchCompositorResize(window, window->size(), previousPlatformSize);
    }

    static int maxRecordedPlatformSizes()
    {
        return ScaleFactorManager::MAX_RECORDED_PLATFORM_SIZES;
    }

    static bool hasPendingResize(const ScaleFactorManager& manager, QWindow* window)
    {
        const auto it = manager.mWindows.constFind(window);
        return it != manager.mWindows.cend() && it->setSize.has_value();
    }

    static void expireResize(ScaleFactorManager& manager, QWindow* window)
    {
        manager.mWindows[window].setSize->deadline = QDeadlineTimer(0);
    }

    static void watchWindowsWindow(ScaleFactorManager& manager, QWindow* window)
    {
        manager.mIsWayland = false;
        manager.watchWindow(window);
    }

    static void setManagedFactor(ScaleFactorManager& manager, QScreen* screen, double factor)
    {
        manager.mManagedScreens.insert(screen->name());
        QHighDpiScaling::setScreenFactor(screen, factor);
    }

    // The way the manager sets a factor (on the screen object and its name, windows rescaled)
    static void setScreenFactor(ScaleFactorManager& manager, QScreen* screen, double factor)
    {
        const bool managed = manager.mManagedScreens.contains(screen->name());
        manager.mManagedScreens.insert(screen->name());
        manager.setScreenFactor(screen, factor, managed);
    }
};

namespace
{
#ifdef Q_OS_WIN
// Added only with the offscreen plugin: native QPA plugins require their own screen types.
class ScaleFactorTestScreen: public QPlatformScreen
{
public:
    ScaleFactorTestScreen(const QString& name, const QRect& geometry):
        mName(name),
        mGeometry(geometry)
    {
        QWindowSystemInterface::handleScreenAdded(this);
    }

    ~ScaleFactorTestScreen() override
    {
        for (auto* sibling: siblings)
        {
            if (sibling != this)
            {
                static_cast<ScaleFactorTestScreen*>(sibling)->siblings.removeAll(this);
            }
        }
    }

    QRect geometry() const override
    {
        return mGeometry;
    }

    int depth() const override
    {
        return 32;
    }

    QImage::Format format() const override
    {
        return QImage::Format_RGB32;
    }

    QString name() const override
    {
        return mName;
    }

    QDpi logicalDpi() const override
    {
        return {96., 96.};
    }

    QDpi logicalBaseDpi() const override
    {
        return {96., 96.};
    }

    QList<QPlatformScreen*> virtualSiblings() const override
    {
        return siblings.isEmpty() ?
                   QList<QPlatformScreen*>{const_cast<ScaleFactorTestScreen*>(this)} :
                   siblings;
    }

    QList<QPlatformScreen*> siblings;

private:
    QString mName;
    QRect mGeometry;
};

struct ScaleFactorTestScreenDeleter
{
    void operator()(ScaleFactorTestScreen* screen) const
    {
        QHighDpiScaling::setScreenFactor(screen->screen(), 1.);
        // Qt removes both the QScreen and its heap-allocated QPlatformScreen.
        QWindowSystemInterface::handleScreenRemoved(screen);
    }
};

using ScaleFactorTestScreenOwner =
    std::unique_ptr<ScaleFactorTestScreen, ScaleFactorTestScreenDeleter>;
#endif
}

TEST_CASE("ScaleFactorManager::fitWindowGeometry()")
{
    // Windows 11 at 125%, reduced to 1: 1920x1032 available (48px taskbar), 1px borders and a
    // 31px title bar at the native scale (39px)
    const QRect available(0, 0, 1920, 1032);
    const QMargins frame(1, 39, 1, 1);
    const QSize minimum(705, 765);

    SECTION("Window that fits: unchanged")
    {
        const QRect geometry(100, 100, 705, 765);
        CHECK(ScaleFactorManager::fitWindowGeometry(geometry, frame, minimum, available) ==
              geometry);
    }

    SECTION("Window partly below the taskbar: moved up, frame included")
    {
        const auto fitted = ScaleFactorManager::fitWindowGeometry(QRect(100, 300, 705, 765),
                                                                  frame,
                                                                  minimum,
                                                                  available);
        CHECK(fitted == QRect(100, 1032 - 1 - 765, 705, 765));
        CHECK(fitted.marginsAdded(frame).bottom() == available.bottom());
    }

    SECTION("Window partly left of or above the screen: moved inside, frame included")
    {
        CHECK(ScaleFactorManager::fitWindowGeometry(QRect(-50, 0, 705, 765),
                                                    frame,
                                                    minimum,
                                                    available) == QRect(1, 39, 705, 765));
    }

    SECTION("Window bigger than the available area: shrunk, not below its minimum size")
    {
        CHECK(ScaleFactorManager::fitWindowGeometry(QRect(0, 0, 3000, 2000),
                                                    frame,
                                                    QSize(),
                                                    available) ==
              QRect(1, 39, 1920 - 2, 1032 - 40));
        // Still bigger at its minimum size: top left corner kept visible
        CHECK(ScaleFactorManager::fitWindowGeometry(QRect(0, 0, 705, 765),
                                                    frame,
                                                    minimum,
                                                    QRect(0, 0, 1366, 720)) ==
              QRect(1, 39, 705, 765));
    }

    SECTION("Kept within its maximum size (fixed size window)")
    {
        // Fixed size: minimum = maximum, whatever the requested size
        const QSize fixed(640, 472);
        const auto fitted = ScaleFactorManager::fitWindowGeometry(QRect(100, 100, 910, 670),
                                                                  frame,
                                                                  fixed,
                                                                  available,
                                                                  fixed);
        CHECK(fitted.size() == fixed);
        CHECK(fitted.topLeft() == QPoint(100, 100));
        // Maximum only
        CHECK(ScaleFactorManager::fitWindowGeometry(QRect(0, 0, 900, 900),
                                                    frame,
                                                    minimum,
                                                    available,
                                                    QSize(800, 800))
                  .size() == QSize(800, 800));
    }

    SECTION("Invalid values: unchanged")
    {
        const QRect geometry(100, 100, 705, 765);
        CHECK(ScaleFactorManager::fitWindowGeometry(geometry, frame, minimum, QRect()) == geometry);
        CHECK(ScaleFactorManager::fitWindowGeometry(QRect(), frame, minimum, available) == QRect());
    }
}

TEST_CASE("ScaleFactorManager::computeTrackSizes()")
{
    // Windows 11 at 100%: 1px borders and a 31px title bar, 1px bottom border
    const QSize frame(2, 32);
    const auto toNativeFrameSize = [frame](const QSize& size) -> std::optional<QSize>
    {
        return size + frame;
    };
    const auto noNativeFrameSize = [](const QSize&) -> std::optional<QSize>
    {
        return std::nullopt;
    };
    // Frameless window: no frame added
    const auto toNativeFramelessSize = [](const QSize& size) -> std::optional<QSize>
    {
        return size;
    };
    const QSize unbounded(ScaleFactorManager::WINDOW_SIZE_MAX, ScaleFactorManager::WINDOW_SIZE_MAX);

    SECTION("Minimum and maximum sizes: both set, frame included")
    {
        const auto sizes = ScaleFactorManager::computeTrackSizes(QSize(705, 765),
                                                                 QSize(900, 900),
                                                                 toNativeFrameSize);
        REQUIRE(sizes);
        CHECK(sizes->minimumWidth == 707);
        CHECK(sizes->minimumHeight == 797);
        CHECK(sizes->maximumWidth == 902);
        CHECK(sizes->maximumHeight == 932);
    }

    SECTION("No minimum size: the platform default is kept")
    {
        const auto sizes =
            ScaleFactorManager::computeTrackSizes(QSize(0, 0), unbounded, toNativeFrameSize);
        REQUIRE(sizes);
        CHECK_FALSE(sizes->minimumWidth);
        CHECK_FALSE(sizes->minimumHeight);
        CHECK_FALSE(sizes->maximumWidth);
        CHECK_FALSE(sizes->maximumHeight);
    }

    SECTION("Minimum size in one dimension only")
    {
        const auto sizes =
            ScaleFactorManager::computeTrackSizes(QSize(600, 0), unbounded, toNativeFrameSize);
        REQUIRE(sizes);
        CHECK(sizes->minimumWidth == 602);
        CHECK_FALSE(sizes->minimumHeight);
    }

    SECTION("Maximum size in one dimension only")
    {
        const auto sizes =
            ScaleFactorManager::computeTrackSizes(QSize(0, 0),
                                                  QSize(ScaleFactorManager::WINDOW_SIZE_MAX, 800),
                                                  toNativeFrameSize);
        REQUIRE(sizes);
        CHECK_FALSE(sizes->maximumWidth);
        CHECK(sizes->maximumHeight == 832);
    }

    SECTION("Maximum size below the minimum: raised to it")
    {
        const auto sizes = ScaleFactorManager::computeTrackSizes(QSize(600, 400),
                                                                 QSize(500, 300),
                                                                 toNativeFrameSize);
        REQUIRE(sizes);
        CHECK(sizes->maximumWidth == 602);
        CHECK(sizes->maximumHeight == 432);
    }

    SECTION("Fixed size window")
    {
        const auto sizes = ScaleFactorManager::computeTrackSizes(QSize(640, 472),
                                                                 QSize(640, 472),
                                                                 toNativeFrameSize);
        REQUIRE(sizes);
        CHECK(sizes->minimumWidth == sizes->maximumWidth);
        CHECK(sizes->minimumHeight == sizes->maximumHeight);
    }

    SECTION("Frameless window without a minimum: the maximum is still set")
    {
        const auto sizes = ScaleFactorManager::computeTrackSizes(QSize(0, 0),
                                                                 QSize(800, 600),
                                                                 toNativeFramelessSize);
        REQUIRE(sizes);
        CHECK_FALSE(sizes->minimumWidth);
        CHECK_FALSE(sizes->minimumHeight);
        CHECK(sizes->maximumWidth == 800);
        CHECK(sizes->maximumHeight == 600);
    }

    SECTION("Frameless window with a minimum in one dimension only")
    {
        const auto sizes = ScaleFactorManager::computeTrackSizes(QSize(0, 400),
                                                                 QSize(800, 600),
                                                                 toNativeFramelessSize);
        REQUIRE(sizes);
        CHECK_FALSE(sizes->minimumWidth);
        CHECK(sizes->minimumHeight == 400);
        CHECK(sizes->maximumWidth == 800);
        CHECK(sizes->maximumHeight == 600);
    }

    SECTION("Native size not computable: nothing is returned")
    {
        CHECK_FALSE(
            ScaleFactorManager::computeTrackSizes(QSize(0, 0), unbounded, noNativeFrameSize));
        CHECK_FALSE(ScaleFactorManager::computeTrackSizes(QSize(600, 400),
                                                          QSize(800, 800),
                                                          noNativeFrameSize));
    }
}

TEST_CASE("ScaleFactorManager screen change compensation")
{
    // Equal OS DPI: a small 100% monitor is reduced to 0.89, a larger one stays at 1.
    CHECK(ScaleFactorManagerTestAccess::compensates(false, 0.89, 1.));
    CHECK(ScaleFactorManagerTestAccess::compensates(false, 1., 0.89));
    // A native DPI change is already compensated by the Windows message filter.
    CHECK_FALSE(ScaleFactorManagerTestAccess::compensates(true, 0.89, 1.5));
    CHECK_FALSE(ScaleFactorManagerTestAccess::compensates(true, 1.5, 0.89));
    CHECK_FALSE(ScaleFactorManagerTestAccess::compensates(false, 1., 1.));
    CHECK_FALSE(ScaleFactorManagerTestAccess::compensates(false, 0.89, 1., false));
}

TEST_CASE("ScaleFactorManager compositor correction state")
{
    ScaleFactorManagerTestAccess::WindowState state;
    const QSize target(600, 400);
    const QSize stale(800, 600);
    ScaleFactorManagerTestAccess::expectResize(state, target, target, stale);
    const auto generation = state.resizeGeneration;

    SECTION("Acknowledging the requested size preserves the pending correction")
    {
        CHECK_FALSE(state.takeCompositorResizeCorrection(target, target));
        CHECK(state.setSize.has_value());
        CHECK(state.resizeGeneration == generation);
    }
    SECTION("A stale configure can be corrected only once")
    {
        CHECK(state.takeCompositorResizeCorrection(stale, stale) == target);
        CHECK_FALSE(state.takeCompositorResizeCorrection(stale, stale));
        CHECK_FALSE(state.setSize);
        CHECK(state.resizeGeneration != generation);
    }
    SECTION("A newer resize cancels a queued correction")
    {
        REQUIRE(state.takeCompositorResizeCorrection(stale, stale) == target);
        CHECK_FALSE(state.takeCompositorResizeCorrection(QSize(700, 500), QSize(700, 500)));
        CHECK_FALSE(state.setSize);
        CHECK(state.resizeGeneration != generation);
    }
    SECTION("A newer adjustment replaces the previous expected size")
    {
        ScaleFactorManagerTestAccess::expectResize(state, QSize(500, 300), QSize(500, 300), target);
        CHECK(state.resizeGeneration != generation);
        CHECK_FALSE(state.takeCompositorResizeCorrection(stale, stale));
        CHECK_FALSE(state.setSize);
    }
    SECTION("Expired expectations accept the old size without correction")
    {
        state.setSize->deadline = QDeadlineTimer(0);
        CHECK_FALSE(state.takeCompositorResizeCorrection(stale, stale));
        CHECK_FALSE(state.setSize);
        CHECK(state.resizeGeneration != generation);
    }
    SECTION("Hide or screen-change invalidation cancels queued work")
    {
        REQUIRE(state.takeCompositorResizeCorrection(stale, stale) == target);
        state.invalidateResize();
        CHECK_FALSE(state.setSize);
        CHECK(state.resizeGeneration != generation);
    }
}

TEST_CASE("ScaleFactorManager compositor correction state of a fixed size window")
{
    ScaleFactorManagerTestAccess::WindowState state;
    const QSize target(640, 384);
    const QSize platformTarget(326, 196);
    const QSize stale(640, 384);
    ScaleFactorManagerTestAccess::expectResize(state, target, platformTarget, stale, 0, true);
    const auto generation = state.resizeGeneration;

    SECTION("Stale configures are corrected each time, without expiring")
    {
        CHECK(state.takeCompositorResizeCorrection(QSize(1255, 753), stale) == target);
        // Resized again from the stale size before the correction (e.g. QML bindings)
        CHECK_FALSE(state.takeCompositorResizeCorrection(QSize(1255, 402), QSize(640, 205)));
        state.setSize->correctionPending = false;
        CHECK_FALSE(state.takeCompositorResizeCorrection(target, platformTarget));
        CHECK(state.takeCompositorResizeCorrection(QSize(1255, 753), stale) == target);
        CHECK(state.setSize.has_value());
        CHECK(state.resizeGeneration == generation);
    }
    SECTION("Resizes by the application become the size to keep")
    {
        const QSize resized(640, 420);
        CHECK_FALSE(state.takeCompositorResizeCorrection(resized, QSize(326, 214)));
        CHECK(state.takeCompositorResizeCorrection(QSize(1255, 753), stale) == resized);
    }
    SECTION("Sizes it had on a screen of another factor are stale")
    {
        const QSize shown(640, 401);
        state.recordPlatformSize(shown, 1.);
        state.recordPlatformSize(platformTarget, 0.51);
        CHECK(state.hadOnOtherFactor(shown, 0.51));
        CHECK_FALSE(state.hadOnOtherFactor(shown, 1.));
        CHECK_FALSE(state.hadOnOtherFactor(platformTarget, 0.51));
        CHECK(state.takeCompositorResizeCorrection(QSize(1255, 786), shown, true) == target);
    }
    SECTION("The expected size is never corrected, even when it was stale on another screen")
    {
        CHECK_FALSE(state.takeCompositorResizeCorrection(QSize(639, 402), platformTarget, true));
        CHECK_FALSE(state.setSize->correctionPending);
    }
    SECTION("Hide or screen-change invalidation cancels it")
    {
        state.invalidateResize();
        CHECK_FALSE(state.setSize);
    }
}

TEST_CASE("ScaleFactorManager recorded platform sizes")
{
    ScaleFactorManagerTestAccess::WindowState state;
    for (int i = 0; i < 20; ++i)
    {
        state.recordPlatformSize(QSize(100 + i, 100), 1.);
    }
    state.recordPlatformSize(QSize(119, 100), 1.);
    CHECK(state.platformSizes.size() == ScaleFactorManagerTestAccess::maxRecordedPlatformSizes());
    CHECK(state.platformSizes.first().size == QSize(119, 100));
    CHECK(state.hadOnOtherFactor(QSize(119, 100), 0.5));
    CHECK_FALSE(state.hadOnOtherFactor(QSize(100, 100), 0.5));
}

#ifdef Q_OS_WIN
TEST_CASE("ScaleFactorManager Windows destination monitor selection")
{
    const auto oldMonitor = reinterpret_cast<HMONITOR>(static_cast<UINT_PTR>(1));
    const auto newMonitor = reinterpret_cast<HMONITOR>(static_cast<UINT_PTR>(2));
    const auto thirdMonitor = reinterpret_cast<HMONITOR>(static_cast<UINT_PTR>(3));
    UINT oldDpi = 144;
    UINT newDpi = 168;
    UINT thirdDpi = 192;
    int cursorQueries = 0;
    int monitorEnumerations = 0;
    const auto dpiForMonitor = [&](HMONITOR monitor)
    {
        return monitor == oldMonitor   ? oldDpi :
               monitor == newMonitor   ? newDpi :
               monitor == thirdMonitor ? thirdDpi :
                                         0u;
    };
    const auto monitors = [&]()
    {
        ++monitorEnumerations;
        return std::vector<HMONITOR>{oldMonitor, newMonitor, thirdMonitor};
    };
    const auto resolve = [&](HMONITOR windowMonitor, HMONITOR cursorMonitor, UINT dpi)
    {
        return ScaleFactorMonitor::resolve(
            windowMonitor,
            dpi,
            [&]()
            {
                ++cursorQueries;
                return cursorMonitor;
            },
            dpiForMonitor,
            monitors);
    };

    // Ordinary resize messages do not query the cursor or enumerate monitors.
    CHECK(resolve(oldMonitor, newMonitor, 144) == oldMonitor);
    CHECK(cursorQueries == 0);
    CHECK(monitorEnumerations == 0);
    // The window is still mostly on the old screen when Windows requests the new DPI.
    CHECK(resolve(oldMonitor, newMonitor, 168) == newMonitor);
    CHECK(resolve(newMonitor, oldMonitor, 144) == oldMonitor);
    // A same-screen DPI change is resolved from Windows even while Qt retains the old DPI.
    oldDpi = 168;
    CHECK(resolve(oldMonitor, newMonitor, 168) == oldMonitor);
    oldDpi = 144;
    // The cursor can be elsewhere for a programmatic move: use a unique native DPI match.
    CHECK(resolve(oldMonitor, thirdMonitor, 168) == newMonitor);
    thirdDpi = 168;
    CHECK(resolve(oldMonitor, nullptr, 168) == nullptr);
    CHECK(resolve(oldMonitor, newMonitor, 168) == newMonitor);
    CHECK(resolve(oldMonitor, nullptr, 216) == nullptr);
    CHECK(resolve(oldMonitor, nullptr, 0) == nullptr);
    // Failed native queries must not guess a destination from zero or a Qt scale factor.
    thirdDpi = 0;
    CHECK(resolve(oldMonitor, nullptr, 168) == nullptr);
    newDpi = 0;
    thirdDpi = 0;
    CHECK(resolve(oldMonitor, newMonitor, 168) == nullptr);
}

TEST_CASE("ScaleFactorManager Windows equal-DPI monitor moves", "[offscreen]")
{
    if (QGuiApplication::platformName() != QLatin1String("offscreen"))
    {
        SKIP("Synthetic monitor transitions require QT_QPA_PLATFORM=offscreen");
    }

    ScaleFactorTestScreenOwner smallOwner(
        new ScaleFactorTestScreen(QStringLiteral("ScaleFactorTestSmall"), QRect(0, 0, 1366, 768)));
    ScaleFactorTestScreenOwner largeOwner(
        new ScaleFactorTestScreen(QStringLiteral("ScaleFactorTestLarge"),
                                  QRect(1600, 0, 1920, 1080)));
    auto& small = *smallOwner;
    auto& large = *largeOwner;
    small.siblings = {&small, &large};
    large.siblings = small.siblings;
    ScaleFactorManager manager;
    ScaleFactorManagerTestAccess::setManagedFactor(manager, small.screen(), 0.89);
    ScaleFactorManagerTestAccess::setManagedFactor(manager, large.screen(), 1.);

    QWindow window;
    const QSize size(1000, 700);
    window.setScreen(small.screen());
    window.setGeometry(QRect(QPoint(100, 100), size));
    window.show();
    QCoreApplication::processEvents();
    REQUIRE(window.screen() == small.screen());
    REQUIRE(window.size() == size);
    ScaleFactorManagerTestAccess::watchWindowsWindow(manager, &window);

    // Deliver only the screen transition: equal native DPI means there is no WM_DPICHANGED.
    // The position remains outside the destination, as during a drag across its edge.
    QWindowSystemInterface::handleWindowScreenChanged<QWindowSystemInterface::SynchronousDelivery>(
        &window,
        large.screen());
    // Qt remaps coordinates to the destination factor synchronously. The queued correction
    // must preserve that position, rather than clamping it inside the destination.
    const auto firstPosition = window.position();
    QCoreApplication::processEvents();
    CHECK(window.screen() == large.screen());
    CHECK(window.position() == firstPosition);
    CHECK(window.size() == size);
    CHECK(window.handle()->geometry().size() == size);
    CHECK_FALSE(ScaleFactorManagerTestAccess::hasPendingResize(manager, &window));

    // Move near the bottom edge: fitting the size must not move the window upwards.
    window.setPosition(QPoint(1600, 500));
    QCoreApplication::processEvents();
    QWindowSystemInterface::handleWindowScreenChanged<QWindowSystemInterface::SynchronousDelivery>(
        &window,
        small.screen());
    const auto secondPosition = window.position();
    QCoreApplication::processEvents();
    CHECK(window.screen() == small.screen());
    CHECK(window.position() == secondPosition);
    CHECK(window.size() == size);
    CHECK(window.handle()->geometry().size() == QSize(890, 623));
}
#endif

#ifdef Q_OS_WIN
TEST_CASE("ScaleFactorManager Windows moves across up to six screens", "[offscreen]")
{
    if (QGuiApplication::platformName() != QLatin1String("offscreen"))
    {
        SKIP("Synthetic monitor transitions require QT_QPA_PLATFORM=offscreen");
    }

    // Side by side, with the same native DPI (no WM_DPICHANGED: moves between them are handled
    // through the screen change) and different factors, including below 1. Names repeat, as for
    // identical monitors.
    struct ScreenSpec
    {
        const char* name;
        QSize size;
        double factor;
    };

    const ScreenSpec specs[] = {{"ScaleFactorTestA", QSize(1366, 768), 0.89},
                                {"ScaleFactorTestB", QSize(1920, 1080), 1.},
                                {"ScaleFactorTestA", QSize(2560, 1440), 1.25},
                                {"ScaleFactorTestC", QSize(1280, 720), 0.83},
                                {"ScaleFactorTestA", QSize(3840, 2160), 1.5},
                                {"ScaleFactorTestB", QSize(1600, 900), 0.67}};

    for (int count = 2; count <= 6; ++count)
    {
        DYNAMIC_SECTION(count << " screens")
        {
            std::vector<std::unique_ptr<ScaleFactorTestScreenOwner>> owners;
            QList<QPlatformScreen*> siblings;
            int x = 0;
            for (int i = 0; i < count; ++i)
            {
                owners.push_back(std::make_unique<ScaleFactorTestScreenOwner>(
                    new ScaleFactorTestScreen(QString::fromLatin1(specs[i].name),
                                              QRect(QPoint(x, 0), specs[i].size))));
                siblings.append(owners.back()->get());
                x += specs[i].size.width();
            }
            for (auto& owner: owners)
            {
                (*owner)->siblings = siblings;
            }

            ScaleFactorManager manager;
            for (int i = 0; i < count; ++i)
            {
                ScaleFactorManagerTestAccess::setScreenFactor(manager,
                                                              (*owners[i])->screen(),
                                                              specs[i].factor);
            }
            // Each screen keeps its own factor, whatever the other screens of the same name have
            for (int i = 0; i < count; ++i)
            {
                INFO("Screen " << i);
                CHECK(QHighDpiScaling::factor((*owners[i])->screen()) ==
                      Catch::Approx(specs[i].factor));
            }

            QWindow window;
            const QSize size(600, 400);
            window.setScreen((*owners[0])->screen());
            window.setGeometry(QRect(QPoint(50, 50), size));
            window.show();
            QCoreApplication::processEvents();
            REQUIRE(window.screen() == (*owners[0])->screen());
            REQUIRE(window.size() == size);
            ScaleFactorManagerTestAccess::watchWindowsWindow(manager, &window);

            // Every ordered pair of screens: the device independent size is kept
            const auto moveTo = [&window, &size](int index, QScreen* screen)
            {
                QWindowSystemInterface::handleWindowScreenChanged<
                    QWindowSystemInterface::SynchronousDelivery>(&window, screen);
                QCoreApplication::processEvents();
                INFO("Moved to screen " << index);
                CHECK(window.screen() == screen);
                CHECK(window.size() == size);
                CHECK(window.handle()->geometry().size() ==
                      QHighDpi::toNative(size, QHighDpiScaling::factor(screen)));
            };
            for (int from = 0; from < count; ++from)
            {
                for (int to = 0; to < count; ++to)
                {
                    if (from != to)
                    {
                        if (window.screen() != (*owners[from])->screen())
                        {
                            moveTo(from, (*owners[from])->screen());
                        }
                        moveTo(to, (*owners[to])->screen());
                    }
                }
            }
        }
    }
}
#endif

TEST_CASE("ScaleFactorManager Wayland resize restoration", "[offscreen]")
{
    if (QGuiApplication::platformName() != QLatin1String("offscreen"))
    {
        SKIP("Synthetic compositor configures require QT_QPA_PLATFORM=offscreen");
    }

    ScaleFactorManager manager;
    QWindow window;
    const QSize target(600, 400);
    const QSize stale(800, 600);
    window.resize(target);
    window.show();
    QCoreApplication::processEvents();
    ScaleFactorManagerTestAccess::watchWaylandWindow(manager, &window);
    ScaleFactorManagerTestAccess::expectResize(manager, &window, stale);
    REQUIRE(ScaleFactorManagerTestAccess::hasPendingResize(manager, &window));

    const auto staleConfigure = [&window, stale]()
    {
        const QRect geometry(window.position(), stale);
        window.handle()->setGeometry(geometry);
        QWindowSystemInterface::handleGeometryChange<QWindowSystemInterface::SynchronousDelivery>(
            &window,
            geometry);
    };

    SECTION("Correct once, then allow an explicit resize to the previous size")
    {
        staleConfigure();
        QCoreApplication::processEvents();
        CHECK(window.size() == target);
        CHECK_FALSE(ScaleFactorManagerTestAccess::hasPendingResize(manager, &window));
        window.resize(stale);
        QCoreApplication::processEvents();
        CHECK(window.size() == stale);
    }
    SECTION("A resize before the queued correction wins")
    {
        staleConfigure();
        window.resize(QSize(700, 500));
        QCoreApplication::processEvents();
        CHECK(window.size() == QSize(700, 500));
        CHECK_FALSE(ScaleFactorManagerTestAccess::hasPendingResize(manager, &window));
    }
    SECTION("An expired correction does not restore a historical size")
    {
        ScaleFactorManagerTestAccess::expireResize(manager, &window);
        staleConfigure();
        QCoreApplication::processEvents();
        CHECK(window.size() == stale);
        CHECK_FALSE(ScaleFactorManagerTestAccess::hasPendingResize(manager, &window));
    }
    SECTION("A later repeated configure is accepted after the first correction")
    {
        staleConfigure();
        QCoreApplication::processEvents();
        REQUIRE(window.size() == target);
        REQUIRE_FALSE(ScaleFactorManagerTestAccess::hasPendingResize(manager, &window));
        // Models a repeated old size after a later move, not a real KWin integration test.
        staleConfigure();
        QCoreApplication::processEvents();
        CHECK(window.size() == stale);
        window.resize(QSize(700, 500));
        QCoreApplication::processEvents();
        CHECK(window.size() == QSize(700, 500));
    }
    SECTION("Hiding cancels a queued correction")
    {
        staleConfigure();
        window.hide();
        QCoreApplication::processEvents();
        CHECK(window.size() == stale);
        CHECK_FALSE(ScaleFactorManagerTestAccess::hasPendingResize(manager, &window));
    }
}
