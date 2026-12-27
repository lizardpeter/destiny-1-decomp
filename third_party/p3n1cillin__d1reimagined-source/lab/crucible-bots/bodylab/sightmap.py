# SPDX-License-Identifier: GPL-2.0-or-later
"""The walking map as a picture, half a metre a point: is there floor, and how high. A line of sight is then a walk over some hundred
points, 20 millionths of a second: cheap enough to ask which places nobody can see. What is no floor for two to fifteen metres is a rock, a
pillar or a wall; more than that is a chasm, and one sees across it. A line that passes more than OVER_M above the floor beside a rock passes
over the rock as well (from the window of Crota's crystal room over his arena); floor well above the line is a slope or a storey in the way. An
approximation: a low wall is one, a hanging rock is none; where it counts (may this bot shoot now) the game is asked itself (brain.py's rays)."""
import array
import math

CELL = 0.5
ROCK_M, CHASM_M = 2.0, 15.0
OVER_M = 5.0             # m a line has to be above the floor beside a rock to pass over it
UNDER_M = 2.5            # m the only floor at a point is above the line: it goes into the ground there
EYE_M = 1.2              # m above the feet


class Sight:
    def __init__(self, polys):
        xs, ys = [p[0] for q in polys for p in q], [p[1] for q in polys for p in q]
        self.x0, self.y0 = min(xs) - 2.0, min(ys) - 2.0
        self.nx, self.ny = int((max(xs) - self.x0 + 4.0) / CELL), int((max(ys) - self.y0 + 4.0) / CELL)
        n = self.nx * self.ny
        self.pic, self.low, self.high = bytearray(n), array.array('h', bytes(2 * n)), array.array('h', bytes(2 * n))
        flat = sorted((sum(p[2] for p in q) / len(q), [((p[0] - self.x0) / CELL, (p[1] - self.y0) / CELL) for p in q]) for q in polys)
        self.z0 = flat[0][0]                                # heights are kept in tenths of a metre above the lowest floor
        for z, q in flat:
            self._fill(q, z, self.high)
        for z, q in reversed(flat):
            self._fill(q, z, self.low)

    def _fill(self, q, z, into):
        low, high = min(p[1] for p in q), max(p[1] for p in q)
        h = array.array('h', [min(32000, int((z - self.z0) * 10))])
        for j in range(int(low), int(high) + 1):
            y = min(max(j + 0.5, low + 1e-6), high - 1e-6)
            cut = []
            for a, b in zip(q, q[1:] + q[:1]):
                if (a[1] <= y) != (b[1] <= y):
                    cut.append(a[0] + (y - a[1]) / (b[1] - a[1]) * (b[0] - a[0]))
            if len(cut) >= 2:
                i, k = j * self.nx + int(min(cut) - 0.3), j * self.nx + int(max(cut) + 0.3) + 1
                self.pic[i:k] = b'\x01' * (k - i)
                into[i:k] = h * (k - i)

    def clear(self, a, b):
        """Is nothing of a rock's size between two places (x, y, z of the feet)?"""
        dx, dy = (b[0] - a[0]) / CELL, (b[1] - a[1]) / CELL
        n = max(2, int(math.hypot(dx, dy)))
        x, y, gx, gy = (a[0] - self.x0) / CELL, (a[1] - self.y0) / CELL, dx / n, dy / n
        if not (0 <= x < self.nx and 0 <= y < self.ny and 0 <= x + dx < self.nx and 0 <= y + dy < self.ny):
            return True
        pic, low, high, nx = self.pic, self.low, self.high, self.nx
        run, lo, hi, over = 0, ROCK_M / CELL, CHASM_M / CELL, OVER_M * 10
        z, gz, beside = (a[2] + EYE_M - self.z0) * 10, (b[2] - a[2]) * 10 / n, None
        for _ in range(n - 1):
            x += gx
            y += gy
            z += gz
            k = int(y) * nx + int(x)
            if pic[k]:
                if lo < run < hi and (beside is None or z - beside < over):
                    return False
                run = 0
                h = high[k]
                beside = h if h <= z + 10 else low[k]
                if beside > z + UNDER_M * 10:
                    return False
            else:
                run += 1
        return True
