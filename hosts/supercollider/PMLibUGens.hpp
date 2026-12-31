#pragma once

#include "SC_PlugIn.hpp"
#include "pmlib.hpp"

#include <algorithm>
#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <memory_resource>
#include <new>
#include <stdexcept>
#include <utility>
#include <variant>
#include <vector>

namespace pmlib_ugens {

class SCWorldMemoryResource final : public std::pmr::memory_resource {
public:
    explicit SCWorldMemoryResource(World* world) noexcept : world_(world) {}

protected:
    static constexpr std::size_t kSCNativeAlign = 16;

    void* do_allocate(std::size_t bytes, std::size_t alignment) override;
    void do_deallocate(void* p, std::size_t bytes, std::size_t alignment) noexcept override;

    [[nodiscard]] bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
        const auto* rhs = dynamic_cast<const SCWorldMemoryResource*>(&other);

        return rhs != nullptr && rhs->world_ == world_;
    }

private:
    World* world_;
};

enum class Opcode : std::uint8_t {
    Specification1D = 1, // [1, maxModes, gamma, kappa, sigma0, sigma1, mass]
    Specification2D,     // [2, maxModes, gamma, kappa, sigma0, sigma1, mass, eps]
    Connection1D,        // [3, elem, x, K, gamma, beta]
    Connection2D,        // [4, elem, x, y, K, gamma, beta]
    Connection1D1D,      // [5, elemA, xa, elemB, xb, K, gamma, beta]
    Connection1D2D,      // [6, elemA, xa, elemB, xb, yb, K, gamma, beta]
    Connection2D1D,      // [7, elemA, xa, ya, elemB, xb, K, gamma, beta]
    Connection2D2D,      // [8, elemA, xa, ya, elemB, xb, yb, K, gamma, beta]
    Input1D,             // [9, elem, x, gain]
    Input2D,             // [10, elem, x, y, gain]
    Output1D,            // [11, elem, x, gain]
    Output2D,            // [12, elem, x, y, gain]
};

inline constexpr int kMinOpcode = std::to_underlying(Opcode::Specification1D);
inline constexpr int kMaxOpcode = std::to_underlying(Opcode::Output2D);

[[nodiscard]] consteval std::size_t operand_count(Opcode op) {
    switch (op) {
    case Opcode::Specification1D:
        return 6;
    case Opcode::Specification2D:
        return 7;
    case Opcode::Connection1D:
        return 2;
    case Opcode::Connection2D:
        return 3;
    case Opcode::Connection1D1D:
        return 4;
    case Opcode::Connection1D2D:
    case Opcode::Connection2D1D:
        return 5;
    case Opcode::Connection2D2D:
        return 6;
    case Opcode::Input1D:
        return 3;
    case Opcode::Input2D:
        return 4;
    case Opcode::Output1D:
        return 3;
    case Opcode::Output2D:
        return 4;
    }

    throw std::invalid_argument("Unknown Opcode");
}

[[nodiscard]] consteval std::size_t min_instruction_size() {
    std::size_t minOps = std::numeric_limits<std::size_t>::max();

    for (int i = kMinOpcode; i <= kMaxOpcode; ++i) {
        minOps = std::min(minOps, operand_count(static_cast<Opcode>(i)));
    }

    return 1 + minOps;
}

inline constexpr std::size_t kMinInstructionSize = min_instruction_size();
inline constexpr std::size_t kSpringOperands = 3; // [K, gamma, beta]

class Network final : public SCUnit {
public:
    using Specification = std::variant<pmlib::Specification1D, pmlib::Specification2D>;

    Network() noexcept;

    void next(int inNumSamples) noexcept;

private:
    struct ConnectionInputs {
        uint32 kIdx{0};
        uint32 gammaIdx{0};
        uint32 betaIdx{0};
        double lastK{std::numeric_limits<double>::quiet_NaN()};
        double lastGamma{std::numeric_limits<double>::quiet_NaN()};
        double lastBeta{std::numeric_limits<double>::quiet_NaN()};
    };

    struct PortInputs {
        std::size_t specIdx{0};
        uint32 xIdx{0};
        std::optional<uint32> yIdx;
        double lastX{0.0};
        double lastY{0.0};
    };

    static constexpr std::size_t kHeaderSize = 4;

    [[nodiscard]] bool initialize();
    [[nodiscard]] bool parse_bytecode(std::size_t bytecodeSize);
    [[nodiscard]] bool parse_specification(Opcode op, std::size_t& cursor, std::size_t end);
    [[nodiscard]] bool parse_connection(Opcode op, std::size_t& cursor, std::size_t end);
    [[nodiscard]] bool parse_port(Opcode op, std::size_t& cursor, std::size_t end);

    template <Opcode Op> [[nodiscard]] bool parse_connection_op(std::size_t& cursor, std::size_t end);
    [[nodiscard]] std::optional<std::pair<pmlib::Spring, ConnectionInputs>> read_spring(std::size_t& cursor,
                                                                                        std::size_t end) noexcept;

    [[nodiscard]] bool any_port_moved() const noexcept;
    [[nodiscard]] std::optional<pmlib::Locatable> make_port_locatable(const PortInputs& pi) const noexcept;

    template <typename UpdateFn>
    void advance_ports(std::pmr::vector<PortInputs>& ports, UpdateFn updateFn, int remSamples) noexcept;

    void process_smoothed(int inNumSamples, std::size_t numOutChannels) noexcept;

    SCWorldMemoryResource mr_;
    pmlib::Network network_;

    std::pmr::vector<Specification> specs_;
    std::pmr::vector<ConnectionInputs> connectionInputs_;
    std::pmr::vector<PortInputs> inputPortInputs_;
    std::pmr::vector<PortInputs> outputPortInputs_;
    std::pmr::vector<const float*> frameInPtrs_;
    std::pmr::vector<float*> frameOutPtrs_;

    std::size_t audioStart_{kHeaderSize};
    std::size_t numAudioInputs_{0};
    bool ready_{false};
};

} // namespace pmlib_ugens
