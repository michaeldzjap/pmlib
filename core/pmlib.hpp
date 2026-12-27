#pragma once

#include <algorithm>
#include <bit>
#include <concepts>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <memory_resource>
#include <new>
#include <optional>
#include <span>
#include <type_traits>
#include <unordered_map>
#include <utility>
#include <variant>
#include <vector>

namespace pmlib {

    namespace detail {

        [[nodiscard]] constexpr double clamp(double v, double lo, double hi, double fallback) noexcept {
            if (v >= -1e18 && v <= 1e18) {
                return std::clamp(v, lo, hi);
            }

            return fallback;
        }

    }

    inline constexpr std::size_t kSimdAlignment = 64;   // 512-bit register / cache line
    inline constexpr std::size_t kSimdDoubleLanes = kSimdAlignment / sizeof(double);   // 8

    static_assert(std::has_single_bit(kSimdDoubleLanes), "kSimdDoubleLanes must be a power of two.");

    /**
     * @brief Round the argument "n" up to the nearest multiple of 8.
     *
     * Examples:
     * n = 0 -> 0
     * n = 1 -> 8
     * n = 7 -> 8
     * n = 8 -> 8
     * n = 9 -> 16
     *
     * @param[in] n The integer to round up.
     * @return The rounded up result.
     */
    [[nodiscard]] constexpr std::size_t round_up_to_simd_width(std::size_t n) noexcept {
        return (n + kSimdDoubleLanes - 1) & ~(kSimdDoubleLanes - 1);
    }

    /**
     * @brief Standard C++23 standalone aligned polymorphic allocator.
     */
    template <typename T, std::size_t Alignment = kSimdAlignment>
    class AlignedPmrAllocator {
        static_assert(std::has_single_bit(Alignment) && Alignment >= alignof(T), "Alignment must be a power of two >= alignof(T).");

    public:
        using value_type = T;

        template <typename U>
        struct rebind {
            using other = AlignedPmrAllocator<U, Alignment>;
        };

        AlignedPmrAllocator() noexcept : mr_(std::pmr::get_default_resource()) {}
        explicit AlignedPmrAllocator(std::pmr::memory_resource* mr) noexcept : mr_((mr != nullptr) ? mr : std::pmr::get_default_resource()) {}

        template <typename U>
        explicit AlignedPmrAllocator(const AlignedPmrAllocator<U, Alignment>& other) noexcept : mr_(other.resource()) {}

        [[nodiscard]] constexpr std::size_t max_size() const noexcept {
            return std::numeric_limits<std::size_t>::max() / sizeof(T);
        }

        [[nodiscard]] T* allocate(std::size_t n) {
            if (n > max_size()) {
                throw std::bad_array_new_length();
            }

            return static_cast<T*>(mr_->allocate(n * sizeof(T), Alignment));
        }

        void deallocate(T* p, std::size_t n) noexcept {
            mr_->deallocate(p, n * sizeof(T), Alignment);
        }

        [[nodiscard]] AlignedPmrAllocator select_on_container_copy_construction() const noexcept {
            return AlignedPmrAllocator{}; // Follows std::pmr semantics: copies use default resource
        }

        [[nodiscard]] std::pmr::memory_resource* resource() const noexcept { return mr_; }

    private:
        std::pmr::memory_resource* mr_;
    };

    template <typename T1, std::size_t A1, typename T2, std::size_t A2>
    [[nodiscard]] bool operator==(const AlignedPmrAllocator<T1, A1>& lhs, const AlignedPmrAllocator<T2, A2>& rhs) noexcept {
        return *lhs.resource() == *rhs.resource();
    }

    template <typename T, std::size_t Alignment = kSimdAlignment>
    using AlignedVector = std::vector<T, AlignedPmrAllocator<T, Alignment>>;

    template <typename T>
    struct PmrDeleter {
        static_assert(! std::is_array_v<T>, "PmrDeleter does not support array types.");

        std::pmr::memory_resource* mr{std::pmr::get_default_resource()};
        std::size_t size{sizeof(T)};
        std::size_t align{alignof(T)};

        PmrDeleter() = default;
        explicit PmrDeleter(std::pmr::memory_resource* r, std::size_t s = sizeof(T), std::size_t a = alignof(T)) noexcept
            : mr((r != nullptr) ? r : std::pmr::get_default_resource()), size(s), align(a) {}

        void operator()(T* p) const noexcept {
            if (p == nullptr) {
                return;
            }

            p->~T();
            mr->deallocate(p, size, align);
        }
    };

    enum class Status : std::uint8_t {
        Ok,
        InvalidSpecification,
        NoValidModes,
    };

    struct Specification1D;
    struct Specification2D;

    struct Locatable1D {
        const Specification1D* spec;
        double x{0.0};

        explicit Locatable1D(const Specification1D& s, double xp = 0.0) noexcept : spec(&s), x(xp) {}
        Locatable1D(const Specification1D&&, double = 0.0) = delete;
    };

    struct Locatable2D {
        const Specification2D* spec;
        double x{0.0};
        double y{0.0};

        explicit Locatable2D(const Specification2D& s, double xp = 0.0, double yp = 0.0) noexcept : spec(&s), x(xp), y(yp) {}
        Locatable2D(const Specification2D&&, double = 0.0, double = 0.0) = delete;
    };

    using Locatable = std::variant<Locatable1D, Locatable2D>;

    /**
     * @brief Parameters for describing a resonator.
     */
    struct Specification {
        /**
         * Spatially scaled wave speed (@f$ \text{s}^{-1} @f$):
         * - 1D @f$ \gamma = \frac{c}{L} = \sqrt{\frac{T_0}{\rho A L^2}} @f$
         * - 2D @f$ \gamma = \frac{c}{\sqrt{L_x L_y}} = \sqrt{\frac{T_0}{\rho A L_x L_y}} @f$
         */
        double gamma{100.0};

        /**
         * Spatially scaled stiffness coefficient (@f$ \text{s}^{-1} @f$):
         * - 1D @f$ \kappa = \sqrt{\frac{EI}{\rho A L^4}} @f$
         * - 2D @f$ \kappa = \sqrt{\frac{D}{\rho H L_x^2 L_y^2}} = \sqrt{\frac{E H^3}{12 (1 - \nu^2) \rho H L_x^2 L_y^2}} @f$
         */
        double kappa{0.3};

        /**
         * Frequency independent damping constant @f$ \sigma_0 @f$ (@f$ \text{s}^{-1} @f$).
         */
        double sigma0{1.2};

        /**
         * Frequency dependent damping constant @f$ \sigma_1 @f$ (@f$ \text{s}^{-1} @f$).
         */
        double sigma1{3e-5};

        /**
         * Total mass @f$ M = \rho A L @f$ in 1D, @f$ M = \rho H L_x L_y @f$ in 2D (@f$ \text{kg} @f$) of the resonator.
         */
        double mass{0.0023};

        /**
         * Maximum number of modes to retain.
         */
        std::size_t max_modes{150};

        [[nodiscard]] constexpr Specification sanitized() const noexcept {
            double gamma_clamped = detail::clamp(gamma, 0.0, 1e9, 200.0);
            const double kappa_clamped = detail::clamp(kappa, 0.0, 1e9, 1.0);

            if (gamma_clamped == 0.0 && kappa_clamped == 0.0) {
                gamma_clamped = 200.0;
            }

            return Specification{
                .gamma = gamma_clamped,
                .kappa = kappa_clamped,
                .sigma0 = detail::clamp(sigma0, 0.0, 1e6, 1.0),
                .sigma1 = detail::clamp(sigma1, 0.0, 1e6, 1.0),
                .mass = detail::clamp(mass, 1e-9, 1e6, 0.01),
                .max_modes = std::clamp<std::size_t>(max_modes, 1, 100000),
            };
        }
    };

    /**
     * @brief Parameters for describing a stiff, damped 1D resonator.
     */
    struct Specification1D {
        double gamma{100.0};
        double kappa{0.3};
        double sigma0{1.2};
        double sigma1{3e-5};
        double mass{0.0023};
        std::size_t max_modes{150};

        [[nodiscard]] explicit constexpr operator Specification() const noexcept {
            return Specification{
                .gamma = gamma,
                .kappa = kappa,
                .sigma0 = sigma0,
                .sigma1 = sigma1,
                .mass = mass,
                .max_modes = max_modes,
            };
        }

        [[nodiscard]] constexpr Specification1D sanitized() const noexcept {
            const auto s = static_cast<Specification>(*this).sanitized();
            return Specification1D{
                .gamma = s.gamma,
                .kappa = s.kappa,
                .sigma0 = s.sigma0,
                .sigma1 = s.sigma1,
                .mass = s.mass,
                .max_modes = s.max_modes,
            };
        }

        [[nodiscard]] Locatable1D at(double x) const& noexcept {
            return Locatable1D{*this, x};
        }

        [[nodiscard]] Locatable1D at(double) const&& = delete;
    };

    /**
     * @brief Parameters for describing a stiff, damped 2D resonator.
     */
    struct Specification2D {
        double gamma{100.0};
        double kappa{0.3};
        double sigma0{1.2};
        double sigma1{3e-5};
        double mass{0.0023};
        double eps{1.45};
        std::size_t max_modes{150};

        [[nodiscard]] explicit constexpr operator Specification() const noexcept {
            return Specification{
                .gamma = gamma,
                .kappa = kappa,
                .sigma0 = sigma0,
                .sigma1 = sigma1,
                .mass = mass,
                .max_modes = max_modes,
            };
        }

        [[nodiscard]] constexpr Specification2D sanitized() const noexcept {
            const auto s = static_cast<Specification>(*this).sanitized();
            return Specification2D{
                .gamma = s.gamma,
                .kappa = s.kappa,
                .sigma0 = s.sigma0,
                .sigma1 = s.sigma1,
                .mass = s.mass,
                .eps = detail::clamp(eps, 1e-4, 1e4, 1.0),
                .max_modes = s.max_modes,
            };
        }

        [[nodiscard]] Locatable2D at(double x, double y) const& noexcept {
            return Locatable2D{*this, x, y};
        }

        [[nodiscard]] Locatable2D at(double, double) const&& = delete;
    };

    /**
     * @brief Parameters for describing a nonlinear spring used to connect 2 network elements.
     */
    struct Spring {
        /**
         * Stiffness coefficient @f$ K @f$ of the spring.
         */
        double K{1000.0};

        /**
         * Nonlinear exponent @f$ \gamma @f$.
         */
        double gamma{1.1};

        /**
         * Gap @f$ \beta @f$.
         */
        double beta{0.0};

        [[nodiscard]] constexpr Spring sanitized() const noexcept {
            return Spring{
                .K = detail::clamp(K, 0.0, 1e15, 0.0),
                .gamma = detail::clamp(gamma, 1e-6, 100.0, 1.1),
                .beta = detail::clamp(beta, 0.0, 1e6, 0.0),
            };
        }
    };

    struct SampleRate {
        double value{44100.0};
        double time_step{1.0 / 44100.0};
        double time_step_half{0.5 / 44100.0};

        constexpr SampleRate() noexcept = default;

        constexpr explicit SampleRate(double v) noexcept {
            const double validated = (v > 0.0 && v < 2500000.0) ? v : 44100.0;

            value = validated;
            time_step = 1.0 / validated;
            time_step_half = 0.5 / validated;
        }
    };

    /**
     * @brief Polyphase FIR Decimator using a Kaiser window.
     *
     * Efficiently decimate a signal by an integer factor using polyphase
     * decomposition in combination with a Kaiser window for a linear phase
     * response of the lowpass filter.
     */
    class Decimator {
    public:
        /**
         * @brief Create a new decimator instance.
         *
         * @param factor The decimation factor.
         * @param num_channels The number of individual audio channels
         * @param num_taps The number of taps to use per phase.
         * @param beta The @f$ \beta @f$ paramater for the Kaiser window.
         * @param mr The memory resource pointer.
         */
        Decimator(int factor, std::size_t num_channels, int num_taps = 16, double beta = 8.5, std::pmr::memory_resource* mr = std::pmr::get_default_resource());

        /**
         * @brief Reset the decimator.
         */
        void reset() noexcept;

        /**
         * @brief Push a frame of input samples into the decimator.
         *
         * Push a frame of input samples (1 sample per audio channel) into the
         * polyphase decimator for a specific phase.
         *
         * @param phase The phase for which to push the samples.
         * @param inputs The frame of input samples.
         */
        void push(int phase, std::span<const double> inputs) noexcept;

        /**
         * @brief Pull a frame of output sample from the decimator.
         *
         * Pull a frame of output samples (1 sample per audio channel) from the
         * polyphase decimator.
         *
         * @param outputs The frame of output samples.
         */
        void pull(std::span<double> outputs) const noexcept;

    private:
        int factor_;
        std::size_t num_channels_;
        int num_taps_;
        std::size_t write_pos_{0};

        AlignedVector<double> taps_;
        AlignedVector<double> history_;
    };

    /**
     * @brief Polyphase FIR Interpolator using a Kaiser window.
     *
     * Efficiently interpolate a signal by an integer factor using polyphase
     * decomposition in combination with a Kaiser window for a linear phase
     * response of the lowpass filter.
     */
    class Interpolator {
    public:
        /**
         * @brief Create a new interpolator instance.
         *
         * @param factor The interpolation factor.
         * @param num_channels The number of individual audio channels
         * @param num_taps The number of taps to use per phase.
         * @param beta The @f$ \beta @f$ paramater for the Kaiser window.
         * @param mr The memory resource pointer.
         */
        Interpolator(int factor, std::size_t num_channels, int num_taps, double beta = 8.5, std::pmr::memory_resource* mr = std::pmr::get_default_resource());

        /**
         * @brief Reset the interpolator.
         */
        void reset() noexcept;

        /**
         * @brief Push a frame of input samples into the inerpolator.
         *
         * Push a frame of input samples (1 sample per audio channel) into the
         * polyphase interpolator.
         *
         * @param inputs The frame of input samples.
         */
        void push(std::span<const double> inputs) noexcept;

        /**
         * @brief Pull a frame of output sample from the interpolator.
         *
         * Pull a frame of output samples (1 sample per audio channel) from the
         * polyphase interpolator for a specific phase.
         *
         * @param phase The phase for which to pull the samples.
         * @param outputs The frame of output samples.
         */
        void pull(int phase, std::span<double> outputs) const noexcept;

    private:
        int factor_;
        std::size_t num_channels_;
        int num_taps_;
        std::size_t write_pos_{0};

        AlignedVector<double> taps_;
        AlignedVector<double> history_;
    };

    /**
     * @brief Abstract base class for a concrete modal resonator implementation.
     */
    class ModalResonator {
    public:
        static constexpr double kFreqMax = 22050.0;

        ModalResonator(int dimension, const Specification& spec, SampleRate rate, std::pmr::memory_resource* mr = std::pmr::get_default_resource());
        ModalResonator(const ModalResonator&) = delete;
        ModalResonator(ModalResonator&&) = delete;

        virtual ~ModalResonator() = default;

        ModalResonator& operator=(const ModalResonator&) = delete;
        ModalResonator& operator=(ModalResonator&&) = delete;

        [[nodiscard]] int dimension() const noexcept { return dimension_; }
        [[nodiscard]] std::size_t num_modes() const noexcept { return omega_.size(); }
        [[nodiscard]] std::size_t max_modes() const noexcept { return spec_.max_modes; }
        [[nodiscard]] double sample_rate() const noexcept { return rate_.value; }

        [[nodiscard]] std::span<const double> omega() const noexcept { return omega_; }
        [[nodiscard]] std::span<const double> loss() const noexcept { return loss_; }

    protected:
        [[nodiscard]] double compute_omega_max() const noexcept;
        [[nodiscard]] double compute_omega(double beta2) const noexcept;
        [[nodiscard]] double compute_loss(double beta2) const noexcept;

        int dimension_;
        Specification spec_;
        SampleRate rate_;

        std::pmr::vector<double> omega_;
        std::pmr::vector<double> loss_;
        std::pmr::vector<double> beta2_;
    };

    /**
     * @brief 1D linear resonator model.
     *
     * Models a linear stiff string or thin bar under simply supported boundary
     * conditions.
     */
    class LinearResonator1D : public ModalResonator {
    public:
        static constexpr int kDimension = 1;

        /**
         * @brief Create a new 1D resonator instance.
         *
         * @param spec The 1D resonator specification.
         * @param rate The sample rate specification (@f$ \text{Hz} @f$).
         * @param mr The memory resource pointer.
         */
        LinearResonator1D(const Specification1D& spec, SampleRate rate, std::pmr::memory_resource* mr = std::pmr::get_default_resource());

        /**
         * @brief Evaluate the mass-normalised eigenfunction chi.
         *
         * Evaluates the function @f$ \chi @f$ at spatially scaled coordinates
         * within @f$ [0, 1] @f$.
         *
         * @param x The spatially scaled @f$ x @f$ coordinate in @f$ [0, 1] @f$.
         * @param chi The view of the data structure in which the result will be placed.
         */
        void evaluate_chi(double x, std::span<double> chi) const noexcept;

    private:
        void compute_modes();

        std::pmr::vector<double> mu_;
    };

    /**
     * @brief 2D linear resonator model.
     *
     * Models a linear thin plate or a membrane with stiffness under simply
     * supported boundary conditions.
     */
    class LinearResonator2D : public ModalResonator {
    public:
        static constexpr int kDimension = 2;

        /**
         * @brief Create a new 2D resonator instance.
         *
         * @param spec The 2D resonator specification.
         * @param rate The sample rate specification (@f$ \text{Hz} @f$).
         * @param mr The memory resource pointer.
         */
        LinearResonator2D(const Specification2D& spec, SampleRate rate, std::pmr::memory_resource* mr = std::pmr::get_default_resource());

        /**
         * @brief Evaluate the mass-normalised eigenfunction chi.
         *
         * Evaluates the function @f$ \chi @f$ at spatially scaled coordinates
         * within @f$ [0, 1]^2 @f$.
         *
         * @param x The spatially scaled @f$ x @f$ coordinate in @f$ [0, 1]^2 @f$.
         * @param y The spatially scaled @f$ y @f$ coordinate in @f$ [0, 1]^2 @f$.
         * @param chi The view of the data structure in which the result will be placed.
         */
        void evaluate_chi(double x, double y, std::span<double> chi) const noexcept;

    private:
        void compute_modes();
        [[nodiscard]] double compute_beta2_max() const noexcept;
        [[nodiscard]] std::pair<int, int> compute_m_max(double beta2_max) const noexcept;

        double eps_;
        std::pmr::vector<double> mu1_;
        std::pmr::vector<double> mu2_;
    };

    /**
     * @brief Mass-normalized (@f$ M = I @f$) modal network solver.
     *
     * Based on the model presented in "Real-Time Modal Synthesis of Nonlinearly
     * Interconnected Networks" by Michele Ducceschi, Stefan Bilbao and Craig J.
     * Webb (2023).
     */
    class Network {
    public:
        /**
         * @brief Create a new network instance.
         *
         * @param eps0 The gauge constant @f$ \epsilon_0 @f$.
         * @param sample_rate The original sample rate (@f$ \text{Hz} @f$).
         * @param oversample_factor The oversample factor.
         * @param mr The memory resource pointer.
         */
        explicit Network(double eps0 = 1e-3, double sample_rate = 44100.0, int oversample_factor = 1, std::pmr::memory_resource* mr = std::pmr::get_default_resource());

        /**
         * @brief Get the number of network connections.
         *
         * @return The number of network connections.
         */
        [[nodiscard]] std::size_t num_connections() const noexcept { return connections_.size(); }

        /**
         * @brief Get the number of inputs of the network.
         *
         * @return The number of inputs.
         */
        [[nodiscard]] std::size_t num_inputs() const noexcept { return inputs_.size(); }

        /**
         * @brief Get the number of outputs of the network.
         *
         * @return The number of outputs.
         */
        [[nodiscard]] std::size_t num_outputs() const noexcept { return outputs_.size(); }

        /**
         * @brief Add a ground connection (i.e. fixed reference frame).
         *
         * @param a The network element specification and connection point.
         * @param spring The spring acting as the connection.
         * @return Reference to this network instance.
         */
        Network& add_connection(Locatable a, Spring spring = {});

        /**
         * @brief Add a connection between two resonator network elements.
         *
         * @param a The first network element specification and connection point.
         * @param b The second network element specification and connection point.
         * @param Spring The spring acting as the connection.
         * @return Reference to this network instance.
         */
        Network& add_connection(Locatable a, Locatable b, Spring spring = {});

        /**
         * @brief Update the parameters of an existing connection.
         *
         * @param idx The index of the connection to update.
         * @param K The string's stiffness coefficient @f$ K @f$.
         * @param gamma The nonlinear exponent @f$ \gamma @f$.
         * @param beta The gap @f$ \beta @f$.
         */
        void update_connection(std::size_t idx, double K, double gamma, double beta) noexcept;

        /**
         * @brief Add an input.
         *
         * @param locatable The locatable denoting the input.
         * @param gain The gain multiplier for the input.
         * @return Reference to this network instance.
         */
        Network& add_input(Locatable locatable, double gain = 1.0);

        /**
         * @brief Add an output.
         *
         * @param locatable The locatable denoting the output.
         * @param gain The gain multiplier for the output.
         * @return Reference to this network instance.
         */
        Network& add_output(Locatable locatable, double gain = 1.0);

        /**
         * @brief Attempt to finalize the construction of the nework.
         *
         * @return The network status
         */
        [[nodiscard]] Status finalize();

        /**
         * @brief Reset the network.
         */
        void reset() noexcept;

        /**
         * @brief Compute the network outputs for the current time instance.
         *
         * Also updates the network state so it can be used in the computations
         * for the next time instance.
         */
        void tick(std::span<const double> inputs, std::span<double> outputs) noexcept;

        /**
         * @brief Process a block of input frames.
         *
         * @param inputs The block of input samples.
         * @param outputs The block in which to place the output samples.
         * @param num_frames The number of frames per block.
         */
        void process(std::span<const float* const> inputs, std::span<float* const> outputs, std::size_t num_frames) noexcept;
        void process(std::span<const double* const> inputs, std::span<double* const> outputs, std::size_t num_frames) noexcept;

    private:
        struct Node1D {
            std::size_t idx{0};
            double x{0.0};
        };

        struct Node2D {
            std::size_t idx{0};
            double x{0.0};
            double y{0.0};
        };

        using Node = std::variant<Node1D, Node2D>;

        struct Connection {
            Node a;
            std::optional<Node> b;
            Spring spring{};
        };

        struct ResolvedPort {
            Node target;
            double gain{1.0};
        };

        enum class StateSlice : std::uint8_t {
            C1 = 0,
            C2,
            Mp1,
            Mp2,
            Q,
            Qm1,
            Vq,
            V,
            A,
            D,
            Fe,
            NumStateSlices
        };

        [[nodiscard]] double* state_ptr(StateSlice slice) noexcept {
            return std::assume_aligned<kSimdAlignment>(
                state_.data() + std::to_underlying(slice) * padded_modes_
            );
        }

        [[nodiscard]] const double* state_ptr(StateSlice slice) const noexcept {
            return std::assume_aligned<kSimdAlignment>(
                state_.data() + std::to_underlying(slice) * padded_modes_
            );
        }

        [[nodiscard]] double* y(std::size_t i) noexcept {
            return std::assume_aligned<kSimdAlignment>(y_.data() + i * padded_modes_);
        }

        [[nodiscard]] const double* y(std::size_t i) const noexcept {
            return std::assume_aligned<kSimdAlignment>(y_.data() + i * padded_modes_);
        }

        [[nodiscard]] double* pi(std::size_t i) noexcept {
            return std::assume_aligned<kSimdAlignment>(pi_.data() + i * padded_modes_);
        }

        [[nodiscard]] const double* pi(std::size_t i) const noexcept {
            return std::assume_aligned<kSimdAlignment>(pi_.data() + i * padded_modes_);
        }

        [[nodiscard]] double* po(std::size_t i) noexcept {
            return std::assume_aligned<kSimdAlignment>(po_.data() + i * padded_modes_);
        }

        [[nodiscard]] const double* po(std::size_t i) const noexcept {
            return std::assume_aligned<kSimdAlignment>(po_.data() + i * padded_modes_);
        }

        template <typename T, typename ...Args>
        std::unique_ptr<ModalResonator, PmrDeleter<ModalResonator>> make_element(Args&&... args) {
            auto* raw = static_cast<T*>(mr_->allocate(sizeof(T), alignof(T)));

            try {
                return {
                    std::construct_at(raw, std::forward<Args>(args)..., mr_),
                    PmrDeleter<ModalResonator>{mr_, sizeof(T), alignof(T)}
                };
            } catch (...) {
                mr_->deallocate(raw, sizeof(T), alignof(T));

                throw;
            }
        }

        template <typename Spec>
        [[nodiscard]] std::size_t get_or_add_element(const Spec& spec);
        [[nodiscard]] Node resolve(Locatable1D locatable);
        [[nodiscard]] Node resolve(Locatable2D locatable);
        [[nodiscard]] Node resolve(Locatable locatable);

        std::optional<std::size_t> compute_offsets();
        void compute_coefficients();
        void build_matrices();
        void reset_state() noexcept;
        void tick_internal(std::span<const double> inputs, std::span<double> outputs) noexcept;
        void tick_oversampled(std::span<const double> inputs, std::span<double> outputs) noexcept;
        void sav_advance() noexcept;
        void linear_advance() noexcept;

        template <std::floating_point Sample>
        void process_impl(std::span<const Sample* const> inputs, std::span<Sample* const> outputs, std::size_t num_frames) noexcept;

        double eps0_{1e-3};
        SampleRate rate_;
        SampleRate oversampled_rate_;
        int oversample_factor_{1};
        std::pmr::memory_resource* mr_;

        std::pmr::unordered_map<const void*, std::size_t> spec_map_;
        std::pmr::vector<std::unique_ptr<ModalResonator, PmrDeleter<ModalResonator>>> elements_;
        std::pmr::vector<Connection> connections_;
        std::pmr::vector<std::pair<std::size_t, std::size_t>> offsets_;

        std::pmr::vector<ResolvedPort> inputs_;
        std::pmr::vector<ResolvedPort> outputs_;

        std::size_t total_modes_{0};
        std::size_t padded_modes_{0};
        double psi_{0.0};

        AlignedVector<double> state_;

        AlignedVector<double> y_;       // The @f$ M \times N_c @f$ matrix @f$ Y @f$, arranged as a vector of @f$ N_c @f$ stacked columns
        AlignedVector<double> k_;       // The size @f$ N_c @f$ vector of spring stiffness coefficients @f$ K^{( \nu )} @f$
        AlignedVector<double> kn_;      // The size @f$ N_c @f$ vector normalization and stiffness scaling coefficient @f$ \frac{K^{( \nu )}}{\gamma^{( \nu )} + 1} @f$
        AlignedVector<double> gamma_;   // The size @f$ N_c @f$ vector of nonlinear exponents @f$ \gamma^{( \nu )} @f$
        AlignedVector<double> beta_;    // The size @f$ N_c @f$ vector gap @f$ \beta^{( \nu )} @f$
        AlignedVector<double> g_;       // The size @f$ N_c @f$ vector @f$ g^{( \nu )} = \frac{\partial \psi}{\partial \eta^{( \nu )}} @f$
        AlignedVector<double> pi_;      // The @f$ M \times N_i @f$ inpit projection matrix @f$ P_i @f$, arranged as a vector of @f$ N_i @f$ stacked columns
        AlignedVector<double> po_;      // The @f$ N_o \times M @f$ output projection matrix @f$ P_o @f$, arranged as a vector of @f$ N_o @f$ stacked columns

        std::pmr::vector<double> block_inputs_;
        std::pmr::vector<double> block_outputs_;
        std::pmr::vector<double> oversampled_inputs_;
        std::pmr::vector<double> oversampled_outputs_;
        std::optional<Interpolator> interpolator_;
        std::optional<Decimator> decimator_;
    };

} // namespace pmlib
