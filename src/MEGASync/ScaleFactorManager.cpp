#include "ScaleFactorManager.h"

#include "Platform.h"

#include <QAbstractNativeEventFilter>
#include <QDebug>
#include <QEvent>
#include <QGuiApplication>
#include <QPointer>
#include <QScopedValueRollback>
#include <QScreen>
#include <QtGui/private/qguiapplication_p.h>
#include <QtGui/private/qhighdpiscaling_p.h>
#include <QtGui/private/qwindow_p.h>
#include <QtGui/qpa/qplatformscreen.h>
#include <QtGui/qpa/qwindowsysteminterface.h>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

#ifdef Q_OS_WIN
#include <windows.h>
#endif

namespace
{
// Returns whether the window can be moved by the user to another screen (through the window
// manager): the other ones are placed by the application (e.g. InfoDialog, frameless popup), for
// which Qt keeps the device independent size (QWindow::setGeometry() sets the screen before the
// platform geometry).
bool isMovedByUser(const QWindow* window)
{
    const auto type = window->type();
    return window->isVisible() && !(window->flags() & Qt::FramelessWindowHint) &&
           type != Qt::Popup && type != Qt::ToolTip && type != Qt::SplashScreen &&
           !(window->windowStates() &
             (Qt::WindowMaximized | Qt::WindowFullScreen | Qt::WindowMinimized));
}

// Scale factor Qt computes from the platform DPI (what Qt uses when nothing overrides it).
// On Wayland the platform reports the base DPI and handles the compositor scale itself,
// so this is 1.0 there. Mirrors QHighDpiScaling::rawScaleFactor(), which uses the horizontal DPI
// (it also applies QT_FONT_DPI, a user override for which this class does nothing).
double getNativeScaleFactor(const QPlatformScreen* platformScreen)
{
    const auto baseDpi = platformScreen->logicalBaseDpi().first;
    if (baseDpi <= 0.)
    {
        return 1.;
    }
    return QHighDpiScaling::roundScaleFactor(platformScreen->logicalDpi().first / baseDpi);
}

// Scale factor for content of contentLength to fit, with its decorations of
// platformFrameLength, in platformAvailableLength (one dimension). Returns nativeFactor when it
// fits or when the values are invalid.
double computeFittingFactor(double nativeFactor,
                            int platformAvailableLength,
                            int contentLength,
                            double platformFrameLength,
                            double minFactor)
{
    if (platformAvailableLength <= 0 || contentLength <= 0)
    {
        return nativeFactor;
    }

    const auto platformContentLength = platformAvailableLength - platformFrameLength;
    if (platformContentLength >= contentLength * nativeFactor)
    {
        return nativeFactor;
    }

    const auto fittingFactor = platformContentLength / contentLength;
    // Floor to the step, with some tolerance for floating point errors
    auto factor = std::floor(fittingFactor / ScaleFactorManager::SCALE_FACTOR_STEP + 1e-9) *
                  ScaleFactorManager::SCALE_FACTOR_STEP;
    factor = std::max(factor, minFactor);
    return std::min(factor, nativeFactor);
}

// Returns whether the geometries of the screen don't match its current factor (computed as
// QScreenPrivate::updateGeometry() does). Qt scales the geometries of a platform screen change
// with the factor in effect when the platform notifies it, and applies them as is when it
// processes the event: when the factor is set in between (resolution change), the geometries
// stay scaled with the previous factor, and positions mapped with the current one (cursor,
// windows) no longer fall in the screen.
bool hasStaleGeometry(const QScreen* screen, const QPlatformScreen* platformScreen)
{
    const auto factor = QHighDpiScaling::factor(screen);
    const auto nativeGeometry = platformScreen->geometry();
    const QRect geometry(nativeGeometry.topLeft(),
                         QHighDpi::fromNative(nativeGeometry.size(), factor));
    const auto availableGeometry =
        QHighDpi::fromNative(platformScreen->availableGeometry(), factor, geometry.topLeft());
    return screen->geometry() != geometry || screen->availableGeometry() != availableGeometry;
}

void applyScreenFactor(QScreen* screen, double factor)
{
    QHighDpiScaling::setScreenFactor(screen, factor);
    if (qFuzzyCompare(QHighDpiScaling::factor(screen), factor))
    {
        return;
    }

    // Qt ignores the factors set on screens until one that is not 1 has been set: go through
    // a neighbouring factor first
    QHighDpiScaling::setScreenFactor(screen, factor + ScaleFactorManager::SCALE_FACTOR_STEP);
    QHighDpiScaling::setScreenFactor(screen, factor);
    if (!qFuzzyCompare(QHighDpiScaling::factor(screen), factor))
    {
        qWarning() << "Screen" << screen->name() << "- scale factor" << factor
                   << "not applied, current factor:" << QHighDpiScaling::factor(screen);
    }
}

#ifdef Q_OS_WIN
QWindow* findTopLevelWindow(HWND hwnd)
{
    const auto topLevelWindows = QGuiApplication::topLevelWindows();
    for (auto* window: topLevelWindows)
    {
        if (window->handle() && reinterpret_cast<HWND>(window->winId()) == hwnd)
        {
            return window;
        }
    }
    return nullptr;
}

bool hasDpi(const QScreen* screen, UINT dpi)
{
    return qRound(screen->handle()->logicalDpi().first) == static_cast<int>(dpi);
}

// Returns the screen of monitor if it has dpi, or else the only screen with that DPI.
QScreen* findScreen(HMONITOR monitor, UINT dpi)
{
    const auto screens = QGuiApplication::screens();
    MONITORINFO monitorInfo{};
    monitorInfo.cbSize = sizeof(monitorInfo);
    if (GetMonitorInfo(monitor, &monitorInfo))
    {
        const auto& rect = monitorInfo.rcMonitor;
        const QRect monitorGeometry(rect.left,
                                    rect.top,
                                    rect.right - rect.left,
                                    rect.bottom - rect.top);
        for (auto* screen: screens)
        {
            if (screen->handle()->geometry() == monitorGeometry && hasDpi(screen, dpi))
            {
                return screen;
            }
        }
    }

    QScreen* dpiScreen = nullptr;
    for (auto* screen: screens)
    {
        if (hasDpi(screen, dpi))
        {
            if (dpiScreen)
            {
                // Ambiguous
                return nullptr;
            }
            dpiScreen = screen;
        }
    }
    return dpiScreen;
}

// Returns the native size of a window of size (device independent) with its frame, on screen at
// dpi, or an empty size when it cannot be computed.
QSize toNativeFrameSize(HWND hwnd, const QSize& size, const QScreen* screen, UINT dpi)
{
    const auto factor = QHighDpiScaling::factor(screen);
    RECT rect{0,
              0,
              static_cast<LONG>(std::lround(size.width() * factor)),
              static_cast<LONG>(std::lround(size.height() * factor))};
    // The frame is drawn by the platform at the DPI of the screen
    if (!AdjustWindowRectExForDpi(&rect,
                                  static_cast<DWORD>(GetWindowLongPtr(hwnd, GWL_STYLE)),
                                  FALSE,
                                  static_cast<DWORD>(GetWindowLongPtr(hwnd, GWL_EXSTYLE)),
                                  dpi))
    {
        return {};
    }
    return QSize(rect.right - rect.left, rect.bottom - rect.top);
}

// When the DPI of a window changes (moved to a screen of another DPI, or DPI change of its own
// screen), Windows scales its native size by the ratio of the DPIs, and so does Qt. That keeps
// its device independent size only when the factors are the native ones: when one of them has
// been reduced, or is not updated yet (DPI change of its own screen, updated afterwards by this
// class), the window grows or shrinks.
// Returns the native size, frame included, that keeps its device independent size with the
// current factor of the screen of monitor, where it will be. Returns an empty size when it is
// not known: the size of Windows or Qt is kept.
QSize computeDpiChangeSize(HWND hwnd,
                           UINT dpi,
                           HMONITOR monitor,
                           const std::function<bool(const QScreen*)>& isManaged)
{
    QWindow* window = findTopLevelWindow(hwnd);
    if (!window || (window->windowStates() &
                    (Qt::WindowMaximized | Qt::WindowFullScreen | Qt::WindowMinimized)))
    {
        return {};
    }

    // Qt postpones the screen change of the window until WM_DPICHANGED: it is still on its
    // previous screen, with its geometry at the factor of that screen
    const QScreen* previousScreen = window->screen();
    const QScreen* newScreen = findScreen(monitor, dpi);
    const auto screens = QGuiApplication::screens();
    if (!newScreen && std::none_of(screens.cbegin(),
                                   screens.cend(),
                                   [dpi](const QScreen* screen)
                                   {
                                       return hasDpi(screen, dpi);
                                   }))
    {
        // No screen has that DPI yet: the DPI of the screen of the window changed, and Qt has not
        // updated the screen yet. This class updates its factor afterwards, then scales its
        // windows: the native size is kept until then.
        newScreen = previousScreen;
    }
    if (!previousScreen || !newScreen || !(isManaged(previousScreen) || isManaged(newScreen)))
    {
        return {};
    }

    return toNativeFrameSize(hwnd, window->geometry().size(), newScreen, dpi);
}

// Qt gives Windows the minimum and maximum sizes of a window (WM_GETMINMAXINFO) scaled with the
// factor of its screen, which it changes only once the window is mostly on its new screen. During
// a DPI change (moved to a screen of another DPI), Windows is thus given the sizes of the previous
// screen, and the new size is clamped to them (e.g. the window keeps its size when moved to a
// screen of lower DPI when it has its minimum size). Sets them with the factor of the screen
// matching the DPI of the window, when it is not the screen Qt has for it yet. Returns false to
// let Qt handle it.
bool setDpiChangeMinMaxInfo(HWND hwnd, MINMAXINFO* minMaxInfo)
{
    QWindow* window = findTopLevelWindow(hwnd);
    const UINT dpi = GetDpiForWindow(hwnd);
    if (!window || !window->screen() || dpi == 0 ||
        qRound(window->screen()->handle()->logicalDpi().first) == static_cast<int>(dpi))
    {
        return false;
    }

    const QScreen* screen = findScreen(MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST), dpi);
    if (!screen)
    {
        return false;
    }

    const auto minimumSize = toNativeFrameSize(hwnd, window->minimumSize(), screen, dpi);
    if (minimumSize.isEmpty())
    {
        return false;
    }
    minMaxInfo->ptMinTrackSize.x = minimumSize.width();
    minMaxInfo->ptMinTrackSize.y = minimumSize.height();

    const auto maximumSize = window->maximumSize();
    if (maximumSize.width() < QWINDOWSIZE_MAX || maximumSize.height() < QWINDOWSIZE_MAX)
    {
        const auto nativeMaximumSize = toNativeFrameSize(hwnd, maximumSize, screen, dpi);
        if (maximumSize.width() < QWINDOWSIZE_MAX)
        {
            minMaxInfo->ptMaxTrackSize.x = nativeMaximumSize.width();
        }
        if (maximumSize.height() < QWINDOWSIZE_MAX)
        {
            minMaxInfo->ptMaxTrackSize.y = nativeMaximumSize.height();
        }
    }
    return true;
}

// Calls onDisplayChange when Windows notifies a DPI, display or system setting change to a
// window of the application: Qt refreshes its platform screens while handling these messages,
// after the filters, so it must defer its work. Uses computeSize for the new size of a window
// whose DPI changes: answered to WM_GETDPISCALEDSIZE in place of Qt when the window is moved by
// the user, set in the rectangle suggested by WM_DPICHANGED otherwise (moved by the system, or
// DPI change of its screen; ignored by Qt when it is moved by setGeometry()).
class DisplayChangeFilter: public QAbstractNativeEventFilter
{
public:
    using ComputeSize = std::function<QSize(HWND, UINT, HMONITOR)>;

    DisplayChangeFilter(std::function<void()> onDisplayChange, ComputeSize computeSize):
        mOnDisplayChange(std::move(onDisplayChange)),
        mComputeSize(std::move(computeSize))
    {}

    bool nativeEventFilter(const QByteArray& eventType, void* message, qintptr* result) override
    {
        if (eventType != "windows_generic_MSG")
        {
            return false;
        }

        const auto* msg = static_cast<const MSG*>(message);
        switch (msg->message)
        {
            case WM_GETDPISCALEDSIZE:
            {
                mDpiScaledSizeWindows.insert(msg->hwnd);
                const auto size =
                    mComputeSize(msg->hwnd,
                                 static_cast<UINT>(msg->wParam),
                                 MonitorFromWindow(msg->hwnd, MONITOR_DEFAULTTONEAREST));
                if (!size.isEmpty())
                {
                    auto* scaledSize = reinterpret_cast<SIZE*>(msg->lParam);
                    scaledSize->cx = size.width();
                    scaledSize->cy = size.height();
                    *result = TRUE;
                    return true;
                }
                break;
            }
            case WM_DPICHANGED:
            {
                // With WM_GETDPISCALEDSIZE, the suggested rectangle has the size it answered
                if (!mDpiScaledSizeWindows.remove(msg->hwnd))
                {
                    auto* suggestedRect = reinterpret_cast<RECT*>(msg->lParam);
                    const auto size =
                        mComputeSize(msg->hwnd,
                                     HIWORD(msg->wParam),
                                     MonitorFromRect(suggestedRect, MONITOR_DEFAULTTONEAREST));
                    if (!size.isEmpty())
                    {
                        suggestedRect->right = suggestedRect->left + size.width();
                        suggestedRect->bottom = suggestedRect->top + size.height();
                    }
                }
                mOnDisplayChange();
                break;
            }
            case WM_GETMINMAXINFO:
            {
                if (setDpiChangeMinMaxInfo(msg->hwnd, reinterpret_cast<MINMAXINFO*>(msg->lParam)))
                {
                    *result = 0;
                    return true;
                }
                break;
            }
            case WM_DISPLAYCHANGE:
            case WM_SETTINGCHANGE:
            {
                mOnDisplayChange();
                break;
            }
            default:
                break;
        }
        return false;
    }

private:
    std::function<void()> mOnDisplayChange;
    ComputeSize mComputeSize;
    QSet<HWND> mDpiScaledSizeWindows;
};
#endif
}

ScaleFactorManager::ScaleFactorManager(QObject* parent):
    QObject(parent)
{
    mAdjustScreensTimer.setSingleShot(true);
    mAdjustScreensTimer.setInterval(0);
    connect(&mAdjustScreensTimer, &QTimer::timeout, this, &ScaleFactorManager::adjustScreens);
}

// Out of line for the forward-declared filter, which removes itself from the application when
// destroyed
ScaleFactorManager::~ScaleFactorManager() = default;

void ScaleFactorManager::start()
{
    const auto userOverride = getUserScalingOverride();
    if (!userOverride.isEmpty())
    {
        qInfo() << "Scale factor not adjusted because" << userOverride << "is set";
        return;
    }

    const auto screens = QGuiApplication::screens();
    for (auto* screen: screens)
    {
        watchScreen(screen);
    }
    connect(qGuiApp, &QGuiApplication::screenAdded, this, &ScaleFactorManager::watchScreen);
    connect(qGuiApp,
            &QGuiApplication::screenRemoved,
            this,
            [this]()
            {
                // A removed screen may have been the one needing the smallest factor
                if (hasSingleFactor())
                {
                    mAdjustScreensTimer.start();
                }
            });

    // DPI changes (see the class documentation)
    connect(qGuiApp,
            &QGuiApplication::applicationStateChanged,
            this,
            [this](Qt::ApplicationState state)
            {
                if (state == Qt::ApplicationActive)
                {
                    mAdjustScreensTimer.start();
                }
            });
#ifdef Q_OS_WIN
    mNativeEventFilter = std::make_unique<DisplayChangeFilter>(
        [this]()
        {
            mAdjustScreensTimer.start();
        },
        [this](HWND hwnd, UINT dpi, HMONITOR monitor)
        {
            return computeDpiChangeSize(hwnd,
                                        dpi,
                                        monitor,
                                        [this](const QScreen* screen)
                                        {
                                            return mManagedScreens.contains(screen->name());
                                        });
        });
    qGuiApp->installNativeEventFilter(mNativeEventFilter.get());
#else
    // Wayland: moves between screens of different factors (handled by the native event filter on
    // Windows, and not needed on X11, where all the screens have the same factor) and compositor
    // resizes
    if (Platform::getInstance()->isWayland())
    {
        qGuiApp->installEventFilter(this);
        const auto topLevelWindows = QGuiApplication::topLevelWindows();
        for (auto* window: topLevelWindows)
        {
            watchWindow(window);
        }
    }
#endif
}

double ScaleFactorManager::computeMinScaleFactor(double platformDevicePixelRatio)
{
    if (platformDevicePixelRatio <= 0.)
    {
        platformDevicePixelRatio = 1.;
    }
    return std::max(MIN_SCALE_FACTOR, MIN_DEVICE_PIXEL_RATIO / platformDevicePixelRatio);
}

double ScaleFactorManager::computeScaleFactor(double nativeFactor,
                                              const QSize& platformAvailableSize,
                                              double minFactor,
                                              const QSize& contentSize,
                                              const QSize& frameSize)
{
    if (nativeFactor <= 0.)
    {
        return nativeFactor;
    }

    // The decorations are drawn at the native scale whatever the Qt factor is (+1 for the
    // bottom border), so only the content area can be shrunk.
    const auto heightFactor =
        computeFittingFactor(nativeFactor,
                             platformAvailableSize.height(),
                             contentSize.height(),
                             std::round(frameSize.height() * nativeFactor) + 1.,
                             minFactor);
    const auto widthFactor = computeFittingFactor(nativeFactor,
                                                  platformAvailableSize.width(),
                                                  contentSize.width(),
                                                  std::round(frameSize.width() * nativeFactor),
                                                  minFactor);
    return std::min(heightFactor, widthFactor);
}

QRect ScaleFactorManager::fitWindowGeometry(const QRect& geometry,
                                            const QMargins& frameMargins,
                                            const QSize& minimumSize,
                                            const QRect& availableGeometry,
                                            const QSize& maximumSize)
{
    if (!geometry.isValid() || !availableGeometry.isValid())
    {
        return geometry;
    }

    // Shrunk so that the window and its frame fit, down to its minimum size, and never bigger
    // than its maximum size (e.g. fixed size window)
    const auto maxSize = availableGeometry.size().shrunkBy(frameMargins).boundedTo(maximumSize);
    auto result = geometry;
    result.setWidth(std::max(std::min(result.width(), maxSize.width()), minimumSize.width()));
    result.setHeight(std::max(std::min(result.height(), maxSize.height()), minimumSize.height()));

    // Moved inside, frame included. When it is still bigger, its top left corner is kept visible.
    auto frame = result.marginsAdded(frameMargins);
    frame.moveLeft(std::max(availableGeometry.left(),
                            std::min(frame.left(), availableGeometry.right() - frame.width() + 1)));
    frame.moveTop(std::max(availableGeometry.top(),
                           std::min(frame.top(), availableGeometry.bottom() - frame.height() + 1)));
    return frame.marginsRemoved(frameMargins);
}

QSize ScaleFactorManager::computeAvailableSize(const QRect& platformAvailableGeometry,
                                               const QRect& platformGeometry,
                                               bool reserveForPanels,
                                               double nativeFactor)
{
    auto size = platformAvailableGeometry.size();
    if (reserveForPanels && platformAvailableGeometry == platformGeometry)
    {
        size -= QSize(static_cast<int>(std::lround(UNKNOWN_WORK_AREA_PANEL_WIDTH * nativeFactor)),
                      static_cast<int>(std::lround(UNKNOWN_WORK_AREA_PANEL_HEIGHT * nativeFactor)));
    }
    return size;
}

double ScaleFactorManager::computeScreenFactor(const QPlatformScreen* platformScreen,
                                               QSize* platformAvailableSize)
{
    const auto nativeFactor = getNativeScaleFactor(platformScreen);
#ifdef Q_OS_LINUX
    // The work area is not known on Wayland, nor reliable on X11 with several screens
    constexpr bool reserveForPanels = true;
#else
    constexpr bool reserveForPanels = false;
#endif
    const auto availableSize = computeAvailableSize(platformScreen->availableGeometry(),
                                                    platformScreen->geometry(),
                                                    reserveForPanels,
                                                    nativeFactor);
    if (platformAvailableSize)
    {
        *platformAvailableSize = availableSize;
    }
    const auto minFactor = computeMinScaleFactor(platformScreen->devicePixelRatio());
    return computeScaleFactor(nativeFactor, availableSize, minFactor);
}

bool ScaleFactorManager::hasSingleFactor()
{
    // X11 has one DPI for all the screens (Xft.dpi): Qt handles windows moved between screens of
    // different factors poorly there (their platform size is kept, and the window manager does not
    // always notify their geometry), so the same factor is used for all the screens
#ifdef Q_OS_LINUX
    return !Platform::getInstance()->isWayland();
#else
    return false;
#endif
}

void ScaleFactorManager::watchScreen(QScreen* screen)
{
    if (!screen)
    {
        return;
    }

    // Changes of the available area (resolution, panels...) may change the needed factor.
    // QScreen::logicalDotsPerInchChanged is not used: with the default rounding policy
    // (PassThrough), QScreen reports the base DPI whatever the platform DPI is, so it is never
    // emitted.
    connect(screen,
            &QScreen::availableGeometryChanged,
            this,
            [this, screen]()
            {
                if (hasSingleFactor())
                {
                    // The factor of all the screens may change
                    adjustScreens();
                }
                else
                {
                    adjustScreen(screen);
                }
            });

    if (hasSingleFactor())
    {
        adjustScreens();
    }
    else
    {
        adjustScreen(screen);
    }
}

void ScaleFactorManager::adjustScreens()
{
    const auto screens = QGuiApplication::screens();
    for (auto* screen: screens)
    {
        adjustScreen(screen);
    }
}

void ScaleFactorManager::adjustScreen(QScreen* screen)
{
    // Setting a factor emits the geometry signals of the screen synchronously
    if (mAdjusting)
    {
        return;
    }
    QScopedValueRollback<bool> adjusting(mAdjusting, true);

    const auto* platformScreen = screen->handle();
    if (!platformScreen)
    {
        return;
    }

    // Platform values are not affected by the factor set by Qt (and by this class),
    // so the computation is stable when the screen is re-evaluated after an adjustment.
    const auto nativeFactor = getNativeScaleFactor(platformScreen);
    QSize platformAvailableSize;
    const auto screenFactor = computeScreenFactor(platformScreen, &platformAvailableSize);
    auto targetFactor = screenFactor;
    if (hasSingleFactor())
    {
        // The smallest factor needed by the screens (the same native factor for all of them)
        const auto screens = QGuiApplication::screens();
        for (auto* otherScreen: screens)
        {
            if (otherScreen->handle())
            {
                targetFactor =
                    std::min(targetFactor, computeScreenFactor(otherScreen->handle(), nullptr));
            }
        }
    }

    const auto name = screen->name();
    const bool reduced = !qFuzzyCompare(targetFactor, nativeFactor);
#ifdef Q_OS_WIN
    // On Windows, the factor of every screen is set, even the native one: the factor Qt
    // computes follows the platform DPI as soon as it changes, while the windows keep their
    // native size until they get WM_DPICHANGED, so their device independent size could not be
    // known when the factor is then reduced. The DPI changes are handled by this class instead.
    constexpr bool manageAllScreens = true;
#else
    constexpr bool manageAllScreens = false;
#endif
    if (!reduced && !manageAllScreens && !mManagedScreens.contains(name))
    {
        // Nominal case: let Qt handle it
        return;
    }

    // The factor Qt uses for a screen that is not managed yet follows its platform DPI: it must
    // be set even when it matches
    const auto currentFactor = QHighDpiScaling::factor(screen);
    if (mManagedScreens.contains(name) && qFuzzyCompare(targetFactor, currentFactor))
    {
        if (hasStaleGeometry(screen, platformScreen))
        {
            // Setting the factor again recomputes the geometries
            qInfo() << "Screen" << name << "- geometry" << screen->geometry()
                    << "does not match scale factor" << currentFactor << ", updating it";
            setScreenFactor(screen, targetFactor);
        }
        return;
    }

    mManagedScreens.insert(name);
    if (reduced)
    {
        qInfo().noquote() << "Screen" << name << "- available size:" << platformAvailableSize
                          << "platform pixels, native scale factor:" << nativeFactor
                          << "- reducing scale factor to" << targetFactor
                          << (targetFactor < screenFactor ?
                                  "so that dialogs fit on another screen (X11: same factor for "
                                  "all the screens)" :
                                  "so that dialogs fit");
    }
    else
    {
        // Native factor: the dialogs fit (again, after a resolution or DPI change)
        qInfo() << "Screen" << name << "- using native scale factor" << nativeFactor;
    }

    setScreenFactor(screen, targetFactor);
}

void ScaleFactorManager::setScreenFactor(QScreen* screen, double factor)
{
    // Unlike a platform DPI change, a factor set on a screen does not update the windows
    // already created on it: their native size is kept, so their device independent size
    // changes behind their back. Their geometry at the current factor is saved to apply it
    // again, scaled with the new factor, as Qt does on a DPI change.
    struct WindowGeometry
    {
        QPointer<QWindow> window;
        QRect geometry;
        QSize platformSize;
    };

    QList<WindowGeometry> windows;
    const auto topLevelWindows = QGuiApplication::topLevelWindows();
    for (auto* window: topLevelWindows)
    {
        if (window->handle() && window->screen() == screen)
        {
            windows.append({window, window->geometry(), window->handle()->geometry().size()});
        }
    }
    const bool isWayland = Platform::getInstance()->isWayland();

    applyScreenFactor(screen, factor);

    QGuiApplicationPrivate::resetCachedDevicePixelRatio();
    for (const auto& windowGeometry: std::as_const(windows))
    {
        QWindow* window = windowGeometry.window;
        if (!window || !window->handle())
        {
            continue;
        }

        QWindowPrivate::get(window)->updateDevicePixelRatio();

        // The platform handles the geometry of maximized, full screen and minimized windows
        if (window->windowStates() &
            (Qt::WindowMaximized | Qt::WindowFullScreen | Qt::WindowMinimized))
        {
            continue;
        }

        // The dialogs are made to fit the screen at the new factor: make them fit it
        resizeWindow(window,
                     fitWindowGeometry(windowGeometry.geometry,
                                       window->frameMargins(),
                                       window->minimumSize(),
                                       screen->availableGeometry(),
                                       window->maximumSize()));

        // On Wayland, the compositor may configure the window afterwards with its size from
        // before the factor change (e.g. KWin after an output change), which Qt reads with the
        // new factor: watch for it to set the size again (see eventFilter())
        if (isWayland)
        {
            watchCompositorResize(window, windowGeometry.platformSize);
        }
    }
}

bool ScaleFactorManager::eventFilter(QObject* watched, QEvent* event)
{
    const auto type = event->type();
    if (type == QEvent::Show || type == QEvent::Resize)
    {
        auto* window = qobject_cast<QWindow*>(watched);
        if (window && window->isTopLevel())
        {
            if (type == QEvent::Show)
            {
                watchWindow(window);
            }
            else
            {
                restoreCompositorResize(window);
            }
        }
    }
    return QObject::eventFilter(watched, event);
}

void ScaleFactorManager::watchWindow(QWindow* window)
{
    if (mWindowScreens.contains(window))
    {
        return;
    }
    mWindowScreens.insert(window, window->screen());
    connect(window,
            &QWindow::screenChanged,
            this,
            [this, window](QScreen* screen)
            {
                onWindowScreenChanged(window, screen);
            });
    connect(window,
            &QObject::destroyed,
            this,
            [this, window]()
            {
                mWindowScreens.remove(window);
                mWindowSizes.remove(window);
            });
}

void ScaleFactorManager::onWindowScreenChanged(QWindow* window, QScreen* screen)
{
    const QPointer<QScreen> previousScreen = mWindowScreens.value(window);
    mWindowScreens.insert(window, screen);

    // Wayland only: on Windows, the native event filter handles it, and on X11 all the screens
    // have the same factor (see adjustScreen()). The previous screen may be being removed.
    if (!Platform::getInstance()->isWayland() || !previousScreen || !screen ||
        previousScreen == screen || !previousScreen->handle() ||
        !QGuiApplication::screens().contains(previousScreen.data()) || !window->handle() ||
        !isMovedByUser(window))
    {
        return;
    }

    // Qt keeps the platform size of a window moved to a screen of another factor, so its
    // device independent size changes (e.g. smaller when moved from a reduced screen). Unlike a
    // platform DPI change, a factor set by this class is not compensated by the platform: keep
    // its device independent size, fitted into the new screen.
    const auto previousFactor = QHighDpiScaling::factor(previousScreen.data());
    const auto factor = QHighDpiScaling::factor(screen);
    if (qFuzzyCompare(previousFactor, factor) ||
        !(mManagedScreens.contains(previousScreen->name()) ||
          mManagedScreens.contains(screen->name())))
    {
        return;
    }

    const auto platformSize = window->handle()->geometry().size();
    const QSize size(qRound(platformSize.width() / previousFactor),
                     qRound(platformSize.height() / previousFactor));

    const auto newSize = fitWindowGeometry(QRect(window->position(), size),
                                           window->frameMargins(),
                                           window->minimumSize(),
                                           screen->availableGeometry(),
                                           window->maximumSize())
                             .size();
    qInfo() << "Window" << window->title() << "- moved to screen" << screen->name()
            << "of scale factor" << factor << "from" << previousFactor << ", keeping its size"
            << newSize;

    // Once Qt is done with the screen change, which sets the geometry from the platform one
    QTimer::singleShot(0,
                       window,
                       [this, window, platformSize, newSize]()
                       {
                           if (!window->handle())
                           {
                               return;
                           }
                           resizeWindow(window, QRect(window->position(), newSize));
                           watchCompositorResize(window, platformSize);
                       });
}

void ScaleFactorManager::resizeWindow(QWindow* window, const QRect& geometry)
{
    // Qt sends a resize event only when the size differs from the one it last reported, which
    // is not updated when the device independent size changes with the factor of the screen
    // (screen change, factor set by this class): the window content would keep its previous
    // size
    QWindowPrivate::get(window)->resizeEventPending = true;

    if (geometry.topLeft() != window->position())
    {
        // Moved inside its screen. QWindow::setGeometry() also sets the screen of the window
        // from the new geometry.
        window->setGeometry(geometry);
    }
    else if (geometry.size() != window->size())
    {
        // Unlike setGeometry(), keeps the screen of the window: on Wayland, the position of a
        // window is the top left corner of the screen it was on, not of the one it is on
        window->resize(geometry.size());
    }
    else
    {
        // Already the right size, but not its content: report its geometry again
        QWindowSystemInterface::handleGeometryChange<QWindowSystemInterface::SynchronousDelivery>(
            window,
            window->handle()->geometry());
    }
}

void ScaleFactorManager::watchCompositorResize(QWindow* window, const QSize& previousPlatformSize)
{
    if (!window->handle())
    {
        return;
    }

    auto& windowSize = mWindowSizes[window];
    windowSize.size = window->size();
    windowSize.platformSize = window->handle()->geometry().size();
    if (!windowSize.previousPlatformSizes.contains(previousPlatformSize))
    {
        windowSize.previousPlatformSizes.append(previousPlatformSize);
    }
    windowSize.previousPlatformSizes.removeAll(windowSize.platformSize);
}

void ScaleFactorManager::restoreCompositorResize(QWindow* window)
{
    const auto it = mWindowSizes.constFind(window);
    if (it == mWindowSizes.cend() || !window->handle() ||
        (window->windowStates() &
         (Qt::WindowMaximized | Qt::WindowFullScreen | Qt::WindowMinimized)))
    {
        return;
    }

    const auto platformSize = window->handle()->geometry().size();
    if (window->size() == it->size || platformSize == it->platformSize)
    {
        // As set, or only its factor changed (screen change, handled by onWindowScreenChanged())
        return;
    }

    if (it->previousPlatformSizes.contains(platformSize))
    {
        // Sent back by the compositor. Only a hint for a floating window (xdg_toplevel.configure):
        // set the size again once Qt is done with the configure event.
        qInfo() << "Window" << window->title() << "- resized by the compositor to a size"
                << "from before the scale factor change, restoring" << it->size;
        QTimer::singleShot(0,
                           window,
                           [this, window]()
                           {
                               const auto it = mWindowSizes.constFind(window);
                               if (it != mWindowSizes.cend() && window->handle())
                               {
                                   resizeWindow(window, QRect(window->position(), it->size));
                               }
                           });
        return;
    }

    // Resized to a new size (by the user or the application): it is the size to keep now
    mWindowSizes.remove(window);
}

QString ScaleFactorManager::getUserScalingOverride()
{
    static const char* const userVariables[] = {"QT_SCALE_FACTOR",
                                                "QT_SCREEN_SCALE_FACTORS",
                                                "QT_USE_PHYSICAL_DPI",
                                                "QT_FONT_DPI"};
    for (const auto* variable: userVariables)
    {
        if (!qEnvironmentVariableIsEmpty(variable))
        {
            return QString::fromUtf8(variable);
        }
    }

    // High-DPI scaling explicitly disabled
    bool ok = false;
    if (qEnvironmentVariableIntValue("QT_ENABLE_HIGHDPI_SCALING", &ok) < 1 && ok)
    {
        return QString::fromUtf8("QT_ENABLE_HIGHDPI_SCALING");
    }

    return {};
}
