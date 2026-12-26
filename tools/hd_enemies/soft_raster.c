/* soft_raster.c -- the triangle rasteriser of the robot builder (soft_raster.py): pictures and ambient occlusion on the CPU.
 * x and y in pixels, z in depth units, smaller = nearer. */
#include <math.h>

/* For every sample the nearest triangle and the weights of its second and third corner. depth starts at a large number, id at -1.
 * cull > 0: only triangles whose corners run counter-clockwise on a y-down picture; 0: all. */
void raster(int ntri, const float *p, int w, int h, float *depth, int *id, float *bary, int cull)
{
	for (int t = 0; t < ntri; t++, p += 9) {
		const float x0 = p[0], y0 = p[1], x1 = p[3], y1 = p[4], x2 = p[6], y2 = p[7];
		const float area = (x1 - x0) * (y2 - y0) - (x2 - x0) * (y1 - y0);
		if (area == 0 || (cull && area > 0))
			continue;
		const int xa = (int) fmaxf(0, floorf(fminf(x0, fminf(x1, x2)))), xb = (int) fminf(w - 1, ceilf(fmaxf(x0, fmaxf(x1, x2))));
		const int ya = (int) fmaxf(0, floorf(fminf(y0, fminf(y1, y2)))), yb = (int) fminf(h - 1, ceilf(fmaxf(y0, fmaxf(y1, y2))));
		const float k = 1 / area;
		for (int y = ya; y <= yb; y++) {
			const float py = y + 0.5f;
			for (int x = xa; x <= xb; x++) {
				const float px = x + 0.5f;
				const float b = ((px - x0) * (y2 - y0) - (x2 - x0) * (py - y0)) * k, c = ((x1 - x0) * (py - y0) - (px - x0) * (y1 - y0)) * k;
				if (b < 0 || c < 0 || b + c > 1)
					continue;
				const float z = p[2] + b * (p[5] - p[2]) + c * (p[8] - p[2]);
				const int i = y * w + x;
				if (z < depth[i]) {
					depth[i] = z;
					id[i] = t;
					bary[2 * i] = b;
					bary[2 * i + 1] = c;
				}
			}
		}
	}
}

/* For every ray the first triangle within tmax, by trying them all: id -1 = none. o, d: (nr, 3). */
void cast(int nr, const float *o, const float *d, int ntri, const float *p, float tmax, float *t, int *id, float *bary)
{
	for (int r = 0; r < nr; r++, o += 3, d += 3) {
		float best = tmax;
		id[r] = -1;
		const float *q = p;
		for (int k = 0; k < ntri; k++, q += 9) {
			const float ax = q[3] - q[0], ay = q[4] - q[1], az = q[5] - q[2], bx = q[6] - q[0], by = q[7] - q[1], bz = q[8] - q[2];
			const float hx = d[1] * bz - d[2] * by, hy = d[2] * bx - d[0] * bz, hz = d[0] * by - d[1] * bx;
			const float det = ax * hx + ay * hy + az * hz;
			if (fabsf(det) < 1e-9f)
				continue;
			const float f = 1 / det, sx = o[0] - q[0], sy = o[1] - q[1], sz = o[2] - q[2];
			const float u = f * (sx * hx + sy * hy + sz * hz);
			if (u < 0 || u > 1)
				continue;
			const float cx = sy * az - sz * ay, cy = sz * ax - sx * az, cz = sx * ay - sy * ax;
			const float v = f * (d[0] * cx + d[1] * cy + d[2] * cz);
			if (v < 0 || u + v > 1)
				continue;
			const float at = f * (bx * cx + by * cy + bz * cz);
			if (at >= 0 && at < best) {
				best = at;
				id[r] = k;
				bary[2 * r] = u;
				bary[2 * r + 1] = v;
			}
		}
		t[r] = best;
	}
}
