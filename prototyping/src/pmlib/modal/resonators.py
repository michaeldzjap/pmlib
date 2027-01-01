"""Modal resonator definitions."""

from abc import ABC, abstractmethod
from collections.abc import Sequence
from math import ceil, floor

import numpy as np
import numpy.typing as npt

from ..resonators import Resonator


class ModalResonator(Resonator, ABC):
    """
    Abstract base class from which all concrete modal resonator classes inherit.
    """

    _freq_max = 22050.0 # Largest frequency (Hz)

    def __init__(
        self,
        gamma: float = 200,
        kappa: float = 1,
        sigma0: float = 1,
        sigma1: float = 1,
        M: float = 0.01,
        max_modes: int = 150,
    ):
        super().__init__(gamma, kappa, sigma0, sigma1, M)

        self.max_modes = max_modes
        self._Mm1 = 1.0 / np.sqrt(M)

        self._omega, self._beta2, self._mu, self._C, self._num_modes = (
            self._compute_modes()
        )

        self._check_modes()

    @classmethod
    def _compute_omega_max(cls) -> float:
        return min((2.0 / cls._k) * 0.99, 2.0 * np.pi * cls._freq_max)

    @property
    def max_modes(self) -> int:
        return self._max_modes

    @max_modes.setter
    def max_modes(self, max_modes: int):
        if max_modes <= 0:
            raise ValueError("Max modes must be strictly positive.")

        self._max_modes = max_modes

    @property
    def omega(self) -> npt.NDArray[np.float64]:
        return self._omega

    @property
    def C(self) -> npt.NDArray[np.float64]:
        return self._C

    @property
    def num_modes(self) -> int:
        return self._num_modes

    def evaluate_chi(self, coords: Sequence[float]) -> npt.NDArray[np.float64]:
        r"""Evaluate the mass-normalised eigenfunction chi at spatially scaled coordinates.

        Evaluates the function :math:`\chi` at coordinates within :math:`[0, 1]^{\alpha}`.

        Parameters
        ----------
        coords : array_like
            The spatially scaled coordinates in :math:`[0, 1]^{\alpha}`.

        Raises
        ------
        ValueError
            If the number of coordinates does not match the dimension.

        Returns
        -------
        ndarray
            The eigenfunction :math:`\chi` evaluated at the given coordinates.
        """
        if len(coords) != self.DIMENSION:
            raise ValueError(
                f"Expected {self.DIMENSION}D coordinates, received {len(coords)}D instead."
            )

        # Eq. (9)
        chi = np.full(
            self.num_modes,
            self._Mm1 * (2.0 ** (0.5 * self.DIMENSION)),
            dtype=np.float64,
        )

        for k, x in enumerate(coords):
            chi *= np.sin(self._mu[:, k] * np.pi * x)

        return chi

    @abstractmethod
    def _compute_modes(
        self,
    ) -> tuple[
        npt.NDArray[np.float64],
        npt.NDArray[np.float64],
        npt.NDArray[np.float64],
        npt.NDArray[np.float64],
        int,
    ]:
        pass

    def _compute_omega(self, beta2: npt.NDArray[np.float64]) -> npt.NDArray[np.float64]:
        return np.sqrt((self.gamma**2) * beta2 + (self.kappa**2) * (beta2**2))  # Eq. (11)

    def _compute_C(self, beta2: npt.NDArray[np.float64]) -> npt.NDArray[np.float64]:
        return 2.0 * (self.sigma0 + self.sigma1 * beta2)

    def _sort_modes(
        self,
        omega: npt.NDArray[np.float64],
        beta2: npt.NDArray[np.float64],
        mu: npt.NDArray[np.float64],
        c: npt.NDArray[np.float64],
    ) -> tuple[npt.NDArray[np.float64], ...]:
        order = np.argsort(omega)  # Sort modes in ascending order

        omega = omega[order]
        beta2 = beta2[order]
        mu = mu[order]
        c = c[order]

        return omega, beta2, mu, c

    def _cap_modes(
        self,
        omega: npt.NDArray[np.float64],
        C: npt.NDArray[np.float64],
    ) -> npt.NDArray[np.bool]:
        return (omega < self._compute_omega_max()) & (self._kh * C < 0.999)

    def _check_modes(self) -> None:
        if self.num_modes == 0:
            raise ValueError(
                "No valid modes remain below the Nyquist / damping stability limits."
            )


class LinearResonator1D(ModalResonator):
    r"""A concrete implementation of a one dimensional linear resonator.

    Parameters
    ----------
    gamma : float, default=200.0
        The spatially scaled wave speed :math:`\gamma = \frac{c}{L}` (:math:`\text{s}^{-1}`).
    kappa : float, default=1.0
        The spatially scaled stiffness coefficient :math:`\kappa = \sqrt{\frac{EI}{\rho A L^4}}` (:math:`\text{s}^{-1}`).
    sigma0 : float, default=1.0
        The frequency independent damping constant :math:`\sigma_0` (:math:`\text{s}^{-1}`).
    sigma1 : float, default=1.0
        The frequency dependent damping constant :math:`\sigma_1` (:math:`\text{s}^{-1}`).
    M : float, default=0.01
        The total mass :math:`M` (:math:`\text{kg}`) of the resonator (for physical impedance scaling).
    max_modes : int, default=150
        The maximum number of modes to retain.
    """

    DIMENSION = 1

    def _compute_modes(
        self,
    ) -> tuple[
        npt.NDArray[np.float64],
        npt.NDArray[np.float64],
        npt.NDArray[np.float64],
        npt.NDArray[np.float64],
        int,
    ]:
        mu = np.arange(1, self.max_modes + 1, dtype=np.float64)
        beta2 = (mu * np.pi) ** 2
        mu = mu[:, None]

        omega, beta2, mu, C = self._sort_modes(
            self._compute_omega(beta2),
            beta2,
            mu,
            self._compute_C(beta2),
        )

        valid = self._cap_modes(omega, C)

        omega = omega[valid]

        return (
            omega,
            beta2[valid],
            mu[valid],
            C[valid],
            len(omega),
        )


class LinearResonator2D(ModalResonator):
    r"""A concrete implementation of a two dimensional linear resonator.

    Parameters
    ----------
    gamma : float, default=200.0
        The spatially scaled wave speed :math:`\gamma = \frac{c}{\sqrt{L_x L_y}}` (:math:`\text{s}^{-1}`).
    kappa : float, default=1.0
        The spatially scaled stiffness coefficient :math:`\kappa = \sqrt{\frac{D}{\rho H (L_x L_y)^2}}` (:math:`\text{s}^{-1}`).
    sigma0 : float, default=1.0
        The frequency independent damping constant :math:`\sigma_0` (:math:`\text{s}^{-1}`).
    sigma1 : float, default=1.0
        The frequency dependent damping constant :math:`\sigma_1` (:math:`\text{s}^{-1}`).
    M : float, default=0.01
        The total mass :math:`M` (:math:`\text{kg}`) of the resonator (for physical impedance scaling).
    eps : float, default=1.0
        The aspect ratio :math:`\epsilon = \frac{L_x}{L_y}`.
    max_modes : int, default=150
        The maximum number of modes to retain.

    Raises
    ------
    ValueError
        If `eps` is not strictly positive.
    """

    DIMENSION = 2

    def __init__(
        self,
        gamma: float = 200,
        kappa: float = 1,
        sigma0: float = 1,
        sigma1: float = 1,
        M: float = 0.01,
        eps: float = 1.0,
        max_modes: int = 150,
    ):
        self.eps = eps

        super().__init__(gamma, kappa, sigma0, sigma1, M, max_modes)

    @property
    def eps(self) -> float:
        return self._eps

    @eps.setter
    def eps(self, eps: float):
        if eps <= 0.0:
            raise ValueError("Aspect ratio epsilon must be strictly positive.")

        self._eps = eps

    def __compute_beta2_max(self) -> float:
        if not self.kappa > 0.0:
            return (self._compute_omega_max() / self.gamma) ** 2

        return (
            -(self.gamma**2)
            + np.sqrt((self.gamma**4) + 4.0 * (self.kappa**2) * (self._compute_omega_max()**2))
        ) / (2.0 * (self.kappa**2))

    def __compute_m_bounds(self, beta2m: float) -> tuple[int, int]:
        """
        Compute tight aspect ratio aware bounds from both frequency cutoff
        bounding rectangle and boundary padded quarter ellipse mode count
        bounding rectangle.
        """

        # Frequency cutoff bounding rectangle
        m1f = max(1, floor(np.sqrt(beta2m * self.eps) / np.pi))
        m2f = max(1, floor(np.sqrt(beta2m / self.eps) / np.pi))

        # Boundary padded quarter ellipse mode count bounding rectangle
        target_area = 2.0 * self.max_modes

        m1c = ceil(np.sqrt((4.0 / np.pi) * target_area * self.eps)) + 4
        m2c = ceil(np.sqrt((4.0 / np.pi) * target_area / self.eps)) + 4

        return max(1, min(m1f, m1c)), max(1, min(m2f, m2c))

    def _compute_modes(
        self,
    ) -> tuple[
        npt.NDArray[np.float64],
        npt.NDArray[np.float64],
        npt.NDArray[np.float64],
        npt.NDArray[np.float64],
        int,
    ]:
        beta2m = self.__compute_beta2_max()

        m1m, m2m = self.__compute_m_bounds(beta2m)

        # Generate a (m1m * m2m) X 2 matrix of the form [[1, 1], [1, 2], ... [1, m2m], ..., [m1m, 1], [m1m, 2], ..., [m1m, m2m]]
        mu = (np.indices((m1m, m2m), dtype=np.float64) + 1).reshape(2, -1).T

        beta2 = (np.pi**2) * ((mu[:, 0] ** 2) / self.eps + self.eps * (mu[:, 1] ** 2))

        omega, beta2, mu, C = self._sort_modes(
            self._compute_omega(beta2),
            beta2,
            mu,
            self._compute_C(beta2),
        )

        valid = self._cap_modes(omega, C)

        omega = omega[valid][: self.max_modes]

        return (
            omega,
            beta2[valid][: self.max_modes],
            mu[valid][: self.max_modes],
            C[valid][: self.max_modes],
            len(omega),
        )
