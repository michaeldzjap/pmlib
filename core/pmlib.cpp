#include "pmlib.hpp"

#include <cmath>
#include <cstring>
#include <functional>
#include <numbers>
#include <ranges>

namespace pmlib {

namespace {
    constexpr double kPi = std::numbers::pi_v<double>;
    constexpr double k2Pi = 2.0 * std::numbers::pi_v<double>;

    namespace simd {

        [[nodiscard]] double dot(std::size_t n, const double* __restrict a, const double* __restrict b) noexcept {
            a = std::assume_aligned<kSimdAlignment>(a);
            b = std::assume_aligned<kSimdAlignment>(b);

            double sum = 0.0;

            for (std::size_t m = 0; m < n; ++m) {
                sum += a[m] * b[m];
            }

            return sum;
        }

        void axpy(std::size_t n, double a, const double* __restrict x, double* __restrict y) noexcept {
            x = std::assume_aligned<kSimdAlignment>(x);
            y = std::assume_aligned<kSimdAlignment>(y);

            for (std::size_t m = 0; m < n; ++m) {
                y[m] += a * x[m];
            }
        }

    } // namespace simd

    // Combines multiple lambdas into a single overloaded callable for std::visit.
    //
    // Example:
    //   auto fn = overloaded{
    //       [](int i)    { return i * 2; },
    //       [](double d) { return d * 0.5; }
    //   };
    //
    // Equivalent generated type:
    //   struct Fn {
    //       auto operator()(int i)    const { return i * 2; }
    //       auto operator()(double d) const { return d * 0.5; }
    //   };
    template <class... Ts> struct make_visitor : Ts... {
        using Ts::operator()...;
    };

    template <typename Weights, typename SliceFn>
    void project_columns(std::size_t n, std::size_t num_columns, const Weights& weights, SliceFn get_slice,
                         double* __restrict dst) noexcept {
        dst = std::assume_aligned<kSimdAlignment>(dst);

        std::memset(dst, 0, n * sizeof(double));

        for (std::size_t i = 0; i < num_columns; ++i) {
            const double w = weights[i];

            if (w == 0.0) {
                continue;
            }

            const auto [col_ptr, start, count] = get_slice(i);

            if (count > 0) {
                simd::axpy(count, w, col_ptr + start, dst + start);
            }
        }
    }

    double bessel_i0(double x) noexcept {
        double sum = 1.0;
        double term = 1.0;
        const double xh = 0.5 * x;

        for (int k = 1; k < 25; ++k) {
            const double r = xh / static_cast<double>(k);

            term *= r * r;
            sum += term;

            if (term < 1e-16 * sum) {
                break;
            }
        }

        return sum;
    }

    void design_polyphase_taps(std::size_t factor, std::size_t num_taps, double beta, double gain,
                               std::span<double> taps, std::pmr::memory_resource* mr) {
        const std::size_t total = factor * num_taps;
        const auto m = static_cast<double>(total - 1);
        const double fc = 0.45 / static_cast<double>(factor);
        const double den = bessel_i0(beta);

        std::pmr::vector<double> prototype(total, 0.0, mr);

        double sum = 0.0;

        for (std::size_t n = 0; n < total; ++n) {
            const double x = static_cast<double>(n) - 0.5 * m;
            const double sinc = (std::abs(x) < 1e-12) ? (2.0 * fc) : (std::sin(k2Pi * fc * x) / (kPi * x));
            const double r = (2.0 * static_cast<double>(n) / m) - 1.0;
            const double window = bessel_i0(beta * std::sqrt(std::max(0.0, 1.0 - r * r))) / den;

            prototype[n] = sinc * window;

            sum += prototype[n];
        }

        const double sc = gain / sum;

        for (std::size_t i = 0; i < factor; ++i) {
            for (std::size_t j = 0; j < num_taps; ++j) {
                taps[i * num_taps + j] = sc * prototype[j * factor + i];
            }
        }
    }

} // namespace

// -------------------------------------------------------------------------
// Decimator
// -------------------------------------------------------------------------

Decimator::Decimator(int factor, std::size_t num_channels, int num_taps, double beta, std::pmr::memory_resource* mr)
    : factor_(std::clamp(factor, 2, 32)), num_channels_(num_channels), num_taps_(std::max(1, num_taps)),
      taps_(static_cast<std::size_t>(factor_ * num_taps_), 0.0, AlignedPmrAllocator<double>{mr}),
      history_(num_channels_ * static_cast<std::size_t>(num_taps_), 0.0, AlignedPmrAllocator<double>{mr}) {
    design_polyphase_taps(static_cast<std::size_t>(factor_), static_cast<std::size_t>(num_taps_), beta, 1.0, taps_, mr);
}

void Decimator::reset() noexcept {
    write_pos_ = 0;

    std::ranges::fill(history_, 0.0);
}

void Decimator::push(int phase, std::span<const double> inputs) noexcept {
    if (num_channels_ == 0) {
        return;
    }

    const auto nt = static_cast<std::size_t>(num_taps_);

    if (phase == 0) {
        write_pos_ = (write_pos_ + nt - 1) % nt;

        for (std::size_t i = 0; i < num_channels_; ++i) {
            history_[i * nt + write_pos_] = 0.0;
        }
    }

    const std::size_t nc = std::min(num_channels_, inputs.size());
    const double* taps = &taps_[static_cast<std::size_t>(phase) * nt];
    const std::size_t k = nt - write_pos_;

    for (std::size_t i = 0; i < nc; ++i) {
        const double v = inputs[i];
        double* history = &history_[i * nt];

        for (std::size_t j = 0; j < k; ++j) {
            history[write_pos_ + j] += taps[j] * v;
        }

        for (std::size_t j = k; j < nt; ++j) {
            history[j - k] += taps[j] * v;
        }
    }
}

void Decimator::pull(std::span<double> outputs) const noexcept {
    if (num_channels_ == 0) {
        return;
    }

    const std::size_t no = std::min(num_channels_, outputs.size());
    const auto nt = static_cast<std::size_t>(num_taps_);
    const std::size_t read_pos = (write_pos_ == 0) ? (nt - 1) : (write_pos_ - 1);

    for (std::size_t i = 0; i < no; ++i) {
        outputs[i] = history_[i * nt + read_pos];
    }
}

// -------------------------------------------------------------------------
// Interpolator
// -------------------------------------------------------------------------

Interpolator::Interpolator(int factor, std::size_t num_channels, int num_taps, double beta,
                           std::pmr::memory_resource* mr)
    : factor_(std::clamp(factor, 2, 32)), num_channels_(num_channels), num_taps_(std::max(1, num_taps)),
      taps_(static_cast<std::size_t>(factor_ * num_taps_), 0.0, AlignedPmrAllocator<double>{mr}),
      history_(num_channels_ * static_cast<std::size_t>(num_taps_), 0.0, AlignedPmrAllocator<double>{mr}) {
    design_polyphase_taps(static_cast<std::size_t>(factor_), static_cast<std::size_t>(num_taps_), beta,
                          static_cast<double>(factor_), taps_, mr);
}

void Interpolator::reset() noexcept {
    write_pos_ = 0;

    std::ranges::fill(history_, 0.0);
}

void Interpolator::push(std::span<const double> inputs) noexcept {
    if (num_channels_ == 0) {
        return;
    }

    const auto nt = static_cast<std::size_t>(num_taps_);
    const std::size_t nc = std::min(num_channels_, inputs.size());

    write_pos_ = (write_pos_ + nt - 1) % nt;

    for (std::size_t i = 0; i < nc; ++i) {
        history_[i * nt + write_pos_] = inputs[i];
    }

    for (std::size_t i = nc; i < num_channels_; ++i) {
        history_[i * nt + write_pos_] = 0.0;
    }
}

void Interpolator::pull(int phase, std::span<double> outputs) const noexcept {
    if (num_channels_ == 0) {
        return;
    }

    const std::size_t no = std::min(num_channels_, outputs.size());
    const auto nt = static_cast<std::size_t>(num_taps_);
    const double* taps = &taps_[static_cast<std::size_t>(phase) * nt];
    const std::size_t k = nt - write_pos_;

    for (std::size_t i = 0; i < no; ++i) {
        const double* history = &history_[i * nt];
        double acc = 0.0;

        for (std::size_t j = 0; j < k; ++j) {
            acc += taps[j] * history[write_pos_ + j];
        }

        for (std::size_t j = k; j < nt; ++j) {
            acc += taps[j] * history[j - k];
        }

        outputs[i] = acc;
    }
}

// -------------------------------------------------------------------------
// ModalResonator
// -------------------------------------------------------------------------

ModalResonator::ModalResonator(int dimension, const Specification& spec, SampleRate rate, std::pmr::memory_resource* mr)
    : dimension_(dimension), spec_(spec.sanitized()), rate_(rate), omega_(mr), loss_(mr), beta2_(mr) {}

double ModalResonator::compute_omega_max() const noexcept {
    return std::min((2.0 / rate_.time_step) * 0.99, k2Pi * kFreqMax);
}

double ModalResonator::compute_omega(double beta2) const noexcept {
    return std::sqrt((spec_.gamma * spec_.gamma) * beta2 + (spec_.kappa * spec_.kappa) * (beta2 * beta2));
}

double ModalResonator::compute_loss(double beta2) const noexcept {
    return 2.0 * (spec_.sigma0 + spec_.sigma1 * beta2);
}

// -------------------------------------------------------------------------
// LinearResonator1D
// -------------------------------------------------------------------------

LinearResonator1D::LinearResonator1D(const Specification1D& spec, SampleRate rate, std::pmr::memory_resource* mr)
    : ModalResonator(kDimension, static_cast<Specification>(spec), rate, mr), mu_(mr) {
    compute_modes();
}

void LinearResonator1D::compute_modes() {
    mu_.reserve(spec_.max_modes);
    omega_.reserve(spec_.max_modes);
    loss_.reserve(spec_.max_modes);
    beta2_.reserve(spec_.max_modes);

    const double kh = rate_.time_step_half;
    const double omega_max = compute_omega_max();

    for (std::size_t i = 1; i <= spec_.max_modes; ++i) {
        const auto m = static_cast<double>(i);
        const double mpi = m * kPi;
        const double beta2 = mpi * mpi;
        const double omega = compute_omega(beta2);
        const double loss = compute_loss(beta2);

        if (omega >= omega_max || (kh * loss) >= 0.999) {
            break;
        }

        omega_.push_back(omega);
        loss_.push_back(loss);
        beta2_.push_back(beta2);
        mu_.push_back(m);
    }
}

void LinearResonator1D::evaluate_chi(double x, std::span<double> chi) const noexcept {
    const double xc = detail::clamp(x, 0.0, 1.0, 0.5);
    const double sc = std::sqrt(2.0 / spec_.mass);

    const std::size_t n = std::min(omega_.size(), chi.size());

    for (std::size_t i = 0; i < n; ++i) {
        chi[i] = sc * std::sin(mu_[i] * kPi * xc);
    }
}

// -------------------------------------------------------------------------
// LinearResonator2D
// -------------------------------------------------------------------------

LinearResonator2D::LinearResonator2D(const Specification2D& spec, SampleRate rate, std::pmr::memory_resource* mr)
    : ModalResonator(kDimension, static_cast<Specification>(spec), rate, mr),
      eps_(detail::clamp(spec.eps, 1e-4, 1e4, 1.0)), mu1_(mr), mu2_(mr) {
    compute_modes();
}

void LinearResonator2D::compute_modes() {
    std::pmr::memory_resource* mr = omega_.get_allocator().resource();

    const double beta2_max = compute_beta2_max();
    const auto [m1_max, m2_max] = compute_m_max(beta2_max);

    struct Mode {
        double omega;
        double loss;
        double beta2;
        double mu1;
        double mu2;
    };

    std::pmr::vector<Mode> modes(mr);

    modes.reserve(static_cast<std::size_t>(m1_max) * static_cast<std::size_t>(m2_max));

    const double pi2 = kPi * kPi;
    const double eps_inv = 1.0 / eps_;

    for (int i = 1; i <= m1_max; ++i) {
        const auto m1 = static_cast<double>(i);
        const double t = m1 * m1 * eps_inv;

        for (int j = 1; j <= m2_max; ++j) {
            const auto m2 = static_cast<double>(j);
            const double b2 = pi2 * (t + m2 * m2 * eps_);

            if (b2 > beta2_max) {
                break;
            }

            modes.push_back({
                .omega = compute_omega(b2),
                .loss = compute_loss(b2),
                .beta2 = b2,
                .mu1 = m1,
                .mu2 = m2,
            });
        }
    }

    std::ranges::stable_sort(modes, [](const Mode& a, const Mode& b) { return a.omega < b.omega; });

    const double kh = rate_.time_step_half;
    const double w_max = compute_omega_max();
    const std::size_t cap = std::min(spec_.max_modes, modes.size());

    omega_.reserve(cap);
    loss_.reserve(cap);
    beta2_.reserve(cap);
    mu1_.reserve(cap);
    mu2_.reserve(cap);

    for (const auto& mode : modes) {
        if (omega_.size() >= spec_.max_modes) {
            break;
        }

        if (mode.omega < w_max && (kh * mode.loss) < 0.999) {
            omega_.push_back(mode.omega);
            loss_.push_back(mode.loss);
            beta2_.push_back(mode.beta2);
            mu1_.push_back(mode.mu1);
            mu2_.push_back(mode.mu2);
        }
    }
}

double LinearResonator2D::compute_beta2_max() const noexcept {
    const double w_max = compute_omega_max();

    if (! (spec_.kappa > 0.0)) {
        const double b_max = w_max / spec_.gamma;

        return b_max * b_max;
    }

    const double g2 = spec_.gamma * spec_.gamma;
    const double k2 = spec_.kappa * spec_.kappa;

    return (-g2 + std::sqrt(g2 * g2 + 4.0 * k2 * w_max * w_max)) / (2.0 * k2);
}

std::pair<int, int> LinearResonator2D::compute_m_max(double beta2_max) const noexcept {
    // Frequency cutoff bounding rectangle
    const int m1f = std::max(1, static_cast<int>(std::floor(std::sqrt(std::max(0.0, beta2_max * eps_)) / kPi)));
    const int m2f = std::max(1, static_cast<int>(std::floor(std::sqrt(std::max(0.0, beta2_max / eps_)) / kPi)));

    // Boundary padded quarter ellipse mode count bounding rectangle
    const double target_area = 2.0 * static_cast<double>(spec_.max_modes);

    const int m1c = static_cast<int>(std::ceil(std::sqrt(4.0 / kPi * target_area * eps_))) + 4;
    const int m2c = static_cast<int>(std::ceil(std::sqrt(4.0 / kPi * target_area / eps_))) + 4;

    return {std::max(1, std::min(m1f, m1c)), std::max(1, std::min(m2f, m2c))};
}

void LinearResonator2D::evaluate_chi(double x, double y, std::span<double> chi) const noexcept {
    const double xc = detail::clamp(x, 0.0, 1.0, 0.5);
    const double yc = detail::clamp(y, 0.0, 1.0, 0.5);
    const double sc = 2.0 / std::sqrt(spec_.mass);

    const std::size_t n = std::min(omega_.size(), chi.size());

    for (std::size_t i = 0; i < n; ++i) {
        chi[i] = sc * std::sin(mu1_[i] * kPi * xc) * std::sin(mu2_[i] * kPi * yc);
    }
}

// -------------------------------------------------------------------------
// Network (Exact Mass-Normalized SAV Solver)
// -------------------------------------------------------------------------

Network::Network(double eps0, double sample_rate, int oversample_factor, std::pmr::memory_resource* mr)
    : eps0_(detail::clamp(eps0, 1e-18, 1e6, 1e-3)), rate_(sample_rate),
      oversampled_rate_(rate_.value * static_cast<double>(std::clamp(oversample_factor, 1, 32))),
      oversample_factor_(std::clamp(oversample_factor, 1, 32)),
      mr_((mr != nullptr) ? mr : std::pmr::get_default_resource()), spec_map_(mr), elements_(mr), connections_(mr),
      offsets_(mr), inputs_(mr), outputs_(mr), state_(AlignedPmrAllocator<double>{mr}),
      y_(AlignedPmrAllocator<double>{mr}), k_(AlignedPmrAllocator<double>{mr}), kn_(AlignedPmrAllocator<double>{mr}),
      gamma_(AlignedPmrAllocator<double>{mr}), beta_(AlignedPmrAllocator<double>{mr}),
      g_(AlignedPmrAllocator<double>{mr}), pi_(AlignedPmrAllocator<double>{mr}), po_(AlignedPmrAllocator<double>{mr}),
      y_ranges_(mr), pi_ranges_(mr), po_ranges_(mr), block_inputs_(mr), block_outputs_(mr), oversampled_inputs_(mr),
      oversampled_outputs_(mr) {}

Network& Network::add_connection(Locatable a, Spring spring) {
    connections_.push_back({.a = resolve(a), .b = std::nullopt, .spring = spring.sanitized()});

    return *this;
}

Network& Network::add_connection(Locatable a, Locatable b, Spring spring) {
    connections_.push_back({.a = resolve(a), .b = resolve(b), .spring = spring.sanitized()});

    return *this;
}

void Network::update_connection(std::size_t idx, double K, double gamma, double beta) noexcept {
    if (idx >= k_.size()) {
        return;
    }

    const Spring s = Spring{.K = K, .gamma = gamma, .beta = beta}.sanitized();

    k_[idx] = s.K;
    kn_[idx] = s.K / (s.gamma + 1.0);
    gamma_[idx] = s.gamma;
    beta_[idx] = s.beta;
}

Network& Network::add_input(Locatable locatable, double gain) {
    const double scaled = detail::clamp(gain, -1e6, 1e6, 0.0) * rate_.value * 0.5;

    inputs_.push_back({.target = resolve(locatable), .gain = scaled});

    return *this;
}

Network& Network::add_output(Locatable locatable, double gain) {
    const double scaled = detail::clamp(gain, -1e6, 1e6, 0.0);

    outputs_.push_back({.target = resolve(locatable), .gain = scaled});

    return *this;
}

void Network::update_input(std::size_t idx, Locatable locatable) noexcept {
    if (idx < inputs_.size()) {
        update_port_slice(inputs_[idx], pi(idx), locatable);
    }
}

void Network::update_output(std::size_t idx, Locatable locatable) noexcept {
    if (idx < outputs_.size()) {
        update_port_slice(outputs_[idx], po(idx), locatable);
    }
}

Status Network::finalize() {
    spec_map_.clear();

    if (elements_.empty() || connections_.empty()) {
        return Status::InvalidSpecification;
    }

    const auto total = compute_offsets();

    if (! total) {
        return Status::NoValidModes;
    }

    total_modes_ = *total;
    padded_modes_ = round_up_to_simd_width(total_modes_);

    compute_coefficients();
    build_matrices();

    const std::size_t ni = inputs_.size();
    const std::size_t no = outputs_.size();

    block_inputs_.assign(ni, 0.0);
    block_outputs_.assign(no, 0.0);
    oversampled_inputs_.assign(ni, 0.0);
    oversampled_outputs_.assign(no, 0.0);

    auto init_resampler = [this](auto& opt, std::size_t num_channels) {
        if (oversample_factor_ > 1 && num_channels > 0) {
            opt.emplace(oversample_factor_, num_channels, 16, 8.5, mr_);

            return;
        }

        opt = std::nullopt;
    };

    init_resampler(interpolator_, ni);
    init_resampler(decimator_, no);

    reset_state();

    return Status::Ok;
}

void Network::reset() noexcept {
    reset_state();

    if (interpolator_) {
        interpolator_->reset();
    }

    if (decimator_) {
        decimator_->reset();
    }
}

void Network::tick(std::span<const double> inputs, std::span<double> outputs) noexcept {
    if (oversample_factor_ == 1) {
        tick_internal(inputs, outputs);
    } else {
        tick_oversampled(inputs, outputs);
    }
}

void Network::process(std::span<const float* const> inputs, std::span<float* const> outputs,
                      std::size_t num_frames) noexcept {
    process_impl<float>(inputs, outputs, num_frames);
}

void Network::process(std::span<const double* const> inputs, std::span<double* const> outputs,
                      std::size_t num_frames) noexcept {
    process_impl<double>(inputs, outputs, num_frames);
}

void Network::tick_internal(std::span<const double> inputs, std::span<double> outputs) noexcept {
    const std::size_t n = padded_modes_;

    if (n == 0) {
        return;
    }

    double* __restrict q = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::Q));
    double* __restrict vq = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::Vq));
    double* __restrict fe = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::Fe));

    // 1 - External force vector @f$ \mathbf{f}_{e}^{n} = P_{i} f_e^{n} @f$
    const std::size_t num_inputs = std::min(inputs_.size(), inputs.size());

    project_columns(
        n, num_inputs, inputs,
        [this](std::size_t c) noexcept {
            const auto [start, count] = pi_ranges_[c];

            return std::tuple{pi(c), start, count};
        },
        fe);

    // 2 - Connection displacements @f$ eta^{n} = Y^{T} q^{n} @f$
    // 3 - Nonlinear potential phi_n and gradient g_n = dphi_n / sqrt(2 * phi_n)
    const std::size_t num_connections = connections_.size();
    double phi = 0.5 * eps0_;
    bool any_spring_active = false;

    for (std::size_t i = 0; i < num_connections; ++i) {
        const auto [start, count] = y_ranges_[i];
        const double eta = (count > 0) ? simd::dot(count, y(i) + start, q + start) : 0.0;
        const double penetration = std::abs(eta) - beta_[i];

        if (penetration <= 0.0) {
            g_[i] = 0.0;

            continue;
        }

        const double gamma = gamma_[i];
        const double pg = [&] noexcept {
            if (gamma == 1.0) {
                return penetration;
            }

            if (gamma == 2.0) {
                return penetration * penetration;
            }

            return std::pow(penetration, gamma);
        }();
        const double sgn = (eta > 0.0) ? 1.0 : -1.0;

        phi += kn_[i] * (pg * penetration);
        g_[i] = k_[i] * pg * sgn; // @f$ \frac{\partial \phi}{\partial \eta^{(\nu)}} @f$

        any_spring_active = true;
    }

    if (any_spring_active) {
        // Normalize @f$ \frac{\partial \phi}{\partial \eta^{(\nu)}} @f$ by @f$ \frac{1}{\sqrt{2 \phi}} @f$ to obtain
        // @f$ g^{n} @f$
        const double norm = 1.0 / std::sqrt(2.0 * phi);

        for (double& g : g_) {
            g *= norm;
        }

        sav_advance();
    } else {
        linear_advance();
    }

    // 5 - Read out outputs @f$ P_{o} \delta_{k+} q^{n} @f$
    read_outputs(vq, outputs);
}

void Network::tick_oversampled(std::span<const double> inputs, std::span<double> outputs) noexcept {
    if (interpolator_) {
        interpolator_->push(inputs);
    }

    for (int phase = 0; phase < oversample_factor_; ++phase) {
        if (interpolator_) {
            interpolator_->pull(phase, oversampled_inputs_);
        }

        tick_internal(oversampled_inputs_, oversampled_outputs_);

        if (decimator_) {
            decimator_->push(phase, oversampled_outputs_);
        }
    }

    if (decimator_) {
        decimator_->pull(outputs);
    }
}

template <std::floating_point Sample>
void Network::process_impl(std::span<const Sample* const> inputs, std::span<Sample* const> outputs,
                           std::size_t num_frames) noexcept {
    if (num_frames == 0) {
        return;
    }

    const std::size_t ni = std::min(inputs_.size(), inputs.size());
    const std::size_t no = std::min(outputs_.size(), outputs.size());

    for (std::size_t i = no; i < outputs.size(); ++i) {
        if (outputs[i]) {
            std::memset(outputs[i], 0, num_frames * sizeof(Sample));
        }
    }

    if (padded_modes_ == 0) {
        for (std::size_t i = 0; i < no; ++i) {
            if (outputs[i]) {
                std::memset(outputs[i], 0, num_frames * sizeof(Sample));
            }
        }

        return;
    }

    std::span<double> ins{block_inputs_.data(), ni};
    std::span<double> outs{block_outputs_.data(), no};

    auto run_block = [&](auto&& tick_fn) noexcept {
        for (std::size_t n = 0; n < num_frames; ++n) {
            for (std::size_t i = 0; i < ni; ++i) {
                ins[i] = static_cast<double>(inputs[i][n]);
            }

            tick_fn(ins, outs);

            for (std::size_t i = 0; i < no; ++i) {
                outputs[i][n] = static_cast<Sample>(outs[i]);
            }
        }
    };

    if (oversample_factor_ == 1) {
        run_block([this](std::span<const double> i, std::span<double> o) noexcept { tick_internal(i, o); });

        return;
    }

    run_block([this](std::span<const double> i, std::span<double> o) noexcept { tick_oversampled(i, o); });
}

void Network::update_port_slice(const ResolvedPort& port, double* slice, Locatable locatable) noexcept {
    const auto* n1 = std::get_if<Node1D>(&port.target);
    const auto* n2 = std::get_if<Node2D>(&port.target);

    if (n1 == nullptr && n2 == nullptr) {
        return;
    }

    const std::size_t idx = (n1 != nullptr) ? n1->idx : n2->idx;

    const auto [start, end] = offsets_[idx];
    const std::size_t nm = end - start;
    const auto& element = *elements_[idx];

    std::span<double> dst{slice + start, nm};

    if (const auto* l1 = std::get_if<Locatable1D>(&locatable);
        l1 != nullptr && element.dimension() == LinearResonator1D::kDimension) {
        static_cast<const LinearResonator1D&>(element).evaluate_chi(l1->x, dst);
    }

    if (const auto* l2 = std::get_if<Locatable2D>(&locatable);
        l2 != nullptr && element.dimension() == LinearResonator2D::kDimension) {
        static_cast<const LinearResonator2D&>(element).evaluate_chi(l2->x, l2->y, dst);
    }

    for (std::size_t i = 0; i < nm; ++i) {
        dst[i] *= port.gain;
    }
}

std::optional<std::size_t> Network::compute_offsets() {
    offsets_.clear();
    offsets_.reserve(elements_.size());

    std::size_t cursor = 0;

    for (const auto& element : elements_) {
        const std::size_t nm = element->num_modes();

        if (nm == 0) {
            return std::nullopt;
        }

        offsets_.emplace_back(cursor, cursor + nm);

        cursor += nm;
    }

    return cursor;
}

void Network::compute_coefficients() {
    const double k = oversampled_rate_.time_step;
    const double kh = oversampled_rate_.time_step_half;
    const double k2 = k * k;

    state_.assign(std::to_underlying(StateSlice::NumStateSlices) * padded_modes_, 0.0);

    double* c1 = state_ptr(StateSlice::C1);
    double* c2 = state_ptr(StateSlice::C2);
    double* mp1 = state_ptr(StateSlice::Mp1);
    double* mp2 = state_ptr(StateSlice::Mp2);

    for (const auto& [element, range] : std::views::zip(elements_, offsets_)) {
        const auto [start, end] = range;
        const auto omega = element->omega();
        const auto loss = element->loss();

        for (std::size_t i = 0; i < (end - start); ++i) {
            const std::size_t idx = start + i;

            const double w = omega[i];
            const double l = loss[i];

            const double mp = 1.0 + kh * l; // @f$ \mathbf{M}_{+} = \mathbf{I} + \frac{k}{2} \mathbf{C} @f$
            const double mm = 1.0 - kh * l; // @f$ \mathbf{M}_{-} = \mathbf{I} - \frac{k}{2} \mathbf{C} @f$
            const double mpi = 1.0 / mp;    // @f$ \mathbf{M}_{+}^{-1} @f$

            c1[idx] = mpi * (2.0 - k2 * w * w); // @f$ \mathbf{M}_{+}^{-1} (2 \mathbf{I} - k^2 \mathbf{\Omega}^2) @f$
            c2[idx] = -mpi * mm;                // @f$ -\mathbf{M}_{+}^{-1} \mathbf{M}_{-}
            mp1[idx] = kh * mpi;                // @f$ \frac{k}{2} \mathbf{M}_{+}^{-1} @f$
            mp2[idx] = k2 * mpi;                // @f$ k^2 \mathbf{M}_{+}^{-1} @f$
        }
    }
}

void Network::build_matrices() {
    std::pmr::vector<double> chi(padded_modes_, 0.0, mr_);

    auto node_idx = [](const Node& node) { return std::visit([](const auto& n) noexcept { return n.idx; }, node); };

    auto evaluate_chi = [this, &node_idx](const Node& node, std::span<double> out) {
        const auto& element = *elements_[node_idx(node)];

        std::visit(make_visitor{
                       [&element, out](const Node1D& n) noexcept {
                           static_cast<const LinearResonator1D&>(element).evaluate_chi(n.x, out);
                       },
                       [&element, out](const Node2D& n) noexcept {
                           static_cast<const LinearResonator2D&>(element).evaluate_chi(n.x, n.y, out);
                       },
                   },
                   node);
    };

    auto build_channels = [&](const auto& channels, auto& v, auto& ranges) {
        v.assign(channels.size() * padded_modes_, 0.0);

        ranges.clear();
        ranges.reserve(channels.size());

        double* slice = v.data();

        for (const auto& port : channels) {
            const auto [start, end] = offsets_[node_idx(port.target)];
            const std::size_t nm = end - start;

            evaluate_chi(port.target, {chi.data(), nm});

            for (std::size_t i = 0; i < nm; ++i) {
                slice[start + i] = port.gain * chi[i];
            }

            ranges.push_back(align_slice_range(start, end));

            slice += padded_modes_;
        }
    };

    const std::size_t num_connections = connections_.size();

    y_.assign(num_connections * padded_modes_, 0.0);
    y_ranges_.clear();
    y_ranges_.reserve(num_connections);

    for (auto* vector : {&k_, &kn_, &gamma_, &beta_, &g_}) {
        vector->clear();
        vector->reserve(num_connections);
    }

    double* yp = y_.data();

    for (const auto& connection : connections_) {
        const auto [sa, ea] = offsets_[node_idx(connection.a)];

        evaluate_chi(connection.a, {yp + sa, ea - sa});

        std::size_t raw_start = sa;
        std::size_t raw_end = ea;

        if (connection.b) {
            const auto [sb, eb] = offsets_[node_idx(*connection.b)];
            const std::size_t nb = eb - sb;

            evaluate_chi(*connection.b, {chi.data(), nb});

            for (std::size_t i = 0; i < nb; ++i) {
                yp[sb + i] -= chi[i];
            }

            raw_start = std::min(raw_start, sb);
            raw_end = std::max(raw_end, eb);
        }

        y_ranges_.push_back(align_slice_range(raw_start, raw_end));

        k_.push_back(connection.spring.K);
        kn_.push_back(connection.spring.K / (connection.spring.gamma + 1.0));
        gamma_.push_back(connection.spring.gamma);
        beta_.push_back(connection.spring.beta);
        g_.push_back(0.0);

        yp += padded_modes_;
    }

    build_channels(inputs_, pi_, pi_ranges_);
    build_channels(outputs_, po_, po_ranges_);
}

void Network::reset_state() noexcept {
    if (padded_modes_ > 0) {
        std::memset(state_ptr(StateSlice::Q), 0, 3 * padded_modes_ * sizeof(double));
    }

    psi_ = std::sqrt(eps0_);
}

void Network::sav_advance() noexcept {
    const std::size_t n = padded_modes_;
    const double k = oversampled_rate_.time_step;
    const double kh = oversampled_rate_.time_step_half;
    const double sr = oversampled_rate_.value;

    const double* __restrict c1 = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::C1));
    const double* __restrict c2 = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::C2));
    const double* __restrict mp1 = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::Mp1));
    const double* __restrict mp2 = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::Mp2));
    double* __restrict q = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::Q));
    double* __restrict qm1 = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::Qm1));
    double* __restrict vq = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::Vq));
    double* __restrict v = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::V));
    double* __restrict a = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::A));
    const double* __restrict fe = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::Fe));

    project_columns(
        n, connections_.size(), g_,
        [this](std::size_t c) noexcept {
            const auto [start, count] = y_ranges_[c];

            return std::tuple{y(c), start, count};
        },
        v);

    // Pass 1: Compute a = mp1 * v and unconstrained d0 while accumulating <v, qm1>, <v, a>, and <v, d0>
    double v_dot_qm1 = 0.0;
    double v_dot_a = 0.0;
    double v_dot_d0 = 0.0;

    for (std::size_t m = 0; m < n; ++m) {
        const double vm = v[m];
        const double am = mp1[m] * vm;
        const double d0m = c1[m] * q[m] + c2[m] * qm1[m] + mp2[m] * fe[m];

        a[m] = am;
        v_dot_qm1 += vm * qm1[m];
        v_dot_a += vm * am;
        v_dot_d0 += vm * d0m;
    }

    const double sc = psi_ - 0.25 * v_dot_qm1;
    const double sck = sc * k;
    const double ba = kh * v_dot_a;
    const double bd = kh * (v_dot_d0 - sck * v_dot_a);
    const double ss = bd / (1.0 + ba);
    const double asc = sck + ss;

    // Pass 2: Finalize qn = d0 - (sc * dt + ss) * a, update modal state, and accumulate <v, qn - qp>
    double v_dot_dq = 0.0;

    for (std::size_t m = 0; m < n; ++m) {
        const double qc = q[m];
        const double qp = qm1[m];
        const double d0m = c1[m] * qc + c2[m] * qp + mp2[m] * fe[m];
        const double qn = d0m - asc * a[m];

        vq[m] = (qn - qc) * sr;
        qm1[m] = qc;
        q[m] = qn;
        v_dot_dq += v[m] * (qn - qp);
    }

    psi_ += 0.5 * v_dot_dq;
}

void Network::linear_advance() noexcept {
    const std::size_t n = padded_modes_;
    const double sr = oversampled_rate_.value;

    const double* __restrict c1 = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::C1));
    const double* __restrict c2 = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::C2));
    const double* __restrict mp2 = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::Mp2));
    const double* __restrict fe = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::Fe));
    double* __restrict q = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::Q));
    double* __restrict qm1 = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::Qm1));
    double* __restrict vq = std::assume_aligned<kSimdAlignment>(state_ptr(StateSlice::Vq));

    for (std::size_t m = 0; m < n; ++m) {
        const double qc = q[m];
        const double qp = qm1[m];
        const double qn = c1[m] * qc + c2[m] * qp + mp2[m] * fe[m];

        qm1[m] = qc;
        q[m] = qn;
        vq[m] = (qn - qc) * sr;
    }
}

void Network::read_outputs(const double* __restrict vq, std::span<double> outputs) const noexcept {
    const std::size_t no = std::min(outputs_.size(), outputs.size());
    std::size_t i = 0;

    for (; i + 4 <= no; i += 4) {
        std::size_t s_start = padded_modes_;
        std::size_t s_end = 0;

        for (std::size_t k = 0; k < 4; ++k) {
            const auto r = po_ranges_[i + k];

            if (r.count > 0) {
                s_start = std::min(s_start, r.start);
                s_end = std::max(s_end, r.start + r.count);
            }
        }

        if (s_start >= s_end) {
            outputs[i] = 0.0;
            outputs[i + 1] = 0.0;
            outputs[i + 2] = 0.0;
            outputs[i + 3] = 0.0;

            continue;
        }

        const double* __restrict p0 = std::assume_aligned<kSimdAlignment>(po(i) + s_start);
        const double* __restrict p1 = std::assume_aligned<kSimdAlignment>(po(i + 1) + s_start);
        const double* __restrict p2 = std::assume_aligned<kSimdAlignment>(po(i + 2) + s_start);
        const double* __restrict p3 = std::assume_aligned<kSimdAlignment>(po(i + 3) + s_start);
        const double* __restrict vq_s = std::assume_aligned<kSimdAlignment>(vq + s_start);

        double s0 = 0.0;
        double s1 = 0.0;
        double s2 = 0.0;
        double s3 = 0.0;

        for (std::size_t m = 0; m < (s_end - s_start); ++m) {
            const double vm = vq_s[m];

            s0 += p0[m] * vm;
            s1 += p1[m] * vm;
            s2 += p2[m] * vm;
            s3 += p3[m] * vm;
        }

        outputs[i] = s0;
        outputs[i + 1] = s1;
        outputs[i + 2] = s2;
        outputs[i + 3] = s3;
    }

    if (i + 2 <= no) {
        const auto r0 = po_ranges_[i];
        const auto r1 = po_ranges_[i + 1];
        const std::size_t s_start = std::min(r0.start, r1.start);
        const std::size_t s_end = std::max(r0.start + r0.count, r1.start + r1.count);

        if (s_start < s_end) {
            const double* __restrict p0 = std::assume_aligned<kSimdAlignment>(po(i) + s_start);
            const double* __restrict p1 = std::assume_aligned<kSimdAlignment>(po(i + 1) + s_start);
            const double* __restrict vq_s = std::assume_aligned<kSimdAlignment>(vq + s_start);

            double s0 = 0.0;
            double s1 = 0.0;

            for (std::size_t m = 0; m < (s_end - s_start); ++m) {
                const double vm = vq_s[m];

                s0 += p0[m] * vm;
                s1 += p1[m] * vm;
            }

            outputs[i] = s0;
            outputs[i + 1] = s1;
        } else {
            outputs[i] = 0.0;
            outputs[i + 1] = 0.0;
        }

        i += 2;
    }

    if (i < no) {
        const auto [start, count] = po_ranges_[i];

        outputs[i] = (count > 0) ? simd::dot(count, po(i) + start, vq + start) : 0.0;
    }
}

template <typename Spec> std::size_t Network::get_or_add_element(const Spec& spec) {
    using Resonator = std::conditional_t<std::is_same_v<Spec, Specification1D>, LinearResonator1D, LinearResonator2D>;

    const auto [it, inserted] = spec_map_.try_emplace(&spec, elements_.size());

    if (inserted) {
        try {
            elements_.emplace_back(make_element<Resonator>(spec, oversampled_rate_));
        } catch (...) {
            spec_map_.erase(it);

            throw;
        }
    }

    return it->second;
}

Network::Node Network::resolve(Locatable1D locatable) {
    return Node1D{
        .idx = get_or_add_element(*locatable.spec),
        .x = detail::clamp(locatable.x, 0.0, 1.0, 0.5),
    };
}

Network::Node Network::resolve(Locatable2D locatable) {
    return Node2D{
        .idx = get_or_add_element(*locatable.spec),
        .x = detail::clamp(locatable.x, 0.0, 1.0, 0.5),
        .y = detail::clamp(locatable.y, 0.0, 1.0, 0.5),
    };
}

Network::Node Network::resolve(Locatable locatable) {
    return std::visit([this](const auto& l) { return resolve(l); }, locatable);
}

} // namespace pmlib
