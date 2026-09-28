#ifndef SCALE_FACTOR_MANAGER_H
#define SCALE_FACTOR_MANAGER_H

#include <QObject>
#include <QRect>
#include <QSet>
#include <QSize>
#include <QString>

class QScreen;

/**
 * @brief The ScaleFactorManager class
 *
 * Qt6 handles high-DPI scaling natively on every platform (per-monitor DPI on Windows,
 * Xft/screen DPI on X11, compositor scale on Wayland), so in the nominal case this class
 * does nothing.
 *
 * Its only job is to make sure the biggest dialogs of the app fit on each screen: when the
 * native scale factor makes the screen's available height (Settings) or width (file manager
 * node selector) too small for them, the factor of that screen is reduced just enough for
 * them to fit.
 *
 * It works on the screens detected by the running QGuiApplication, so it must be started
 * after the application is created, and before the first window is shown. It follows screen
 * changes (hotplug, resolution or DPI changes) for the lifetime of the application.
 *
 * Nothing is done if the user already configured Qt scaling through environment variables.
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
    // the native scale factor. The platform draws them at the native scale: they don't shrink
    // when the Qt scale factor is reduced.
#ifdef Q_OS_WIN
    // Windows 11: caption (23) + frame (4) + padded border (4), scaled by the OS with the DPI.
    // Horizontally only the 1px visible borders count: the resize borders are invisible.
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
    // Reduced scale factors are floored to a multiple of this step
    static constexpr double SCALE_FACTOR_STEP = 0.01;

    explicit ScaleFactorManager(QObject* parent = nullptr);

    // Adjusts the current screens and starts following screen changes.
    void start();

    // Returns the scale factor to use for a screen whose native scale factor is nativeFactor
    // and whose available size, in platform pixels (unscaled by Qt), is platformAvailableSize,
    // so that a window of contentSize with frameSize decorations fits in both dimensions.
    // Returns nativeFactor when it fits.
    static double computeScaleFactor(double nativeFactor,
                                     const QSize& platformAvailableSize,
                                     const QSize& contentSize = QSize(MAX_DIALOG_CONTENT_WIDTH,
                                                                      MAX_DIALOG_CONTENT_HEIGHT),
                                     const QSize& frameSize = QSize(WINDOW_FRAME_WIDTH,
                                                                    WINDOW_FRAME_HEIGHT));

    // Returns the size, in platform pixels, available for windows on a screen. When the
    // platform does not know the work area (available geometry == screen geometry on Wayland),
    // room is reserved for panels.
    static QSize computeAvailableSize(const QRect& platformAvailableGeometry,
                                      const QRect& platformGeometry,
                                      bool isWayland,
                                      double nativeFactor);

private:
    void watchScreen(QScreen* screen);
    void adjustScreen(QScreen* screen);

    static QString getUserScalingOverride();

    // Screens (by name) whose factor has been overridden by this class
    QSet<QString> mOverriddenScreens;
};

#endif
