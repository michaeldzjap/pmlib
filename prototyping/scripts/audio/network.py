"""Modal network audio render."""

import wave

import numpy as np
import numpy.typing as npt
from pmlib.core import Unit
from pmlib.modal.networks import Connection, Network, Point, Spring, Tap
from pmlib.modal.resonators import LinearResonator1D, LinearResonator2D, ModalResonator

# Global parameters
SR = 44100  # sample rate (Hz)
M = 4 # oversample factor
SRO = SR * M

Unit.sample_rate(SRO)

duration = 6.0  # simulation duration (s)
elements: list[ModalResonator] = [
    LinearResonator1D(
        gamma=110.0, kappa=0.3, sigma0=1.2, sigma1=3e-5, M=0.0023, max_modes=150
    ),
    LinearResonator2D(
        gamma=0.0,
        kappa=43.0,
        sigma0=0.8,
        sigma1=8e-7,
        M=0.75,
        eps=1.45,
        max_modes=1200,
    ),
]
connections = [
    Connection(
        connectables=[
            Point(element_index=0, coords=(0.92,)),
            Point(element_index=1, coords=(0.33, 0.37)),
        ],
        spring=Spring(K=5e7, gamma=2.2, beta=0.006),
    ),
    # Connection(
    #     connectables=[
    #         Point(element_index=0, coords=(0.12,)),
    #     ],
    #     spring=Spring(K=2e6, gamma=1.5, beta=2e-4),
    # ),
]
inputs = [Tap(element_index=0, coords=(0.27,), gain=1.0)]
outputs = [
    [
        Tap(element_index=0, coords=(0.45,), gain=0.15),
        Tap(element_index=1, coords=(0.28, 0.65), gain=0.85),
    ],
    [
        Tap(element_index=0, coords=(0.55,), gain=0.15),
        Tap(element_index=1, coords=(0.74, 0.35), gain=0.85),
    ],
]

network = Network(
    elements=elements,
    connections=connections,
    inputs=inputs,
    outputs=outputs,
)

# Derived parameters
N = int(SRO * duration)
out = np.zeros((2, N), dtype=np.float64)

def save_wav(
    filename: str,
    audio: npt.NDArray[np.float64],
    target: float = 0.0,
) -> None:
    """
    Saves mono (N,) or multi-channel (C, N) float64 audio to 16-bit PCM WAV,
    preserving relative inter-channel balance when normalizing.
    """
    signal = np.atleast_2d(audio)
    signal -= np.mean(signal, axis=1, keepdims=True)

    peak = np.max(np.abs(signal))

    if peak > 0.0:
        signal *= (10.0 ** (target / 20.0)) / peak

    interleaved = np.clip(np.round(signal.T * 32767.0), -32768, 32767).astype(np.int16)

    with wave.open(filename, "wb") as file:
        file.setnchannels(signal.shape[0])
        file.setsampwidth(2)
        file.setframerate(SR)
        file.writeframes(interleaved.tobytes())


def downsample(audio: npt.NDArray[np.float64], factor: int, taps: int = 32, beta: float = 9.0) -> npt.NDArray[np.float64]:
    """
    Linear phase Kaiser windowed sinc polyphase FIR decimator for (C, N) or (N,)
    audio. Provides >90 dB stopband attenuation at default settings with exact
    group delay alignment.
    """
    if factor == 1:
        return audio

    if factor < 1:
        raise ValueError("Downsample factor must be equal or greater than 1.")

    signal = np.atleast_2d(audio)
    num_channels, ni = signal.shape
    no = ni // factor
    signal = signal[:, : no * factor]

    # Design prototype lowpass FIR filter with cutoff at 0.45 * SR = 0.90 * (SR / 2)
    num_taps = (factor * taps) | 1
    lenh = (num_taps - 1) // 2
    n = np.arange(num_taps, dtype=np.float64) - lenh

    fcn = 0.45 / factor # Normalized to SR * M = 1.0
    h = 2.0 * fcn * np.sinc(2.0 * fcn * n) * np.kaiser(num_taps, beta)
    h /= np.sum(h)

    # Pad symmetric group delay so output phase aligns with t = 0
    padded = np.pad(signal, ((0, 0), (lenh, lenh)), mode="constant")

    # Polyphase decomposition: evaluate output only at multiples of factor
    out = np.zeros((num_channels, no), dtype=np.float64)

    for p in range(factor):
        hp = h[p::factor]
        sub = padded[:, p::factor]
        windows = np.lib.stride_tricks.sliding_window_view(sub, len(hp), axis=1)
        out += windows[:, :no, :] @ hp

    return out[0] if audio.ndim == 1 else out


for n in range(N):
    t = n / SRO
    fe = 15.0 * (np.sin(np.pi * t / 0.0005) ** 2) if 0.0 <= t <= 0.0005 else 0.0

    out[:, n] = network.tick(np.array([fe]))

downsampled = downsample(out, factor=M)

save_wav("storage/audio/output.wav", downsampled)
