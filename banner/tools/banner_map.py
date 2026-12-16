"""Game zoom camera -> fixed HOME Menu banner camera.

HOME camera (pycgfx banner-camera.gltf, Forsaken SPEC §4): eye C = (0, 1, 44.786) looking down -Z,
vertical FOV 30 deg, aspect 400/240, near 26.5, far 1000.

REST MAPPING. The banner's rest pose is the game's FINAL camera pose (eye (0,5,-9)*SF, focus straight
ahead, no pitch). A game point p with final-camera coords (x right, y up, d forward) goes to
    q = (k*a*x, 1 + k*a*y, C_z - k*d),   a = tan(15)/tan(23.75)
so the HOME camera sees exactly the game's vertical view, and the same horizontal angle per pixel
(no stretch): the banner's 5:3 shows the game's 4:3 in its middle 80% plus real scene each side.

MOTION. The HOME camera cannot move and every bone must stay at the origin (a billboard keeps its
world translation, so an off-origin bone is swept round the HOME Menu's turn: Forsaken SPEC §2,
T2K DOCTRINE). The game camera's move at stage time tau is: eye offset D = eye(tau) - eye_final
(y and z only) and a pitch theta about x (it keeps looking at a fixed focus). Seen through the fixed
HOME camera that is G(q) = C + R(phi) (q + delta - C), delta = (0, -k*a*Dy, k*Dz), tan(phi) = a*tan(theta).
A bone transform B(q) = T + s*R*q equals G up to a scale about the HOME eye (which a single eye
cannot see) when R = R(phi), s = C_z / [R(phi)(C - delta)]_z and T = C + s*R(phi)(delta - C), which
makes T_x = T_z = 0: the bone only scales, pitches and slides along the turn axis.
Cost: depth from the HOME eye is s times the exact depth, so the near plane sits 26.5/s units out.
"""
import numpy as np
import gamecam as gc

C = np.array([0.0, 1.0, 44.786])
VFOV = np.radians(30.0)
ASPECT = 400.0 / 240.0
NEAR, FAR = 26.5, 1000.0
A = np.tan(np.radians(15.0)) / np.tan(np.radians(23.75))
EYE_F = gc.EYE1


def home_proj():
    """HOME camera, row-vector clip matrix (GL conventions, looking down -Z from C)."""
    f = 1.0 / np.tan(VFOV / 2)
    V = np.eye(4)
    V[3, :3] = -C
    Pm = np.zeros((4, 4))
    Pm[0, 0] = f / ASPECT
    Pm[1, 1] = f
    Pm[2, 2] = (FAR + NEAR) / (NEAR - FAR)
    Pm[2, 3] = -1.0
    Pm[3, 2] = 2 * FAR * NEAR / (NEAR - FAR)
    return V @ Pm


class Mapping:
    def __init__(self, k, flip_x):
        self.k = k
        self.sx = -1.0 if flip_x else 1.0

    def rest(self, p):
        """Game world points (N,3) -> banner rest positions (N,3)."""
        r = np.asarray(p, float) - EYE_F
        return np.stack([self.sx * self.k * A * r[:, 0], 1 + self.k * A * r[:, 1], C[2] - self.k * r[:, 2]], 1)

    def motion(self, tau, shake_y=0.0, pitch=True):
        """(s, phi, Ty) of the bone at game stage time tau (seconds), plus the exact visual target."""
        b = min(max(tau, 0.0), 1.0)
        eye = gc.eye_at(b, shake_y)
        D = eye - EYE_F
        f = gc.FOCUS - eye
        theta = np.arctan2(-f[1], f[2])          # >0 when the camera looks DOWN (eye above focus)
        phi = np.arctan(A * np.tan(theta)) if pitch else 0.0
        delta = np.array([0.0, -self.k * A * D[1], self.k * D[2]])
        R = rot_x(phi)                          # looking down = the scene turns UP about the eye (+x)
        v = R @ (C - delta)
        s = C[2] / v[2]
        T = C + s * (R @ (delta - C))
        assert abs(T[0]) < 1e-9 and abs(T[2]) < 1e-6, T
        return s, phi, T[1]


def rot_x(a):
    c, s = np.cos(a), np.sin(a)
    return np.array([[1, 0, 0], [0, c, -s], [0, s, c]])


def bone_apply(q, s, rx, ty):
    """B(q) = T + s * Rx(rx) * q   (column-vector form, q (N,3))."""
    return (s * (rot_x(rx) @ np.asarray(q, float).T)).T + np.array([0.0, ty, 0.0])
