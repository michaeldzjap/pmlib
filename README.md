# pmlib

[![CI](https://github.com/michaeldzjap/pmlib/actions/workflows/ci.yml/badge.svg)](https://github.com/michaeldzjap/pmlib/actions/workflows/ci.yml)
[![Changelog](https://github.com/michaeldzjap/pmlib/actions/workflows/changelog.yml/badge.svg)](https://github.com/michaeldzjap/pmlib/actions/workflows/changelog.yml)
[![C++23](https://shields.io/badge/C%2B%2B-23-blue.svg)](https://cppreference.com/w/cpp/23)
[![License: GPL v3](https://shields.io/badge/License-MIT-yellow.svg)](https://opensource.org/licenses/MIT)

A physical modelling library for building nonlinearly interconnected resonator networks written in modern C++ with ports to various audio platforms (e.g. SuperCollider).

Version 2 of _pmlib_ is largely based on the model presented in the paper ["Real-Time Modal Synthesis of Nonlinearly Interconnected Networks"](https://mdphys.org/PDF/dafxModes_2023.pdf) (2023), by authors M. Duccheschi, S.Bilbao & C.J. Webb.

---

## Features

* **Stable Nonlinear Solver:** Utilizing the Scalar Auxiliary Variable (SAV) approach allows for explicit updates in time and ensures simulations remain stable, even under highly nonlinear connection conditions.
* **1D & 2D Modal Resonators:**
  * **1D (`LinearResonator1D`):** Ideal strings, stiff strings, and Euler–Bernoulli bars under simply supported boundary conditions.
  * **2D (`LinearResonator2D`):** Rectangular membranes and Kirchhoff thin plates with configurable aspect ratio (ε) under simply supported boundary conditions.
* **Arbitrary Coupling Topologies:** Connect any number of 1D and 2D resonators to rigid boundaries / fixed reference frames or to each other using a nonlinear spring type connection.
* **Built-In Polyphase Oversampling:** Reduce aliasing under highly nonlinear connection conditions using Kaiser-windowed FIR interpolation and decimation.
* **SuperCollider Host (`PMNetwork`):** Full `scsynth` and `supernova` (`SUPERNOVA=ON`) plugin support with a declarative `sclang` class library and documentation containing various examples.

---

## Repository Structure

```text
pmlib/
├── core/                  # Header + implementation of the core engine
├── hosts/
│   └── supercollider/     # SuperCollider UGen (PMLibUGens), sclang classes, tests & help files
├── tests/                 # Catch2 v3 C++ unit test suite
├── CMakeLists.txt         # Root CMake configuration
├── CMakePresets.json      # Preset workflows for building, testing & code quality
└── cliff.toml             # Conventional Commits changelog configuration
```

---

## Building & Testing

`pmlib` uses CMake 3.25+ presets for all developer and CI workflows.

### Core C++ Library & Unit Tests

```bash
# Configure, build, and run Catch2 tests (Debug with ASan / UBSan)
cmake --workflow --preset debug

# Configure, build, and run Catch2 tests (Release with native SIMD)
cmake --workflow --preset release

# Formatting and static analysis
cmake --workflow --preset format-check
cmake --workflow --preset lint
```

### SuperCollider UGen

Set `SC_PATH` to a local clone of the SuperCollider source tree (matching your installed SuperCollider version), then build and install the extension into your user `Extensions` directory:

```bash
export SC_PATH=/path/to/supercollider
cmake --workflow --preset supercollider
```

To build with **Supernova** multi-core support (`PMLibUGens_supernova`):

```bash
cmake --preset supercollider -DSUPERNOVA=ON
cmake --build --preset supercollider
cmake --install build/supercollider
```

Run the headless `sclang` unit test suite (assuming `sclang` is in your path):

```bash
sclang hosts/supercollider/sc/run_tests.scd
```

---

## Usage Examples

### C++ Core API

Simple example of a string connected to a plate via a nonlinear stiff spring. The string is excited and the velocity of the plate's displacement is picked up at two separate locations, producing a stereo output.

```cpp
#include "pmlib.hpp"
#include <array>

int main() {
    pmlib::Specification1D string{.gamma = 110.0, .kappa = 0.05, .max_modes = 48};
    pmlib::Specification2D plate{.gamma = 0.0, .kappa = 23.0, .eps = 1.4, .max_modes = 120};

    pmlib::Network network(/*eps0=*/1e-3, /*sample_rate=*/48000.0, /*oversample_factor=*/2);

    network.add_connection(string.at(0.85), plate.at(0.32, 0.44), pmlib::Spring{.K = 20000.0, .gamma = 1.5, .beta = 0.0})
       .add_input(string.at(0.39), /*gain=*/1.0)
       .add_output(plate.at(0.25, 0.75), /*gain=*/2.0)
       .add_output(plate.at(0.78, 0.30), /*gain=*/2.0);

    if (network.finalize() != pmlib::Status::Ok) {
        return 1;
    }

    std::array<double, 1> in{12.0};
    std::array<double, 2> out{0.0, 0.0};

    network.tick(in, out);

    return 0;
}
```

### SuperCollider

Define the same network in SuperCollider as:

```supercollider
(
var string = PMResonator1D(gamma: 110.0, kappa: 0.08, sigma0: 0.5, sigma1: 0.0002, maxModes: 64);
var plate = PMResonator2D(gamma: 0.0, kappa: 23.0, sigma0: 0.9, sigma1: 0.0005, eps: 1.4, maxModes: 140);

var def = PMNetworkDef.new
    .addConnection(string.at(0.85), plate.at(0.32@0.44), PMSpring(k: 20000, gamma: 1.5))
    .addInput(string.at(0.39), 1.0)
    .addOutput(plate.at(0.25@0.75), 2.0)
    .addOutput(plate.at(0.78@0.30), 2.0);

SynthDef(\network, { |out = 0, amp = 1.0, force = 12, excFreq = 0.2, gate = 1|
    var exc = EnvGen.ar(Env.perc(0.0001, 0.0003), Impulse.kr(excFreq)) * force;
    var sig = PMNetwork.ar(def, exc, oversample: 2);
    var env = EnvGen.kr(Env.asr(0.005, 1.0, 0.1), gate, doneAction: Done.freeSelf);

    Out.ar(out, LeakDC.ar(sig, mul: amp * env).tanh);
}).add;
)

x = Synth(\network);

x.set(\gate, 0);
```

---

## FAQ

### What are the differences between v1 and v2?

There are quite a lot actually. Conceptually, v2 is not that much different from v1: a tool for assembling networks of interconnected 1D and 2D resonators. The only difference here is that whereas in v1, connections between network elements were always of a rigid type. In v2 the connections between network elements take the form of (non)linear springs with an optionally gap between the spring and the connecting elements. Due to this nonlinear spring connection v2 allows for a much wider range of sounds.

From a numerical perspective v1 and v2 are also quite different. V1 used a hybrid finite difference / modal approach. The complete network (resonator elements and connections) was discretised using finite differences from which all modal coordinates were extracted after employing a similarity transformation[^1]. V2 uses a different, more modern and numerically robust approach[^2].

Lastly, codewise v1 and v2 are also quite different. V1 used a very inneficient _SuperCollider_ -> _Python_ -> _SuperCollider_ process: the network was assembled in SuperCollider, the modal coefficients where then computed offline in _Python_ and written to a _JSON_ file, which then finally were parsed by _SuperCollider_ in order to simulate the network in real-time. In v2 all numerical computations and real-time simulation are done in _C++_. Because the core implementation is written in plain _C++23_ it is easy to interface with different audio platforms by writing specific host adapters / ports that target the core module. Currently, only a _SuperCollider_ port exists, but it would be relatively easy to add a port for _Pure Data_ or even a _VST_.

### Are v1 and v2 compatible?

No. First of all, the API has changed significantly, so v1 network configurations won't work in v2. Second of all, porting the elements of a v1 network configuration to a v2 network configuration most likely won't result in the same results sonically speaking. Mainly because the connection type is different (rigid vs. nonlinear spring), but also because v1 most likely contained inaccuracies with regards to the numerical implementation.

### Does v2 have any limitations?

No. In theory you could combine arbitrary complex networks with as many connections and inputs and outputs as you want, as long as there exists at least 1 connection between either 2 network elements or a network element and a fixed reference frame. The only practical limitation are computing resources. Eventhough v2 is considerably more computationally efficient than v1, physical modelling inherently just is quite a computationally demanding process, especially for real-time purposes at typical audio sample rates. 

### Why can't I choose between different boundary conditions anymore in v2?

In v1 you had the choice between 3 different boundary conditions. In v2 there is only 1 type of boundary condition: simply supported. The main reason for this is that simply supported boundary conditions translate to simple sinusiodal modal shapes and hence, makes it possible to compute all modal coordinates directly without having to rely on complex numerical solvers that otherwise would negatively impact computation times. Sonically, the impact of this is minimal.

---

## Contributing & Commits

This repository uses [Conventional Commits](https://conventionalcommits.org) (`feat:`, `fix:`, `perf:`, `docs:`, `test:`, `ci:`, `build:`, `refactor:`) enforced by `commitlint` in CI and automatically rendered into `CHANGELOG.md` via [git-cliff](https://git-cliff.org).

---

## License

`pmlib` is licensed under the MIT License. See `LICENSE` for details.

[^1]: "Exploring the Creative Potential of Physically Inspired Sound Synthesis" (2015), M.J. Dzjaparidze

[^2]: "Real-Time Modal Synthesiss of Nonlinearly Interconnected Networks" (2023), M. Ducceschi, S. Bilbao, C.J. Webb
