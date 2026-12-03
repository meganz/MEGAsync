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

constexpr auto contentHeight = ScaleFactorManager::MAX_DIALOG_CONTENT_HEIGHT;
constexpr auto contentWidth = ScaleFactorManager::MAX_DIALOG_CONTENT_WIDTH;
// Windows 11 frame, set explicitly so that the expectations don't depend on the platform
const QSize frame(2, 31);
// Linux frame (KDE, GNOME), for the Wayland cases
const QSize waylandFrame(8, 36);
// Minimum factor when the platform applies no scale on top of Qt's (Windows, X11)
const double noPlatformScaleMin = ScaleFactorManager::computeMinScaleFactor(1.);
// Minimum factor with a compositor scale of 2 (Wayland at 200%)
const double compositorScale2Min = ScaleFactorManager::computeMinScaleFactor(2.);
// Width large enough not to constrain the factor
constexpr auto wide = 100000;

// Windows 11 work area, in physical pixels: the taskbar (bottom) is 48px at 100% and is scaled
QSize workArea(int screenWidth, int screenHeight, double scale)
{
    return QSize(screenWidth, screenHeight - static_cast<int>(std::lround(48 * scale)));
}

// The arithmetic is checked with the lowest minimum, the minimum itself in dedicated sections
double compute(double nativeFactor,
               const QSize& platformAvailableSize,
               double minFactor = ScaleFactorManager::MIN_SCALE_FACTOR)
{
    return ScaleFactorManager::computeScaleFactor(nativeFactor,
                                                  platformAvailableSize,
                                                  minFactor,
                                                  QSize(contentWidth, contentHeight),
                                                  frame);
}

double computeForHeight(double nativeFactor,
                        int platformAvailableHeight,
                        double minFactor = ScaleFactorManager::MIN_SCALE_FACTOR)
{
    return compute(nativeFactor, QSize(wide, platformAvailableHeight), minFactor);
}

double computeWayland(const QSize& platformAvailableSize, double minFactor)
{
    return ScaleFactorManager::computeScaleFactor(1.,
                                                  platformAvailableSize,
                                                  minFactor,
                                                  QSize(contentWidth, contentHeight),
                                                  waylandFrame);
}
}

TEST_CASE("ScaleFactorManager::computeMinScaleFactor()")
{
    constexpr auto minDpr = ScaleFactorManager::MIN_DEVICE_PIXEL_RATIO;
    constexpr auto minFactor = ScaleFactorManager::MIN_SCALE_FACTOR;

    SECTION("The device pixel ratio is not reduced below the minimum, nor the factor")
    {
        for (const double platformScale: {1., 1.5, 2., 3.})
        {
            const auto factor = ScaleFactorManager::computeMinScaleFactor(platformScale);
            CHECK(factor == Catch::Approx(std::max(minFactor, minDpr / platformScale)));
            CHECK(factor * platformScale >= minDpr - 1e-9);
            CHECK(factor >= minFactor - 1e-9);
        }
    }

    SECTION("Platform scale below 1: the factor is raised to keep the minimum device pixel ratio")
    {
        // Independent from the values of the constants: the device pixel ratio limit is used
        // whenever it is above the factor limit
        for (const double platformScale: {0.25, 0.5, 0.75})
        {
            const auto factor = ScaleFactorManager::computeMinScaleFactor(platformScale);
            CHECK(factor * platformScale ==
                  Catch::Approx(std::max(minDpr, minFactor * platformScale)));
        }
        CHECK(ScaleFactorManager::computeMinScaleFactor(0.25) == Catch::Approx(minDpr / 0.25));
    }

    SECTION("Invalid values: no platform scale")
    {
        const auto noPlatformScale = ScaleFactorManager::computeMinScaleFactor(1.);
        CHECK(ScaleFactorManager::computeMinScaleFactor(0.) == Catch::Approx(noPlatformScale));
        CHECK(ScaleFactorManager::computeMinScaleFactor(-1.) == Catch::Approx(noPlatformScale));
    }
}

TEST_CASE("ScaleFactorManager::computeScaleFactor()")
{
    SECTION("Dialogs fit: native factor is kept")
    {
        CHECK(compute(1., workArea(1920, 1080, 1.)) == Catch::Approx(1.));
        CHECK(compute(1.25, workArea(1920, 1080, 1.25)) == Catch::Approx(1.25));
        CHECK(compute(1.5, workArea(2560, 1440, 1.5)) == Catch::Approx(1.5));
        CHECK(compute(2.5, workArea(3840, 2160, 2.5)) == Catch::Approx(2.5));
        CHECK(compute(1., workArea(1600, 900, 1.)) == Catch::Approx(1.));
        CHECK(compute(1., workArea(1080, 1920, 1.)) == Catch::Approx(1.));
    }

    SECTION("Height does not fit: factor is reduced")
    {
        CHECK(compute(1.5, workArea(1920, 1080, 1.5)) == Catch::Approx(1.25));
        CHECK(compute(1.75, workArea(1920, 1080, 1.75)) == Catch::Approx(1.23));
        CHECK(compute(2., workArea(1920, 1080, 2.)) == Catch::Approx(1.20));
        CHECK(compute(1., workArea(1366, 768, 1.)) == Catch::Approx(0.89));
        CHECK(compute(1.25, workArea(1600, 900, 1.25)) == Catch::Approx(1.04));
        CHECK(compute(1.75, workArea(2560, 1440, 1.75)) == Catch::Approx(1.70));
        CHECK(compute(2., workArea(2560, 1440, 2.)) == Catch::Approx(1.67));
        CHECK(compute(3., workArea(3840, 2160, 3.)) == Catch::Approx(2.51));
    }

    SECTION("Width does not fit: factor is reduced")
    {
        // Portrait 1080x1920 at 125%: (1080 - round(2 * 1.25)) / 1024 = 1.052
        CHECK(compute(1.25, workArea(1080, 1920, 1.25)) == Catch::Approx(1.05));
        // Portrait 1200x1920 at 150%: (1200 - round(2 * 1.5)) / 1024 = 1.168
        CHECK(compute(1.5, workArea(1200, 1920, 1.5)) == Catch::Approx(1.16));
        // 1024 content + 2 frame
        CHECK(compute(1., QSize(1026, 2000)) == Catch::Approx(1.));
        CHECK(compute(1., QSize(1025, 2000)) < 1.);
    }

    SECTION("Both dimensions do not fit: the most constrained one wins")
    {
        // 1024x768 at 100%: width (1022 / 1024 = 0.998), height (688 / 765 = 0.899)
        CHECK(compute(1., workArea(1024, 768, 1.)) == Catch::Approx(0.89));
        // 1280x1024 at 150%: width (1277 / 1024 = 1.247), height (904 / 765 = 1.181)
        CHECK(compute(1.5, workArea(1280, 1024, 1.5)) == Catch::Approx(1.18));
    }

    SECTION("Reduced to exactly 1")
    {
        // 1600x900 at 125% with an 805px work area: (805 - 40) / 765 = 1
        CHECK(computeForHeight(1.25, 805, noPlatformScaleMin) == Catch::Approx(1.));
        CHECK(computeForHeight(1.25, 812, noPlatformScaleMin) == Catch::Approx(1.));
    }

    SECTION("Exact fit: native factor is kept")
    {
        // 765 content + 31 frame + 1 bottom border
        CHECK(computeForHeight(1., 797) == Catch::Approx(1.));
        CHECK(computeForHeight(1., 796) < 1.);
        // 765 * 2 content + 62 frame + 1 bottom border
        CHECK(computeForHeight(2., 1593) == Catch::Approx(2.));
    }

    SECTION("Reduced factor lands on a step and makes the window fit")
    {
        const double nativeFactor = 3.;
        const double frameHeight = std::round(frame.height() * nativeFactor) + 1.;
        const double frameWidth = std::round(frame.width() * nativeFactor);
        for (int height = 500; height < 3000; height += 7)
        {
            const int width = height * 4 / 3;
            const double factor = compute(nativeFactor, QSize(width, height));
            const double steps = factor / ScaleFactorManager::SCALE_FACTOR_STEP;
            CHECK(steps == Catch::Approx(std::round(steps)));
            CHECK(factor <= nativeFactor);
            if (factor > ScaleFactorManager::MIN_SCALE_FACTOR + 1e-9)
            {
                // The frame stays at the native scale, only the content is scaled
                CHECK(height - frameHeight >= contentHeight * factor - 1e-6);
                CHECK(width - frameWidth >= contentWidth * factor - 1e-6);
            }
        }
    }

    SECTION("Reduced factor is never lower than the minimum")
    {
        CHECK(computeForHeight(1., 200) == Catch::Approx(ScaleFactorManager::MIN_SCALE_FACTOR));
        CHECK(compute(1., QSize(300, 2000)) == Catch::Approx(ScaleFactorManager::MIN_SCALE_FACTOR));
        CHECK(computeForHeight(1.5, 200, 0.8) == Catch::Approx(0.8));
    }

    SECTION("Minimum factor of 1: the factor is not reduced below 1")
    {
        // 1366x768 at 100%: would be 0.89
        CHECK(compute(1., workArea(1366, 768, 1.), 1.) == Catch::Approx(1.));
        // 1366x768 at 125%: (708 - 40) / 765 = 0.873
        CHECK(compute(1.25, workArea(1366, 768, 1.25), 1.) == Catch::Approx(1.));
        // Reductions above 1 are not affected
        CHECK(compute(1.5, workArea(1920, 1080, 1.5), 1.) == Catch::Approx(1.25));
        CHECK(compute(1.25, workArea(1600, 900, 1.25), 1.) == Catch::Approx(1.04));
    }

    SECTION("No platform scale (Windows, X11): reduced, not below the minimum factor")
    {
        CHECK(compute(1., workArea(1366, 768, 1.), noPlatformScaleMin) ==
              Catch::Approx(std::max(0.89, noPlatformScaleMin)));
        CHECK(compute(1.25, workArea(1366, 768, 1.25), noPlatformScaleMin) ==
              Catch::Approx(std::max(0.87, noPlatformScaleMin)));
    }

    SECTION("Invalid values: native factor is kept")
    {
        CHECK(compute(1.5, QSize(0, 0)) == Catch::Approx(1.5));
        CHECK(compute(1.5, QSize(-10, -10)) == Catch::Approx(1.5));
        CHECK(ScaleFactorManager::computeScaleFactor(1.5,
                                                     QSize(1000, 1000),
                                                     ScaleFactorManager::MIN_SCALE_FACTOR,
                                                     QSize(0, 0)) == Catch::Approx(1.5));
    }
}

TEST_CASE("ScaleFactorManager::computeAvailableSize()")
{
    constexpr auto panelHeight = ScaleFactorManager::UNKNOWN_WORK_AREA_PANEL_HEIGHT;
    constexpr auto panelWidth = ScaleFactorManager::UNKNOWN_WORK_AREA_PANEL_WIDTH;
    const QRect screen(0, 0, 1280, 720);

    SECTION("Work area reported by the platform (Windows, X11): used as is")
    {
        const QRect workArea(0, 0, 1280, 676);
        CHECK(ScaleFactorManager::computeAvailableSize(workArea, screen, false, 1.) ==
              QSize(1280, 676));
        CHECK(ScaleFactorManager::computeAvailableSize(workArea, screen, true, 1.) ==
              QSize(1280, 676));
    }

    SECTION("Work area unknown on Wayland: room is reserved for horizontal and side panels")
    {
        CHECK(ScaleFactorManager::computeAvailableSize(screen, screen, true, 1.) ==
              QSize(1280 - panelWidth, 720 - panelHeight));
        CHECK(ScaleFactorManager::computeAvailableSize(screen, screen, true, 2.) ==
              QSize(1280 - 2 * panelWidth, 720 - 2 * panelHeight));
    }

    SECTION("Whole screen available outside Wayland (auto-hidden taskbar): used as is")
    {
        CHECK(ScaleFactorManager::computeAvailableSize(screen, screen, false, 1.) ==
              QSize(1280, 720));
    }

    SECTION("KDE Wayland at 200%, 1280x720 logical with a 44px panel: dialogs fit in the work area")
    {
        const auto available = ScaleFactorManager::computeAvailableSize(screen, screen, true, 1.);
        const auto factor = computeWayland(available, compositorScale2Min);
        CHECK(factor < 1.);
        CHECK(contentHeight * factor + waylandFrame.height() + 1 <= 720 - 44);
        CHECK(contentWidth * factor + waylandFrame.width() <= 1280);
    }

    SECTION("KDE Wayland at 100%, 1280x720 with a 44px panel: reduced down to the minimum")
    {
        const auto available = ScaleFactorManager::computeAvailableSize(screen, screen, true, 1.);
        // Height: (720 - 48 - 37) / 765 = 0.83
        CHECK(computeWayland(available, noPlatformScaleMin) ==
              Catch::Approx(std::max(0.83, noPlatformScaleMin)));
    }

    SECTION("Ubuntu Wayland, 1152x864 logical with a 32px top bar and a 72px dock: dialogs fit")
    {
        const QRect ubuntuScreen(0, 0, 1152, 864);
        const auto available =
            ScaleFactorManager::computeAvailableSize(ubuntuScreen, ubuntuScreen, true, 1.);
        const auto factor = computeWayland(available, compositorScale2Min);
        // Both fit, with the reserve for panels: width (1152 - 72 - 8) / 1024 = 1.046, height
        // (864 - 48 - 37) / 765 = 1.018
        CHECK(factor == Catch::Approx(1.));
        CHECK(contentWidth * factor + waylandFrame.width() <= 1152 - 72);
        CHECK(contentHeight * factor + waylandFrame.height() + 1 <= 864 - 32);
    }

    SECTION("Wayland at 200%, narrow screen with a side dock: width is reduced")
    {
        const QRect narrowScreen(0, 0, 1080, 1920);
        const auto available =
            ScaleFactorManager::computeAvailableSize(narrowScreen, narrowScreen, true, 1.);
        // (1080 - 72 - 8) / 1024 = 0.976
        const auto factor = computeWayland(available, compositorScale2Min);
        CHECK(factor == Catch::Approx(0.97));
        CHECK(contentWidth * factor + waylandFrame.width() <= 1080 - 72);
    }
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

namespace
{
// Restores an environment variable when destroyed
class ScopedEnvironmentVariable
{
public:
    explicit ScopedEnvironmentVariable(const char* name):
        mName(name),
        mWasSet(qEnvironmentVariableIsSet(name)),
        mValue(qgetenv(name))
    {}

    ~ScopedEnvironmentVariable()
    {
        if (mWasSet)
        {
            qputenv(mName, mValue);
        }
        else
        {
            qunsetenv(mName);
        }
    }

    ScopedEnvironmentVariable(const ScopedEnvironmentVariable&) = delete;
    ScopedEnvironmentVariable& operator=(const ScopedEnvironmentVariable&) = delete;

private:
    const char* mName;
    bool mWasSet;
    QByteArray mValue;
};

// Returns the override reported with variable set to value (not set when null)
QString overrideWith(const char* variable, const char* value)
{
    const ScopedEnvironmentVariable saved(variable);
    if (value)
    {
        qputenv(variable, value);
    }
    else
    {
        qunsetenv(variable);
    }
    return ScaleFactorManager::userScalingOverride();
}
}

TEST_CASE("ScaleFactorManager::userScalingOverride()")
{
    constexpr const char* variables[] = {ScaleFactorManager::USE_QT_SCALING_ENV_VAR,
                                         "QT_SCALE_FACTOR",
                                         "QT_SCREEN_SCALE_FACTORS",
                                         "QT_USE_PHYSICAL_DPI",
                                         "QT_FONT_DPI",
                                         "QT_ENABLE_HIGHDPI_SCALING"};
    // None of them set while the sections run
    const ScopedEnvironmentVariable saved0(variables[0]);
    const ScopedEnvironmentVariable saved1(variables[1]);
    const ScopedEnvironmentVariable saved2(variables[2]);
    const ScopedEnvironmentVariable saved3(variables[3]);
    const ScopedEnvironmentVariable saved4(variables[4]);
    const ScopedEnvironmentVariable saved5(variables[5]);
    for (const auto* variable: variables)
    {
        qunsetenv(variable);
    }
    REQUIRE(ScaleFactorManager::userScalingOverride().isEmpty());

    SECTION("MEGA_USE_QT_SCALING: any value other than 0")
    {
        const auto* variable = ScaleFactorManager::USE_QT_SCALING_ENV_VAR;
        CHECK(overrideWith(variable, "1") == QString::fromLatin1(variable));
        CHECK(overrideWith(variable, "true") == QString::fromLatin1(variable));
        CHECK(overrideWith(variable, "0").isEmpty());
        CHECK(overrideWith(variable, "").isEmpty());
    }

    SECTION("QT_SCALE_FACTOR: a number other than 1, as Qt")
    {
        CHECK(overrideWith("QT_SCALE_FACTOR", "1.5") == QStringLiteral("QT_SCALE_FACTOR"));
        CHECK(overrideWith("QT_SCALE_FACTOR", "0.5") == QStringLiteral("QT_SCALE_FACTOR"));
        // Applied by Qt, not ignored
        CHECK(overrideWith("QT_SCALE_FACTOR", "0") == QStringLiteral("QT_SCALE_FACTOR"));
        CHECK(overrideWith("QT_SCALE_FACTOR", "1").isEmpty());
        CHECK(overrideWith("QT_SCALE_FACTOR", "1.0").isEmpty());
        CHECK(overrideWith("QT_SCALE_FACTOR", "abc").isEmpty());
        CHECK(overrideWith("QT_SCALE_FACTOR", "").isEmpty());
    }

    SECTION("QT_SCREEN_SCALE_FACTORS: at least one positive factor, as Qt")
    {
        CHECK(overrideWith("QT_SCREEN_SCALE_FACTORS", "1.5;1") ==
              QStringLiteral("QT_SCREEN_SCALE_FACTORS"));
        CHECK(overrideWith("QT_SCREEN_SCALE_FACTORS", "eDP-1=2") ==
              QStringLiteral("QT_SCREEN_SCALE_FACTORS"));
        CHECK(overrideWith("QT_SCREEN_SCALE_FACTORS", "abc;eDP-1=2") ==
              QStringLiteral("QT_SCREEN_SCALE_FACTORS"));
        CHECK(overrideWith("QT_SCREEN_SCALE_FACTORS", "").isEmpty());
        // Ignored by Qt: not a number, or not a positive factor
        CHECK(overrideWith("QT_SCREEN_SCALE_FACTORS", "abc").isEmpty());
        CHECK(overrideWith("QT_SCREEN_SCALE_FACTORS", "eDP-1=abc;0").isEmpty());
        CHECK(overrideWith("QT_SCREEN_SCALE_FACTORS", "eDP-1=-1").isEmpty());
        CHECK(overrideWith("QT_SCREEN_SCALE_FACTORS", ";").isEmpty());
    }

    SECTION("QT_USE_PHYSICAL_DPI and QT_FONT_DPI: a positive integer, as Qt")
    {
        for (const auto* variable: {"QT_USE_PHYSICAL_DPI", "QT_FONT_DPI"})
        {
            INFO(variable);
            CHECK(overrideWith(variable, "1") == QString::fromLatin1(variable));
            CHECK(overrideWith(variable, "120") == QString::fromLatin1(variable));
            CHECK(overrideWith(variable, "0").isEmpty());
            CHECK(overrideWith(variable, "-1").isEmpty());
            CHECK(overrideWith(variable, "abc").isEmpty());
            CHECK(overrideWith(variable, "").isEmpty());
        }
    }

    SECTION("QT_ENABLE_HIGHDPI_SCALING: 0 disables Qt scaling")
    {
        CHECK(overrideWith("QT_ENABLE_HIGHDPI_SCALING", "0") ==
              QStringLiteral("QT_ENABLE_HIGHDPI_SCALING"));
        CHECK(overrideWith("QT_ENABLE_HIGHDPI_SCALING", "1").isEmpty());
        CHECK(overrideWith("QT_ENABLE_HIGHDPI_SCALING", "abc").isEmpty());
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
