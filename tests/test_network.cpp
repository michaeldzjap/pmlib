#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "pmlib.hpp"

#include <array>
#include <cmath>
#include <cstddef>
#include <memory_resource>
#include <vector>

using Catch::Matchers::WithinAbs;

TEST_CASE("Network finalize validation errors", "[network][lifecycle]") {
    pmlib::Network emptyNetwork;

    REQUIRE(emptyNetwork.finalize() == pmlib::Status::InvalidSpecification);

    // Network with resonators and ports but zero connections is invalid
    pmlib::Specification1D validSpec{.gamma = 220.0, .kappa = 0.05, .max_modes = 16};
    pmlib::Network unconnectedNetwork{1e-3, 44100.0, 1};

    unconnectedNetwork.add_input(validSpec.at(0.2)).add_output(validSpec.at(0.8));

    REQUIRE(unconnectedNetwork.finalize() == pmlib::Status::InvalidSpecification);

    // Resonator whose fundamental frequency exceeds Nyquist produces zero valid modes
    pmlib::Specification1D ultraHighFreq{.gamma = 1e8, .kappa = 0.0, .max_modes = 8};
    pmlib::Network noModesNet{1e-3, 44100.0, 1};

    noModesNet.add_connection(ultraHighFreq.at(0.5), pmlib::Spring{}).add_output(ultraHighFreq.at(0.5));

    REQUIRE(noModesNet.finalize() == pmlib::Status::NoValidModes);
}

TEST_CASE("Network lossless nonlinear SAV simulation stays bounded and finite", "[network][sav]") {
    pmlib::Specification1D stringSpec{
        .gamma = 220.0,
        .kappa = 0.05,
        .sigma0 = 0.0,
        .sigma1 = 0.0,
        .mass = 0.005,
        .max_modes = 32,
    };

    pmlib::Specification2D plateSpec{
        .gamma = 140.0,
        .kappa = 0.4,
        .sigma0 = 0.0,
        .sigma1 = 0.0,
        .mass = 0.05,
        .eps = 1.3,
        .max_modes = 64,
    };

    pmlib::Network network(1e-3, 48000.0, 2);

    network.add_connection(stringSpec.at(0.37), plateSpec.at(0.41, 0.63), pmlib::Spring{1e7, 2.5, 0.0})
        .add_input(stringSpec.at(0.13), 1.0)
        .add_output(plateSpec.at(0.71, 0.29), 1.0);

    REQUIRE(network.num_connections() == 1);
    REQUIRE(network.num_inputs() == 1);
    REQUIRE(network.num_outputs() == 1);
    REQUIRE(network.finalize() == pmlib::Status::Ok);

    std::array<double, 1> in{1.0};
    std::array<double, 1> out{0.0};

    network.tick(in, out);

    in[0] = 0.0;

    double maxAbs = 0.0;

    for (int n = 0; n < 48000; ++n) {
        network.tick(in, out);

        REQUIRE(std::isfinite(out[0]));

        maxAbs = std::max(maxAbs, std::abs(out[0]));
    }

    REQUIRE(maxAbs > 0.0);
    REQUIRE(maxAbs < 1e4);
}

TEST_CASE("Network process() matches tick() for both double and float blocks", "[network][process]") {
    pmlib::Specification1D spec{.gamma = 300.0, .kappa = 0.1, .max_modes = 16};

    auto makeNetwork = [&] {
        pmlib::Network network(1e-3, 44100.0, 2);

        network.add_connection(spec.at(0.5), pmlib::Spring{5000.0, 1.5, 0.0})
            .add_input(spec.at(0.2), 1.0)
            .add_output(spec.at(0.7), 1.0);

        REQUIRE(network.finalize() == pmlib::Status::Ok);

        return network;
    };

    auto networkTick = makeNetwork();
    auto networkDouble = makeNetwork();
    auto networkFloat = makeNetwork();

    constexpr std::size_t kFrames = 64;

    std::vector<double> inDouble(kFrames, 0.0);
    std::vector<float> inFloat(kFrames, 0.0f);

    inDouble[0] = 0.5;
    inDouble[17] = -0.25;
    inFloat[0] = 0.5f;
    inFloat[17] = -0.25f;

    std::vector<double> outDouble(kFrames, 0.0);
    std::vector<float> outFloat(kFrames, 0.0f);

    const std::array<const double*, 1> inDPtrs{inDouble.data()};
    std::array<double*, 1> outDPtrs{outDouble.data()};

    networkDouble.process(inDPtrs, outDPtrs, kFrames);

    const std::array<const float*, 1> inFPtrs{inFloat.data()};
    std::array<float*, 1> outFPtrs{outFloat.data()};

    networkFloat.process(inFPtrs, outFPtrs, kFrames);

    for (std::size_t n = 0; n < kFrames; ++n) {
        std::array<double, 1> in{inDouble[n]};
        std::array<double, 1> out{0.0};

        networkTick.tick(in, out);

        REQUIRE_THAT(outDouble[n], WithinAbs(out[0], 1e-12));
        REQUIRE_THAT(static_cast<double>(outFloat[n]), WithinAbs(out[0], 1e-5));
    }
}

TEST_CASE("Network reset() and update_connection() alter and restore state deterministically", "[network][control]") {
    pmlib::Specification1D spec{.gamma = 250.0, .kappa = 0.2, .max_modes = 12};

    pmlib::Network network(1e-3, 44100.0, 1);

    network.add_connection(spec.at(0.45), pmlib::Spring{0.0, 1.5, 0.0})
        .add_input(spec.at(0.15), 1.0)
        .add_output(spec.at(0.8), 1.0);

    REQUIRE(network.finalize() == pmlib::Status::Ok);

    auto runImpulse = [&] {
        std::vector<double> trace(128, 0.0);
        std::array<double, 1> in{1.0};
        std::array<double, 1> out{0.0};

        for (double& sample : trace) {
            network.tick(in, out);
            in[0] = 0.0;
            sample = out[0];
        }

        return trace;
    };

    const auto baseline = runImpulse();

    network.reset();

    const auto afterReset = runImpulse();

    for (std::size_t i = 0; i < baseline.size(); ++i) {
        REQUIRE_THAT(afterReset[i], WithinAbs(baseline[i], 1e-15));
    }

    // Engage a stiff nonlinear spring and verify response diverges from uncoupled baseline
    network.reset();
    network.update_connection(0, 1e7, 2.0, 0.0);

    const auto coupled = runImpulse();

    double maxDiff = 0.0;

    for (std::size_t i = 0; i < baseline.size(); ++i) {
        maxDiff = std::max(maxDiff, std::abs(coupled[i] - baseline[i]));
    }

    REQUIRE(maxDiff > 1e-4);
}

TEST_CASE("Network performs zero allocations during audio processing", "[network][realtime]") {
    // Switching upstream resource after finalize() triggers std::bad_alloc if any allocation occurs in process()
    struct SwitchableResource final : std::pmr::memory_resource {
        bool allowAllocations{true};

        void* do_allocate(std::size_t bytes, std::size_t align) override {
            if (! allowAllocations) {
                throw std::bad_alloc();
            }

            return std::pmr::new_delete_resource()->allocate(bytes, align);
        }

        void do_deallocate(void* p, std::size_t bytes, std::size_t align) noexcept override {
            std::pmr::new_delete_resource()->deallocate(p, bytes, align);
        }

        [[nodiscard]] bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
            return this == &other;
        }
    };

    SwitchableResource rtGuard;
    pmlib::Specification1D spec{.gamma = 220.0, .kappa = 0.1, .max_modes = 24};

    pmlib::Network network(1e-3, 48000.0, 2, &rtGuard);

    network.add_connection(spec.at(0.5), pmlib::Spring{1e5, 1.8, 0.0})
        .add_input(spec.at(0.2), 1.0)
        .add_output(spec.at(0.7), 1.0);

    REQUIRE(network.finalize() == pmlib::Status::Ok);

    // Block all further allocations
    rtGuard.allowAllocations = false;

    constexpr std::size_t kFrames = 64;

    std::array<float, kFrames> inBuf{};
    std::array<float, kFrames> outBuf{};

    inBuf[0] = 1.0f;

    const std::array<const float*, 1> inPtrs{inBuf.data()};
    std::array<float*, 1> outPtrs{outBuf.data()};

    REQUIRE_NOTHROW(network.process(inPtrs, outPtrs, kFrames));
    REQUIRE_NOTHROW(network.reset());
}
