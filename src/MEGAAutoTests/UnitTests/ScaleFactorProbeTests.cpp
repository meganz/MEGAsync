#include "ScaleFactorCalculator.h"
#include "ScaleFactorProbe.h"
#include <catch.hpp>

namespace
{
constexpr bool x11 = false;
constexpr bool wayland = true;

// Screen of platformSize (platform pixels) whose work area is not reported
ScaleFactorProbe::Screen screen(const QSize& platformSize, double nativeFactor, double dpr)
{
    const QRect geometry(QPoint(0, 0), (QSizeF(platformSize) / nativeFactor).toSize());
    return {geometry, geometry, dpr};
}

ScaleFactorProbe::Screen x11Screen(int width, int height, double factor)
{
    return screen(QSize(width, height), factor, factor);
}

ScaleFactorProbe::Screen waylandScreen(int logicalWidth, int logicalHeight, double scale)
{
    return screen(QSize(logicalWidth, logicalHeight), 1., scale);
}
}

TEST_CASE("ScaleFactorProbe::computeGlobalFactor()")
{
    SECTION("No screen: no adjustment")
    {
        CHECK(ScaleFactorProbe::computeGlobalFactor({}, x11) == Catch::Approx(1.));
    }

    SECTION("Dialogs fit: no adjustment")
    {
        CHECK(ScaleFactorProbe::computeGlobalFactor({x11Screen(1920, 1080, 1.)}, x11) ==
              Catch::Approx(1.));
        CHECK(ScaleFactorProbe::computeGlobalFactor({x11Screen(3840, 2160, 2.)}, x11) ==
              Catch::Approx(1.));
        CHECK(ScaleFactorProbe::computeGlobalFactor({waylandScreen(1920, 1080, 1.)}, wayland) ==
              Catch::Approx(1.));
        CHECK(ScaleFactorProbe::computeGlobalFactor({waylandScreen(1920, 1080, 2.)}, wayland) ==
              Catch::Approx(1.));
    }

    SECTION("X11: the factor is relative to the native one")
    {
        // 1366x768 at 100%: 0.89 needed (see ScaleFactorCalculator::MIN_DEVICE_PIXEL_RATIO)
        CHECK(ScaleFactorProbe::computeGlobalFactor({x11Screen(1366, 768, 1.)}, x11) ==
              Catch::Approx(0.89));
        // 1920x1080 at 150%: 1.24 needed
        CHECK(ScaleFactorProbe::computeGlobalFactor({x11Screen(1920, 1080, 1.5)}, x11) ==
              Catch::Approx(1.24 / 1.5));
    }

    SECTION("Wayland: the native factor is 1, the compositor scales")
    {
        // Same logical size as 1366x768 at 100%, whatever the compositor scale is
        CHECK(ScaleFactorProbe::computeGlobalFactor({waylandScreen(1366, 768, 1.)}, wayland) ==
              Catch::Approx(0.89));
        CHECK(ScaleFactorProbe::computeGlobalFactor({waylandScreen(1366, 768, 2.)}, wayland) ==
              Catch::Approx(0.89));
    }

    SECTION("The reported work area is used")
    {
        auto withPanel = x11Screen(1366, 768, 1.);
        withPanel.availableGeometry.setHeight(768 - 28);
        const auto expected =
            ScaleFactorCalculator::computeScaleFactor(1.,
                                                      QSize(1366, 768 - 28),
                                                      ScaleFactorCalculator::MIN_SCALE_FACTOR);
        CHECK(ScaleFactorProbe::computeGlobalFactor({withPanel}, x11) == Catch::Approx(expected));
        CHECK(expected > 0.89);
    }

    SECTION("Several screens: the one that needs the least reduction")
    {
        // A small screen does not shrink the UI on one where the dialogs fit
        CHECK(ScaleFactorProbe::computeGlobalFactor(
                  {waylandScreen(640, 360, 2.), waylandScreen(3072, 1728, 2.)},
                  wayland) == Catch::Approx(1.));
        CHECK(ScaleFactorProbe::computeGlobalFactor(
                  {waylandScreen(1366, 768, 1.), waylandScreen(2560, 1440, 1.)},
                  wayland) == Catch::Approx(1.));
        // They fit on none of them
        CHECK(ScaleFactorProbe::computeGlobalFactor(
                  {waylandScreen(640, 400, 1.), waylandScreen(1366, 768, 1.)},
                  wayland) == Catch::Approx(0.89));
        CHECK(ScaleFactorProbe::computeGlobalFactor(
                  {x11Screen(1366, 768, 1.), x11Screen(640, 400, 1.)},
                  x11) == Catch::Approx(0.89));
    }

    SECTION("Several screens: only one reports its work area")
    {
        auto withPanel = x11Screen(1366, 768, 1.);
        withPanel.availableGeometry.setHeight(768 - 28);
        // More room than on the same screen with room kept for panels (0.89)
        const auto factor =
            ScaleFactorProbe::computeGlobalFactor({x11Screen(1366, 768, 1.), withPanel}, x11);
        CHECK(factor > 0.89);
        CHECK(factor == Catch::Approx(ScaleFactorProbe::computeGlobalFactor({withPanel}, x11)));
    }

    SECTION("Never below the minimum factor")
    {
        CHECK(ScaleFactorProbe::computeGlobalFactor({x11Screen(640, 400, 1.)}, x11) ==
              Catch::Approx(ScaleFactorCalculator::MIN_SCALE_FACTOR));
        // The minimum is the one of the Qt factor: relative to a native factor of 2
        CHECK(ScaleFactorProbe::computeGlobalFactor({x11Screen(640, 400, 2.)}, x11) ==
              Catch::Approx(ScaleFactorCalculator::MIN_SCALE_FACTOR / 2.));
    }

    SECTION("Invalid device pixel ratio: screen ignored")
    {
        auto invalid = x11Screen(640, 480, 1.);
        invalid.devicePixelRatio = 0.;
        CHECK(ScaleFactorProbe::computeGlobalFactor({invalid}, x11) == Catch::Approx(1.));
    }
}

TEST_CASE("ScaleFactorProbe::parseOutput()")
{
    SECTION("Factor")
    {
        CHECK(ScaleFactorProbe::parseOutput("MEGA_SCALE_FACTOR=0.890000\n") == Catch::Approx(0.89));
        CHECK(ScaleFactorProbe::parseOutput("MEGA_SCALE_FACTOR=1.000000\n") == Catch::Approx(1.));
    }

    SECTION("Other lines are ignored")
    {
        CHECK(ScaleFactorProbe::parseOutput("some plugin output\nMEGA_SCALE_FACTOR=0.75\nmore\n") ==
              Catch::Approx(0.75));
    }

    SECTION("Invalid output")
    {
        CHECK_FALSE(ScaleFactorProbe::parseOutput(""));
        CHECK_FALSE(ScaleFactorProbe::parseOutput("0.89\n"));
        CHECK_FALSE(ScaleFactorProbe::parseOutput("MEGA_SCALE_FACTOR=\n"));
        CHECK_FALSE(ScaleFactorProbe::parseOutput("MEGA_SCALE_FACTOR=abc\n"));
        CHECK_FALSE(ScaleFactorProbe::parseOutput("MEGA_SCALE_FACTOR=nan\n"));
        CHECK_FALSE(ScaleFactorProbe::parseOutput("MEGA_SCALE_FACTOR=0\n"));
        CHECK_FALSE(ScaleFactorProbe::parseOutput("MEGA_SCALE_FACTOR=-0.5\n"));
        CHECK_FALSE(ScaleFactorProbe::parseOutput("MEGA_SCALE_FACTOR=1.5\n"));
    }
}

TEST_CASE("ScaleFactorProbe environment")
{
    constexpr const char* scaleFactor = "QT_SCALE_FACTOR";
    const bool wasSet = qEnvironmentVariableIsSet(scaleFactor);
    const QByteArray previous = qgetenv(scaleFactor);

    SECTION("apply(): nothing run nor set when the user configured Qt scaling")
    {
        qputenv(scaleFactor, "1.5");
        CHECK(ScaleFactorProbe::apply(0, nullptr).contains(QLatin1String(scaleFactor)));
        CHECK(qgetenv(scaleFactor) == "1.5");
        // Not considered set by apply()
        ScaleFactorProbe::restoreEnvironment();
        CHECK(qgetenv(scaleFactor) == "1.5");
    }

    SECTION("restoreEnvironment(): the variable of the user is kept")
    {
        qputenv(scaleFactor, "0.8");
        ScaleFactorProbe::restoreEnvironment();
        CHECK(qgetenv(scaleFactor) == "0.8");
    }

    if (wasSet)
    {
        qputenv(scaleFactor, previous);
    }
    else
    {
        qunsetenv(scaleFactor);
    }
}
