#ifndef SCALE_FACTOR_MANAGER_H
#define SCALE_FACTOR_MANAGER_H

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
class ScaleFactorManager: public QObject
{
    Q_OBJECT

public:
    // Minimum content (client area) size of the biggest dialogs in MEGAsync, in device
    // independent pixels:
    // - height: Settings (SettingsDialog.ui minimum height)
    // - width: file manager node selector (FileManagerNodeSelector.cpp minimum width)
    static constexpr int MAX_DIALOG_CONTENT_HEIGHT = 765;
    static constexpr int MAX_DIALOG_CONTENT_WIDTH = 1024;
    // Size of the window decorations (title bar + borders) in device independent pixels at
    // the native scale factor (scaled with it, +1 unscaled pixel for the bottom border in
    // height). The platform draws them at the native scale: they don't shrink when the Qt scale
    // factor is reduced.
#ifdef Q_OS_WIN
    // Windows 11: caption (23) + frame (4) + padded border (4), scaled by the OS with the DPI.
    // Horizontally only the 1px visible borders count (the resize borders are invisible):
    // scaled too, which is a little conservative.
    static constexpr int WINDOW_FRAME_HEIGHT = 31;
    static constexpr int WINDOW_FRAME_WIDTH = 2;
#else
    // Depends on the window manager: ~30-37 on KDE (Breeze) and GNOME (Mutter), with side
    // borders of up to ~4px
    static constexpr int WINDOW_FRAME_HEIGHT = 36;
    static constexpr int WINDOW_FRAME_WIDTH = 8;
#endif
    // Room reserved for panels (taskbar, dock...) in device independent pixels, when the
    // platform does not report the work area: Wayland has no protocol for it, so Qt reports
    // the whole screen as available. As the panels' position is unknown, room is reserved for
    // both a horizontal and a vertical one:
    // - height: default KDE Plasma panel (44), GNOME top bar (32)
    // - width: Ubuntu Dock with its default 48px icons (~64-72), vertical Plasma panel (44)
    static constexpr int UNKNOWN_WORK_AREA_PANEL_HEIGHT = 48;
    static constexpr int UNKNOWN_WORK_AREA_PANEL_WIDTH = 72;
    // Never reduce the scale below this value, the UI would not be usable anyway
    static constexpr double MIN_SCALE_FACTOR = 0.5;
    // The reduced factor never makes the device pixel ratio (Qt factor x platform scale) go
    // below this. Qt clamps the factors it computes itself to 1 as it "does not render
    // correctly" below, but in practice the artifacts are minor and tolerated for these small
    // screens (e.g. 1366x768 at 100%, which needs 0.89). Raise it to 1 if a platform turns out
    // not to render correctly below.
    static constexpr double MIN_DEVICE_PIXEL_RATIO = .5;
    // Maximum size of a window (QWINDOWSIZE_MAX, only defined in a Qt platform header)
    static constexpr int WINDOW_SIZE_MAX = (1 << 24) - 1;
    // Reduced scale factors are floored to a multiple of this step
    static constexpr double SCALE_FACTOR_STEP = 0.01;

    // Environment variable disabling this class when set to a value other than 0: Qt scaling
    // only
    static constexpr const char* USE_QT_SCALING_ENV_VAR = "MEGA_USE_QT_SCALING";

    explicit ScaleFactorManager(QObject* parent = nullptr);
    ~ScaleFactorManager() override;

    // Adjusts the current screens and starts following screen changes.
    void start();

    // Returns the lowest scale factor for a screen whose platform device pixel ratio (applied
    // by the platform on top of the Qt factor: compositor scale on Wayland, Retina on macOS,
    // 1 elsewhere) is platformDevicePixelRatio.
    static double computeMinScaleFactor(double platformDevicePixelRatio);

    // Returns the scale factor to use for a screen whose native scale factor is nativeFactor
    // and whose available size, in platform pixels (unscaled by Qt), is platformAvailableSize,
    // so that a window of contentSize with frameSize decorations fits in both dimensions.
    // The factor is never reduced below minFactor. Returns nativeFactor when it fits.
    static double computeScaleFactor(double nativeFactor,
                                     const QSize& platformAvailableSize,
                                     double minFactor,
                                     const QSize& contentSize = QSize(MAX_DIALOG_CONTENT_WIDTH,
                                                                      MAX_DIALOG_CONTENT_HEIGHT),
                                     const QSize& frameSize = QSize(WINDOW_FRAME_WIDTH,
                                                                    WINDOW_FRAME_HEIGHT));

    // Returns the size, in platform pixels, available for windows on a screen. When
    // reserveForPanels is set and the available geometry is the whole screen, the work area is
    // considered unknown and room is reserved for panels (Linux: Wayland has no protocol for it,
    // and on X11 the work area is one rectangle for all the screens, which does not exclude the
    // panels of all of them, e.g. through XWayland).
    static QSize computeAvailableSize(const QRect& platformAvailableGeometry,
                                      const QRect& platformGeometry,
                                      bool reserveForPanels,
                                      double nativeFactor);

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

    // Returns the environment variable through which the user configured Qt scaling (this class
    // does nothing then), parsed as Qt does, or an empty string.
    static QString userScalingOverride();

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
