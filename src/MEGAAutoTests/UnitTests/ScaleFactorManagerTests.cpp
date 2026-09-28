#include "ScaleFactorManager.h"
#include <catch.hpp>

#include <cmath>

namespace
{
constexpr auto contentHeight = ScaleFactorManager::MAX_DIALOG_CONTENT_HEIGHT;
constexpr auto contentWidth = ScaleFactorManager::MAX_DIALOG_CONTENT_WIDTH;
// Windows 11 frame, set explicitly so that the expectations don't depend on the platform
const QSize frame(2, 31);
// Width large enough not to constrain the factor
constexpr auto wide = 100000;

// Windows 11 work area, in physical pixels: the taskbar (bottom) is 48px at 100% and is scaled
QSize workArea(int screenWidth, int screenHeight, double scale)
{
    return QSize(screenWidth, screenHeight - static_cast<int>(std::lround(48 * scale)));
}

double compute(double nativeFactor, const QSize& platformAvailableSize)
{
    return ScaleFactorManager::computeScaleFactor(nativeFactor,
                                                  platformAvailableSize,
                                                  QSize(contentWidth, contentHeight),
                                                  frame);
}

double computeForHeight(double nativeFactor, int platformAvailableHeight)
{
    return compute(nativeFactor, QSize(wide, platformAvailableHeight));
}
}

TEST_CASE("ScaleFactorManager::computeScaleFactor()")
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
        // Portrait 1080x1920 at 125%: (1080 - 2) / 1024 = 1.052
        CHECK(compute(1.25, workArea(1080, 1920, 1.25)) == Catch::Approx(1.05));
        // Portrait 1200x1920 at 150%: (1200 - 3) / 1024 = 1.168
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
            const double steps = factor / ScaleFactorManager::SCALE_FACTOR_STEP;
            CHECK(steps == Catch::Approx(std::round(steps)));
            CHECK(factor <= nativeFactor);
            if (factor > ScaleFactorManager::MIN_SCALE_FACTOR)
            {
                // The frame stays at the native scale, only the content is scaled
                CHECK(height - frameHeight >= contentHeight * factor - 1e-6);
                CHECK(width - frameWidth >= contentWidth * factor - 1e-6);
            }
        }
    }

    SECTION("Reduced factor is never lower than the minimum")
    {
        CHECK(computeForHeight(1., 200) == Catch::Approx(ScaleFactorManager::MIN_SCALE_FACTOR));
        CHECK(compute(1., QSize(300, 2000)) == Catch::Approx(ScaleFactorManager::MIN_SCALE_FACTOR));
    }

    SECTION("Invalid values: native factor is kept")
    {
        CHECK(compute(1.5, QSize(0, 0)) == Catch::Approx(1.5));
        CHECK(compute(1.5, QSize(-10, -10)) == Catch::Approx(1.5));
        CHECK(ScaleFactorManager::computeScaleFactor(1.5, QSize(1000, 1000), QSize(0, 0)) ==
              Catch::Approx(1.5));
    }
}

TEST_CASE("ScaleFactorManager::computeAvailableSize()")
{
    constexpr auto panelHeight = ScaleFactorManager::UNKNOWN_WORK_AREA_PANEL_HEIGHT;
    constexpr auto panelWidth = ScaleFactorManager::UNKNOWN_WORK_AREA_PANEL_WIDTH;
    const QRect screen(0, 0, 1280, 720);

    SECTION("Work area reported by the platform (Windows, X11): used as is")
    {
        const QRect workArea(0, 0, 1280, 676);
        CHECK(ScaleFactorManager::computeAvailableSize(workArea, screen, false, 1.) ==
              QSize(1280, 676));
        CHECK(ScaleFactorManager::computeAvailableSize(workArea, screen, true, 1.) ==
              QSize(1280, 676));
    }

    SECTION("Work area unknown on Wayland: room is reserved for horizontal and side panels")
    {
        CHECK(ScaleFactorManager::computeAvailableSize(screen, screen, true, 1.) ==
              QSize(1280 - panelWidth, 720 - panelHeight));
        CHECK(ScaleFactorManager::computeAvailableSize(screen, screen, true, 2.) ==
              QSize(1280 - 2 * panelWidth, 720 - 2 * panelHeight));
    }

    SECTION("Whole screen available outside Wayland (auto-hidden taskbar): used as is")
    {
        CHECK(ScaleFactorManager::computeAvailableSize(screen, screen, false, 1.) ==
              QSize(1280, 720));
    }

    SECTION("KDE Wayland, 1280x720 logical with a 44px panel: dialogs fit in the work area")
    {
        const auto available = ScaleFactorManager::computeAvailableSize(screen, screen, true, 1.);
        const auto factor = ScaleFactorManager::computeScaleFactor(1., available);
        CHECK(factor < 1.);
        CHECK(contentHeight * factor + ScaleFactorManager::WINDOW_FRAME_HEIGHT + 1 <= 720 - 44);
        CHECK(contentWidth * factor + ScaleFactorManager::WINDOW_FRAME_WIDTH <= 1280);
    }

    SECTION("Ubuntu Wayland, 1152x864 logical with a 32px top bar and a 72px dock: dialogs fit")
    {
        const QRect ubuntuScreen(0, 0, 1152, 864);
        const auto available =
            ScaleFactorManager::computeAvailableSize(ubuntuScreen, ubuntuScreen, true, 1.);
        const auto factor = ScaleFactorManager::computeScaleFactor(1., available);
        // Width is the limit: (1152 - 72 - 8) / 1024 = 1.046, height (864 - 48 - 37) / 765 = 1.018
        CHECK(factor == Catch::Approx(1.));
        CHECK(contentWidth * factor + ScaleFactorManager::WINDOW_FRAME_WIDTH <= 1152 - 72);
        CHECK(contentHeight * factor + ScaleFactorManager::WINDOW_FRAME_HEIGHT + 1 <= 864 - 32);
    }

    SECTION("Wayland, narrow screen with a side dock: width is reduced")
    {
        const QRect narrowScreen(0, 0, 1080, 1920);
        const auto available =
            ScaleFactorManager::computeAvailableSize(narrowScreen, narrowScreen, true, 1.);
        // (1080 - 72 - 8) / 1024 = 0.976
        const auto factor = ScaleFactorManager::computeScaleFactor(1., available);
        CHECK(factor == Catch::Approx(0.97));
        CHECK(contentWidth * factor + ScaleFactorManager::WINDOW_FRAME_WIDTH <= 1080 - 72);
    }
}
