#include "SC_PlugIn.h"
#include "pmlib.hpp"

#include <bit>
#include <cstddef>
#include <cstdint>
#include <limits>
#include <memory>
#include <memory_resource>
#include <new>

static InterfaceTable* ft;

namespace {

    class SCWorldMemoryResource final : public std::pmr::memory_resource {
    public:
        explicit SCWorldMemoryResource(World* world) noexcept : world_(world) {}

    protected:
        static constexpr std::size_t kSCNativeAlign = 16;

        void* do_allocate(std::size_t bytes, std::size_t alignment) override {
            if (alignment <= kSCNativeAlign) {
                void* raw = RTAlloc(world_, bytes);

                if (! raw) {
                    throw std::bad_alloc();
                }

                return raw;
            }

            if (! std::has_single_bit(alignment) || bytes > std::numeric_limits<std::size_t>::max() - alignment - sizeof(void*)) {
                throw std::bad_array_new_length();
            }

            const std::size_t total = bytes + alignment + sizeof(void*);
            void* raw = RTAlloc(world_, total);

            if (! raw) {
                throw std::bad_alloc();
            }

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
        AddElement1D = 1,           // [1, gamma, kappa, sigma0, sigma1, mass, maxModes]
        AddElement2D = 2,           // [2, gamma, kappa, sigma0, sigma1, mass, eps, maxModes]
        AddConnection1D = 3,        // [3, elem, x, K, gamma, beta]
        AddConnection2D = 4,        // [4, elem, x, y, K, gamma, beta]
        AddConnection1D1D = 5,      // [5, elemA, xa, elemB, xb, K, gamma, beta]
        AddConnection1D2D = 6,      // [6, elemA, xa, elemB, xb, yb, K, gamma, beta]
        AddConnection2D1D = 7,      // [7, elemA, xa, ya, elemB, xb, K, gamma, beta]
        AddConnection2D2D = 8,      // [8, elemA, xa, ya, elemB, xb, yb, K, gamma, beta]
        AddInput1D = 9,             // [9, elem, x, gain]
        AddInput2D = 10,            // [10, elem, x, y, gain]
        AddOutput1D = 11,           // [11, elem, x, gain]
        AddOutput2D = 12,           // [12, elem, x, y, gain]
    };

} // namespace

struct Network : public Unit {
    bool constructed = false;
    SCWorldMemoryResource* mr = nullptr;
    std::unique_ptr<pmlib::Network, pmlib::PmrDeleter<pmlib::Network>> network;

    std::size_t num_inputs = 0;
    std::size_t num_outputs = 0;
    std::size_t num_connections = 0;

    pmlib::AlignedVector<double> in;
    pmlib::AlignedVector<double> out;
};
