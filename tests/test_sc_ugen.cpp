#include <catch2/catch_test_macros.hpp>
#include <catch2/matchers/catch_matchers_floating_point.hpp>

#include "PMLibUGens.hpp"

#include <array>
#include <cmath>
#include <vector>

namespace {

struct UGenHarness {
    World world{.sampleRate = 48000.0, .bufLength = 64};
    std::vector<std::vector<float>> inputStorage;
    std::vector<const float*> inPtrs;
    std::vector<std::vector<float>> outputStorage;
    std::vector<float*> outPtrs;
    alignas(pmlib_ugens::Network) std::array<std::byte, sizeof(pmlib_ugens::Network)> unitStorage{};
    pmlib_ugens::Network* unit{nullptr};

    UGenHarness(int oversample, float eps0, const std::vector<float>& bytecode, std::size_t numAudioInputs,
                std::size_t numAudioOutputs, int blockSize = 64) {
        world.bufLength = blockSize;

        std::vector<float> header{
            static_cast<float>(oversample),
            eps0,
            static_cast<float>(bytecode.size()),
            static_cast<float>(numAudioInputs),
        };

        const std::size_t totalInputs = header.size() + bytecode.size() + numAudioInputs;

        inputStorage.resize(totalInputs, std::vector<float>(static_cast<std::size_t>(blockSize), 0.0f));

        for (std::size_t i = 0; i < header.size(); ++i) {
            inputStorage[i][0] = header[i];
        }

        for (std::size_t i = 0; i < bytecode.size(); ++i) {
            inputStorage[header.size() + i][0] = bytecode[i];
        }

        inPtrs.resize(totalInputs);

        for (std::size_t i = 0; i < totalInputs; ++i) {
            inPtrs[i] = inputStorage[i].data();
        }

        outputStorage.resize(numAudioOutputs, std::vector<float>(static_cast<std::size_t>(blockSize), 123.0f));
        outPtrs.resize(numAudioOutputs);

        for (std::size_t i = 0; i < numAudioOutputs; ++i) {
            outPtrs[i] = outputStorage[i].data();
        }

        SCUnit::sMockInit = Unit{
            .mWorld = &world,
            .mCalcFunc = nullptr,
            .mInBuf = inPtrs.data(),
            .mOutBuf = outPtrs.data(),
            .mNumInputs = static_cast<uint32>(totalInputs),
            .mNumOutputs = static_cast<uint32>(numAudioOutputs),
        };

        unit = std::construct_at(reinterpret_cast<pmlib_ugens::Network*>(unitStorage.data()));
    }

    UGenHarness(const UGenHarness&) = delete;
    UGenHarness(UGenHarness&&) = delete;

    ~UGenHarness() {
        if (unit != nullptr) {
            std::destroy_at(unit);
        }
    }

    UGenHarness& operator=(const UGenHarness&) = delete;
    UGenHarness& operator=(UGenHarness&&) = delete;
};

} // namespace

TEST_CASE("SC PMNetwork UGen parses valid bytecode and synthesizes audio", "[sc][ugen]") {
    // [1: Spec1D] maxModes=16, gamma=250, kappa=0.1, sigma0=1.0, sigma1=1e-5, mass=0.01
    // [3: Conn1D] elem=0, x=0.5, K=5000, gamma=1.5, beta=0
    // [9: Input1D] elem=0, x=0.2, gain=1.0
    // [11: Output1D] elem=0, x=0.7, gain=1.0
    const std::vector<float> bytecode{
        1.0f, 16.0f, 250.0f, 0.1f, 1.0f, 1e-5f, 0.01f, 3.0f, 0.0f, 0.5f, 5000.0f,
        1.5f, 0.0f,  9.0f,   0.0f, 0.2f, 1.0f,  11.0f, 0.0f, 0.7f, 1.0f,
    };

    UGenHarness h(2, 1e-3f, bytecode, 1, 1, 64);

    // Inject an impulse into audio input 0 (index 4 + bytecode.size())
    h.inputStorage[4 + bytecode.size()][0] = 1.0f;
    h.unit->next(64);

    float maxAbs = 0.0f;

    for (float s : h.outputStorage[0]) {
        REQUIRE(std::isfinite(s));

        maxAbs = std::max(maxAbs, std::abs(s));
    }

    REQUIRE(maxAbs > 0.0f);
}

TEST_CASE("SC PMNetwork UGen outputs silence on malformed or truncated bytecode", "[sc][ugen]") {
    SECTION("Out-of-bounds resonator index") {
        const std::vector<float> badIndex{
            1.0f, 16.0f, 250.0f, 0.1f, 1.0f, 1e-5f, 0.01f, 11.0f, 99.0f, 0.5f, 1.0f, // elem 99 does not exist
        };
        UGenHarness h(1, 1e-3f, badIndex, 0, 1, 32);

        h.unit->next(32);

        for (float s : h.outputStorage[0]) {
            REQUIRE(s == 0.0f);
        }
    }

    SECTION("Truncated instruction") {
        const std::vector<float> truncated{
            1.0f,
            16.0f,
            250.0f, // missing remaining 4 operands
        };
        UGenHarness h(1, 1e-3f, truncated, 0, 1, 32);

        h.unit->next(32);

        for (float s : h.outputStorage[0]) {
            REQUIRE(s == 0.0f);
        }
    }

    SECTION("Network with zero connections") {
        const std::vector<float> noConnections{
            1.0f, 16.0f, 250.0f, 0.1f, 1.0f, 1e-5f, 0.01f, 9.0f, 0.0f, 0.2f, 1.0f, 11.0f, 0.0f, 0.8f, 1.0f,
        };
        UGenHarness h(1, 1e-3f, noConnections, 1, 1, 32);

        h.inputStorage[4 + noConnections.size()][0] = 1.0f;
        h.unit->next(32);

        for (float s : h.outputStorage[0]) {
            REQUIRE(s == 0.0f);
        }
    }
}
