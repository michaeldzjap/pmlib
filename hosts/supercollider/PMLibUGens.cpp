#include "PMLibUGens.hpp"

#include <array>
#include <cassert>
#include <cmath>
#include <concepts>
#include <optional>
#include <span>

InterfaceTable* ft;

namespace {

    template <std::integral T>
    [[nodiscard]] constexpr T to_integral(double v, T lo, T hi, T fallback) noexcept {
        if (! std::isfinite(v) || v < static_cast<double>(lo) || v > static_cast<double>(hi)) {
            return fallback;
        }

        return static_cast<T>(v);
    }

    template <typename Spec, typename... Coords>
    [[nodiscard]] auto get_locatable(
        std::span<const pmlib_ugens::Network::Specification> specs, double rawIdx, Coords... coords
    ) noexcept -> std::optional<decltype(std::declval<const Spec&>().at(coords...))> {
        const auto idx = to_integral<std::size_t>(rawIdx, 0, specs.size(), specs.size());

        if (idx >= specs.size()) return std::nullopt;

        if (const auto* spec = std::get_if<Spec>(&specs[idx])) {
            return spec->at(coords...);
        }

        return std::nullopt;
    }

    template <auto Param>
    [[nodiscard]] auto read_args(const SCUnit& unit, std::size_t& cursor, std::size_t end) noexcept {
        constexpr std::size_t N = []() consteval {
            if constexpr (std::same_as<decltype(Param), pmlib_ugens::Opcode>) {
                return pmlib_ugens::operand_count(Param);
            } else {
                return static_cast<std::size_t>(Param);
            }
        }();

        if (cursor + N > end) {
            return std::optional<std::array<double, N>>{std::nullopt};
        }

        std::array<double, N> values{};

        for (std::size_t i = 0; i < N; ++i) {
            values[i] = static_cast<double>(unit.in0(static_cast<uint32>(cursor++)));
        }

        return std::optional<std::array<double, N>>{values};
    }

} // namespace

namespace pmlib_ugens {

    Network::Network() noexcept :
        mr_(mWorld),
        network_(static_cast<double>(in0(1)), sampleRate(), to_integral<int>(in0(0), 1, 32, 1), &mr_),
        specs_(&mr_) {
        try {
            ready_ = initialize();
        } catch (...) {
            ready_ = false;
        }

        set_calc_function<Network, &Network::next>();
    }

    bool Network::initialize() {
        const auto totalInputs = static_cast<std::size_t>(numInputs());
        const auto bytecodeSize = to_integral<std::size_t>(in0(2), 0, totalInputs, 0);

        numAudioInputs_ = to_integral<std::size_t>(in0(3), 0, totalInputs, 0);
        audioStart_ = kHeaderSize + bytecodeSize;

        const std::size_t availableAudio = (audioStart_ <= totalInputs) ? (totalInputs - audioStart_) : 0;

        if (bytecodeSize == 0 || numAudioInputs_ > availableAudio) {
            return false;
        }

        specs_.reserve(bytecodeSize / kMinInstructionSize + 1);

        if (! parse_bytecode(bytecodeSize) || network_.finalize() != pmlib::Status::Ok) {
            return false;
        }

        return true;
    }

    void Network::next(int inNumSamples) noexcept {
        const auto numOutChannels = static_cast<std::size_t>(numOutputs());

        if (! ready_) {
            for (std::size_t i = 0; i < numOutChannels; ++i) {
                Clear(inNumSamples, out(static_cast<uint32>(i)));
            }

            return;
        }

        network_.process({mInBuf + audioStart_, numAudioInputs_}, {mOutBuf, numOutChannels}, static_cast<std::size_t>(inNumSamples));
    }

    bool Network::parse_bytecode(std::size_t bytecodeSize) {
        const std::size_t end = kHeaderSize + bytecodeSize;

        if (end > static_cast<std::size_t>(numInputs())) {
            return false;
        }

        std::size_t cursor = kHeaderSize;

        while (cursor < end) {
            const auto rawOp = read_args<1>(*this, cursor, end);

            if (! rawOp) return false;

            const auto op = static_cast<Opcode>(to_integral<int>((*rawOp)[0], kMinOpcode, kMaxOpcode, -1));

            switch (op) {
                case Opcode::Specification1D: {
                    const auto args = read_args<Opcode::Specification1D>(*this, cursor, end);

                    if (! args) return false;

                    const auto [maxModes, gamma, kappa, sigma0, sigma1, mass] = *args;

                    assert(specs_.size() < specs_.capacity());

                    specs_.emplace_back(pmlib::Specification1D{
                        .gamma = gamma,
                        .kappa = kappa,
                        .sigma0 = sigma0,
                        .sigma1 = sigma1,
                        .mass = mass,
                        .max_modes = to_integral<std::size_t>(maxModes, 1, 100000, 1),
                    });

                    break;
                }

                case Opcode::Specification2D: {
                    const auto args = read_args<Opcode::Specification2D>(*this, cursor, end);

                    if (! args) return false;

                    const auto [maxModes, gamma, kappa, sigma0, sigma1, mass, eps] = *args;

                    assert(specs_.size() < specs_.capacity());

                    specs_.emplace_back(pmlib::Specification2D{
                        .gamma = gamma,
                        .kappa = kappa,
                        .sigma0 = sigma0,
                        .sigma1 = sigma1,
                        .mass = mass,
                        .eps = eps,
                        .max_modes = to_integral<std::size_t>(maxModes, 1, 100000, 1),
                    });

                    break;
                }

                case Opcode::Connection1D: {
                    const auto args = read_args<Opcode::Connection1D>(*this, cursor, end);

                    if (! args) return false;

                    const auto [idxA, xA, k, gamma, beta] = *args;
                    const auto a = get_locatable<pmlib::Specification1D>(specs_, idxA, xA);

                    if (! a) return false;

                    network_.add_connection(*a, pmlib::Spring{k, gamma, beta});

                    break;
                }

                case Opcode::Connection2D: {
                    const auto args = read_args<Opcode::Connection2D>(*this, cursor, end);

                    if (! args) return false;

                    const auto [idxA, xA, yA, k, gamma, beta] = *args;
                    const auto a = get_locatable<pmlib::Specification2D>(specs_, idxA, xA, yA);

                    if (! a) return false;

                    network_.add_connection(*a, pmlib::Spring{k, gamma, beta});

                    break;
                }

                case Opcode::Connection1D1D: {
                    const auto args = read_args<Opcode::Connection1D1D>(*this, cursor, end);

                    if (! args) return false;

                    const auto [idxA, xA, idxB, xB, k, gamma, beta] = *args;
                    const auto a = get_locatable<pmlib::Specification1D>(specs_, idxA, xA);
                    const auto b = get_locatable<pmlib::Specification1D>(specs_, idxB, xB);

                    if (! a || ! b) return false;

                    network_.add_connection(*a, *b, pmlib::Spring{k, gamma, beta});

                    break;
                }

                case Opcode::Connection1D2D: {
                    const auto args = read_args<Opcode::Connection1D2D>(*this, cursor, end);

                    if (! args) return false;

                    const auto [idxA, xA, idxB, xB, yB, k, gamma, beta] = *args;
                    const auto a = get_locatable<pmlib::Specification1D>(specs_, idxA, xA);
                    const auto b = get_locatable<pmlib::Specification2D>(specs_, idxB, xB, yB);

                    if (! a || ! b) return false;

                    network_.add_connection(*a, *b, pmlib::Spring{k, gamma, beta});

                    break;
                }

                case Opcode::Connection2D1D: {
                    const auto args = read_args<Opcode::Connection2D1D>(*this, cursor, end);

                    if (! args) return false;

                    const auto [idxA, xA, yA, idxB, xB, k, gamma, beta] = *args;
                    const auto a = get_locatable<pmlib::Specification2D>(specs_, idxA, xA, yA);
                    const auto b = get_locatable<pmlib::Specification1D>(specs_, idxB, xB);

                    if (! a || ! b) return false;

                    network_.add_connection(*a, *b, pmlib::Spring{k, gamma, beta});

                    break;
                }

                case Opcode::Connection2D2D: {
                    const auto args = read_args<Opcode::Connection2D2D>(*this, cursor, end);

                    if (! args) return false;

                    const auto [idxA, xA, yA, idxB, xB, yB, k, gamma, beta] = *args;
                    const auto a = get_locatable<pmlib::Specification2D>(specs_, idxA, xA, yA);
                    const auto b = get_locatable<pmlib::Specification2D>(specs_, idxB, xB, yB);

                    if (! a || ! b) return false;

                    network_.add_connection(*a, *b, pmlib::Spring{k, gamma, beta});

                    break;
                }

                case Opcode::Input1D:
                case Opcode::Output1D: {
                    const auto args = read_args<Opcode::Input1D>(*this, cursor, end);

                    if (! args) return false;

                    const auto [idx, x, gain] = *args;
                    const auto locatable = get_locatable<pmlib::Specification1D>(specs_, idx, x);

                    if (! locatable) return false;

                    if (op == Opcode::Input1D) {
                        network_.add_input(*locatable, gain);
                    } else {
                        network_.add_output(*locatable, gain);
                    }

                    break;
                }

                case Opcode::Input2D:
                case Opcode::Output2D: {
                    const auto args = read_args<Opcode::Input2D>(*this, cursor, end);

                    if (! args) return false;

                    const auto [idx, x, y, gain] = *args;
                    const auto locatable = get_locatable<pmlib::Specification2D>(specs_, idx, x, y);

                    if (! locatable) return false;

                    if (op == Opcode::Input2D) {
                        network_.add_input(*locatable, gain);
                    } else {
                        network_.add_output(*locatable, gain);
                    }

                    break;
                }

                default:
                    return false;
            }
        }

        return true;
    }

} // namespace pmlib_ugens

PluginLoad(PMLibUGens) {
    ft = inTable;

    registerUnit<pmlib_ugens::Network>(ft, "PMNetwork");
}
