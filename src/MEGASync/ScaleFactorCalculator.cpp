#include "ScaleFactorCalculator.h"

#include <QLatin1String>
#include <QStringList>

#include <algorithm>
#include <cmath>

namespace
{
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
    auto factor = std::floor(fittingFactor / ScaleFactorCalculator::SCALE_FACTOR_STEP + 1e-9) *
                  ScaleFactorCalculator::SCALE_FACTOR_STEP;
    factor = std::max(factor, minFactor);
    return std::min(factor, nativeFactor);
}
}

double ScaleFactorCalculator::computeMinScaleFactor(double platformDevicePixelRatio)
{
    if (platformDevicePixelRatio <= 0.)
    {
        platformDevicePixelRatio = 1.;
    }
    return std::max(MIN_SCALE_FACTOR, MIN_DEVICE_PIXEL_RATIO / platformDevicePixelRatio);
}

double ScaleFactorCalculator::computeScaleFactor(double nativeFactor,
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

QSize ScaleFactorCalculator::computeAvailableSize(const QRect& platformAvailableGeometry,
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

QString ScaleFactorCalculator::userScalingOverride()
{
    // Qt scaling only, without any adjustment (e.g. to compare with it, or if it causes issues)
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
