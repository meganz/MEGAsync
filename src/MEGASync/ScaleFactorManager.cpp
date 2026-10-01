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
#include <QWindow>

#include <algorithm>
#include <cmath>
#include <utility>

#ifdef Q_OS_WIN
#include "platform/win/ScaleFactorMonitor.h"

#include <QtGui/qscreen_platform.h>

#include <functional>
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
    // Qt ignores the factors set on screens until one that is not 1 has been set, and reports 1
    // for all the screens while its scaling is inactive (e.g. all of them at 100%): a factor of 1
    // would not be kept when the platform DPI changes afterwards. Go through a neighbouring
    // factor first.
    if (qFuzzyCompare(factor, 1.))
    {
        setScreenFactorFor(screen, factor + ScaleFactorManager::SCALE_FACTOR_STEP);
    }
    setScreenFactorFor(screen, factor);
    if (!qFuzzyCompare(QHighDpiScaling::factor(screen), factor))
    {
        qWarning() << "Screen" << screen->name() << "- scale factor" << factor
                   << "not applied, current factor:" << QHighDpiScaling::factor(screen);
    }
}

QString getUserScalingOverride()
{
    // Qt scaling only, without this class (e.g. to compare with it, or if it causes issues)
    const auto useQtScaling = qEnvironmentVariable(ScaleFactorManager::USE_QT_SCALING_ENV_VAR);
    if (!useQtScaling.isEmpty() && useQtScaling != QLatin1String("0"))
    {
        return QString::fromLatin1(ScaleFactorManager::USE_QT_SCALING_ENV_VAR);
    }

    static const char* const userVariables[] = {"QT_SCALE_FACTOR",
                                                "QT_SCREEN_SCALE_FACTORS",
                                                "QT_USE_PHYSICAL_DPI",
                                                "QT_FONT_DPI"};
    for (const auto* variable: userVariables)
    {
        if (!qEnvironmentVariableIsEmpty(variable))
        {
            return QString::fromLatin1(variable);
        }
    }

    // High-DPI scaling explicitly disabled
    bool ok = false;
    if (qEnvironmentVariableIntValue("QT_ENABLE_HIGHDPI_SCALING", &ok) < 1 && ok)
    {
        return QStringLiteral("QT_ENABLE_HIGHDPI_SCALING");
    }

    return {};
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
// dpi, or an empty size when it cannot be computed.
QSize toNativeFrameSize(HWND hwnd, const QSize& size, const QScreen* screen, UINT dpi)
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
        return {};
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

    return toNativeFrameSize(hwnd, size.value_or(window->geometry().size()), newScreen, dpi);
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

    const auto minimumSize = toNativeFrameSize(hwnd, window->minimumSize(), screen, dpi);
    if (minimumSize.isEmpty())
    {
        return false;
    }
    minMaxInfo->ptMinTrackSize.x = minimumSize.width();
    minMaxInfo->ptMinTrackSize.y = minimumSize.height();

    constexpr int sizeMax = ScaleFactorManager::WINDOW_SIZE_MAX;
    const auto maximumSize = window->maximumSize();
    if (maximumSize.width() < sizeMax || maximumSize.height() < sizeMax)
    {
        const auto nativeMaximumSize = toNativeFrameSize(hwnd, maximumSize, screen, dpi);
        if (nativeMaximumSize.isEmpty())
        {
            return false;
        }
        if (maximumSize.width() < sizeMax)
        {
            minMaxInfo->ptMaxTrackSize.x = nativeMaximumSize.width();
        }
        if (maximumSize.height() < sizeMax)
        {
            minMaxInfo->ptMaxTrackSize.y = nativeMaximumSize.height();
        }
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

std::optional<QSize>
    ScaleFactorManager::WatchedWindow::takeCompositorResizeCorrection(const QSize& size,
                                                                      const QSize& platformSize)
{
    if (!setSize)
    {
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
        resizeWindow(window, fitToScreen(window, windowGeometry.geometry, screen));

        // On Wayland, the compositor may configure the window afterwards with its size from
        // before the factor change (e.g. KWin after an output change), which Qt reads with the
        // new factor: watch for it to set the size again (see restoreCompositorResize())
        if (mIsWayland && windowGeometry.window)
        {
            watchCompositorResize(window, windowGeometry.platformSize);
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
                restoreCompositorResize(window);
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

void ScaleFactorManager::onWindowScreenChanged(QWindow* window, QScreen* screen)
{
    const auto it = mWindows.find(window);
    if (it == mWindows.end())
    {
        return;
    }
    const auto previousScreen = std::exchange(it->screen, QPointer<QScreen>(screen));
    it->invalidateResize();
    const auto generation = it->resizeGeneration;

    // The previous screen may be being removed
    if (!previousScreen || !screen || previousScreen == screen || !previousScreen->handle() ||
        !screen->handle() || !QGuiApplication::screens().contains(previousScreen.data()) ||
        !window->handle() || !isMovedByUser(window))
    {
        return;
    }

    // Qt keeps the platform size of a window moved to a screen of another factor, so its
    // device independent size changes (e.g. smaller when moved from a reduced screen). Unlike a
    // platform DPI change, a factor set by this class is not compensated by the platform: keep
    // its device independent size, fitted into the new screen.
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
    const auto size = QHighDpi::fromNative(platformSize, previousFactor);
    const auto newSize = fitToScreen(window, QRect(window->position(), size), screen).size();
    qInfo() << "Window" << window->title() << "- moved to screen" << screen->name()
            << "of scale factor" << factor << "from" << previousFactor << ", keeping its size"
            << newSize;

    // Once Qt is done with the screen change, which sets the geometry from the platform one
    QTimer::singleShot(0,
                       this,
                       [this,
                        window = QPointer<QWindow>(window),
                        screen = QPointer<QScreen>(screen),
                        generation,
                        factor,
                        platformSize,
                        newSize]()
                       {
                           const auto it = mWindows.constFind(window.data());
                           if (window && screen && window->handle() && it != mWindows.cend() &&
                               it->resizeGeneration == generation && window->screen() == screen &&
                               isMovedByUser(window) &&
                               qFuzzyCompare(QHighDpiScaling::factor(screen.data()), factor) &&
                               window->handle()->geometry().size() == platformSize)
                           {
                               auto geometry =
                                   fitToScreen(window, QRect(window->position(), newSize), screen);
                               // Windows may still be in its native move loop: keep the
                               // position under the cursor. Wayland cannot position windows.
                               geometry.moveTopLeft(window->position());
                               resizeWindow(window, geometry);
                               if (mIsWayland && window)
                               {
                                   watchCompositorResize(window, platformSize);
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

void ScaleFactorManager::watchCompositorResize(QWindow* window, const QSize& previousPlatformSize)
{
    // Only the watched windows (shown), whose entry is removed when they are destroyed
    const auto it = mWindows.find(window);
    if (!mIsWayland || it == mWindows.end() || !window->handle() || !window->isVisible())
    {
        return;
    }

    it->invalidateResize();
    const auto platformSize = window->handle()->geometry().size();
    if (!previousPlatformSize.isValid() || previousPlatformSize == platformSize)
    {
        return;
    }

    it->setSize = SetSize{window->size(),
                          platformSize,
                          previousPlatformSize,
                          QDeadlineTimer(COMPOSITOR_RESIZE_TIMEOUT_MS)};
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
    const auto correction = it->takeCompositorResizeCorrection(window->size(), platformSize);
    if (!correction)
    {
        return;
    }

    const auto generation = it->resizeGeneration;
    const auto deadline = it->setSize->deadline;
    // A stale configure is only a hint for a floating window. Correct it once Qt has
    // finished processing it, unless a newer resize or screen change superseded it.
    QTimer::singleShot(0,
                       this,
                       [this,
                        window = QPointer<QWindow>(window),
                        generation,
                        deadline,
                        platformSize,
                        size = *correction]()
                       {
                           const auto it = mWindows.find(window.data());
                           if (!window || !window->handle() || !window->isVisible() ||
                               isSizedByPlatform(window) || it == mWindows.end() ||
                               it->resizeGeneration != generation || deadline.hasExpired())
                           {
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
