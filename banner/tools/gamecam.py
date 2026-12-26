"""The intro zoom camera (introcam.c), evaluated at any stage time, as a row-vector clip matrix.

clip = [p 1] @ view(eye, focus) @ PF, where PF (perspective * flipX, camera.c) is recovered once from a
dumped frame and checked constant across frames.
"""
import numpy as np

SF = 1024 / 100.0
EYE0 = np.array([0, 5, -194.0]) * SF
EYE1 = np.array([0, 5, -9.0]) * SF
FOCUS = np.array([0, 5, 15.0]) * SF


def arc(b):
    return -(np.cos(np.radians(b * 360.0)) - 1) * 0.5


def eye_at(b, shake_y=0.0):
    b = min(max(b, 0.0), 1.0)
    e = EYE0 + (EYE1 - EYE0) * b
    e[1] += arc(b) * 15 * SF + shake_y
    return e


def view(eye, focus=FOCUS):
    """World -> camera (row vectors): camera looks down -Z, +Y up (any fixed convention works)."""
    f = focus - eye; f /= np.linalg.norm(f)
    r = np.cross(f, [0, 1, 0]); r /= np.linalg.norm(r)
    u = np.cross(r, f)
    R = np.stack([r, u, -f], 1)          # columns = camera axes in world
    M = np.eye(4)
    M[:3, :3] = R
    M[3, :3] = -eye @ R
    return M


def recover_pf(proj, eye):
    return np.linalg.inv(view(eye)) @ proj.astype(np.float64)
