"""Core definitions."""

from abc import ABC


class Unit(ABC):
    """
    Abstract base class from which all other sound generating / processing units
    inherit.
    """

    _sr: int = 44100
    _k: float = 1.0 / _sr
    _kh: float = 0.5 * _k

    @classmethod
    def sample_rate(cls, value: int) -> None:
        """
        Set the sample rate.

        Parameters
        ----------
        value : int
            The new sample rate.

        Raises
        ------
        ValueError
            If the new sample rate is not strictly positive.
        """
        if value <= 0:
            raise ValueError("Sample rate must be strictly positive.")

        cls._sr = value
        cls._k = 1.0 / value
        cls._kh = 0.5 * cls._k
