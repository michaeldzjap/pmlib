#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "pmlib.hpp"

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <limits>
#include <numbers>
#include <vector>

using Catch::Matchers::WithinAbs;
using Catch::Matchers::WithinRel;

TEST_CASE("SIMD rounding and AlignedPmrAllocator alignment", "[core][simd]") {
    REQUIRE(pmlib::round_up_to_simd_width(0) == 0);
    REQUIRE(pmlib::round_up_to_simd_width(1) == 8);
    REQUIRE(pmlib::round_up_to_simd_width(7) == 8);
    REQUIRE(pmlib::round_up_to_simd_width(8) == 8);
    REQUIRE(pmlib::round_up_to_simd_width(9) == 16);

    pmlib::AlignedVector<double> vec(17, 1.0);

    const auto addr = reinterpret_cast<std::uintptr_t>(vec.data());

    REQUIRE((addr % pmlib::kSimdAlignment) == 0);
}

TEST_CASE("Specification, Spring, and SampleRate sanitization", "[core][sanitization]") {
    constexpr double kNaN = std::numeric_limits<double>::quiet_NaN();
    constexpr double kInf = std::numeric_limits<double>::infinity();

    SECTION("Zero wave speed and stiffness falls back to default gamma") {
        const auto spec = pmlib::Specification{.gamma = 0.0, .kappa = 0.0}.sanitized();

        REQUIRE_THAT(spec.gamma, WithinAbs(200.0, 1e-12));
        REQUIRE_THAT(spec.kappa, WithinAbs(0.0, 1e-12));
    }

    SECTION("Non-finite and out-of-range values clamp safely") {
        const auto spec =
            pmlib::Specification{
                .gamma = kNaN,
                .kappa = -50.0,
                .sigma0 = kInf,
                .sigma1 = -1.0,
                .mass = 0.0,
                .max_modes = 0,
            }
                .sanitized();

        REQUIRE_THAT(spec.gamma, WithinAbs(200.0, 1e-12));
        REQUIRE_THAT(spec.kappa, WithinAbs(0.0, 1e-12));
        REQUIRE_THAT(spec.sigma0, WithinAbs(1.0, 1e-12));
        REQUIRE_THAT(spec.sigma1, WithinAbs(0.0, 1e-12));
        REQUIRE_THAT(spec.mass, WithinAbs(1e-9, 1e-18));
        REQUIRE(spec.max_modes == 1);

        const auto spring = pmlib::Spring{.K = -10.0, .gamma = kNaN, .beta = kInf}.sanitized();

        REQUIRE_THAT(spring.K, WithinAbs(0.0, 1e-12));
        REQUIRE_THAT(spring.gamma, WithinAbs(1.1, 1e-12));
        REQUIRE_THAT(spring.beta, WithinAbs(0.0, 1e-12));

        const pmlib::SampleRate invalidRate{-44100.0};

        REQUIRE_THAT(invalidRate.value, WithinAbs(44100.0, 1e-12));
        REQUIRE_THAT(invalidRate.time_step, WithinAbs(1.0 / 44100.0, 1e-18));
    }
}

TEST_CASE("LinearResonator1D analytical frequencies and boundary conditions", "[resonator][1d]") {
    const pmlib::Specification1D spec{
        .gamma = 200.0,
        .kappa = 0.5,
        .sigma0 = 1.0,
        .sigma1 = 0.0,
        .mass = 0.02,
        .max_modes = 10,
    };

    const pmlib::SampleRate sr{48000.0};
    const pmlib::LinearResonator1D resonator{spec, sr};

    REQUIRE(resonator.dimension() == 1);
    REQUIRE(resonator.num_modes() == 10);

    const auto omegas = resonator.omega();

    for (std::size_t idx = 0; idx < omegas.size(); ++idx) {
        const auto m = static_cast<double>(idx + 1);
        const double beta2 = (m * std::numbers::pi) * (m * std::numbers::pi);
        const double expectedOmega =
            std::sqrt(spec.gamma * spec.gamma * beta2 + spec.kappa * spec.kappa * beta2 * beta2);

        REQUIRE_THAT(omegas[idx], WithinRel(expectedOmega, 1e-12));
    }

    // Simply supported boundaries: chi(0) == 0 and chi(1) == 0
    std::vector<double> chi(resonator.num_modes(), 1.0);

    resonator.evaluate_chi(0.0, chi);

    for (double v : chi) {
        REQUIRE_THAT(v, WithinAbs(0.0, 1e-14));
    }

    resonator.evaluate_chi(1.0, chi);

    for (double v : chi) {
        REQUIRE_THAT(v, WithinAbs(0.0, 1e-13));
    }
}

TEST_CASE("LinearResonator2D mode ordering and boundary conditions", "[resonator][2d]") {
    const pmlib::Specification2D spec{
        .gamma = 150.0,
        .kappa = 0.8,
        .sigma0 = 1.5,
        .sigma1 = 1e-4,
        .mass = 0.1,
        .eps = std::numbers::phi,
        .max_modes = 64,
    };

    const pmlib::LinearResonator2D resonator{spec, pmlib::SampleRate{48000.0}};

    REQUIRE(resonator.dimension() == 2);
    REQUIRE(resonator.num_modes() > 0);
    REQUIRE(resonator.num_modes() <= 64);

    // Modes must be sorted in non-decreasing angular frequency order
    const auto omegas = resonator.omega();

    REQUIRE(std::ranges::is_sorted(omegas));

    // Boundary edges x = 0, x = 1, y = 0, y = 1 must vanish
    std::vector<double> chi(resonator.num_modes(), 1.0);

    resonator.evaluate_chi(0.0, 0.37, chi);

    for (double v : chi) {
        REQUIRE_THAT(v, WithinAbs(0.0, 1e-14));
    }

    resonator.evaluate_chi(0.42, 1.0, chi);

    for (double v : chi) {
        REQUIRE_THAT(v, WithinAbs(0.0, 1e-13));
    }
}
