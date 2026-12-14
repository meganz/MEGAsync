#ifndef SCALE_FACTOR_PROBE_H
#define SCALE_FACTOR_PROBE_H

#include <QByteArray>
#include <QList>
#include <QRect>
#include <QString>

#include <optional>

/**
 * @brief Makes the biggest dialogs fit on the screens with the public API of Qt only (see
 * ScaleFactorManager for the private API version).
 *
 * A child process (the app run with PROBE_ARGUMENT) reads the screens and prints the factor, which
 * the parent sets through QT_SCALE_FACTOR before creating its application. The child never
 * destroys its QGuiApplication: creating then destroying one before the real one crashes later.
 *
 * One factor for all the screens, not updated until the app restarts: the one the primary screen
 * needs or, on Wayland where Qt does not know which one it is, the one of the screen that needs
 * the least reduction (the dialogs may not fit on the other screens).
 */
class ScaleFactorProbe
{
public:
    // Makes the app print the factor and exit
    static constexpr const char* PROBE_ARGUMENT = "--probe-scale-factor";
    // Line printed by the child: prefix + factor
    static constexpr const char* OUTPUT_PREFIX = "MEGA_SCALE_FACTOR=";
    // No adjustment if the child takes longer
    static constexpr int TIMEOUT_MS = 3000;

    // Geometries in device independent pixels
    struct Screen
    {
        QRect geometry;
        QRect availableGeometry;
        double devicePixelRatio;
    };

    // Whether this process is the child
    static bool isChild(int argc, char* argv[]);

    // Child: prints the factor and exits
    [[noreturn]] static void runChild(int argc, char* argv[]);

    // Runs the child and sets QT_SCALE_FACTOR if needed. To call before creating the
    // application, with the arguments of the process: the child gets them too, so that Qt uses
    // the same platform and display. Returns a message to log.
    static QString apply(int argc, char* argv[]);

    // Unsets QT_SCALE_FACTOR once the application is created, so that child processes and
    // restarts don't inherit it
    static void restoreEnvironment();

    // QT_SCALE_FACTOR needed for the dialogs to fit on the screen that needs the least reduction
    // (1 when they fit on one of them, or without any valid screen).
    // platformScales: the device pixel ratio is applied by the platform (Wayland), not by Qt.
    static double computeGlobalFactor(const QList<Screen>& screens, bool platformScales);

    // Factor printed by the child, if valid
    static std::optional<double> parseOutput(const QByteArray& output);
};

#endif
