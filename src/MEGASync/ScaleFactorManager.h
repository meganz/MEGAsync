#ifndef SCALE_FACTOR_MANAGER_H
#define SCALE_FACTOR_MANAGER_H

#include "ScaleFactorCalculator.h"

#include <QDeadlineTimer>
#include <QHash>
#include <QList>
#include <QMargins>
#include <QObject>
#include <QPointer>
#include <QRect>
#include <QSet>
#include <QSize>
#include <QString>
#include <QTimer>

#include <functional>
#include <memory>
#include <optional>

class QAbstractNativeEventFilter;
class QWindowSystemEventHandler;
class QScreen;
class QWindow;

/**
 * @brief The ScaleFactorManager class
 *
 * Qt6 handles high-DPI scaling natively on every platform (per-monitor DPI on Windows,
 * Xft/screen DPI on X11, compositor scale on Wayland). The native scale is kept when the dialogs
 * fit. On Linux, no factor is set in that nominal case. On Windows this class sets the factor of
 * every screen (the native one when the dialogs fit), and handles the DPI change messages to keep
 * the size of the windows moved between screens, which Qt does not reliably do itself.
 * Once set, the factor of a screen stays managed by this class (Qt cannot unset it).
 *
 * Its only job is to make sure the biggest dialogs of the app fit on each screen: when the
 * native scale factor makes the screen's available height (Settings) or width (file manager
 * node selector) too small for them, the factor of that screen is reduced just enough for
 * them to fit. On X11, which has one DPI for all the screens, the same factor is used for all
 * of them: the smallest one needed.
 *
 * It works on the screens detected by the running QGuiApplication, so it must be started
 * after the application is created, and before the first window is shown. It follows screen
 * changes (hotplug, resolution or work area changes) for the lifetime of the application.
 *
 * Once a factor has been set on a screen, Qt no longer follows the platform DPI of that screen
 * and emits no signal when it changes, so the screens are also re-evaluated when the platform
 * notifies a DPI or display change (Windows) and when the application becomes active.
 *
 * Nothing is done if the user already configured Qt scaling through environment variables, or
 * set MEGA_USE_QT_SCALING (to a value other than 0) to use Qt scaling only.
 */
class ScaleFactorManager: public QObject, public ScaleFactorCalculator
{
    Q_OBJECT

public:
    // Maximum size of a window (QWINDOWSIZE_MAX, only defined in a Qt platform header)
    static constexpr int WINDOW_SIZE_MAX = (1 << 24) - 1;

    explicit ScaleFactorManager(QObject* parent = nullptr);
    ~ScaleFactorManager() override;

    // Adjusts the current screens and starts following screen changes.
    void start();

    // Returns the geometry, in device independent pixels, to give to a window of geometry
    // with frameMargins decorations so that it fits, frame included, in availableGeometry:
    // it is moved inside, and shrunk when needed but not below minimumSize. Its size is also
    // kept within minimumSize and maximumSize.
    static QRect fitWindowGeometry(const QRect& geometry,
                                   const QMargins& frameMargins,
                                   const QSize& minimumSize,
                                   const QRect& availableGeometry,
                                   const QSize& maximumSize = QSize(WINDOW_SIZE_MAX,
                                                                    WINDOW_SIZE_MAX));

    // Tracking sizes (Windows: WM_GETMINMAXINFO), in native pixels and frame included, of a
    // window of minimumSize and maximumSize, as Qt computes them: a dimension of the minimum is
    // only set when the window has one (the platform default keeps the caption buttons
    // reachable otherwise), and the maximum is never below the minimum. toNativeFrameSize
    // returns the native size, frame included, of a size (a dimension can be 0, e.g. frameless
    // window without a minimum in that dimension), or nothing when it cannot be computed: nothing
    // is returned then.
    struct TrackSizes
    {
        std::optional<int> minimumWidth;
        std::optional<int> minimumHeight;
        std::optional<int> maximumWidth;
        std::optional<int> maximumHeight;
    };

    static std::optional<TrackSizes> computeTrackSizes(
        const QSize& minimumSize,
        const QSize& maximumSize,
        const std::function<std::optional<QSize>(const QSize&)>& toNativeFrameSize);

protected:
    // Tracks shown top level windows on Windows and Wayland, and pending compositor
    // resizes on Wayland.
    bool eventFilter(QObject* watched, QEvent* event) override;

private:
    friend class ScaleFactorManagerTestAccess;

    // Only correct an immediate stale configure, not historical sizes indefinitely.
    // Later repeated KWin configures are accepted: sizes alone cannot distinguish them from
    // intentional resizes. Verify output changes followed by window moves on real KWin.
    static constexpr int COMPOSITOR_RESIZE_TIMEOUT_MS = 1000;
    // Platform sizes recorded for each window (see WatchedWindow::platformSizes)
    static constexpr int MAX_RECORDED_PLATFORM_SIZES = 8;

    // One expected stale platform size following a manager-initiated Wayland resize.
    struct SetSize
    {
        // Device independent size set by this class
        QSize size;
        // Platform size matching it
        QSize platformSize;
        // Consumed (made invalid) when a correction is queued
        QSize previousPlatformSize;
        QDeadlineTimer deadline;
        // Fixed size window: the user cannot resize it, so the previous platform size is stale
        // until it changes screen again (e.g. KWin configures it with it when it is activated).
        // Neither expires nor is consumed, and follows the resizes of the application.
        bool fixedSize = false;
        // Fixed size: a correction is queued, the resizes until then are ignored
        bool correctionPending = false;
    };

    // Top level window tracked on Windows or Wayland
    struct WatchedWindow
    {
        // Its screen, to know the screen it leaves
        QPointer<QScreen> screen;
        // Wayland: its device independent size on that screen, from its last resize there. Qt may
        // recompute it with the factor of the new screen before notifying the screen change.
        QSize size;
        std::optional<SetSize> setSize;
        // Invalidates deferred work after a newer adjustment, resize, hide or screen change
        quint64 resizeGeneration = 0;
        // Windows: device independent size to keep across DPI changes, until checked once Qt
        // handled them, and the last of these changes
        std::optional<QSize> dpiChangeSize;
        // Horizontal position to resize it around, from 0 (left edge) to 1 (right edge)
        std::optional<double> dpiChangeAnchor;
        quint64 dpiChangeSerial = 0;

        // Wayland: platform sizes it had on its screens with their factor, the last one first.
        // The compositor may configure it with any of them later (KWin: the last size it
        // configured itself, e.g. when it was shown, when it activates it).
        struct PlatformSize
        {
            QSize size;
            double factor;
        };

        QList<PlatformSize> platformSizes;

        void invalidateResize();
        // staleSize: platformSize is one it had on a screen of another factor
        std::optional<QSize> takeCompositorResizeCorrection(const QSize& size,
                                                            const QSize& platformSize,
                                                            bool staleSize = false);
        void recordPlatformSize(const QSize& platformSize, double factor);
        // Returns whether it had platformSize on a screen of another factor than factor
        bool hadOnOtherFactor(const QSize& platformSize, double factor) const;
    };

    static bool needsScreenChangeCompensation(bool nativeDpiChanged,
                                              double previousFactor,
                                              double factor,
                                              bool managedMove);

    // Returns whether the same factor is used for all the screens (X11)
    bool hasSingleFactor() const;

    void watchScreen(QScreen* screen);
    // Adjusts the screen, or all of them when they have a single factor
    void onScreenChanged(QScreen* screen);
    void adjustScreens();
    // singleFactor: the factor of all the screens, when they have a single factor
    void adjustScreen(QScreen* screen, std::optional<double> singleFactor = std::nullopt);
    // managed: whether the factor of the screen was already set by this class
    void setScreenFactor(QScreen* screen, double factor, bool managed);
    void watchWindow(QWindow* window);
    // Returns whether the device independent size of the window is kept when it changes screen
    bool keepsSizeOnScreenChange(const QWindow* window) const;
    void onWindowScreenChanged(QWindow* window, QScreen* screen);
    void resizeWindow(QWindow* window, const QRect& geometry);
#ifdef Q_OS_WIN
    void keepSizeOnDpiChange(QWindow* window, const QSize& size, std::optional<double> anchor);
#endif
    // size: the device independent size just set (not reported by the window yet)
    void watchCompositorResize(QWindow* window,
                               const QSize& size,
                               const QSize& previousPlatformSize);
    // Wayland: sets back the platform size of a fixed size window that the compositor resized to a
    // stale size (see WatchedWindow::platformSizes), before Qt applies it. Returns whether the
    // geometry change must be dropped.
    bool dropStaleCompositorResize(QWindow* window);
    void restoreCompositorResize(QWindow* window);

    // Screens (by name) whose factor has been set by this class. Qt keeps using the factor set
    // on a screen (there is no way to unset it), so they stay managed by this class for the
    // lifetime of the application, even once their native factor is restored. The factor is also
    // set on the screen object itself, for screens of the same name.
    QSet<QString> mManagedScreens;
    // Coalesces the re-evaluations requested by the platform notifications
    QTimer mAdjustScreensTimer;
    std::unique_ptr<QAbstractNativeEventFilter> mNativeEventFilter;
    std::unique_ptr<QWindowSystemEventHandler> mGeometryChangeFilter;
    bool mIsWayland = false;
    bool mAdjusting = false;
    QHash<QWindow*, WatchedWindow> mWindows;
};

#endif
