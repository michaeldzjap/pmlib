"""Modal network definitions."""

from collections.abc import Sequence
from dataclasses import dataclass

import numpy as np
import numpy.typing as npt

from ..core import Unit
from .resonators import ModalResonator


@dataclass(frozen=True, slots=True)
class Point:
    """
    A data value object that uniquely identifies a spatially scaled point
    somewhere on a specific network network element.
    """

    element_index: int
    coords: Sequence[float]


@dataclass(frozen=True, slots=True)
class Tap(Point):
    """
    A data value object representing a spatial excitation (input) or pickup
    (output) point on a specific network element.
    """

    gain: float = 1.0


@dataclass(frozen=True)
class Spring:
    r"""A data value object containing the spring parameters associated with a
    connection.

    Parameters
    ----------
    K : float, default=1000.0
        The stiffness coefficient :math:`K` of the spring.
    gamma : float, default=1.1
        The nonlinear exponent :math:`\gamma`.
    beta : float, default=0.0
        The gap :math:`\beta`.
    """

    K: float = 1000.0
    gamma: float = 1.1
    beta: float = 0.0


@dataclass(frozen=True)
class Connection:
    """
    A data value object denoting a connection between two network elements.
    """

    connectables: Sequence[Point]
    spring: Spring


class Network(Unit):
    r"""
    Mass-normalized (:math:`M = I`) modal network solver.

    Based on the model presented in "Real-Time Modal Synthesis of Nonlinearly
    Interconnected Networks" by Michele Ducceschi, Stefan Bilbao and Craig J.
    Webb.

    Parameters
    ----------
    elements : sequence of ModalResonator
        The individual network elements to be interconnected.
    connections : sequence of Connection
        A collection of `Connection` objects denoting all connections between
        the network elements.
    inputs : sequence of Tap
        A collection of `Tap` objects denoting all inputs of the network.
    outputs : sequence of Tap
        A collection of `Tap` objects denoting all outputs of the network.
    eps0 : float, default=1e-3
        The gauge constant :math:`\epsilon_0`.

    Raises
    ------
    ValueError
        If `elements`, `connections`, `inputs` or `outputs` is empty or `eps0`
        is not strictly positive.

    Notes
    -----
    The gauge constant :math:`\epsilon_0` is introduced to shift the
    zero-point of the potential eq. (13) without affecting the force :math:`f`
    in eq. (12).
    """

    def __init__(
        self,
        elements: Sequence[ModalResonator],
        connections: Sequence[Connection],
        inputs: Sequence[Tap | Sequence[Tap]],
        outputs: Sequence[Tap | Sequence[Tap]],
        eps0: float = 1e-3,
    ):
        self.elements = elements

        self._offsets, self._total_modes = self.__compute_offsets()

        self.connections = connections
        self.inputs = inputs
        self.outputs = outputs
        self.eps0 = eps0

        self._C = self.__compute_C()
        self._omega = self.__compute_omega()
        self._omega2 = self._omega**2

        Mp = self.__compute_Mp()
        Mm = self.__compute_Mm()

        self._Mpi = 1.0 / Mp
        self._kh_Mpi = self._kh * self._Mpi
        self._k2_Mpi = (self._k**2) * self._Mpi

        self._cqn = self._Mpi * (2.0 - (self._k**2) * self._omega2)
        self._cqnm1 = -self._Mpi * Mm

        # State variables
        self._q_np1 = np.zeros(self.total_modes, dtype=np.float64)
        self._q_n = np.zeros(self.total_modes, dtype=np.float64)
        self._q_nm1 = np.zeros(self.total_modes, dtype=np.float64)
        self._vq_n = np.zeros(self.total_modes, dtype=np.float64)
        self._psi_nh = np.sqrt(self.eps0)

        self._v_n = np.zeros(self.total_modes, dtype=np.float64)
        self._a_n = np.zeros(self.total_modes, dtype=np.float64)
        self._d = np.zeros(self.total_modes, dtype=np.float64)
        self._tmp = np.zeros(self.total_modes, dtype=np.float64)

        num_connections = len(connections)

        self._eta_n = np.zeros(num_connections, dtype=np.float64)
        self._penetration = np.zeros(num_connections, dtype=np.float64)
        self._dphi_n = np.zeros(num_connections, dtype=np.float64)
        self._g_n = np.zeros(num_connections, dtype=np.float64)

        # Connection structures
        self._Y = np.empty((self.total_modes, num_connections), dtype=np.float64)
        self._K = np.empty(num_connections, dtype=np.float64)
        self._gamma = np.empty(num_connections, dtype=np.float64)
        self._gammaip1 = np.empty(num_connections, dtype=np.float64)
        self._beta = np.empty(num_connections, dtype=np.float64)

        for index, connection in enumerate(connections):
            self.__add_connection(index, connection)

        self._fe_n = np.zeros(self.total_modes, dtype=np.float64)

    @property
    def elements(self) -> Sequence[ModalResonator]:
        return self._elements

    @elements.setter
    def elements(self, elements: Sequence[ModalResonator]):
        if len(elements) == 0:
            raise ValueError("At least one network element must be provided.")

        self._elements = elements

    @property
    def connections(self) -> Sequence[Connection]:
        return self._connections

    @connections.setter
    def connections(self, connections: Sequence[Connection]):
        if len(connections) == 0:
            raise ValueError("At least one connection must be provided.")

        self._connections = connections

    @property
    def inputs(self) -> Sequence[Tap | Sequence[Tap]]:
        return self._inputs

    @inputs.setter
    def inputs(self, inputs: Sequence[Tap | Sequence[Tap]]):
        if len(inputs) == 0:
            raise ValueError("At least one input must be provided.")

        self._inputs = inputs
        self._Pi = self.__create_projection_matrix(inputs)

    @property
    def outputs(self) -> Sequence[Tap | Sequence[Tap]]:
        return self._outputs

    @outputs.setter
    def outputs(self, outputs: Sequence[Tap | Sequence[Tap]]):
        if len(outputs) == 0:
            raise ValueError("At least one output must be provided.")

        self._outputs = outputs
        self._Po = np.ascontiguousarray(self.__create_projection_matrix(outputs).T)

    @property
    def eps0(self) -> float:
        return self._eps0

    @eps0.setter
    def eps0(self, eps0: float):
        if eps0 <= 0.0:
            raise ValueError(
                "SAV regularization offset eps0 must be strictly positive."
            )

        self._eps0 = eps0

    @property
    def total_modes(self) -> int:
        return self._total_modes

    def tick(self, inputs: npt.NDArray[np.float64]) -> npt.NDArray[np.float64]:
        np.dot(self._Pi, inputs, out=self._fe_n)

        # 1. Connection displacements eta_n = Y^T q^n
        np.dot(self._Y.T, self._q_n, out=self._eta_n)

        # 2. Safe nonlinear potential & gradient evaluation (masked where inactive)
        np.abs(self._eta_n, out=self._penetration)
        np.subtract(self._penetration, self._beta, out=self._penetration)
        np.maximum(self._penetration, 0.0, out=self._penetration)

        active = self._penetration > 0.0

        self._dphi_n.fill(0.0)

        phi_n = 0.5 * self.eps0

        if np.any(active):
            pa = self._penetration[active]
            ka = self._K[active]
            ga = self._gamma[active]
            gip1a = self._gammaip1[active]

            phi_n += np.sum(ka * gip1a * (pa ** (ga + 1.0)))  # Eq. (13), (20)

            self._dphi_n[active] = ka * (pa**ga) * np.sign(self._eta_n[active])

        np.multiply(
            self._dphi_n, 1.0 / np.sqrt(2.0 * phi_n), out=self._g_n
        )  # Eq. (22), (23)

        # 3. Rank-1 Sherman-Morrison linear solve Eq. (39)
        np.dot(self._Y, self._g_n, out=self._v_n)

        np.multiply(self._kh_Mpi, self._v_n, out=self._a_n)

        sc = self._psi_nh - 0.25 * np.dot(self._v_n, self._q_nm1)

        # d = cqn * q_n + cqnm1 * q_nm1 + k^2 * Mpi * (fe_n - v_n * sc)
        np.multiply(self._cqn, self._q_n, out=self._d)
        np.multiply(self._cqnm1, self._q_nm1, out=self._tmp)

        self._d += self._tmp

        np.multiply(self._v_n, sc, out=self._tmp)
        np.subtract(self._fe_n, self._tmp, out=self._tmp)

        self._tmp *= self._k2_Mpi
        self._d += self._tmp

        # Since b = 0.5 * k * v_n -> b^T d = 0.5 * k * (v_n^T d) and b^T a = 0.5 * k * (v_n^T a)
        bd = self._kh * np.dot(self._v_n, self._d)
        ba = self._kh * np.dot(self._v_n, self._a_n)
        ss = bd / (1.0 + ba)

        np.multiply(self._a_n, ss, out=self._tmp)
        np.subtract(self._d, self._tmp, out=self._q_np1)

        # 4. SAV auxiliary variable state update Eq. (35c)
        np.subtract(self._q_np1, self._q_nm1, out=self._tmp)

        self._psi_nh += 0.5 * np.dot(self._v_n, self._tmp)

        np.subtract(self._q_np1, self._q_n, out=self._vq_n)

        self._vq_n *= self._sr

        self._q_nm1[:] = self._q_n
        self._q_n[:] = self._q_np1

        return np.dot(self._Po, self._vq_n)

    r"""Interconnect two network elements.

    Connections take the form of nonlinear springs transferring vibrations
    across the network. These are energy-storing devices, for which the
    resulting force may be given as the gradient of a potential:
    :math:`f(\eta) = -\frac{d\phi}{d\eta}`, where :math:`\eta` is the elongation
    of the spring. Intermittent contact is permitted, such that
    :math:`\phi(\eta) = \frac{K}{\gamma + 1}[\vert\eta\vert - \beta]_{+}^{\gamma + 1} + \frac{\epsilon_0}{2} \geq 0`

    Parameters
    ----------
    index : int
        The index of the connection.
    connection : Connection
        The data value object that denotes a connection between 2 network
        elements.

    Raises
    ------
    ValueError
        If `K` is negative or `gamma` is not strictly positive or `beta` is
        negative or the length of `connections` is not between 1 and 2.

    Notes
    -----
    A value of :math:`\beta > 0` allows for intermittent contact. Note that no
    force is exerted by the spring when :math:`\vert\eta\vert < \beta`,
    resulting in a rattling-type force. When :math:`\beta = 0`, linear and cubic
    springs are recovered by setting :math:`\gamma= {1,3}`, respectively.

    Furthermore, it is possible to connect a network element to a fixed
    reference frame by simply omitting the `index` and `coords` for the second
    network element reference for a `Connection` instance.
    """

    def __add_connection(self, index: int, connection: Connection) -> None:
        if connection.spring.K < 0.0:
            raise ValueError("K must be non-negative.")
        if connection.spring.gamma <= 0.0:
            raise ValueError("Gamma must be strictly positive.")
        if connection.spring.beta < 0.0:
            raise ValueError("Beta must be non-negative.")
        if not 1 <= len(connection.connectables) <= 2:
            raise ValueError(
                "Connections must contain between 1 and 2 connectable objects."
            )

        # Create a new column for Y, denoting the connection
        Yc = np.zeros(self.total_modes, dtype=np.float64)
        sa, ea = self._offsets[connection.connectables[0].element_index]

        Yc[sa:ea] = self.elements[
            connection.connectables[0].element_index
        ].evaluate_chi(connection.connectables[0].coords)

        if len(connection.connectables) == 2:
            sb, eb = self._offsets[connection.connectables[1].element_index]

            Yc[sb:eb] -= self.elements[
                connection.connectables[1].element_index
            ].evaluate_chi(connection.connectables[1].coords)

        self._Y[:, index] = Yc
        self._K[index] = connection.spring.K
        self._gamma[index] = connection.spring.gamma
        self._gammaip1[index] = 1.0 / (self._gamma[index] + 1.0)
        self._beta[index] = connection.spring.beta

    def __compute_offsets(self) -> tuple[list[tuple[int, int]], int]:
        offsets: list[tuple[int, int]] = []

        cursor = 0

        for element in self.elements:
            offsets.append((cursor, cursor + element.num_modes))

            cursor += element.num_modes

        return offsets, cursor

    def __compute_C(self) -> npt.NDArray[np.float64]:
        return np.concatenate([element.C for element in self.elements])

    def __compute_omega(self) -> npt.NDArray[np.float64]:
        return np.concatenate([element.omega for element in self.elements])

    def __compute_Mp(self) -> npt.NDArray[np.float64]:
        return 1.0 + 0.5 * self._k * self._C

    def __compute_Mm(self) -> npt.NDArray[np.float64]:
        return 1.0 - 0.5 * self._k * self._C

    def __create_tap_vector(self, taps: Tap | Sequence[Tap]) -> npt.NDArray[np.float64]:
        taps = [taps] if isinstance(taps, Tap) else list(taps)

        p = np.zeros(self.total_modes, dtype=np.float64)

        for tap in taps:
            s, e = self._offsets[tap.element_index]

            p[s:e] += tap.gain * self.elements[tap.element_index].evaluate_chi(
                tap.coords
            )

        return p

    def __create_projection_matrix(
        self, channels: Sequence[Tap | Sequence[Tap]]
    ) -> npt.NDArray[np.float64]:
        """
        Builds an (M, N) spatial projection matrix.
        """
        return np.column_stack([self.__create_tap_vector(c) for c in channels])
