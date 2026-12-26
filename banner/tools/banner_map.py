"""Game zoom camera -> fixed HOME Menu banner camera.

HOME camera (pycgfx banner-camera.gltf, Forsaken SPEC §4): eye C = (0, 1, 44.786) looking down -Z,
vertical FOV 30 deg, aspect 400/240, near 26.5, far 1000.

REST MAPPING. The banner's rest pose is the game's FINAL camera pose (eye (0,5,-9)*SF, focus straight
ahead, no pitch). A game point p with final-camera coords (x right, y up, d forward) goes to
    q = (k*a*x, 1 + k*a*y, C_z - k*d),   a = tan(15)/tan(23.75)
so the HOME camera sees exactly the game's vertical view, and the same horizontal angle per pixel
(no stretch): the banner's 5:3 shows the game's 4:3 in its middle 80% plus real scene each side.

Every bone stays on the HOME Menu's turn axis: a billboard keeps its world translation, so an off-axis bone is
swept round when the menu turns the model.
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
