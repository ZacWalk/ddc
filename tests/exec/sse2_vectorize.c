int printf(const char* format, ...);

static int g_a[64];
static int g_extrema[64];
static int g_b[64];
static int g_c[64];
static long long g_la[40];
static unsigned long long g_lb[40];
static float g_fa[40];
static float g_fb[40];
static double g_da[40];
static double g_db[40];
static int g_m1[256];
static int g_m2[256];
static int g_mc[256];

int sum_i32(int* p, int n)
{
	int s = 17;
	int i;
	for (i = 0; i < n; i = i + 1) s = s + p[i];
	return s;
}

int weighted_i32(int* p, int n, int scale, int bias)
{
	int total = -9;
	int i;
	for (i = 0; i < n; i = i + 1)
	{
		int w = scale * bias + scale * 8 - scale;
		total = total + p[i] * w + (scale * bias);
	}
	return total;
}

int dot_i32(int* x, int* y, int n)
{
	int s = 0;
	int i;
	for (i = 0; i < n; i = i + 1) s = s + x[i] * y[i];
	return s;
}

int max_i32(int* p, int n)
{
	int m = p[0];
	int i;
	for (i = 0; i < n; i = i + 1)
	{
		if (p[i] > m) m = p[i];
	}
	return m;
}

int min_i32(int* p, int n)
{
	int m = p[0];
	int i;
	for (i = 0; i < n; i = i + 1)
	{
		if (p[i] < m) m = p[i];
	}
	return m;
}

unsigned int sum_u32_idx(int* p, unsigned int n)
{
	unsigned int s = 0u;
	unsigned int i;
	for (i = 0u; i < n; i = i + 1u) s = s + (unsigned int)p[i];
	return s;
}

long long bitwise_i64(long long* p, int n, long long* out_or, long long* out_and)
{
	long long x = 0;
	long long o = 0;
	long long a = -1;
	int i;
	for (i = 0; i < n; i = i + 1)
	{
		x = x ^ p[i];
		o = o | p[i];
		a = a & p[i];
	}
	*out_or = o;
	*out_and = a;
	return x;
}

int multi_redload(int* p, int n)
{
	int s = 0;
	int t = 0;
	int i;
	for (i = 0; i < n; i = i + 1)
	{
		s = s + p[i];
		t = t + p[i] * 3;
	}
	return s + t;
}

void saxpy_f32(float* y, float* x, float alpha, int n)
{
	int i;
	for (i = 0; i < n; i = i + 1) y[i] = y[i] + alpha * x[i];
}

void daxpy_div_f64(double* y, double* x, double alpha, int n)
{
	int i;
	for (i = 0; i < n; i = i + 1) y[i] = (y[i] - alpha * x[i]) / 2.0;
}

void clamp_i32(int* dst, int* src, int n)
{
	int i;
	for (i = 0; i < n; i = i + 1)
	{
		int v = src[i];
		if (v < -10) v = -10;
		if (v > 25) v = 25;
		dst[i] = v;
	}
}

void shift_map_i32(int* p, int n)
{
	int i;
	for (i = 0; i < n; i = i + 1) p[i] = ((p[i] << 2) ^ (p[i] >> 1)) - 5;
}

void shift_map_u64(unsigned long long* p, int n)
{
	int i;
	for (i = 0; i < n; i = i + 1) p[i] = (p[i] << 3) ^ (p[i] >> 2);
}

void add_ptrs(int* dst, int* src, int n)
{
	int i;
	for (i = 0; i < n; i = i + 1) dst[i] = src[i] + 1;
}

void prefix_dep(int* p, int n)
{
	int i;
	for (i = 1; i < n; i = i + 1) p[i] = p[i - 1] + 1;
}

int ikj_matmul_16(void)
{
	int i;
	int j;
	int k;
	int sum = 0;
	for (i = 0; i < 256; i = i + 1) g_mc[i] = 0;
	for (i = 0; i < 16; i = i + 1)
	{
		for (k = 0; k < 16; k = k + 1)
		{
			int t = g_m1[i * 16 + k];
			for (j = 0; j < 16; j = j + 1) g_mc[i * 16 + j] = g_mc[i * 16 + j] + t * g_m2[k * 16 + j];
		}
	}
	for (i = 0; i < 256; i = i + 1) sum = sum + g_mc[i];
	return sum;
}

int main(void)
{
	int sizes[13];
	int si;
	int i;
	int ok = 1;

	sizes[0] = -5;
	sizes[1] = 0;
	sizes[2] = 1;
	sizes[3] = 2;
	sizes[4] = 3;
	sizes[5] = 4;
	sizes[6] = 7;
	sizes[7] = 8;
	sizes[8] = 9;
	sizes[9] = 15;
	sizes[10] = 16;
	sizes[11] = 17;
	sizes[12] = 37;

	for (i = 0; i < 64; i = i + 1)
	{
		g_a[i] = (i * 19 - 300) * ((i & 1) ? -1 : 1);
		g_extrema[i] = g_a[i];
		g_b[i] = i * 7 - 50;
	}
	g_extrema[5] = -2147483647 - 1;
	g_extrema[22] = 2147483647;
	if (min_i32(g_extrema, 37) != -2147483647 - 1 || max_i32(g_extrema, 37) != 2147483647) ok = 0;
	if (sum_i32(g_a, 8) != -59 || weighted_i32(g_a, 8, 3, 5) != -2625 ||
	    dot_i32(g_a, g_b, 8) != 8476 || multi_redload(g_a, 8) != -304) ok = 0;

	/* Verify reductions across all boundary lengths and unaligned offsets 0..3. */
	for (si = 0; si < 13; si = si + 1)
	{
		int n = sizes[si];
		int off;
		for (off = 0; off < 4; off = off + 1)
		{
			int expected_sum = 17;
			int expected_w = -9;
			int expected_dot = 0;
			int expected_red = 0;
			unsigned int expected_u = 0u;
			int w = 3 * 5 + 3 * 8 - 3;
			for (i = 0; i < n; i = i + 1)
			{
				int a = g_a[off + i];
				int b = g_b[off + i];
				expected_sum = expected_sum + a;
				expected_w = expected_w + a * w + 15;
				expected_dot = expected_dot + a * b;
				expected_red = expected_red + a + a * 3;
				expected_u = expected_u + (unsigned int)a;
			}
			if (sum_i32(g_a + off, n) != expected_sum) ok = 0;
			if (weighted_i32(g_a + off, n, 3, 5) != expected_w) ok = 0;
			if (dot_i32(g_a + off, g_b + off, n) != expected_dot) ok = 0;
			if (multi_redload(g_a + off, n) != expected_red) ok = 0;
			if (n >= 0 && sum_u32_idx(g_a + off, (unsigned int)n) != expected_u) ok = 0;
			if (n > 0)
			{
				int emax = g_a[off];
				int emin = g_a[off];
				for (i = 0; i < n; i = i + 1)
				{
					if (g_a[off + i] > emax) emax = g_a[off + i];
					if (g_a[off + i] < emin) emin = g_a[off + i];
				}
				if (max_i32(g_a + off, n) != emax) ok = 0;
				if (min_i32(g_a + off, n) != emin) ok = 0;
			}
		}
	}

	/* 64-bit bitwise reductions and unsigned shifts. */
	for (i = 0; i < 40; i = i + 1)
	{
		g_la[i] = ((long long)i * 0x123456789LL) ^ 0x55aa55aa55aa55aaLL;
		g_lb[i] = (unsigned long long)g_la[i];
	}
	{
		long long gor = 0;
		long long gand = 0;
		long long gx = bitwise_i64(g_la + 1, 33, &gor, &gand);
		long long ex = 0;
		long long eo = 0;
		long long ea = -1;
		for (i = 0; i < 33; i = i + 1)
		{
			ex = ex ^ g_la[1 + i];
			eo = eo | g_la[1 + i];
			ea = ea & g_la[1 + i];
		}
		if (gx != ex || gor != eo || gand != ea) ok = 0;
	}
	shift_map_u64(g_lb + 1, 33);
	for (i = 0; i < 33; i = i + 1)
	{
		unsigned long long v = (unsigned long long)g_la[1 + i];
		unsigned long long expected = (v << 3) ^ (v >> 2);
		if ((unsigned long long)g_lb[1 + i] != expected) ok = 0;
	}

	/* Float and double element-wise loops (unaligned). */
	for (i = 0; i < 40; i = i + 1)
	{
		g_fa[i] = (float)(i - 10) * 0.5f;
		g_fb[i] = (float)(i + 3) * 0.25f;
		g_da[i] = (double)(i - 10) * 0.5;
		g_db[i] = (double)(i + 3) * 0.25;
	}
	saxpy_f32(g_fa + 1, g_fb + 1, 2.5f, 35);
	daxpy_div_f64(g_da + 1, g_db + 1, 1.5, 35);
	for (i = 0; i < 35; i = i + 1)
	{
		float ef = (float)(i - 9) * 0.5f + 2.5f * ((float)(i + 4) * 0.25f);
		double ed = ((double)(i - 9) * 0.5 - 1.5 * ((double)(i + 4) * 0.25)) / 2.0;
		if (g_fa[1 + i] != ef) ok = 0;
		if (g_da[1 + i] != ed) ok = 0;
	}

	/* Clamp and in-place shift map. */
	clamp_i32(g_c + 1, g_a + 1, 35);
	for (i = 0; i < 35; i = i + 1)
	{
		int v = g_a[1 + i];
		if (v < -10) v = -10;
		if (v > 25) v = 25;
		if (g_c[1 + i] != v) ok = 0;
	}
	for (i = 0; i < 35; i = i + 1) g_c[i] = i * 5;
	shift_map_i32(g_c, 35);
	for (i = 0; i < 35; i = i + 1)
	{
		int v = i * 5;
		int expected = ((v * 4) ^ (v / 2)) - 5;
		if (g_c[i] != expected) ok = 0;
	}

	/* Runtime alias guard: disjoint, identical, and overlapping dst == src + 1. */
	for (i = 0; i < 40; i = i + 1) g_c[i] = i * 3;
	add_ptrs(g_c + 20, g_c, 19);
	for (i = 0; i < 19; i = i + 1)
	{
		if (g_c[20 + i] != i * 3 + 1) ok = 0;
	}
	add_ptrs(g_c, g_c, 19);
	for (i = 0; i < 19; i = i + 1)
	{
		if (g_c[i] != i * 3 + 1) ok = 0;
	}
	for (i = 0; i < 25; i = i + 1) g_c[i] = 100;
	add_ptrs(g_c + 1, g_c, 20);
	for (i = 0; i <= 20; i = i + 1)
	{
		if (g_c[i] != 100 + i) ok = 0;
	}

	/* Statically rejected loop-carried dependence. */
	for (i = 0; i < 25; i = i + 1) g_c[i] = 50;
	prefix_dep(g_c, 21);
	for (i = 0; i < 21; i = i + 1)
	{
		if (g_c[i] != 50 + i) ok = 0;
	}

	/* 2D ikj matmul (constant bound + invariant load + splat mul + zero fill). */
	for (i = 0; i < 256; i = i + 1)
	{
		g_m1[i] = (i * 7 + 3) % 19 - 9;
		g_m2[i] = (i * 11 + 5) % 17 - 8;
	}
	{
		int got = ikj_matmul_16();
		int expected = 0;
		int j;
		int k;
		for (i = 0; i < 16; i = i + 1)
		{
			for (j = 0; j < 16; j = j + 1)
			{
				int cell = 0;
				for (k = 0; k < 16; k = k + 1) cell = cell + g_m1[i * 16 + k] * g_m2[k * 16 + j];
				expected = expected + cell;
			}
		}
		if (got != expected) ok = 0;
	}

	printf("sse2_vectorize ok=%d\n", ok);
	return ok ? 0 : 1;
}
