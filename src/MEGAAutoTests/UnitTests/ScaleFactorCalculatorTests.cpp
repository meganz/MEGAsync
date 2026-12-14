#include "ScaleFactorCalculator.h"
#include <catch.hpp>

#include <QByteArray>
#include <QRect>
#include <QSize>
#include <QString>

#include <algorithm>
#include <cmath>

namespace
{
constexpr auto contentHeight = ScaleFactorCalculator::MAX_DIALOG_CONTENT_HEIGHT;
constexpr auto contentWidth = ScaleFactorCalculator::MAX_DIALOG_CONTENT_WIDTH;
// Windows 11 frame, set explicitly so that the expectations don't depend on the platform
const QSize frame(2, 31);
// Linux frame (KDE, GNOME), for the Wayland cases
const QSize waylandFrame(8, 36);
// Minimum factor when the platform applies no scale on top of Qt's (Windows, X11)
const double noPlatformScaleMin = ScaleFactorCalculator::computeMinScaleFactor(1.);
// Minimum factor with a compositor scale of 2 (Wayland at 200%)
const double compositorScale2Min = ScaleFactorCalculator::computeMinScaleFactor(2.);
// Width large enough not to constrain the factor
constexpr auto wide = 100000;

// Windows 11 work area, in physical pixels: the taskbar (bottom) is 48px at 100% and is scaled
QSize workArea(int screenWidth, int screenHeight, double scale)
{
    return QSize(screenWidth, screenHeight - static_cast<int>(std::lround(48 * scale)));
}

// The arithmetic is checked with the lowest minimum, the minimum itself in dedicated sections
double compute(double nativeFactor,
               const QSize& platformAvailableSize,
               double minFactor = ScaleFactorCalculator::MIN_SCALE_FACTOR)
{
    return ScaleFactorCalculator::computeScaleFactor(nativeFactor,
                                                     platformAvailableSize,
                                                     minFactor,
                                                     QSize(contentWidth, contentHeight),
                                                     frame);
}

double computeForHeight(double nativeFactor,
                        int platformAvailableHeight,
                        double minFactor = ScaleFactorCalculator::MIN_SCALE_FACTOR)
{
    return compute(nativeFactor, QSize(wide, platformAvailableHeight), minFactor);
}

double computeWayland(const QSize& platformAvailableSize, double minFactor)
{
    return ScaleFactorCalculator::computeScaleFactor(1.,
                                                     platformAvailableSize,
                                                     minFactor,
                                                     QSize(contentWidth, contentHeight),
                                                     waylandFrame);
}
}

TEST_CASE("ScaleFactorCalculator::computeMinScaleFactor()")
{
    constexpr auto minDpr = ScaleFactorCalculator::MIN_DEVICE_PIXEL_RATIO;
    constexpr auto minFactor = ScaleFactorCalculator::MIN_SCALE_FACTOR;

    SECTION("The device pixel ratio is not reduced below the minimum, nor the factor")
    {
        for (const double platformScale: {1., 1.5, 2., 3.})
        {
            const auto factor = ScaleFactorCalculator::computeMinScaleFactor(platformScale);
            CHECK(factor == Catch::Approx(std::max(minFactor, minDpr / platformScale)));
            CHECK(factor * platformScale >= minDpr - 1e-9);
            CHECK(factor >= minFactor - 1e-9);
        }
    }

    SECTION("Platform scale below 1: the factor is raised to keep the minimum device pixel ratio")
    {
        // Independent from the values of the constants: the device pixel ratio limit is used
        // whenever it is above the factor limit
        for (const double platformScale: {0.25, 0.5, 0.75})
        {
            const auto factor = ScaleFactorCalculator::computeMinScaleFactor(platformScale);
            CHECK(factor * platformScale ==
                  Catch::Approx(std::max(minDpr, minFactor * platformScale)));
        }
        CHECK(ScaleFactorCalculator::computeMinScaleFactor(0.25) == Catch::Approx(minDpr / 0.25));
    }

    SECTION("Invalid values: no platform scale")
    {
        const auto noPlatformScale = ScaleFactorCalculator::computeMinScaleFactor(1.);
        CHECK(ScaleFactorCalculator::computeMinScaleFactor(0.) == Catch::Approx(noPlatformScale));
        CHECK(ScaleFactorCalculator::computeMinScaleFactor(-1.) == Catch::Approx(noPlatformScale));
    }
}

TEST_CASE("ScaleFactorCalculator::computeScaleFactor()")
{
    SECTION("Dialogs fit: native factor is kept")
    {
        CHECK(compute(1., workArea(1920, 1080, 1.)) == Catch::Approx(1.));
        CHECK(compute(1.25, workArea(1920, 1080, 1.25)) == Catch::Approx(1.25));
        CHECK(compute(1.5, workArea(2560, 1440, 1.5)) == Catch::Approx(1.5));
        CHECK(compute(2.5, workArea(3840, 2160, 2.5)) == Catch::Approx(2.5));
        CHECK(compute(1., workArea(1600, 900, 1.)) == Catch::Approx(1.));
        CHECK(compute(1., workArea(1080, 1920, 1.)) == Catch::Approx(1.));
    }

    SECTION("Height does not fit: factor is reduced")
    {
        CHECK(compute(1.5, workArea(1920, 1080, 1.5)) == Catch::Approx(1.25));
        CHECK(compute(1.75, workArea(1920, 1080, 1.75)) == Catch::Approx(1.23));
        CHECK(compute(2., workArea(1920, 1080, 2.)) == Catch::Approx(1.20));
        CHECK(compute(1., workArea(1366, 768, 1.)) == Catch::Approx(0.89));
        CHECK(compute(1.25, workArea(1600, 900, 1.25)) == Catch::Approx(1.04));
        CHECK(compute(1.75, workArea(2560, 1440, 1.75)) == Catch::Approx(1.70));
        CHECK(compute(2., workArea(2560, 1440, 2.)) == Catch::Approx(1.67));
        CHECK(compute(3., workArea(3840, 2160, 3.)) == Catch::Approx(2.51));
    }

    SECTION("Width does not fit: factor is reduced")
    {
        // Portrait 1080x1920 at 125%: (1080 - round(2 * 1.25)) / 1024 = 1.052
        CHECK(compute(1.25, workArea(1080, 1920, 1.25)) == Catch::Approx(1.05));
        // Portrait 1200x1920 at 150%: (1200 - round(2 * 1.5)) / 1024 = 1.168
        CHECK(compute(1.5, workArea(1200, 1920, 1.5)) == Catch::Approx(1.16));
        // 1024 content + 2 frame
        CHECK(compute(1., QSize(1026, 2000)) == Catch::Approx(1.));
        CHECK(compute(1., QSize(1025, 2000)) < 1.);
    }

    SECTION("Both dimensions do not fit: the most constrained one wins")
    {
        // 1024x768 at 100%: width (1022 / 1024 = 0.998), height (688 / 765 = 0.899)
        CHECK(compute(1., workArea(1024, 768, 1.)) == Catch::Approx(0.89));
        // 1280x1024 at 150%: width (1277 / 1024 = 1.247), height (904 / 765 = 1.181)
        CHECK(compute(1.5, workArea(1280, 1024, 1.5)) == Catch::Approx(1.18));
    }

    SECTION("Reduced to exactly 1")
    {
        // 1600x900 at 125% with an 805px work area: (805 - 40) / 765 = 1
        CHECK(computeForHeight(1.25, 805, noPlatformScaleMin) == Catch::Approx(1.));
        CHECK(computeForHeight(1.25, 812, noPlatformScaleMin) == Catch::Approx(1.));
    }

    SECTION("Exact fit: native factor is kept")
    {
        // 765 content + 31 frame + 1 bottom border
        CHECK(computeForHeight(1., 797) == Catch::Approx(1.));
        CHECK(computeForHeight(1., 796) < 1.);
        // 765 * 2 content + 62 frame + 1 bottom border
        CHECK(computeForHeight(2., 1593) == Catch::Approx(2.));
    }

    SECTION("Reduced factor lands on a step and makes the window fit")
    {
        const double nativeFactor = 3.;
        const double frameHeight = std::round(frame.height() * nativeFactor) + 1.;
        const double frameWidth = std::round(frame.width() * nativeFactor);
        for (int height = 500; height < 3000; height += 7)
        {
            const int width = height * 4 / 3;
            const double factor = compute(nativeFactor, QSize(width, height));
            const double steps = factor / ScaleFactorCalculator::SCALE_FACTOR_STEP;
            CHECK(steps == Catch::Approx(std::round(steps)));
            CHECK(factor <= nativeFactor);
            if (factor > ScaleFactorCalculator::MIN_SCALE_FACTOR + 1e-9)
            {
                // The frame stays at the native scale, only the content is scaled
                CHECK(height - frameHeight >= contentHeight * factor - 1e-6);
                CHECK(width - frameWidth >= contentWidth * factor - 1e-6);
            }
        }
    }

    SECTION("Reduced factor is never lower than the minimum")
    {
        CHECK(computeForHeight(1., 200) == Catch::Approx(ScaleFactorCalculator::MIN_SCALE_FACTOR));
        CHECK(compute(1., QSize(300, 2000)) ==
              Catch::Approx(ScaleFactorCalculator::MIN_SCALE_FACTOR));
        CHECK(computeForHeight(1.5, 200, 0.8) == Catch::Approx(0.8));
    }

    SECTION("Minimum factor of 1: the factor is not reduced below 1")
    {
        // 1366x768 at 100%: would be 0.89
        CHECK(compute(1., workArea(1366, 768, 1.), 1.) == Catch::Approx(1.));
        // 1366x768 at 125%: (708 - 40) / 765 = 0.873
        CHECK(compute(1.25, workArea(1366, 768, 1.25), 1.) == Catch::Approx(1.));
        // Reductions above 1 are not affected
        CHECK(compute(1.5, workArea(1920, 1080, 1.5), 1.) == Catch::Approx(1.25));
        CHECK(compute(1.25, workArea(1600, 900, 1.25), 1.) == Catch::Approx(1.04));
    }

    SECTION("No platform scale (Windows, X11): reduced, not below the minimum factor")
    {
        CHECK(compute(1., workArea(1366, 768, 1.), noPlatformScaleMin) ==
              Catch::Approx(std::max(0.89, noPlatformScaleMin)));
        CHECK(compute(1.25, workArea(1366, 768, 1.25), noPlatformScaleMin) ==
              Catch::Approx(std::max(0.87, noPlatformScaleMin)));
    }

    SECTION("Invalid values: native factor is kept")
    {
        CHECK(compute(1.5, QSize(0, 0)) == Catch::Approx(1.5));
        CHECK(compute(1.5, QSize(-10, -10)) == Catch::Approx(1.5));
        CHECK(ScaleFactorCalculator::computeScaleFactor(1.5,
                                                        QSize(1000, 1000),
                                                        ScaleFactorCalculator::MIN_SCALE_FACTOR,
                                                        QSize(0, 0)) == Catch::Approx(1.5));
    }
}

TEST_CASE("ScaleFactorCalculator::computeAvailableSize()")
{
    constexpr auto panelHeight = ScaleFactorCalculator::UNKNOWN_WORK_AREA_PANEL_HEIGHT;
    constexpr auto panelWidth = ScaleFactorCalculator::UNKNOWN_WORK_AREA_PANEL_WIDTH;
    const QRect screen(0, 0, 1280, 720);

    SECTION("Work area reported by the platform (Windows, X11): used as is")
    {
        const QRect workArea(0, 0, 1280, 676);
        CHECK(ScaleFactorCalculator::computeAvailableSize(workArea, screen, false, 1.) ==
              QSize(1280, 676));
        CHECK(ScaleFactorCalculator::computeAvailableSize(workArea, screen, true, 1.) ==
              QSize(1280, 676));
    }

    SECTION("Work area unknown on Wayland: room is reserved for horizontal and side panels")
    {
        CHECK(ScaleFactorCalculator::computeAvailableSize(screen, screen, true, 1.) ==
              QSize(1280 - panelWidth, 720 - panelHeight));
        CHECK(ScaleFactorCalculator::computeAvailableSize(screen, screen, true, 2.) ==
              QSize(1280 - 2 * panelWidth, 720 - 2 * panelHeight));
    }

    SECTION("Whole screen available outside Wayland (auto-hidden taskbar): used as is")
    {
        CHECK(ScaleFactorCalculator::computeAvailableSize(screen, screen, false, 1.) ==
              QSize(1280, 720));
    }

    SECTION("KDE Wayland at 200%, 1280x720 logical with a 44px panel: dialogs fit in the work area")
    {
        const auto available =
            ScaleFactorCalculator::computeAvailableSize(screen, screen, true, 1.);
        const auto factor = computeWayland(available, compositorScale2Min);
        CHECK(factor < 1.);
        CHECK(contentHeight * factor + waylandFrame.height() + 1 <= 720 - 44);
        CHECK(contentWidth * factor + waylandFrame.width() <= 1280);
    }

    SECTION("KDE Wayland at 100%, 1280x720 with a 44px panel: reduced down to the minimum")
    {
        const auto available =
            ScaleFactorCalculator::computeAvailableSize(screen, screen, true, 1.);
        // Height: (720 - 48 - 37) / 765 = 0.83
        CHECK(computeWayland(available, noPlatformScaleMin) ==
              Catch::Approx(std::max(0.83, noPlatformScaleMin)));
    }

    SECTION("Ubuntu Wayland, 1152x864 logical with a 32px top bar and a 72px dock: dialogs fit")
    {
        const QRect ubuntuScreen(0, 0, 1152, 864);
        const auto available =
            ScaleFactorCalculator::computeAvailableSize(ubuntuScreen, ubuntuScreen, true, 1.);
        const auto factor = computeWayland(available, compositorScale2Min);
        // Both fit, with the reserve for panels: width (1152 - 72 - 8) / 1024 = 1.046, height
        // (864 - 48 - 37) / 765 = 1.018
        CHECK(factor == Catch::Approx(1.));
        CHECK(contentWidth * factor + waylandFrame.width() <= 1152 - 72);
        CHECK(contentHeight * factor + waylandFrame.height() + 1 <= 864 - 32);
    }

    SECTION("Wayland at 200%, narrow screen with a side dock: width is reduced")
    {
        const QRect narrowScreen(0, 0, 1080, 1920);
        const auto available =
            ScaleFactorCalculator::computeAvailableSize(narrowScreen, narrowScreen, true, 1.);
        // (1080 - 72 - 8) / 1024 = 0.976
        const auto factor = computeWayland(available, compositorScale2Min);
        CHECK(factor == Catch::Approx(0.97));
        CHECK(contentWidth * factor + waylandFrame.width() <= 1080 - 72);
    }
}

namespace
{
// Restores an environment variable when destroyed
class ScopedEnvironmentVariable
{
public:
    explicit ScopedEnvironmentVariable(const char* name):
        mName(name),
        mWasSet(qEnvironmentVariableIsSet(name)),
        mValue(qgetenv(name))
    {}

    ~ScopedEnvironmentVariable()
    {
        if (mWasSet)
        {
            qputenv(mName, mValue);
        }
        else
        {
            qunsetenv(mName);
        }
    }

    ScopedEnvironmentVariable(const ScopedEnvironmentVariable&) = delete;
    ScopedEnvironmentVariable& operator=(const ScopedEnvironmentVariable&) = delete;

private:
    const char* mName;
    bool mWasSet;
    QByteArray mValue;
};

// Returns the override reported with variable set to value (not set when null)
QString overrideWith(const char* variable, const char* value)
{
    const ScopedEnvironmentVariable saved(variable);
    if (value)
    {
        qputenv(variable, value);
    }
    else
    {
        qunsetenv(variable);
    }
    return ScaleFactorCalculator::userScalingOverride();
}
}

TEST_CASE("ScaleFactorCalculator::userScalingOverride()")
{
    constexpr const char* variables[] = {ScaleFactorCalculator::USE_QT_SCALING_ENV_VAR,
                                         "QT_SCALE_FACTOR",
                                         "QT_SCREEN_SCALE_FACTORS",
                                         "QT_USE_PHYSICAL_DPI",
                                         "QT_FONT_DPI",
                                         "QT_ENABLE_HIGHDPI_SCALING"};
    // None of them set while the sections run
    const ScopedEnvironmentVariable saved0(variables[0]);
    const ScopedEnvironmentVariable saved1(variables[1]);
    const ScopedEnvironmentVariable saved2(variables[2]);
    const ScopedEnvironmentVariable saved3(variables[3]);
    const ScopedEnvironmentVariable saved4(variables[4]);
    const ScopedEnvironmentVariable saved5(variables[5]);
    for (const auto* variable: variables)
    {
        qunsetenv(variable);
    }
    REQUIRE(ScaleFactorCalculator::userScalingOverride().isEmpty());

    SECTION("MEGA_USE_QT_SCALING: any value other than 0")
    {
        const auto* variable = ScaleFactorCalculator::USE_QT_SCALING_ENV_VAR;
        CHECK(overrideWith(variable, "1") == QString::fromLatin1(variable));
        CHECK(overrideWith(variable, "true") == QString::fromLatin1(variable));
        CHECK(overrideWith(variable, "0").isEmpty());
        CHECK(overrideWith(variable, "").isEmpty());
    }

    SECTION("QT_SCALE_FACTOR: a number other than 1, as Qt")
    {
        CHECK(overrideWith("QT_SCALE_FACTOR", "1.5") == QStringLiteral("QT_SCALE_FACTOR"));
        CHECK(overrideWith("QT_SCALE_FACTOR", "0.5") == QStringLiteral("QT_SCALE_FACTOR"));
        // Applied by Qt, not ignored
        CHECK(overrideWith("QT_SCALE_FACTOR", "0") == QStringLiteral("QT_SCALE_FACTOR"));
        CHECK(overrideWith("QT_SCALE_FACTOR", "1").isEmpty());
        CHECK(overrideWith("QT_SCALE_FACTOR", "1.0").isEmpty());
        CHECK(overrideWith("QT_SCALE_FACTOR", "abc").isEmpty());
        CHECK(overrideWith("QT_SCALE_FACTOR", "").isEmpty());
    }

    SECTION("QT_SCREEN_SCALE_FACTORS: at least one positive factor, as Qt")
    {
        CHECK(overrideWith("QT_SCREEN_SCALE_FACTORS", "1.5;1") ==
              QStringLiteral("QT_SCREEN_SCALE_FACTORS"));
        CHECK(overrideWith("QT_SCREEN_SCALE_FACTORS", "eDP-1=2") ==
              QStringLiteral("QT_SCREEN_SCALE_FACTORS"));
        CHECK(overrideWith("QT_SCREEN_SCALE_FACTORS", "abc;eDP-1=2") ==
              QStringLiteral("QT_SCREEN_SCALE_FACTORS"));
        CHECK(overrideWith("QT_SCREEN_SCALE_FACTORS", "").isEmpty());
        // Ignored by Qt: not a number, or not a positive factor
        CHECK(overrideWith("QT_SCREEN_SCALE_FACTORS", "abc").isEmpty());
        CHECK(overrideWith("QT_SCREEN_SCALE_FACTORS", "eDP-1=abc;0").isEmpty());
        CHECK(overrideWith("QT_SCREEN_SCALE_FACTORS", "eDP-1=-1").isEmpty());
        CHECK(overrideWith("QT_SCREEN_SCALE_FACTORS", ";").isEmpty());
    }

    SECTION("QT_USE_PHYSICAL_DPI and QT_FONT_DPI: a positive integer, as Qt")
    {
        for (const auto* variable: {"QT_USE_PHYSICAL_DPI", "QT_FONT_DPI"})
        {
            INFO(variable);
            CHECK(overrideWith(variable, "1") == QString::fromLatin1(variable));
            CHECK(overrideWith(variable, "120") == QString::fromLatin1(variable));
            CHECK(overrideWith(variable, "0").isEmpty());
            CHECK(overrideWith(variable, "-1").isEmpty());
            CHECK(overrideWith(variable, "abc").isEmpty());
            CHECK(overrideWith(variable, "").isEmpty());
        }
    }

    SECTION("QT_ENABLE_HIGHDPI_SCALING: 0 disables Qt scaling")
    {
        CHECK(overrideWith("QT_ENABLE_HIGHDPI_SCALING", "0") ==
              QStringLiteral("QT_ENABLE_HIGHDPI_SCALING"));
        CHECK(overrideWith("QT_ENABLE_HIGHDPI_SCALING", "1").isEmpty());
        CHECK(overrideWith("QT_ENABLE_HIGHDPI_SCALING", "abc").isEmpty());
    }
}
