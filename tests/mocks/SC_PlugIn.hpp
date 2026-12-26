#pragma once

#include <cstddef>
#include <cstdint>
#include <cstdlib>
#include <cstring>

#ifdef _WIN32
#include <malloc.h>
#endif

using uint32 = std::uint32_t;

struct World {
    double sampleRate{48000.0};
    int bufLength{64};
};

struct InterfaceTable {};

inline void* RTAlloc(World*, std::size_t size) noexcept {
    // SuperCollider guarantees 16-byte alignment from RTAlloc
    const std::size_t padded = (size + 15) & ~std::size_t{15};
    const std::size_t allocSize = padded == 0 ? 16 : padded;

#ifdef _WIN32
    return _aligned_malloc(allocSize, 16);
#else
    return std::aligned_alloc(16, allocSize);
#endif
}

inline void RTFree(World*, void* ptr) noexcept {
#ifdef _WIN32
    _aligned_free(ptr);
#else
    std::free(ptr);
#endif
}

inline void Clear(int numSamples, float* out) noexcept {
    if (out && numSamples > 0) {
        std::memset(out, 0, static_cast<std::size_t>(numSamples) * sizeof(float));
    }
}

struct Unit;
using UnitCalcFunc = void (*)(Unit*, int);

struct Unit {
    World* mWorld;
    UnitCalcFunc mCalcFunc;
    const float* const* mInBuf;
    float* const* mOutBuf;
    uint32 mNumInputs;
    uint32 mNumOutputs;
};

class SCUnit : public Unit {
public:
    SCUnit() noexcept {} // Do NOT zero Unit fields; scsynth populates them before placement-new

    [[nodiscard]] uint32 numInputs() const noexcept { return mNumInputs; }
    [[nodiscard]] uint32 numOutputs() const noexcept { return mNumOutputs; }
    [[nodiscard]] double sampleRate() const noexcept { return mWorld ? mWorld->sampleRate : 44100.0; }

    [[nodiscard]] const float* in(uint32 idx) const noexcept { return mInBuf[idx]; }
    [[nodiscard]] float* out(uint32 idx) const noexcept { return mOutBuf[idx]; }
    [[nodiscard]] float in0(uint32 idx) const noexcept { return mInBuf[idx][0]; }

    template <typename UnitType, void (UnitType::*CalcMethod)(int)>
    void set_calc_function() noexcept {
        mCalcFunc = [](Unit* unit, int inNumSamples) {
            (static_cast<UnitType*>(unit)->*CalcMethod)(inNumSamples);
        };

        (static_cast<UnitType*>(this)->*CalcMethod)(1);
    }
};

template <typename UnitType>
void registerUnit(InterfaceTable*, const char*) noexcept {}

#define PluginLoad(name) extern "C" void name##_Load(InterfaceTable* inTable)
