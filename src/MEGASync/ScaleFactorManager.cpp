#include "ScaleFactorManager.h"

#include "Platform.h"

#include <QDebug>
#include <QGuiApplication>
#include <QScreen>
#include <QtGui/private/qhighdpiscaling_p.h>
#include <QtGui/qpa/qplatformscreen.h>

#include <algorithm>
#include <cmath>

namespace
{
// Scale factor Qt computes from the platform DPI (what Qt uses when nothing overrides it).
// On Wayland the platform reports the base DPI and handles the compositor scale itself,
// so this is 1.0 there.
double getNativeScaleFactor(const QPlatformScreen* platformScreen)
{
    const auto baseDpi = platformScreen->logicalBaseDpi().second;
    if (baseDpi <= 0.)
    {
        return 1.;
    }
    return QHighDpiScaling::roundScaleFactor(platformScreen->logicalDpi().second / baseDpi);
}

// Scale factor for content of contentLength to fit, with its decorations of
// platformFrameLength, in platformAvailableLength (one dimension). Returns nativeFactor when it
// fits or when the values are invalid.
double computeFittingFactor(double nativeFactor,
                            int platformAvailableLength,
                            int contentLength,
                            double platformFrameLength)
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
    factor = std::max(factor, ScaleFactorManager::MIN_SCALE_FACTOR);
    return std::min(factor, nativeFactor);
}
}

ScaleFactorManager::ScaleFactorManager(QObject* parent):
    QObject(parent)
{}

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
}

double ScaleFactorManager::computeScaleFactor(double nativeFactor,
                                              const QSize& platformAvailableSize,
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
                             std::round(frameSize.height() * nativeFactor) + 1.);
    const auto widthFactor = computeFittingFactor(nativeFactor,
                                                  platformAvailableSize.width(),
                                                  contentSize.width(),
                                                  std::round(frameSize.width() * nativeFactor));
    return std::min(heightFactor, widthFactor);
}

QSize ScaleFactorManager::computeAvailableSize(const QRect& platformAvailableGeometry,
                                               const QRect& platformGeometry,
                                               bool isWayland,
                                               double nativeFactor)
{
    auto size = platformAvailableGeometry.size();
    if (isWayland && platformAvailableGeometry == platformGeometry)
    {
        size -= QSize(static_cast<int>(std::lround(UNKNOWN_WORK_AREA_PANEL_WIDTH * nativeFactor)),
                      static_cast<int>(std::lround(UNKNOWN_WORK_AREA_PANEL_HEIGHT * nativeFactor)));
    }
    return size;
}

void ScaleFactorManager::watchScreen(QScreen* screen)
{
    if (!screen)
    {
        return;
    }

    // Changes of the platform DPI (logicalDotsPerInchChanged) or of the available area
    // (resolution, panels...) may change the needed factor.
    connect(screen,
            &QScreen::availableGeometryChanged,
            this,
            [this, screen]()
            {
                adjustScreen(screen);
            });
    connect(screen,
            &QScreen::logicalDotsPerInchChanged,
            this,
            [this, screen]()
            {
                adjustScreen(screen);
            });

    adjustScreen(screen);
}

void ScaleFactorManager::adjustScreen(QScreen* screen)
{
    const auto* platformScreen = screen->handle();
    if (!platformScreen)
    {
        return;
    }

    // Platform values are not affected by the factor set by Qt (and by this class),
    // so the computation is stable when the screen is re-evaluated after an adjustment.
    const auto nativeFactor = getNativeScaleFactor(platformScreen);
    const auto platformAvailableSize = computeAvailableSize(platformScreen->availableGeometry(),
                                                            platformScreen->geometry(),
                                                            Platform::getInstance()->isWayland(),
                                                            nativeFactor);
    const auto targetFactor = computeScaleFactor(nativeFactor, platformAvailableSize);

    const auto name = screen->name();
    const bool reduced = !qFuzzyCompare(targetFactor, nativeFactor);
    if (!reduced && !mOverriddenScreens.contains(name))
    {
        // Nominal case: let Qt handle it
        return;
    }

    const auto currentFactor = QHighDpiScaling::factor(screen);
    if (qFuzzyCompare(targetFactor, currentFactor))
    {
        return;
    }

    if (reduced)
    {
        mOverriddenScreens.insert(name);
        qInfo() << "Screen" << name << "- available size:" << platformAvailableSize
                << "platform pixels, native scale factor:" << nativeFactor
                << "- reducing scale factor to" << targetFactor << "so that dialogs fit";
    }
    else
    {
        // The dialog fits again (resolution or DPI change): restore the native factor
        mOverriddenScreens.remove(name);
        qInfo() << "Screen" << name << "- restoring native scale factor" << nativeFactor;
    }

    QHighDpiScaling::setScreenFactor(screen, targetFactor);
}

QString ScaleFactorManager::getUserScalingOverride()
{
    static const char* const userVariables[] = {"QT_SCALE_FACTOR",
                                                "QT_SCREEN_SCALE_FACTORS",
                                                "QT_USE_PHYSICAL_DPI"};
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
