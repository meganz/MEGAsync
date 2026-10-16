#include "ScaleFactorManager.h"

#include "Platform.h"

#include <QAbstractNativeEventFilter>
#include <QDebug>
#include <QEvent>
#include <QGuiApplication>
#include <QList>
#include <QScopedValueRollback>
#include <QScreen>
#include <QtGui/private/qguiapplication_p.h>
#include <QtGui/private/qhighdpiscaling_p.h>
#include <QtGui/private/qwindow_p.h>
#include <QtGui/qpa/qplatformscreen.h>
#include <QtGui/qpa/qplatformwindow.h>
#include <QtGui/qpa/qwindowsysteminterface.h>
#include <QtGui/qpa/qwindowsysteminterface_p.h>
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <functional>
#include <utility>

#ifdef Q_OS_WIN
#include "platform/win/ScaleFactorMonitor.h"

#include <QtGui/qscreen_platform.h>

#include <vector>
#include <windows.h>
#endif

static_assert(ScaleFactorManager::WINDOW_SIZE_MAX == QWINDOWSIZE_MAX);

namespace
{
// Returns whether the platform handles the geometry of the window: maximized, full screen or
// minimized.
bool isSizedByPlatform(const QWindow* window)
{
    return window->windowStates() &
           (Qt::WindowMaximized | Qt::WindowFullScreen | Qt::WindowMinimized);
}

// Returns whether the window can be moved by the user to another screen (through the window
// manager): the other ones are placed by the application (e.g. InfoDialog, frameless popup), for
// which Qt keeps the device independent size (QWindow::setGeometry() sets the screen before the
// platform geometry).
bool isMovedByUser(const QWindow* window)
{
    const auto type = window->type();
    return window->isVisible() && !(window->flags() & Qt::FramelessWindowHint) &&
           type != Qt::Popup && type != Qt::ToolTip && type != Qt::SplashScreen &&
           !isSizedByPlatform(window);
}

// Returns whether the Wayland compositor can change the screen of the window: it places all the
// top level windows, including the ones placed by the application (e.g. InfoDialog, placed again
// by the compositor each time it is shown, possibly on another screen). Popups are positioned
// relative to their parent.
bool isPlacedByCompositor(const QWindow* window)
{
    const auto type = window->type();
    return window->isVisible() && type != Qt::Popup && type != Qt::ToolTip &&
           !isSizedByPlatform(window);
}

// Returns whether the window has a fixed size. QML windows often bind their minimum and maximum
// sizes to their size: these follow a size Qt computed with the factor of another screen.
bool hasFixedSize(const QWindow* window)
{
    return window->minimumSize() == window->maximumSize();
}

// Sets the minimum and maximum sizes of a fixed size window to size: the size is bounded by them
// (by the compositor too on Wayland)
void setFixedSize(QWindow* window, const QSize& size)
{
    // Minimum first when it shrinks: each one resizes the window to be within them
    if (size.width() < window->minimumWidth() || size.height() < window->minimumHeight())
    {
        window->setMinimumSize(size);
        window->setMaximumSize(size);
    }
    else
    {
        window->setMaximumSize(size);
        window->setMinimumSize(size);
    }
}

// Returns whether a window moved from previousScreen to screen is concerned by the factors set
// by this class
bool isManagedMove(const QSet<QString>& managedScreens,
                   const QScreen* previousScreen,
                   const QScreen* screen)
{
    return managedScreens.contains(previousScreen->name()) ||
           managedScreens.contains(screen->name());
}

// Returns the geometry to give to the window so that it fits in the screen (see
// ScaleFactorManager::fitWindowGeometry())
QRect fitToScreen(const QWindow* window, const QRect& geometry, const QScreen* screen)
{
    return ScaleFactorManager::fitWindowGeometry(geometry,
                                                 window->frameMargins(),
                                                 window->minimumSize(),
                                                 screen->availableGeometry(),
                                                 window->maximumSize());
}

// Scale factor Qt computes from the platform DPI (what Qt uses when nothing overrides it).
// On Wayland the platform reports the base DPI and handles the compositor scale itself,
// so this is 1.0 there. Mirrors QHighDpiScaling::rawScaleFactor(), which uses the horizontal DPI
// (it also applies QT_FONT_DPI, a user override for which this class does nothing).
double getNativeScaleFactor(const QPlatformScreen* platformScreen)
{
    const auto baseDpi = platformScreen->logicalBaseDpi().first;
    const auto dpi = platformScreen->logicalDpi().first;
    if (baseDpi <= 0. || dpi <= 0. || !std::isfinite(dpi / baseDpi))
    {
        return 1.;
    }
    return QHighDpiScaling::roundScaleFactor(dpi / baseDpi);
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

struct ScreenFactor
{
    // Factor needed by the screen for the dialogs to fit
    double factor;
    double nativeFactor;
    // Available size, in platform pixels
    QSize availableSize;
};

ScreenFactor computeScreenFactor(const QPlatformScreen* platformScreen)
{
    const auto nativeFactor = getNativeScaleFactor(platformScreen);
#ifdef Q_OS_LINUX
    // The work area is not known on Wayland, nor reliable on X11 with several screens
    constexpr bool reserveForPanels = true;
#else
    constexpr bool reserveForPanels = false;
#endif
    const auto availableSize =
        ScaleFactorManager::computeAvailableSize(platformScreen->availableGeometry(),
                                                 platformScreen->geometry(),
                                                 reserveForPanels,
                                                 nativeFactor);
    const auto minFactor =
        ScaleFactorManager::computeMinScaleFactor(platformScreen->devicePixelRatio());
    return {ScaleFactorManager::computeScaleFactor(nativeFactor, availableSize, minFactor),
            nativeFactor,
            availableSize};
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

// Factor set on a screen object, which Qt uses before the one set for its name (see
// QHighDpiScaling::screenSubfactor()). QHighDpiScaling::setScreenFactor() sets it only for the
// screens without a name: the screens of the same name (identical monitors: Qt names them
// "<name> (<index>)" when it enumerates them, but keeps the name of a connected screen, so a
// monitor connected again can get the name of another one) would share their factor.
constexpr const char* SCREEN_FACTOR_PROPERTY = "_q_scaleFactor";

// Returns whether a factor has been set on this screen object (not only on its name)
bool hasScreenFactor(const QScreen* screen)
{
    return screen->property(SCREEN_FACTOR_PROPERTY).isValid();
}

void setScreenFactorFor(QScreen* screen, double factor)
{
    // Set first: QHighDpiScaling::setScreenFactor() recomputes the geometries of the screen
    screen->setProperty(SCREEN_FACTOR_PROPERTY, factor);
    QHighDpiScaling::setScreenFactor(screen, factor);
}

void applyScreenFactor(QScreen* screen, double factor)
{
    // Qt ignores the factors set on screens until one that is not 1 has been set (once, for the
    // lifetime of the application), and reports 1 for all the screens while its scaling is
    // inactive (e.g. all of them at 100%): a factor of 1 would not be kept when the platform DPI
    // changes afterwards. Go through a neighbouring factor the first time.
    static bool screenFactorsEnabled = false;
    if (!screenFactorsEnabled && qFuzzyCompare(factor, 1.))
    {
        setScreenFactorFor(screen, factor + ScaleFactorManager::SCALE_FACTOR_STEP);
    }
    setScreenFactorFor(screen, factor);
    screenFactorsEnabled = true;
    if (!qFuzzyCompare(QHighDpiScaling::factor(screen), factor))
    {
        qWarning() << "Screen" << screen->name() << "- scale factor" << factor
                   << "not applied, current factor:" << QHighDpiScaling::factor(screen);
    }
}

#ifdef Q_OS_WIN
BOOL CALLBACK appendMonitor(HMONITOR monitor, HDC, LPRECT, LPARAM data)
{
    reinterpret_cast<std::vector<HMONITOR>*>(data)->push_back(monitor);
    return TRUE;
}

HMONITOR findDpiChangeMonitor(HWND hwnd, UINT dpi)
{
    return ScaleFactorMonitor::resolve(
        MonitorFromWindow(hwnd, MONITOR_DEFAULTTONEAREST),
        dpi,
        ScaleFactorMonitor::cursorMonitor,
        ScaleFactorMonitor::effectiveDpi,
        []()
        {
            std::vector<HMONITOR> monitors;
            if (!EnumDisplayMonitors(nullptr,
                                     nullptr,
                                     appendMonitor,
                                     reinterpret_cast<LPARAM>(&monitors)))
            {
                // An incomplete list cannot establish a unique match.
                monitors.clear();
            }
            return monitors;
        });
}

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

// Monitor identity remains valid while Qt's geometry and DPI are being refreshed.
// Map the selected native monitor directly, rather than guessing from Qt's stale DPI.
QScreen* findScreen(HMONITOR monitor)
{
    if (!monitor)
    {
        return nullptr;
    }
    const auto screens = QGuiApplication::screens();
    for (auto* screen: screens)
    {
        const auto* nativeScreen = screen->nativeInterface<QNativeInterface::QWindowsScreen>();
        if (nativeScreen && nativeScreen->handle() == monitor)
        {
            return screen;
        }
    }
    return nullptr;
}

// Returns the native size of a window of size (device independent) with its frame, on screen at
// dpi, or nothing when it cannot be computed. A dimension can be 0 (frameless window without a
// minimum in that dimension).
std::optional<QSize>
    toNativeFrameSize(HWND hwnd, const QSize& size, const QScreen* screen, UINT dpi)
{
    const auto nativeSize = QHighDpi::toNative(size, QHighDpiScaling::factor(screen));
    RECT rect{0, 0, nativeSize.width(), nativeSize.height()};
    // The frame is drawn by the platform at the DPI of the screen
    if (!AdjustWindowRectExForDpi(&rect,
                                  static_cast<DWORD>(GetWindowLongPtr(hwnd, GWL_STYLE)),
                                  FALSE,
                                  static_cast<DWORD>(GetWindowLongPtr(hwnd, GWL_EXSTYLE)),
                                  dpi))
    {
        return std::nullopt;
    }
    return QSize(rect.right - rect.left, rect.bottom - rect.top);
}

// When the DPI of a window changes (moved to a screen of another DPI, or DPI change of its own
// screen), Windows scales its native size by the ratio of the DPIs, and so does Qt. That keeps
// its device independent size only when the factors are the native ones: when one of them has
// been reduced, or is not updated yet (DPI change of its own screen, updated afterwards by this
// class), the window grows or shrinks.
// Returns the native size, frame included, that keeps its device independent size (size, or else
// its current one) with the current factor of the screen of monitor, where it will be. Returns an
// empty size when it is not known: the size of Windows or Qt is kept.
QSize computeDpiChangeSize(HWND hwnd,
                           UINT dpi,
                           HMONITOR monitor,
                           const QSet<QString>& managedScreens,
                           const std::optional<QSize>& size)
{
    QWindow* window = findTopLevelWindow(hwnd);
    if (!window || isSizedByPlatform(window))
    {
        return {};
    }

    // Qt postpones the screen change of the window until WM_DPICHANGED: it is still on its
    // previous screen, with its geometry at the factor of that screen
    const QScreen* previousScreen = window->screen();
    // On a same-monitor DPI change this also finds the screen before Qt refreshes its DPI.
    // Its current factor keeps the native size until adjustScreens() updates it afterwards.
    const QScreen* newScreen = findScreen(monitor);
    if (!previousScreen || !newScreen || !isManagedMove(managedScreens, previousScreen, newScreen))
    {
        return {};
    }

    return toNativeFrameSize(hwnd, size.value_or(window->geometry().size()), newScreen, dpi)
        .value_or(QSize());
}

// Qt gives Windows the minimum and maximum sizes of a window (WM_GETMINMAXINFO) scaled with the
// factor of its screen, which it changes only once the window is mostly on its new screen, plus
// its frame margins, which it measures before resizing the window on a DPI change (margins of the
// previous DPI). During a screen change, Windows is thus given wrong sizes, and the new size is
// clamped to them (e.g. the window keeps its size when moved to a screen of lower DPI when it has
// its minimum size, or grows by the difference of the frames). Sets them with the factor of the
// screen matching the monitor and DPI of the window (or its screen, when it is not known), and the
// frame at the DPI of the window. Also covers equal-DPI screens with different reduced Qt factors.
// Returns false to let Qt handle it: frameless windows (Qt also sets their maximized geometry),
// and other screens it cannot be computed for.
bool setDpiChangeMinMaxInfo(HWND hwnd, MINMAXINFO* minMaxInfo, const QSet<QString>& managedScreens)
{
    QWindow* window = findTopLevelWindow(hwnd);
    const UINT dpi = GetDpiForWindow(hwnd);
    if (!window || !window->screen() || dpi == 0)
    {
        return false;
    }

    const QScreen* screen = findScreen(findDpiChangeMonitor(hwnd, dpi));
    if (window->flags() & Qt::FramelessWindowHint)
    {
        if (!screen || screen == window->screen())
        {
            return false;
        }
    }
    else if (!screen)
    {
        screen = window->screen();
    }
    // Qt computes them right when no factor has been set (nominal case)
    if (!isManagedMove(managedScreens, window->screen(), screen))
    {
        return false;
    }

    const auto trackSizes =
        ScaleFactorManager::computeTrackSizes(window->minimumSize(),
                                              window->maximumSize(),
                                              [hwnd, screen, dpi](const QSize& size)
                                              {
                                                  return toNativeFrameSize(hwnd, size, screen, dpi);
                                              });
    if (!trackSizes)
    {
        return false;
    }
    if (trackSizes->minimumWidth)
    {
        minMaxInfo->ptMinTrackSize.x = *trackSizes->minimumWidth;
    }
    if (trackSizes->minimumHeight)
    {
        minMaxInfo->ptMinTrackSize.y = *trackSizes->minimumHeight;
    }
    if (trackSizes->maximumWidth)
    {
        minMaxInfo->ptMaxTrackSize.x = *trackSizes->maximumWidth;
    }
    if (trackSizes->maximumHeight)
    {
        minMaxInfo->ptMaxTrackSize.y = *trackSizes->maximumHeight;
    }
    return true;
}

// Returns the horizontal position of the cursor in rect, from 0 (left edge) to 1 (right edge), to
// resize a window dragged by its title bar around the cursor, which keeps it on the title bar.
std::optional<double> cursorAnchor(const RECT& rect)
{
    POINT cursor{};
    if (rect.right <= rect.left || !GetCursorPos(&cursor))
    {
        return std::nullopt;
    }
    return std::clamp(static_cast<double>(cursor.x - rect.left) / (rect.right - rect.left), 0., 1.);
}

// Calls onDisplayChange when Windows notifies a DPI, display or system setting change to a
// window of the application: Qt refreshes its platform screens while handling these messages,
// after the filters, so it must defer its work. Sets the new size of a window whose DPI changes
// (computeDpiChangeSize()): answered to WM_GETDPISCALEDSIZE in place of Qt when the window is
// moved by the user, set in the rectangle suggested by WM_DPICHANGED otherwise (moved by the
// system, or DPI change of its screen; ignored by Qt when it is moved by setGeometry()).
class DisplayChangeFilter: public QAbstractNativeEventFilter
{
public:
    // managedScreens: screens whose factor is set by the manager, which owns this filter.
    // onDpiChange: called with the device independent size of a window before Qt handles its DPI
    // change, to make sure it has it afterwards (resized around the horizontal anchor, from 0 for
    // its left edge to 1 for its right one, or else from its left edge).
    using OnDpiChange = std::function<void(QWindow*, const QSize&, std::optional<double>)>;

    DisplayChangeFilter(std::function<void()> onDisplayChange,
                        OnDpiChange onDpiChange,
                        const QSet<QString>& managedScreens):
        mOnDisplayChange(std::move(onDisplayChange)),
        mOnDpiChange(std::move(onDpiChange)),
        mManagedScreens(managedScreens)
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
            // Moves by the user (window dragged by its title bar): a move does not change the
            // device independent size of the window, but a slow move across the edge of two
            // screens makes its DPI change back and forth, each time from the size the previous
            // change left (Qt's screen not changed yet, size clamped to the minimum of the other
            // screen...), which drifts. The size from before the move is kept instead. The
            // pressed button tells a move from a resize (WM_SIZING and WM_MOVING don't reach the
            // filters): posted, it comes through the event dispatcher.
            case WM_NCLBUTTONDOWN:
            {
                if (msg->wParam == HTCAPTION)
                {
                    mCaptionPressedWindow = msg->hwnd;
                }
                else
                {
                    mCaptionPressedWindow = nullptr;
                }
                break;
            }
            case WM_ENTERSIZEMOVE:
            {
                if (std::exchange(mCaptionPressedWindow, nullptr) == msg->hwnd)
                {
                    if (QWindow* window = findTopLevelWindow(msg->hwnd);
                        window && !isSizedByPlatform(window))
                    {
                        mMoveSizes.insert(msg->hwnd, window->size());
                    }
                }
                break;
            }
            case WM_EXITSIZEMOVE:
            {
                const auto size = mMoveSizes.take(msg->hwnd);
                RECT rect{};
                if (QWindow* window = findTopLevelWindow(msg->hwnd);
                    window && size.isValid() && GetWindowRect(msg->hwnd, &rect))
                {
                    // Corrects a size Windows clamped during the move, around the cursor
                    mOnDpiChange(window, size, cursorAnchor(rect));
                }
                break;
            }
            case WM_DESTROY:
            {
                mMoveSizes.remove(msg->hwnd);
                mDpiScaledSizeWindows.remove(msg->hwnd);
                break;
            }
            case WM_GETDPISCALEDSIZE:
            {
                mDpiScaledSizeWindows.insert(msg->hwnd);
                const auto size = computeDpiChangeSize(
                    msg->hwnd,
                    static_cast<UINT>(msg->wParam),
                    findDpiChangeMonitor(msg->hwnd, static_cast<UINT>(msg->wParam)),
                    mManagedScreens,
                    moveSize(msg->hwnd));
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
                // Qt has not changed the screen nor the size of the window yet. Qt keeps it right
                // when no factor has been set (nominal case). While the user moves the window,
                // resizing it again would make it flicker and leave the cursor off its title
                // bar: it is checked once the move ends instead.
                if (QWindow* window = findTopLevelWindow(msg->hwnd);
                    window && window->screen() && !isSizedByPlatform(window) &&
                    !mMoveSizes.contains(msg->hwnd))
                {
                    const QScreen* screen =
                        findScreen(MonitorFromRect(reinterpret_cast<const RECT*>(msg->lParam),
                                                   MONITOR_DEFAULTTONEAREST));
                    if (isManagedMove(mManagedScreens,
                                      window->screen(),
                                      screen ? screen : window->screen()))
                    {
                        mOnDpiChange(window, window->geometry().size(), std::nullopt);
                    }
                }
                // With WM_GETDPISCALEDSIZE, the suggested rectangle has the size it answered
                if (!mDpiScaledSizeWindows.remove(msg->hwnd))
                {
                    auto* suggestedRect = reinterpret_cast<RECT*>(msg->lParam);
                    const auto size = computeDpiChangeSize(
                        msg->hwnd,
                        HIWORD(msg->wParam),
                        MonitorFromRect(suggestedRect, MONITOR_DEFAULTTONEAREST),
                        mManagedScreens,
                        moveSize(msg->hwnd));
                    if (!size.isEmpty())
                    {
                        // Moved by the user: around the cursor, which stays on the title bar
                        const auto anchor = mMoveSizes.contains(msg->hwnd) ?
                                                cursorAnchor(*suggestedRect) :
                                                std::nullopt;
                        const auto width = suggestedRect->right - suggestedRect->left;
                        suggestedRect->left += static_cast<LONG>(
                            std::lround((width - size.width()) * anchor.value_or(0.)));
                        suggestedRect->right = suggestedRect->left + size.width();
                        suggestedRect->bottom = suggestedRect->top + size.height();
                    }
                }
                mOnDisplayChange();
                break;
            }
            case WM_GETMINMAXINFO:
            {
                if (setDpiChangeMinMaxInfo(msg->hwnd,
                                           reinterpret_cast<MINMAXINFO*>(msg->lParam),
                                           mManagedScreens))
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
    // Size of the window when its move by the user started, while it is moved
    std::optional<QSize> moveSize(HWND hwnd) const
    {
        const auto it = mMoveSizes.constFind(hwnd);
        return it != mMoveSizes.cend() ? std::optional<QSize>(*it) : std::nullopt;
    }

    std::function<void()> mOnDisplayChange;
    OnDpiChange mOnDpiChange;
    const QSet<QString>& mManagedScreens;
    QSet<HWND> mDpiScaledSizeWindows;
    // Window whose title bar was pressed last, which starts its move loop
    HWND mCaptionPressedWindow = nullptr;
    QHash<HWND, QSize> mMoveSizes;
};
#endif

// Gives the geometry changes of the windows, notified by the platform, to onGeometryChange before
// Qt applies them: dropped when it returns true.
class GeometryChangeFilter: public QWindowSystemEventHandler
{
public:
    explicit GeometryChangeFilter(std::function<bool(QWindow*)> onGeometryChange):
        mOnGeometryChange(std::move(onGeometryChange))
    {}

    ~GeometryChangeFilter() override
    {
        // Spelled so in Qt
        QWindowSystemInterfacePrivate::removeWindowSystemEventhandler(this);
    }

    bool sendEvent(QWindowSystemInterfacePrivate::WindowSystemEvent* event) override
    {
        if (event->type == QWindowSystemInterfacePrivate::GeometryChange)
        {
            const auto* geometryChange =
                static_cast<QWindowSystemInterfacePrivate::GeometryChangeEvent*>(event);
            if (geometryChange->window && mOnGeometryChange(geometryChange->window))
            {
                return true;
            }
        }
        return QWindowSystemEventHandler::sendEvent(event);
    }

private:
    std::function<bool(QWindow*)> mOnGeometryChange;
};
}

ScaleFactorManager::ScaleFactorManager(QObject* parent):
    QObject(parent),
    mIsWayland(Platform::getInstance()->isWayland())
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
    const auto userOverride = userScalingOverride();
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
    adjustScreens();

    connect(qGuiApp,
            &QGuiApplication::screenAdded,
            this,
            [this](QScreen* screen)
            {
                watchScreen(screen);
                onScreenChanged(screen);
            });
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
        [this](QWindow* window, const QSize& size, std::optional<double> anchor)
        {
            keepSizeOnDpiChange(window, size, anchor);
        },
        mManagedScreens);
    qGuiApp->installNativeEventFilter(mNativeEventFilter.get());
#endif
    // Windows also needs screen tracking: equal native DPI does not imply equal reduced Qt
    // factors, and those moves produce no WM_DPICHANGED. X11 uses a single factor.
#ifdef Q_OS_WIN
    constexpr bool trackWindows = true;
#else
    const bool trackWindows = mIsWayland;
#endif
    if (mIsWayland)
    {
        // Only one handler can be installed
        auto filter = std::make_unique<GeometryChangeFilter>(
            [this](QWindow* window)
            {
                return dropStaleCompositorResize(window);
            });
        QWindowSystemInterfacePrivate::installWindowSystemEventHandler(filter.get());
        if (QWindowSystemInterfacePrivate::eventHandler == filter.get())
        {
            mGeometryChangeFilter = std::move(filter);
        }
        else
        {
            qWarning() << "Window system event handler already installed: stale compositor "
                          "resizes are corrected after they are applied";
        }
    }
    if (trackWindows)
    {
        qGuiApp->installEventFilter(this);
        const auto topLevelWindows = QGuiApplication::topLevelWindows();
        for (auto* window: topLevelWindows)
        {
            watchWindow(window);
        }
    }
}

void ScaleFactorManager::WatchedWindow::invalidateResize()
{
    ++resizeGeneration;
    setSize.reset();
}

void ScaleFactorManager::WatchedWindow::recordPlatformSize(const QSize& platformSize, double factor)
{
    const auto it = std::find_if(platformSizes.begin(),
                                 platformSizes.end(),
                                 [&platformSize, factor](const PlatformSize& recorded)
                                 {
                                     return recorded.size == platformSize &&
                                            qFuzzyCompare(recorded.factor, factor);
                                 });
    if (it != platformSizes.end())
    {
        platformSizes.erase(it);
    }
    platformSizes.prepend({platformSize, factor});
    if (platformSizes.size() > MAX_RECORDED_PLATFORM_SIZES)
    {
        platformSizes.removeLast();
    }
}

bool ScaleFactorManager::WatchedWindow::hadOnOtherFactor(const QSize& platformSize,
                                                         double factor) const
{
    return std::any_of(platformSizes.cbegin(),
                       platformSizes.cend(),
                       [&platformSize, factor](const PlatformSize& recorded)
                       {
                           return recorded.size == platformSize &&
                                  !qFuzzyCompare(recorded.factor, factor);
                       });
}

std::optional<QSize>
    ScaleFactorManager::WatchedWindow::takeCompositorResizeCorrection(const QSize& size,
                                                                      const QSize& platformSize,
                                                                      bool staleSize)
{
    if (!setSize)
    {
        return std::nullopt;
    }
    if (setSize->fixedSize)
    {
        if (setSize->correctionPending)
        {
            // Resized again before the correction, from the stale size (e.g. QML bindings)
            return std::nullopt;
        }
        if (size == setSize->size || platformSize == setSize->platformSize)
        {
            // The expected size, including the acknowledgement of our own resize
            return std::nullopt;
        }
        if (staleSize || (setSize->previousPlatformSize.isValid() &&
                          platformSize == setSize->previousPlatformSize))
        {
            setSize->correctionPending = true;
            return setSize->size;
        }
        // Resized by the application (e.g. content height): the size to keep from now on
        setSize->size = size;
        setSize->platformSize = platformSize;
        return std::nullopt;
    }
    if (setSize->deadline.hasExpired())
    {
        invalidateResize();
        return std::nullopt;
    }
    if (size == setSize->size || platformSize == setSize->platformSize)
    {
        // The expected size, including the acknowledgement of our own resize.
        return std::nullopt;
    }
    if (setSize->previousPlatformSize.isValid() && platformSize == setSize->previousPlatformSize)
    {
        // Consume the expectation before queuing work: the same size cannot keep undoing
        // deliberate resizes, and a second resize will invalidate the queued correction.
        setSize->previousPlatformSize = QSize();
        return setSize->size;
    }
    invalidateResize();
    return std::nullopt;
}

bool ScaleFactorManager::needsScreenChangeCompensation(bool nativeDpiChanged,
                                                       double previousFactor,
                                                       double factor,
                                                       bool managedMove)
{
    return !nativeDpiChanged && !qFuzzyCompare(previousFactor, factor) && managedMove;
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

std::optional<ScaleFactorManager::TrackSizes> ScaleFactorManager::computeTrackSizes(
    const QSize& minimumSize,
    const QSize& maximumSize,
    const std::function<std::optional<QSize>(const QSize&)>& toNativeFrameSize)
{
    const auto nativeMinimumSize = toNativeFrameSize(minimumSize);
    if (!nativeMinimumSize)
    {
        return std::nullopt;
    }

    TrackSizes sizes;
    if (minimumSize.width() > 0)
    {
        sizes.minimumWidth = nativeMinimumSize->width();
    }
    if (minimumSize.height() > 0)
    {
        sizes.minimumHeight = nativeMinimumSize->height();
    }

    const auto boundedMaximumSize = maximumSize.expandedTo(minimumSize);
    if (boundedMaximumSize.width() < WINDOW_SIZE_MAX ||
        boundedMaximumSize.height() < WINDOW_SIZE_MAX)
    {
        const auto nativeMaximumSize = toNativeFrameSize(boundedMaximumSize);
        if (!nativeMaximumSize)
        {
            return std::nullopt;
        }
        if (boundedMaximumSize.width() < WINDOW_SIZE_MAX)
        {
            sizes.maximumWidth = nativeMaximumSize->width();
        }
        if (boundedMaximumSize.height() < WINDOW_SIZE_MAX)
        {
            sizes.maximumHeight = nativeMaximumSize->height();
        }
    }
    return sizes;
}

QString ScaleFactorManager::userScalingOverride()
{
    // Qt scaling only, without this class (e.g. to compare with it, or if it causes issues)
    const auto useQtScaling = qEnvironmentVariable(USE_QT_SCALING_ENV_VAR);
    if (!useQtScaling.isEmpty() && useQtScaling != QLatin1String("0"))
    {
        return QString::fromLatin1(USE_QT_SCALING_ENV_VAR);
    }

    // Parsed as Qt does (QHighDpiScaling::initHighDpiScaling()): the values it ignores (not a
    // number, a global factor of 1) are not overrides. Qt applies any other global factor, even
    // 0 or a negative one.
    bool ok = false;
    const auto scaleFactor = qEnvironmentVariable("QT_SCALE_FACTOR").toDouble(&ok);
    if (ok && !qFuzzyCompare(scaleFactor, 1.))
    {
        return QStringLiteral("QT_SCALE_FACTOR");
    }
    // Semicolon-separated "factor" or "name=factor" entries: Qt keeps the ones whose factor is a
    // positive number (QHighDpiScaling::parseScreenScaleFactorsSpec())
    const auto screenFactors = qEnvironmentVariable("QT_SCREEN_SCALE_FACTORS").split(u';');
    for (const auto& spec: screenFactors)
    {
        const auto factor = spec.mid(spec.lastIndexOf(u'=') + 1).toDouble(&ok);
        if (ok && factor > 0.)
        {
            return QStringLiteral("QT_SCREEN_SCALE_FACTORS");
        }
    }
    for (const auto* variable: {"QT_USE_PHYSICAL_DPI", "QT_FONT_DPI"})
    {
        if (qEnvironmentVariableIntValue(variable, &ok) > 0 && ok)
        {
            return QString::fromLatin1(variable);
        }
    }

    // High-DPI scaling explicitly disabled
    if (qEnvironmentVariableIntValue("QT_ENABLE_HIGHDPI_SCALING", &ok) < 1 && ok)
    {
        return QStringLiteral("QT_ENABLE_HIGHDPI_SCALING");
    }

    return {};
}

bool ScaleFactorManager::hasSingleFactor() const
{
    // X11 has one DPI for all the screens (Xft.dpi): Qt handles windows moved between screens of
    // different factors poorly there (their platform size is kept, and the window manager does not
    // always notify their geometry), so the same factor is used for all the screens
#ifdef Q_OS_LINUX
    return !mIsWayland;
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
                onScreenChanged(screen);
            });
}

void ScaleFactorManager::onScreenChanged(QScreen* screen)
{
    if (hasSingleFactor())
    {
        // The factor of all the screens may change
        adjustScreens();
    }
    else if (screen)
    {
        adjustScreen(screen);
    }
}

void ScaleFactorManager::adjustScreens()
{
    // Setting a factor emits the geometry signals of the screen synchronously
    if (mAdjusting)
    {
        return;
    }

    const auto screens = QGuiApplication::screens();
    std::optional<double> singleFactor;
    if (hasSingleFactor())
    {
        // The smallest factor needed by the screens (the same native factor for all of them).
        // Platform values are not affected by the factors set, so it can be computed first.
        for (const auto* screen: screens)
        {
            if (screen->handle())
            {
                const auto factor = computeScreenFactor(screen->handle()).factor;
                singleFactor = std::min(singleFactor.value_or(factor), factor);
            }
        }
    }

    for (auto* screen: screens)
    {
        adjustScreen(screen, singleFactor);
    }
}

void ScaleFactorManager::adjustScreen(QScreen* screen, std::optional<double> singleFactor)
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
    const auto screenFactor = computeScreenFactor(platformScreen);
    const auto nativeFactor = screenFactor.nativeFactor;
    const auto targetFactor = singleFactor.value_or(screenFactor.factor);

    const auto name = screen->name();
    const bool reduced = !qFuzzyCompare(targetFactor, nativeFactor);
    // Its factor has been set on it, or on its name (e.g. monitor connected again), which Qt keeps
    // using
    const bool managed = hasScreenFactor(screen) || mManagedScreens.contains(name);
#ifdef Q_OS_WIN
    // On Windows, the factor of every screen is set, even the native one, and the DPI changes are
    // handled by this class: Qt does not keep the size of the windows moved between screens of
    // different DPIs reliably (e.g. clamped to minimum sizes computed with the frame of the
    // previous DPI), even with the native factors.
    constexpr bool manageAllScreens = true;
#else
    constexpr bool manageAllScreens = false;
#endif
    if (!reduced && !manageAllScreens && !managed)
    {
        // Nominal case: let Qt handle it
        return;
    }

    // The factor Qt uses for a screen that is not managed yet follows its platform DPI: it must
    // be set even when it matches
    const auto currentFactor = QHighDpiScaling::factor(screen);
    // Only when set on this screen: the factor set on its name may be the one of another screen
    // of the same name, which changes with it
    if (hasScreenFactor(screen) && qFuzzyCompare(targetFactor, currentFactor))
    {
        if (hasStaleGeometry(screen, platformScreen))
        {
            // Setting the factor again recomputes the geometries
            qInfo() << "Screen" << name << "- geometry" << screen->geometry()
                    << "does not match scale factor" << currentFactor << ", updating it";
            setScreenFactor(screen, targetFactor, true);
        }
        return;
    }

    mManagedScreens.insert(name);
    if (reduced)
    {
        qInfo().noquote() << "Screen" << name << "- available size:" << screenFactor.availableSize
                          << "platform pixels, native scale factor:" << nativeFactor
                          << "- setting scale factor to" << targetFactor << "(was"
                          << QString::number(currentFactor) + QStringLiteral(")")
                          << (targetFactor < screenFactor.factor ?
                                  "so that dialogs fit on another screen (X11: same factor for "
                                  "all the screens)" :
                                  "so that dialogs fit");
    }
    else
    {
        // Native factor: the dialogs fit (again, after a resolution or DPI change)
        qInfo().noquote() << "Screen" << name << "- using native scale factor" << nativeFactor
                          << "(was" << QString::number(currentFactor) + QStringLiteral(")");
    }

    setScreenFactor(screen, targetFactor, managed);
}

void ScaleFactorManager::setScreenFactor(QScreen* screen, double factor, bool managed)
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
            auto geometry = window->geometry();
            if (!managed)
            {
                // The factor Qt uses for a screen that is not managed follows its platform DPI as
                // soon as it changes, while the windows keep their native size until the platform
                // resizes them (WM_DPICHANGED on Windows): the size computed from it is wrong then.
                // The size last reported to the window is the device independent size it has.
                geometry.setSize(QWindowPrivate::get(window)->geometry.size());
            }
            windows.append({window, geometry, window->handle()->geometry().size()});
            const auto it = mWindows.find(window);
            if (it != mWindows.end())
            {
                it->invalidateResize();
            }
        }
    }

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

        // updateDevicePixelRatio() sends an event synchronously; its handler may destroy the
        // window or its platform handle.
        if (!windowGeometry.window || !window->handle() || isSizedByPlatform(window))
        {
            continue;
        }

        // The dialogs are made to fit the screen at the new factor: make them fit it
        const auto geometry = fitToScreen(window, windowGeometry.geometry, screen);
        resizeWindow(window, geometry);

        // On Wayland, the compositor may configure the window afterwards with its size from
        // before the factor change (e.g. KWin after an output change), which Qt reads with the
        // new factor: watch for it to set the size again (see restoreCompositorResize())
        if (mIsWayland && windowGeometry.window)
        {
            watchCompositorResize(window, geometry.size(), windowGeometry.platformSize);
        }
    }
}

bool ScaleFactorManager::eventFilter(QObject* watched, QEvent* event)
{
    // Application event filter: called for all the events of the application
    const auto type = event->type();
    if ((type == QEvent::Show || type == QEvent::Resize || type == QEvent::Hide) &&
        watched->isWindowType())
    {
        auto* window = static_cast<QWindow*>(watched);
        if (window->isTopLevel())
        {
            if (type == QEvent::Show)
            {
                watchWindow(window);
            }
            else if (type == QEvent::Hide)
            {
                const auto it = mWindows.find(window);
                if (it != mWindows.end())
                {
                    it->invalidateResize();
                }
            }
            else if (mIsWayland)
            {
                const auto it = mWindows.find(window);
                restoreCompositorResize(window);
                // Not once Qt has moved it to another screen, before notifying it, nor from a
                // stale compositor resize being corrected
                if (it != mWindows.end() && window->handle() && window->screen() == it->screen &&
                    !(it->setSize && it->setSize->correctionPending))
                {
                    const auto platformSize = window->handle()->geometry().size();
                    // Its size as set by this class, rather than the one Qt computes back from the
                    // rounded platform size (which would drift with each screen change)
                    it->size = it->setSize && platformSize == it->setSize->platformSize ?
                                   it->setSize->size :
                                   window->size();
                    it->recordPlatformSize(platformSize, QHighDpiScaling::factor(window->screen()));
                }
            }
        }
    }
    return QObject::eventFilter(watched, event);
}

void ScaleFactorManager::watchWindow(QWindow* window)
{
    if (mWindows.contains(window))
    {
        return;
    }

    WatchedWindow watchedWindow;
    watchedWindow.screen = window->screen();
    watchedWindow.size = window->size();
    mWindows.insert(window, watchedWindow);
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
                mWindows.remove(window);
            });
}

bool ScaleFactorManager::keepsSizeOnScreenChange(const QWindow* window) const
{
    // On Wayland the compositor also changes the screen of the windows placed by the application,
    // and Qt keeps their platform size then
    return mIsWayland ? isPlacedByCompositor(window) : isMovedByUser(window);
}

void ScaleFactorManager::onWindowScreenChanged(QWindow* window, QScreen* screen)
{
    const auto it = mWindows.find(window);
    if (it == mWindows.end())
    {
        return;
    }
    const auto previousScreen = std::exchange(it->screen, QPointer<QScreen>(screen));
    const auto previousSize = std::exchange(it->size, QSize());
    it->invalidateResize();
    const auto generation = it->resizeGeneration;

    // The previous screen may be being removed
    if (!previousScreen || !screen || previousScreen == screen || !previousScreen->handle() ||
        !screen->handle() || !QGuiApplication::screens().contains(previousScreen.data()) ||
        !window->handle() || !keepsSizeOnScreenChange(window))
    {
        return;
    }

    // Qt keeps the platform size of a window moved to a screen of another factor, so its
    // device independent size changes (e.g. smaller when moved from a reduced screen). Unlike a
    // platform DPI change, a factor set by this class is not compensated by the platform: keep
    // its device independent size, fitted into the new screen. When the application moves the
    // window itself, Qt sets its platform size for the new screen right after this signal: it
    // is then left as is (checked below).
    const auto previousFactor = QHighDpiScaling::factor(previousScreen.data());
    const auto factor = QHighDpiScaling::factor(screen);
    bool nativeDpiChanged = false;
#ifdef Q_OS_WIN
    const auto previousDpi = previousScreen->handle()->logicalDpi();
    const auto dpi = screen->handle()->logicalDpi();
    nativeDpiChanged = !qFuzzyCompare(previousDpi.first, dpi.first) ||
                       !qFuzzyCompare(previousDpi.second, dpi.second);
#endif
    if (!needsScreenChangeCompensation(
            nativeDpiChanged,
            previousFactor,
            factor,
            isManagedMove(mManagedScreens, previousScreen.data(), screen)))
    {
        return;
    }

    const auto platformSize = window->handle()->geometry().size();
    // On Wayland, Qt may already have recomputed its size with the new factor, and the window
    // (e.g. QML bindings) changed its platform size from it: its size on the previous screen is
    // the one recorded there
    const auto size = mIsWayland && previousSize.isValid() ?
                          previousSize :
                          QHighDpi::fromNative(platformSize, previousFactor);
    // Platform size the compositor may configure it with afterwards: the one it had there
    const auto previousPlatformSize = mIsWayland && previousSize.isValid() ?
                                          QHighDpi::toNative(previousSize, previousFactor) :
                                          platformSize;
    // Wayland: a fixed size window keeps its size: its minimum and maximum sizes may already
    // follow the one Qt computed with the new factor
    const bool fixedSize = mIsWayland && hasFixedSize(window);
    const auto newSize =
        fixedSize ? size : fitToScreen(window, QRect(window->position(), size), screen).size();
    qInfo() << "Window" << window->title() << "- moved to screen" << screen->name()
            << "of scale factor" << factor << "from" << previousFactor << ", keeping its size"
            << newSize << "(size" << window->size() << ", minimum" << window->minimumSize()
            << ", maximum" << window->maximumSize() << ")";

    // Once Qt is done with the screen change, which sets the geometry from the platform one
    QTimer::singleShot(
        0,
        this,
        [this,
         window = QPointer<QWindow>(window),
         screen = QPointer<QScreen>(screen),
         generation,
         factor,
         platformSize,
         previousPlatformSize,
         fixedSize,
         newSize]()
        {
            const auto it = mWindows.constFind(window.data());
            if (window && screen && window->handle() && it != mWindows.cend() &&
                it->resizeGeneration == generation && window->screen() == screen &&
                keepsSizeOnScreenChange(window) &&
                qFuzzyCompare(QHighDpiScaling::factor(screen.data()), factor) &&
                // Moved by the application: Qt set its platform size for the new
                // screen. Not on Wayland, where the window may change it itself
                // (the recorded size is kept: the same one when moved by the
                // application).
                (mIsWayland || window->handle()->geometry().size() == platformSize))
            {
                if (fixedSize)
                {
                    setFixedSize(window, newSize);
                }
                auto geometry = fixedSize ?
                                    QRect(window->position(), newSize) :
                                    fitToScreen(window, QRect(window->position(), newSize), screen);
                // Windows may still be in its native move loop: keep the
                // position under the cursor. Wayland cannot position windows.
                geometry.moveTopLeft(window->position());
                resizeWindow(window, geometry);
                if (mIsWayland && window)
                {
                    watchCompositorResize(window, geometry.size(), previousPlatformSize);
                }
            }
        });
}

#ifdef Q_OS_WIN
void ScaleFactorManager::keepSizeOnDpiChange(QWindow* window,
                                             const QSize& size,
                                             std::optional<double> anchor)
{
    // The size Windows gives a window on a DPI change can still be clamped to minimum and maximum
    // sizes computed before the change (e.g. while the window flips between two screens across
    // their edge, or from sizes Windows cached for its move loop): set it again once Qt handled the
    // change, unless a newer one happens first.
    const auto it = mWindows.find(window);
    if (it == mWindows.end() || !size.isValid())
    {
        return;
    }

    // Successive DPI changes before the check (window across the edge of the screens): the size
    // to keep is still the one from before the first of them
    if (!it->dpiChangeSize)
    {
        it->dpiChangeSize = size;
    }
    it->dpiChangeAnchor = anchor;
    const auto serial = ++it->dpiChangeSerial;
    QTimer::singleShot(
        0,
        this,
        [this, window = QPointer<QWindow>(window), serial]()
        {
            const auto it = mWindows.find(window.data());
            if (!window || it == mWindows.end() || it->dpiChangeSerial != serial)
            {
                return;
            }
            const auto size = *std::exchange(it->dpiChangeSize, std::nullopt);
            const auto anchor = std::exchange(it->dpiChangeAnchor, std::nullopt).value_or(0.);
            if (!window->handle() || !window->screen() || isSizedByPlatform(window) ||
                window->size() == size)
            {
                return;
            }

            const auto newSize =
                fitToScreen(window, QRect(window->position(), size), window->screen()).size();
            // Around the anchor (the cursor, at the end of a move by the user)
            const auto position =
                window->position() +
                QPoint(static_cast<int>(std::lround((window->width() - newSize.width()) * anchor)),
                       0);
            qInfo() << "Window" << window->title() << "- resized to" << window->size()
                    << "by a DPI change, restoring" << newSize;
            resizeWindow(window, QRect(position, newSize));
        });
}
#endif

void ScaleFactorManager::resizeWindow(QWindow* window, const QRect& geometry)
{
    // Qt sends a resize event only when the size differs from the one it last reported, which
    // is not updated when the device independent size changes with the factor of the screen
    // (screen change, factor set by this class): the window content would keep its previous
    // size
    QWindowPrivate::get(window)->resizeEventPending = true;

    // Qt gives the platform the minimum and maximum sizes of the window, scaled with the factor of
    // its screen, only when they are set: on Wayland, the compositor keeps applying the ones of
    // the previous factor (e.g. a fixed size dialog kept at its previous platform size)
    if (mIsWayland)
    {
        window->handle()->propagateSizeHints();
    }

    if (geometry.topLeft() != window->position())
    {
        // Moved inside its screen. QWindow::setGeometry() also sets the screen of the window from
        // the new geometry, but keeps its current screen when it contains the geometry center, as
        // here (even when screens overlap in device independent pixels, with factors below 1).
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

void ScaleFactorManager::watchCompositorResize(QWindow* window,
                                               const QSize& size,
                                               const QSize& previousPlatformSize)
{
    // Only the watched windows (shown), whose entry is removed when they are destroyed
    const auto it = mWindows.find(window);
    if (!mIsWayland || it == mWindows.end() || !window->handle() || !window->isVisible())
    {
        return;
    }

    it->invalidateResize();
    const auto platformSize = window->handle()->geometry().size();
    // Always for a fixed size window: the compositor may configure it later with a size it had
    // before (see WatchedWindow::platformSizes)
    const bool fixedSize = hasFixedSize(window);
    if (!fixedSize && (!previousPlatformSize.isValid() || previousPlatformSize == platformSize))
    {
        return;
    }

    // The size of the window is updated once Qt processes its geometry change
    it->setSize = SetSize{size,
                          platformSize,
                          previousPlatformSize,
                          QDeadlineTimer(COMPOSITOR_RESIZE_TIMEOUT_MS),
                          fixedSize};
    if (fixedSize)
    {
        return;
    }
    const auto generation = it->resizeGeneration;
    QTimer::singleShot(COMPOSITOR_RESIZE_TIMEOUT_MS,
                       this,
                       [this, window = QPointer<QWindow>(window), generation]()
                       {
                           const auto it = mWindows.find(window.data());
                           if (window && it != mWindows.end() && it->resizeGeneration == generation)
                           {
                               it->invalidateResize();
                           }
                       });
}

bool ScaleFactorManager::dropStaleCompositorResize(QWindow* window)
{
    const auto it = mWindows.find(window);
    if (it == mWindows.end() || !it->setSize || !it->setSize->fixedSize ||
        it->setSize->correctionPending || !window->handle() || !window->isVisible() ||
        isSizedByPlatform(window) || !window->screen())
    {
        return false;
    }

    const auto& setSize = *it->setSize;
    // Its latest platform geometry: Qt sets it before queuing the change
    const auto geometry = window->handle()->geometry();
    if (geometry.size() == setSize.platformSize ||
        !(it->hadOnOtherFactor(geometry.size(), QHighDpiScaling::factor(window->screen())) ||
          (setSize.previousPlatformSize.isValid() &&
           geometry.size() == setSize.previousPlatformSize)))
    {
        return false;
    }

    // Set back before Qt resizes the window, so that it is never drawn at that size
    qInfo() << "Window" << window->title() << "- ignoring a stale compositor resize to"
            << geometry.size() << "platform pixels, keeping" << setSize.size;
    window->handle()->setGeometry(QRect(geometry.topLeft(), setSize.platformSize));
    return true;
}

void ScaleFactorManager::restoreCompositorResize(QWindow* window)
{
    const auto it = mWindows.find(window);
    if (it == mWindows.end() || !it->setSize || !window->handle())
    {
        return;
    }
    if (!window->isVisible() || isSizedByPlatform(window))
    {
        it->invalidateResize();
        return;
    }

    const auto platformSize = window->handle()->geometry().size();
    const bool staleSize =
        it->setSize->fixedSize && window->screen() &&
        it->hadOnOtherFactor(platformSize, QHighDpiScaling::factor(window->screen()));
    const auto correction =
        it->takeCompositorResizeCorrection(window->size(), platformSize, staleSize);
    if (!correction)
    {
        return;
    }

    const auto generation = it->resizeGeneration;
    const auto deadline = it->setSize->deadline;
    const bool fixedSize = it->setSize->fixedSize;
    // A stale configure is only a hint for a floating window. Correct it once Qt has
    // finished processing it, unless a newer resize or screen change superseded it.
    QTimer::singleShot(0,
                       this,
                       [this,
                        window = QPointer<QWindow>(window),
                        generation,
                        deadline,
                        fixedSize,
                        platformSize,
                        size = *correction]()
                       {
                           const auto it = mWindows.find(window.data());
                           if (!window || !window->handle() || !window->isVisible() ||
                               isSizedByPlatform(window) || it == mWindows.end() ||
                               it->resizeGeneration != generation ||
                               (!fixedSize && deadline.hasExpired()))
                           {
                               return;
                           }
                           if (fixedSize)
                           {
                               // Kept for the next ones (e.g. each time KWin activates it). It
                               // may have been resized meanwhile from the stale size (its minimum
                               // and maximum sizes following it, e.g. QML bindings).
                               it->setSize->correctionPending = false;
                               qInfo() << "Window" << window->title()
                                       << "- correcting a stale compositor resize of a fixed size "
                                          "window, restoring"
                                       << size;
                               setFixedSize(window, size);
                               resizeWindow(window, QRect(window->position(), size));
                               return;
                           }
                           // An explicit resize may already have updated the platform window
                           // without delivering its Qt resize event yet.
                           if (window->handle()->geometry().size() != platformSize)
                           {
                               it->invalidateResize();
                               return;
                           }
                           it->invalidateResize();
                           qInfo() << "Window" << window->title()
                                   << "- correcting one stale compositor resize, restoring" << size;
                           resizeWindow(window, QRect(window->position(), size));
                       });
}
