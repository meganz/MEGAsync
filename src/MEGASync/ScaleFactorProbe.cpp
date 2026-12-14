#include "ScaleFactorProbe.h"

#include "ScaleFactorCalculator.h"

#include <QGuiApplication>
#include <QProcess>
#include <QScreen>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <unistd.h>

namespace
{
// Factors closer to 1 than this are not applied
constexpr double FACTOR_EPSILON = 1e-6;
// Sanity check: lower values cannot be factors
constexpr double MIN_VALID_FACTOR = 0.05;
constexpr const char* SCALE_FACTOR_ENV_VAR = "QT_SCALE_FACTOR";

// Whether apply() set SCALE_FACTOR_ENV_VAR
bool factorSet = false;
}

bool ScaleFactorProbe::isChild(int argc, char* argv[])
{
    return argc >= 2 && std::strcmp(argv[1], PROBE_ARGUMENT) == 0;
}

void ScaleFactorProbe::runChild(int argc, char* argv[])
{
    // No window is shown
    QCoreApplication::setAttribute(Qt::AA_DisableSessionManager);
    // Never destroyed, see the class
    auto* app = new QGuiApplication(argc, argv);

    const bool platformScales =
        QGuiApplication::platformName().startsWith(QLatin1String("wayland"));
    // The primary screen is the reference. On Wayland Qt does not know it (it is the first one
    // announced): all the screens are considered, see computeGlobalFactor().
    const auto appScreens = platformScales ? app->screens() : QList<QScreen*>{app->primaryScreen()};
    QList<Screen> screens;
    for (const auto* screen: appScreens)
    {
        if (screen)
        {
            screens.append(
                {screen->geometry(), screen->availableGeometry(), screen->devicePixelRatio()});
        }
    }
    const auto factor = computeGlobalFactor(screens, platformScales);

    // Not printf(): its decimal separator depends on the locale
    const auto output = OUTPUT_PREFIX + QByteArray::number(factor, 'f', 6) + '\n';
    std::fwrite(output.constData(), 1, static_cast<size_t>(output.size()), stdout);
    std::fflush(stdout);
    // Skips destructors and exit handlers
    _exit(0);
}

QString ScaleFactorProbe::apply(int argc, char* argv[])
{
    const auto userOverride = ScaleFactorCalculator::userScalingOverride();
    if (!userOverride.isEmpty())
    {
        return QStringLiteral("Scale factor not adjusted because %1 is set").arg(userOverride);
    }

    // The factor is only read when the application is created
    Q_ASSERT(!QCoreApplication::instance());

    QProcess process;
    // Qt may write warnings to stderr: only stdout is read
    process.setProcessChannelMode(QProcess::ForwardedErrorChannel);
    process.setStandardInputFile(QProcess::nullDevice());
    // Still the running executable if its file was replaced (package update)
    QStringList arguments{QString::fromLatin1(PROBE_ARGUMENT)};
    for (int i = 1; i < argc; ++i)
    {
        arguments.append(QString::fromLocal8Bit(argv[i]));
    }
    process.start(QStringLiteral("/proc/self/exe"), arguments, QIODevice::ReadOnly);
    if (!process.waitForFinished(TIMEOUT_MS))
    {
        const auto error = process.errorString();
        process.kill();
        process.waitForFinished(TIMEOUT_MS);
        return QStringLiteral("Scale factor not adjusted: the screens could not be read (%1)")
            .arg(error);
    }
    if (process.exitStatus() != QProcess::NormalExit || process.exitCode() != 0)
    {
        return QStringLiteral("Scale factor not adjusted: reading the screens failed (exit "
                              "status %1, code %2)")
            .arg(process.exitStatus())
            .arg(process.exitCode());
    }

    const auto factor = parseOutput(process.readAllStandardOutput());
    if (!factor)
    {
        return QStringLiteral("Scale factor not adjusted: no valid factor was computed");
    }
    if (*factor > 1. - FACTOR_EPSILON)
    {
        return QStringLiteral("Scale factor not adjusted: the dialogs fit on the screens");
    }

    const auto value = QByteArray::number(*factor, 'f', 6);
    qputenv(SCALE_FACTOR_ENV_VAR, value);
    factorSet = true;
    return QStringLiteral("Scale factor multiplied by %1 for the dialogs to fit on the screens")
        .arg(QString::fromLatin1(value));
}

void ScaleFactorProbe::restoreEnvironment()
{
    if (factorSet)
    {
        qunsetenv(SCALE_FACTOR_ENV_VAR);
        factorSet = false;
    }
}

double ScaleFactorProbe::computeGlobalFactor(const QList<Screen>& screens, bool platformScales)
{
    // The factor of the screen that needs the least reduction: a small screen does not shrink
    // the UI on a bigger one
    auto globalFactor = 0.;
    for (const auto& screen: screens)
    {
        if (screen.devicePixelRatio <= 0. || !std::isfinite(screen.devicePixelRatio))
        {
            continue;
        }

        // devicePixelRatio = native factor (Qt) x platform scale: one of them is 1
        const auto nativeFactor = platformScales ? 1. : screen.devicePixelRatio;
        const auto platformDevicePixelRatio = platformScales ? screen.devicePixelRatio : 1.;

        // To platform pixels. Both are converted the same way so that they stay equal when the
        // work area is not reported.
        const auto toPlatform = [nativeFactor](const QRect& rect)
        {
            return QRect(rect.topLeft(), (QSizeF(rect.size()) * nativeFactor).toSize());
        };
        // The work area is not known on Wayland, nor reliable on X11 with several screens
        constexpr bool reserveForPanels = true;
        const auto availableSize =
            ScaleFactorCalculator::computeAvailableSize(toPlatform(screen.availableGeometry),
                                                        toPlatform(screen.geometry),
                                                        reserveForPanels,
                                                        nativeFactor);
        const auto minFactor =
            ScaleFactorCalculator::computeMinScaleFactor(platformDevicePixelRatio);
        const auto factor =
            ScaleFactorCalculator::computeScaleFactor(nativeFactor, availableSize, minFactor);
        globalFactor = std::max(globalFactor, factor / nativeFactor);
    }
    return globalFactor > 0. ? std::min(globalFactor, 1.) : 1.;
}

std::optional<double> ScaleFactorProbe::parseOutput(const QByteArray& output)
{
    const auto lines = output.split('\n');
    for (const auto& line: lines)
    {
        if (!line.startsWith(OUTPUT_PREFIX))
        {
            continue;
        }

        bool ok = false;
        const auto factor =
            line.mid(static_cast<qsizetype>(qstrlen(OUTPUT_PREFIX))).trimmed().toDouble(&ok);
        if (ok && std::isfinite(factor) && factor >= MIN_VALID_FACTOR && factor <= 1.)
        {
            return factor;
        }
        return std::nullopt;
    }
    return std::nullopt;
}
