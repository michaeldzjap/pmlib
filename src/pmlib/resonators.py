"""Resonator definitions."""

from enum import Enum, auto
from inspect import isabstract
from typing import Any

from .core import Unit


class BoundaryCondition(Enum):
    """All supported boundary conditions."""

    CLAMPED = auto()
    SIMPLY_SUPPORTED = auto()


class Resonator(Unit):
    """
    Abstract base class from which all concrete resonator classes inherit.
    """

    DIMENSION: int

    def __init__(
        self,
        gamma: float = 200.0,
        kappa: float = 1.0,
        sigma0: float = 1.0,
        sigma1: float = 1.0,
        M: float = 0.01,
    ):
        self.gamma = gamma
        self.kappa = kappa
        self.sigma0 = sigma0
        self.sigma1 = sigma1
        self.M = M

    def __init__subclass__(self, **kwargs: Any):
        super().__init_subclass__(**kwargs)

        if isabstract(self):  # Skip the check if this subclass is still abstract
            return
        if not hasattr(self, "DIMENSION"):
            raise TypeError(f"{self.__name__} must define class attribute 'DIMENSION'")

    @property
    def gamma(self) -> float:
        return self._gamma

    @gamma.setter
    def gamma(self, gamma: float):
        if gamma < 0:
            raise ValueError("Gamma must be non-negative.")

        if gamma == 0.0 and self.kappa == 0.0:
            raise ValueError("Either gamma or kappa must be greater than 0.")

        self._gamma = gamma

    @property
    def kappa(self) -> float:
        return self._kappa

    @kappa.setter
    def kappa(self, kappa: float):
        if kappa < 0:
            raise ValueError("Kappa must be non-negative.")

        if self.gamma == 0.0 and kappa == 0.0:
            raise ValueError("Either gamma or kappa must be greater than 0.")

        self._kappa = kappa

    @property
    def sigma0(self) -> float:
        return self._sigma0

    @sigma0.setter
    def sigma0(self, sigma0: float):
        if sigma0 < 0:
            raise ValueError("Sigma0 must be non-negative.")

        self._sigma0 = sigma0

    @property
    def sigma1(self) -> float:
        return self._sigma1

    @sigma1.setter
    def sigma1(self, sigma1: float):
        if sigma1 < 0:
            raise ValueError("Sigma1 must be non-negative.")

        self._sigma1 = sigma1

    @property
    def M(self) -> float:
        return self._M

    @M.setter
    def M(self, M: float):
        if M <= 0.0:
            raise ValueError("M must be strictly positive.")

        self._M = M
