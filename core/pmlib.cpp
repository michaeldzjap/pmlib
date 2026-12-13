#include "pmlib.hpp"

#include <cmath>
#include <numbers>
#include <stdexcept>

namespace pmlib {

    namespace {
        constexpr double kPi = std::numbers::pi_v<double>;
        constexpr double k2Pi = 2.0 * std::numbers::pi_v<double>;
    } // namespace

    // -------------------------------------------------------------------------
    // ModalResonator
    // -------------------------------------------------------------------------

    ModalResonator::ModalResonator(
        int dimension, const Specification& spec, SampleRate rate, std::pmr::memory_resource* mr
    ) : dimension_(dimension),
        spec_(spec),
        rate_(rate),
        omega_(mr),
        loss_(mr),
        beta2_(mr) {}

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

    LinearResonator1D::LinearResonator1D(
        const Specification1D& spec, SampleRate rate, std::pmr::memory_resource* mr
    ) : ModalResonator(kDimension, spec, rate, mr),
        mu_(mr) {
        compute_modes();
    }

    void LinearResonator1D::compute_modes() {
        mu_.reserve(spec_.max_modes);
        omega_.reserve(spec_.max_modes);
        loss_.reserve(spec_.max_modes);
        beta2_.reserve(spec_.max_modes);

        const double kh = 0.5 * rate_.time_step;
        const double omega_max = compute_omega_max();

        for (std::size_t i = 0; i <= spec_.max_modes; ++i) {
            const double m = static_cast<double>(i);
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
        const double sc = std::sqrt(2.0 / spec_.mass);

        const std::size_t n = omega_.size();

        for (std::size_t i = 0; i < n; ++i) {
            chi[i] = sc * std::sin(mu_[i] * kPi * x);
        }
    }

    // -------------------------------------------------------------------------
    // LinearResonator2D
    // -------------------------------------------------------------------------

    LinearResonator2D::LinearResonator2D(
        const Specification2D& spec, SampleRate rate, std::pmr::memory_resource* mr
    ) : ModalResonator(kDimension, spec, rate, mr),
        eps_(detail::clamp(spec.eps, 1e-4, 1e4, 1.0)),
        mu1_(mr),
        mu2_(mr) {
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

        modes.reserve(static_cast<std::size_t>(m1_max * m2_max));

        const double kPi2 = kPi * kPi;
        const double eps_inv = 1.0 / eps_;

        for (int i = 1; i <= m1_max; ++i) {
            const double m1 = static_cast<double>(i);
            const double t = m1 * m1 * eps_inv;

            for (int j = 1; j <= m2_max; ++j) {
                const double m2 = static_cast<double>(j);
                const double b2 = kPi2 * (t + m2 * m2 * eps_);

                if (b2 > beta2_max) {
                    break;
                }

                modes.push_back({compute_omega(b2), compute_loss(b2), b2, m1, m2});
            }
        }

        std::ranges::stable_sort(modes, [](const Mode& a, const Mode& b) { return a.omega < b.omega; });

        const double kh = 0.5 * rate_.time_step;
        const double w_max = compute_omega_max();
        const std::size_t cap = std::min(spec_.max_modes, modes.size());

        omega_.reserve(cap);
        loss_.reserve(cap);
        beta2_.reserve(cap);
        mu1_.reserve(cap);
        mu2_.reserve(cap);

        for (const auto& mode : modes) {
            if (omega_.size() >= spec_.max_modes) break;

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

    void LinearResonator2D::evaluate_chi(double x, double y, std::span<double> out) const noexcept {
        const double sc = std::sqrt(2.0 / spec_.mass);

        const std::size_t n = omega_.size();

        for (std::size_t i = 0; i < n; ++i) {
            out[i] = sc * std::sin(mu1_[i] * kPi * x) * std::sin(mu2_[i] * kPi * y);
        }
    }

    // -------------------------------------------------------------------------
    // Network (Exact Mass-Normalized SAV Solver)
    // -------------------------------------------------------------------------

    Network::Network(
        double eps0, double sample_rate, int oversample_factor, std::pmr::memory_resource* mr
    ) : mr_(mr ? mr : std::pmr::get_default_resource()),
        eps0_(detail::clamp(eps0, 1e-18, 1e6, 1e-3)),
        oversample_factor_(std::clamp(oversample_factor, 1, 32)),
        rate_(sample_rate),
        oversampled_rate_(rate_.value * static_cast<double>(oversample_factor_)),
        elements_(mr),
        connections_(mr),
        offsets_(mr) {}

    std::size_t Network::add_element(const Specification1D& spec) {
        elements_.emplace_back(make_element<LinearResonator1D>(spec, oversampled_rate_));

        return elements_.size() - 1;
    }

    std::size_t Network::add_element(const Specification2D& spec) {
        elements_.emplace_back(make_element<LinearResonator2D>(spec, oversampled_rate_));

        return elements_.size() - 1;
    }

    std::size_t Network::add_connection(Point1D a, Spring spring) {
        connections_.push_back({a, std::nullopt, spring.sanitized()});

        return connections_.size() - 1;
    }

    std::size_t Network::add_connection(Point2D a, Spring spring) {
        connections_.push_back({a, std::nullopt, spring.sanitized()});

        return connections_.size() - 1;
    }

    std::size_t Network::add_connection(Point1D a, Point1D b, Spring spring) {
        connections_.push_back({a, b, spring.sanitized()});

        return connections_.size() - 1;
    }

    std::size_t Network::add_connection(Point1D a, Point2D b, Spring spring) {
        connections_.push_back({a, b, spring.sanitized()});

        return connections_.size() - 1;
    }

    std::size_t Network::add_connection(Point2D a, Point1D b, Spring spring) {
        return add_connection(b, a, spring);
    }

    std::size_t Network::add_connection(Point2D a, Point2D b, Spring spring) {
        connections_.push_back({a, b, spring.sanitized()});

        return connections_.size() - 1;
    }

} // namespace pmlib
