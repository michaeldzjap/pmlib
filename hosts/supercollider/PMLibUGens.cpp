#include "PMLibUGens.hpp"

#include <array>
#include <cassert>
#include <cmath>
#include <concepts>
#include <optional>
#include <ranges>
#include <span>

InterfaceTable* ft;

namespace {

template <std::integral T> [[nodiscard]] constexpr T to_integral(double v, T lo, T hi, T fallback) noexcept {
    if (! std::isfinite(v) || v < static_cast<double>(lo) || v > static_cast<double>(hi)) {
        return fallback;
    }

    return static_cast<T>(v);
}

template <typename Spec, typename... Coords>
[[nodiscard]] auto get_locatable(std::span<const pmlib_ugens::Network::Specification> specs, double rawIdx,
                                 Coords... coords) noexcept
    -> std::optional<decltype(std::declval<const Spec&>().at(coords...))> {
    const auto idx = to_integral<std::size_t>(rawIdx, 0, specs.size(), specs.size());

    if (idx >= specs.size()) return std::nullopt;

    if (const auto* spec = std::get_if<Spec>(&specs[idx])) {
        return spec->at(coords...);
    }

    return std::nullopt;
}

template <auto Param> [[nodiscard]] auto read_args(const SCUnit& unit, std::size_t& cursor, std::size_t end) noexcept {
    constexpr std::size_t kNumOperands = [] consteval {
        if constexpr (std::same_as<decltype(Param), pmlib_ugens::Opcode>) {
            return pmlib_ugens::operand_count(Param);
        } else {
            return static_cast<std::size_t>(Param);
        }
    }();

    if (cursor + kNumOperands > end) {
        return std::optional<std::array<double, kNumOperands>>{std::nullopt};
    }

    std::array<double, kNumOperands> values{};

    for (std::size_t i = 0; i < kNumOperands; ++i) {
        values[i] = static_cast<double>(unit.in0(static_cast<uint32>(cursor++)));
    }

    return std::optional<std::array<double, kNumOperands>>{values};
}

} // namespace

namespace pmlib_ugens {

void* SCWorldMemoryResource::do_allocate(std::size_t bytes, std::size_t alignment) {
    if (alignment <= alignof(std::max_align_t)) {
        void* raw = RTAlloc(world_, bytes);

        if (raw == nullptr) {
            throw std::bad_alloc();
        }

        return raw;
    }

    const std::size_t total = bytes + alignment + sizeof(void*);
    void* raw = RTAlloc(world_, total);

    if (raw == nullptr) {
        throw std::bad_alloc();
    }

    std::size_t space = total - sizeof(void*);
    void* alignedPtr = static_cast<std::byte*>(raw) + sizeof(void*);

    if (std::align(alignment, bytes, alignedPtr, space) == nullptr) {
        RTFree(world_, raw);

        throw std::bad_alloc();
    }

    static_cast<void**>(alignedPtr)[-1] = raw;

    return alignedPtr;
}

void SCWorldMemoryResource::do_deallocate(void* p, std::size_t /* bytes */, std::size_t alignment) noexcept {
    if (p == nullptr) {
        return;
    }

    if (alignment <= alignof(std::max_align_t)) {
        RTFree(world_, p);

        return;
    }

    void* raw = static_cast<void**>(p)[-1];

    RTFree(world_, raw);
}

Network::Network() noexcept
    : mr_(mWorld), network_(static_cast<double>(in0(1)), sampleRate(), to_integral<int>(in0(0), 1, 32, 1), &mr_),
      specs_(&mr_), connectionInputs_(&mr_), inputPortInputs_(&mr_), outputPortInputs_(&mr_), frameInPtrs_(&mr_),
      frameOutPtrs_(&mr_) {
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
    connectionInputs_.reserve(bytecodeSize / kMinInstructionSize + 1);
    inputPortInputs_.reserve(bytecodeSize / kMinInstructionSize + 1);
    outputPortInputs_.reserve(bytecodeSize / kMinInstructionSize + 1);

    if (! parse_bytecode(bytecodeSize) || network_.finalize() != pmlib::Status::Ok) {
        return false;
    }

    frameInPtrs_.resize(numAudioInputs_);
    frameOutPtrs_.resize(static_cast<std::size_t>(numOutputs()));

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

    for (auto&& [i, ci] : std::views::zip(std::views::iota(0uz), connectionInputs_)) {
        const auto k = static_cast<double>(in0(ci.kIdx));
        const auto gamma = static_cast<double>(in0(ci.gammaIdx));
        const auto beta = static_cast<double>(in0(ci.betaIdx));

        if (k != ci.lastK || gamma != ci.lastGamma || beta != ci.lastBeta) {
            network_.update_connection(i, k, gamma, beta);

            ci.lastK = k;
            ci.lastGamma = gamma;
            ci.lastBeta = beta;
        }
    }

    if (inNumSamples > 0 && any_port_moved()) {
        process_smoothed(inNumSamples, numOutChannels);

        return;
    }

    network_.process({mInBuf + audioStart_, numAudioInputs_}, {mOutBuf, numOutChannels},
                     static_cast<std::size_t>(inNumSamples));
}

bool Network::parse_bytecode(std::size_t bytecodeSize) {
    const std::size_t end = kHeaderSize + bytecodeSize;

    if (std::cmp_greater(end, numInputs())) {
        return false;
    }

    std::size_t cursor = kHeaderSize;

    while (cursor < end) {
        const auto rawOp = read_args<1>(*this, cursor, end);

        if (! rawOp) {
            return false;
        }

        const int rawCode = to_integral<int>((*rawOp)[0], kMinOpcode, kMaxOpcode, -1);

        if (rawCode < kMinOpcode || rawCode > kMaxOpcode) {
            return false;
        }

        const auto op = static_cast<Opcode>(rawCode);

        switch (op) {
        case Opcode::Specification1D:
        case Opcode::Specification2D:
            if (! parse_specification(op, cursor, end)) {
                return false;
            }

            break;
        case Opcode::Connection1D:
        case Opcode::Connection2D:
        case Opcode::Connection1D1D:
        case Opcode::Connection1D2D:
        case Opcode::Connection2D1D:
        case Opcode::Connection2D2D:
            if (! parse_connection(op, cursor, end)) {
                return false;
            }

            break;
        case Opcode::Input1D:
        case Opcode::Input2D:
        case Opcode::Output1D:
        case Opcode::Output2D:
            if (! parse_port(op, cursor, end)) {
                return false;
            }

            break;
        default:
            return false;
        }
    }

    return true;
}

bool Network::parse_specification(Opcode op, std::size_t& cursor, std::size_t end) {
    if (op == Opcode::Specification1D) {
        const auto args = read_args<Opcode::Specification1D>(*this, cursor, end);

        if (! args) {
            return false;
        }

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

        return true;
    }

    const auto args = read_args<Opcode::Specification2D>(*this, cursor, end);

    if (! args) {
        return false;
    }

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

    return true;
}

template <Opcode Op> bool Network::parse_connection_op(std::size_t& cursor, std::size_t end) {
    const auto args = read_args<Op>(*this, cursor, end);

    if (! args) {
        return false;
    }

    constexpr bool kHasTwoEndpoints = Op == Opcode::Connection1D1D || Op == Opcode::Connection1D2D ||
                                      Op == Opcode::Connection2D1D || Op == Opcode::Connection2D2D;

    std::optional<pmlib::Locatable> a;
    std::optional<pmlib::Locatable> b;

    if constexpr (Op == Opcode::Connection1D) {
        const auto [idxA, xA] = *args;

        a = get_locatable<pmlib::Specification1D>(specs_, idxA, xA);
    } else if constexpr (Op == Opcode::Connection2D) {
        const auto [idxA, xA, yA] = *args;

        a = get_locatable<pmlib::Specification2D>(specs_, idxA, xA, yA);
    } else if constexpr (Op == Opcode::Connection1D1D) {
        const auto [idxA, xA, idxB, xB] = *args;

        a = get_locatable<pmlib::Specification1D>(specs_, idxA, xA);
        b = get_locatable<pmlib::Specification1D>(specs_, idxB, xB);
    } else if constexpr (Op == Opcode::Connection1D2D) {
        const auto [idxA, xA, idxB, xB, yB] = *args;

        a = get_locatable<pmlib::Specification1D>(specs_, idxA, xA);
        b = get_locatable<pmlib::Specification2D>(specs_, idxB, xB, yB);
    } else if constexpr (Op == Opcode::Connection2D1D) {
        const auto [idxA, xA, yA, idxB, xB] = *args;

        a = get_locatable<pmlib::Specification2D>(specs_, idxA, xA, yA);
        b = get_locatable<pmlib::Specification1D>(specs_, idxB, xB);
    } else if constexpr (Op == Opcode::Connection2D2D) {
        const auto [idxA, xA, yA, idxB, xB, yB] = *args;

        a = get_locatable<pmlib::Specification2D>(specs_, idxA, xA, yA);
        b = get_locatable<pmlib::Specification2D>(specs_, idxB, xB, yB);
    }

    if (! a || (kHasTwoEndpoints && ! b)) {
        return false;
    }

    const auto spring = read_spring(cursor, end);

    if (! spring) {
        return false;
    }

    if constexpr (kHasTwoEndpoints) {
        network_.add_connection(*a, *b, spring->first);
    } else {
        network_.add_connection(*a, spring->first);
    }

    connectionInputs_.push_back(spring->second);

    return true;
}

bool Network::parse_connection(Opcode op, std::size_t& cursor, std::size_t end) {
    switch (op) {
    case Opcode::Connection1D:
        return parse_connection_op<Opcode::Connection1D>(cursor, end);
    case Opcode::Connection2D:
        return parse_connection_op<Opcode::Connection2D>(cursor, end);
    case Opcode::Connection1D1D:
        return parse_connection_op<Opcode::Connection1D1D>(cursor, end);
    case Opcode::Connection1D2D:
        return parse_connection_op<Opcode::Connection1D2D>(cursor, end);
    case Opcode::Connection2D1D:
        return parse_connection_op<Opcode::Connection2D1D>(cursor, end);
    case Opcode::Connection2D2D:
        return parse_connection_op<Opcode::Connection2D2D>(cursor, end);
    default:
        return false;
    }
}

bool Network::parse_port(Opcode op, std::size_t& cursor, std::size_t end) {
    if (op == Opcode::Input1D || op == Opcode::Output1D) {
        const auto xIdx = static_cast<uint32>(cursor + 1);
        const auto args = read_args<Opcode::Input1D>(*this, cursor, end);

        if (! args) {
            return false;
        }

        const auto [idx, x, gain] = *args;
        const auto locatable = get_locatable<pmlib::Specification1D>(specs_, idx, x);

        if (! locatable) {
            return false;
        }

        if (op == Opcode::Input1D) {
            network_.add_input(*locatable, gain);
            inputPortInputs_.push_back(
                {.specIdx = static_cast<std::size_t>(idx), .xIdx = xIdx, .yIdx = std::nullopt, .lastX = x});
        } else {
            network_.add_output(*locatable, gain);
            outputPortInputs_.push_back(
                {.specIdx = static_cast<std::size_t>(idx), .xIdx = xIdx, .yIdx = std::nullopt, .lastX = x});
        }

        return true;
    }

    const auto xIdx = static_cast<uint32>(cursor + 1);
    const auto yIdx = static_cast<uint32>(cursor + 2);
    const auto args = read_args<Opcode::Input2D>(*this, cursor, end);

    if (! args) {
        return false;
    }

    const auto [idx, x, y, gain] = *args;
    const auto locatable = get_locatable<pmlib::Specification2D>(specs_, idx, x, y);

    if (! locatable) {
        return false;
    }

    if (op == Opcode::Input2D) {
        network_.add_input(*locatable, gain);
        inputPortInputs_.push_back({.xIdx = xIdx, .yIdx = yIdx, .lastX = x, .lastY = y});
    } else {
        network_.add_output(*locatable, gain);
        outputPortInputs_.push_back({.xIdx = xIdx, .yIdx = yIdx, .lastX = x, .lastY = y});
    }

    return true;
}

std::optional<std::pair<pmlib::Spring, Network::ConnectionInputs>> Network::read_spring(std::size_t& cursor,
                                                                                        std::size_t end) noexcept {
    const auto kIdx = static_cast<uint32>(cursor);
    const auto gammaIdx = static_cast<uint32>(cursor + 1);
    const auto betaIdx = static_cast<uint32>(cursor + 2);

    const auto args = read_args<kSpringOperands>(*this, cursor, end);

    if (! args) {
        return std::nullopt;
    }

    const auto [k, gamma, beta] = *args;

    return std::pair{
        pmlib::Spring{.K = k, .gamma = gamma, .beta = beta},
        ConnectionInputs{
            .kIdx = kIdx,
            .gammaIdx = gammaIdx,
            .betaIdx = betaIdx,
            .lastK = k,
            .lastGamma = gamma,
            .lastBeta = beta,
        },
    };
}

bool Network::any_port_moved() const noexcept {
    auto moved = [this](const PortInputs& pi) noexcept {
        if (static_cast<double>(in0(pi.xIdx)) != pi.lastX) {
            return true;
        }

        return pi.yIdx && static_cast<double>(in0(*pi.yIdx)) != pi.lastY;
    };

    return std::ranges::any_of(inputPortInputs_, moved) || std::ranges::any_of(outputPortInputs_, moved);
}

std::optional<pmlib::Locatable> Network::make_port_locatable(const PortInputs& pi) const noexcept {
    if (pi.yIdx) {
        return get_locatable<pmlib::Specification2D>(specs_, static_cast<double>(pi.specIdx), pi.lastX, pi.lastY);
    }

    return get_locatable<pmlib::Specification1D>(specs_, static_cast<double>(pi.specIdx), pi.lastX);
}

template <typename UpdateFn>
void Network::advance_ports(std::pmr::vector<PortInputs>& ports, UpdateFn updateFn, int remSamples) noexcept {
    const auto invRem = 1.0 / static_cast<double>(remSamples);

    for (auto&& [i, pi] : std::views::zip(std::views::iota(0uz), ports)) {
        const auto targetX = static_cast<double>(in0(pi.xIdx));
        const auto targetY = pi.yIdx ? static_cast<double>(in0(*pi.yIdx)) : 0.0;

        if (targetX == pi.lastX && (! pi.yIdx || targetY == pi.lastY)) {
            continue;
        }

        pi.lastX = (remSamples == 1) ? targetX : (pi.lastX + (targetX - pi.lastX) * invRem);

        if (pi.yIdx) {
            pi.lastY = (remSamples == 1) ? targetY : (pi.lastY + (targetY - pi.lastY) * invRem);
        }

        if (const auto loc = make_port_locatable(pi)) {
            updateFn(i, *loc);
        }
    }
}

void Network::process_smoothed(int inNumSamples, std::size_t numOutChannels) noexcept {
    for (int n = 0; n < inNumSamples; ++n) {
        const int rem = inNumSamples - n;

        advance_ports(
            inputPortInputs_,
            [this](std::size_t idx, pmlib::Locatable loc) noexcept { network_.update_input(idx, loc); }, rem);

        advance_ports(
            outputPortInputs_,
            [this](std::size_t idx, pmlib::Locatable loc) noexcept { network_.update_output(idx, loc); }, rem);

        for (std::size_t c = 0; c < numAudioInputs_; ++c) {
            frameInPtrs_[c] = mInBuf[audioStart_ + c] + n;
        }

        for (std::size_t c = 0; c < numOutChannels; ++c) {
            frameOutPtrs_[c] = mOutBuf[c] + n;
        }

        network_.process({frameInPtrs_.data(), numAudioInputs_}, {frameOutPtrs_.data(), numOutChannels}, 1);
    }
}

} // namespace pmlib_ugens

PluginLoad(PMLibUGens) {
    ft = inTable;

    registerUnit<pmlib_ugens::Network>(ft, "PMNetwork");
}
