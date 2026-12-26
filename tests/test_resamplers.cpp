#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "pmlib.hpp"

#include <array>

using Catch::Matchers::WithinAbs;

TEST_CASE("Interpolator and Decimator achieve DC unity gain and clean reset", "[resampler]") {
    constexpr int kFactor = 4;
    constexpr std::size_t kChannels = 2;
    constexpr int kTaps = 16;

    pmlib::Interpolator interpolator{kFactor, kChannels, kTaps};
    pmlib::Decimator decimator{kFactor, kChannels, kTaps};

    const std::array<double, kChannels> dcInput{1.0, -0.5};

    std::array<double, kChannels> upFrame{0.0, 0.0};
    std::array<double, kChannels> downFrame{0.0, 0.0};

    // Run long enough for both 16-tap polyphase FIR filters to settle
    for (int n = 0; n < 64; ++n) {
        interpolator.push(dcInput);

        for (int phase = 0; phase < kFactor; ++phase) {
            interpolator.pull(phase, upFrame);
            decimator.push(phase, upFrame);
        }

        decimator.pull(downFrame);
    }

    REQUIRE_THAT(downFrame[0], WithinAbs(1.0, 1e-4));
    REQUIRE_THAT(downFrame[1], WithinAbs(-0.5, 1e-4));

    // Reset must clear internal delay lines completely
    interpolator.reset();
    decimator.reset();

    const std::array<double, kChannels> zeroInput{0.0, 0.0};

    interpolator.push(zeroInput);

    for (int phase = 0; phase < kFactor; ++phase) {
        interpolator.pull(phase, upFrame);
        decimator.push(phase, upFrame);
    }

    decimator.pull(downFrame);

    REQUIRE_THAT(downFrame[0], WithinAbs(0.0, 1e-15));
    REQUIRE_THAT(downFrame[1], WithinAbs(0.0, 1e-15));
}
