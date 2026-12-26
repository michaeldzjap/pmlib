#pragma once

#include "SC_PlugIn.hpp"
#include "pmlib.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory_resource>
#include <new>
#include <optional>
#include <ranges>
#include <utility>
#include <vector>

extern InterfaceTable* ft;

namespace pmlib_ugens {

    class SCWorldMemoryResource final : public std::pmr::memory_resource {
    public:
        explicit SCWorldMemoryResource(World* world) noexcept : world_(world) {}

    protected:
        static constexpr std::size_t kSCNativeAlign = 16;

        void* do_allocate(std::size_t bytes, std::size_t alignment) override {
            if (alignment <= kSCNativeAlign) {
                void* raw = RTAlloc(world_, bytes);

                if (! raw) throw std::bad_alloc();

                return raw;
            }

            if (! std::has_single_bit(alignment) ||
                bytes > std::numeric_limits<std::size_t>::max() - alignment - sizeof(void*)) {
                throw std::bad_array_new_length();
            }

            const std::size_t total = bytes + alignment + sizeof(void*);
            void* raw = RTAlloc(world_, total);

            if (! raw) throw std::bad_alloc();

            const std::uintptr_t addr = reinterpret_cast<std::uintptr_t>(raw) + sizeof(void*);
            const std::uintptr_t aligned = (addr + (alignment - 1)) & ~(alignment - 1);

            reinterpret_cast<void**>(aligned)[-1] = raw;

            return reinterpret_cast<void*>(aligned);
        }

        void do_deallocate(void* p, std::size_t /* bytes */, std::size_t alignment) noexcept override {
            if (! p) return;

            if (alignment <= kSCNativeAlign) {
                RTFree(world_, p);

                return;
            }

            void* raw = reinterpret_cast<void**>(p)[-1];

            RTFree(world_, raw);
        }

        bool do_is_equal(const std::pmr::memory_resource& other) const noexcept override {
            if (const auto* sc = dynamic_cast<const SCWorldMemoryResource*>(other)) {
                return world_ == sc->world_;
            }

            return false;
        }

    private:
        World* world_;
    };

    enum class Opcode : int {
        Specification1D = 1,    // [1, gamma, kappa, sigma0, sigma1, mass, maxModes]
        Specification2D,        // [2, gamma, kappa, sigma0, sigma1, mass, eps, maxModes]
        Connection1D,           // [3, elem, x, K, gamma, beta]
        Connection2D,           // [4, elem, x, y, K, gamma, beta]
        Connection1D1D,         // [5, elemA, xa, elemB, xb, K, gamma, beta]
        Connection1D2D,         // [6, elemA, xa, elemB, xb, yb, K, gamma, beta]
        Connection2D1D,         // [7, elemA, xa, ya, elemB, xb, K, gamma, beta]
        Connection2D2D,         // [8, elemA, xa, ya, elemB, xb, yb, K, gamma, beta]
        Input1D,                // [9, elem, x, gain]
        Input2D,                // [10, elem, x, y, gain]
        Output1D,               // [11, elem, x, gain]
        Output2D,               // [12, elem, x, y, gain]
    };

    inline constexpr int kMinOpcode = std::to_underlying(Opcode::Specification1D);
    inline constexpr int kMaxOpcode = std::to_underlying(Opcode::Output2D);

    [[nodiscard]] consteval std::size_t operand_count(Opcode op) {
        switch (op) {
            case Opcode::Specification1D: return 6;
            case Opcode::Specification2D: return 7;
            case Opcode::Connection1D: return 5;
            case Opcode::Connection2D: return 6;
            case Opcode::Connection1D1D: return 7;
            case Opcode::Connection1D2D: return 8;
            case Opcode::Connection2D1D: return 8;
            case Opcode::Connection2D2D: return 9;
            case Opcode::Input1D: return 3;
            case Opcode::Input2D: return 4;
            case Opcode::Output1D: return 3;
            case Opcode::Output2D: return 4;
        }

        throw "Unknown Opcode";
    }

    [[nodiscard]] consteval std::size_t min_instruction_size() {
        std::size_t minOps = std::numeric_limits<std::size_t>::max();

        for (int i = kMinOpcode; i <= kMaxOpcode; ++i) {
            minOps = std::min(minOps, operand_count(static_cast<Opcode>(i)));
        }

        return 1 + minOps;
    }

    inline constexpr std::size_t kMinInstructionSize = min_instruction_size();

    class Network final : public SCUnit {
    public:
        using Specification = std::variant<pmlib::Specification1D, pmlib::Specification2D>;

        Network() noexcept;

        void next(int inNumSamples) noexcept;

    private:
        static constexpr std::size_t kHeaderSize = 4;
        static constexpr std::size_t kMinInstructionSize = 4; // shortest instruction: opcode + 3 operands (kInput1D / kOutput1D)

        [[nodiscard]] bool initialize();
        [[nodiscard]] bool parse_bytecode(std::size_t bytecodeSize);

        SCWorldMemoryResource mr_;
        pmlib::Network network_;

        std::pmr::vector<Specification> specs_;

        std::size_t audioStart_{kHeaderSize};
        std::size_t numAudioInputs_{0};
        bool ready_{false};
    };

} // namespace pmlib_ugens
