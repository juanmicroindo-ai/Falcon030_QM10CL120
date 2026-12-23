/* Copyright (C) 1993 by Sun Microsystems, Inc. All rights reserved.
   Developed at SunPro, a Sun Microsystems, Inc. business.
   Permission to use, copy, modify, and distribute this software is freely granted,
   provided that this notice is preserved. (sin, exp and sqrt, from fdlibm) */
/* Double precision sin, exp and sqrt WITHOUT FPU (-msoft-float): the usual maths library algorithms
   (fdlibm, Sun Microsystems 1993, free use with this notice): argument reduction + polynomial, and
   bit-by-bit integer square root. This is what a program does on a Falcon without a 68882. */
typedef union { double d; struct { unsigned long hi, lo; } w; } du;   /* big-endian */

static double k_sin(double x) {
	double z = x * x, v = z * x;
	double r = 8.33333333332248946124e-03 + z * (-1.98412698298579493134e-04 + z * (2.75573137070700676789e-06
	         + z * (-2.50507602534068634195e-08 + z * 1.58969099521155010221e-10)));
	return x + v * (-1.66666666666666324348e-01 + z * r);
}
static double k_cos(double x) {
	double z = x * x;
	double r = z * (4.16666666666666019037e-02 + z * (-1.38888888888741095749e-03 + z * (2.48015872894767294178e-05
	         + z * (-2.75573143513906633035e-07 + z * (2.08757232129817482790e-09 + z * -1.13596475577881948265e-11)))));
	return 1.0 - (0.5 * z - z * r);
}
double s_sin(double x) {                          /* x >= 0 and small */
	long n = (long)(x * 6.36619772367581382433e-01 + 0.5);
	double fn = n, y = (x - fn * 1.57079632673412561417e+00) - fn * 6.07710050650619224932e-11;
	switch (n & 3) {
	case 0: return k_sin(y);
	case 1: return k_cos(y);
	case 2: return -k_sin(y);
	default: return -k_cos(y);
	}
}
double s_exp(double x) {                          /* x <= 0 and small */
	long k = (long)(1.44269504088896338700e+00 * x - 0.5);
	double t = k, hi = x - t * 6.93147180369123816490e-01, lo = t * 1.90821492927058770002e-10, r = hi - lo;
	t = r * r;
	double c = r - t * (1.66666666666666019037e-01 + t * (-2.77777777770155933842e-03 + t * (6.61375632143793436117e-05
	         + t * (-1.65339022054652515390e-06 + t * 4.13813679705723846039e-08))));
	du y; y.d = 1.0 - ((lo - (r * c) / (2.0 - c)) - hi);
	y.w.hi += (unsigned long)k << 20;
	return y.d;
}
double s_sqrt(double x) {                         /* x normal and positive, or zero */
	du z; z.d = x;
	long ix0 = z.w.hi; unsigned long ix1 = z.w.lo;
	if ((ix0 | ix1) == 0) return x;
	long m = (ix0 >> 20) - 1023; ix0 = (ix0 & 0xfffff) | 0x100000;
	if (m & 1) { ix0 += ix0 + ((ix1 & 0x80000000UL) >> 31); ix1 += ix1; }
	m >>= 1;
	ix0 += ix0 + ((ix1 & 0x80000000UL) >> 31); ix1 += ix1;
	long q = 0, s0 = 0; unsigned long q1 = 0, s1 = 0, r = 0x200000, t1; long t;
	while (r) { t = s0 + r; if (t <= ix0) { s0 = t + r; ix0 -= t; q += r; } ix0 += ix0 + ((ix1 & 0x80000000UL) >> 31); ix1 += ix1; r >>= 1; }
	r = 0x80000000UL;
	while (r) {
		t1 = s1 + r; t = s0;
		if (t < ix0 || (t == ix0 && t1 <= ix1)) {
			s1 = t1 + r; if ((t1 & 0x80000000UL) && !(s1 & 0x80000000UL)) s0++;
			ix0 -= t; if (ix1 < t1) ix0--; ix1 -= t1; q1 += r;
		}
		ix0 += ix0 + ((ix1 & 0x80000000UL) >> 31); ix1 += ix1; r >>= 1;
	}
	if (ix0 | ix1) { if (q1 == 0xffffffffUL) { q1 = 0; q++; } else q1 += q1 & 1; }
	z.w.hi = (q >> 1) + 0x3fe00000 + (m << 20);
	z.w.lo = (q1 >> 1) | ((q & 1) ? 0x80000000UL : 0);
	return z.d;
}
/* the two libgcc conversions of Linux/m68k use the FPU: here they do not */
double __floatsidf(long v) {
	du y; y.w.hi = 0; y.w.lo = 0;
	if (!v) return y.d;
	unsigned long a = v, s = 0; int e = 1023 + 31;
	if (v < 0) { a = -a; s = 0x80000000UL; }
	int n; __asm__("bfffo %1{#0:#32},%0" : "=d"(n) : "d"(a));
	a <<= n; e -= n;
	y.w.hi = s | ((unsigned long)e << 20) | ((a >> 11) & 0xfffff); y.w.lo = a << 21;
	return y.d;
}
long __fixdfsi(double d) {
	du y; y.d = d; int e = (int)((y.w.hi >> 20) & 0x7ff) - 1023;
	if (e < 0) return 0;
	unsigned long m = 0x80000000UL | ((y.w.hi & 0xfffff) << 11) | (y.w.lo >> 21);
	m >>= 31 - e;
	return (y.w.hi & 0x80000000UL) ? -(long)m : (long)m;
}
/* double product with MULU.L 32x32->64 (libgcc goes bit by bit). Round to even; no NaN/inf/denormals */
double __muldf3(double a, double b) {
	du x, y; x.d = a; y.d = b;
	unsigned long s = (x.w.hi ^ y.w.hi) & 0x80000000UL;
	int ea = (x.w.hi >> 20) & 0x7ff, eb = (y.w.hi >> 20) & 0x7ff, e = ea + eb - 1022;
	if (!ea || !eb) { x.w.hi = s; x.w.lo = 0; return x.d; }
	unsigned long ah = 0x80000000UL | ((x.w.hi & 0xfffff) << 11) | (x.w.lo >> 21), al = x.w.lo << 11;
	unsigned long bh = 0x80000000UL | ((y.w.hi & 0xfffff) << 11) | (y.w.lo >> 21), bl = y.w.lo << 11;
	unsigned long long p1 = (unsigned long long)ah * bl, p2 = (unsigned long long)al * bh, p0 = (unsigned long long)al * bl;
	unsigned long long mid = (p0 >> 32) + (unsigned long)p1 + (unsigned long)p2;
	unsigned long long h = (unsigned long long)ah * bh + (p1 >> 32) + (p2 >> 32) + (mid >> 32);
	unsigned long st = (unsigned long)mid | (unsigned long)p0, hh = h >> 32, hl = h;
	if (!(hh & 0x80000000UL)) { hh = hh + hh + (hl >> 31); hl = hl + hl + ((unsigned long)mid >> 31); st <<= 1; e--; }
	unsigned long rest = hl & 0x7ff; hl = (hl >> 11) | (hh << 21); hh = (hh >> 11) & 0xfffff;
	x.w.hi = s | ((unsigned long)e << 20) | hh; x.w.lo = hl;
	if (rest > 0x400 || (rest == 0x400 && (st || (hl & 1)))) if (++x.w.lo == 0) x.w.hi++;
	return x.d;
}
/* double add, subtract and divide with integers (no libgcc). Round to even; no NaN/inf/denormals */
typedef unsigned long ul;
static double addsub(double a, double b, ul neg) {
	du x, y; x.d = a; y.d = b; y.w.hi ^= neg;
	ul xh = x.w.hi & 0x7fffffffUL, yh = y.w.hi & 0x7fffffffUL;
	if (yh > xh || (yh == xh && y.w.lo > x.w.lo)) { du t = x; x = y; y = t; ul u = xh; xh = yh; yh = u; }
	int e = xh >> 20, d = e - (int)(yh >> 20);
	if (!(yh >> 20) || d > 55) { if (!(xh >> 20)) { x.w.hi &= y.w.hi & 0x80000000UL; x.w.lo = 0; } return x.d; }
	ul s = x.w.hi & 0x80000000UL, sub = (x.w.hi ^ y.w.hi) & 0x80000000UL;
	ul mh = (((xh & 0xfffff) | 0x100000) << 3) | (x.w.lo >> 29), ml = x.w.lo << 3;
	ul nh = (((yh & 0xfffff) | 0x100000) << 3) | (y.w.lo >> 29), nl = y.w.lo << 3, st = 0;
	if (d >= 32) { st = nl; nl = nh; nh = 0; d -= 32; }
	if (d) { st |= nl << (32 - d); nl = (nl >> d) | (nh << (32 - d)); nh >>= d; }
	if (st) nl |= 1;
	if (!sub) {
		ml += nl; mh += nh + (ml < nl);
		if (mh & 0x1000000UL) { ml = (ml >> 1) | (mh << 31) | (ml & 1); mh >>= 1; e++; }
	} else {
		ul t = ml; ml -= nl; mh -= nh + (ml > t);
		if (!(mh | ml)) { x.w.hi = 0; x.w.lo = 0; return x.d; }
		if (!mh) { mh = ml; ml = 0; e -= 32;
			if (mh & 0xff000000UL) { int q; __asm__("bfffo %1{#0:#32},%0" : "=d"(q) : "d"(mh)); q = 8 - q; ml = mh << (32 - q); mh >>= q; e += q; } }
		int n; __asm__("bfffo %1{#0:#32},%0" : "=d"(n) : "d"(mh)); n -= 8;
		if (n > 0) { mh = (mh << n) | (ml >> (32 - n)); ml <<= n; e -= n; }
	}
	ul r = ml & 7; ml = (ml >> 3) | (mh << 29); mh >>= 3;
	if (r > 4 || (r == 4 && (ml & 1))) if (++ml == 0) mh++;
	x.w.hi = s | (((ul)(e - 1) << 20) + mh); x.w.lo = ml;
	return x.d;
}
double __adddf3(double a, double b) { return addsub(a, b, 0); }
double __subdf3(double a, double b) { return addsub(a, b, 0x80000000UL); }
double __divdf3(double a, double b) {
	du x, y; x.d = a; y.d = b;
	ul s = (x.w.hi ^ y.w.hi) & 0x80000000UL;
	int e = (int)((x.w.hi >> 20) & 0x7ff) - (int)((y.w.hi >> 20) & 0x7ff) + 1023;
	if (!((x.w.hi >> 20) & 0x7ff)) { x.w.hi = s; x.w.lo = 0; return x.d; }
	ul rh = (x.w.hi & 0xfffff) | 0x100000, rl = x.w.lo, dh = (y.w.hi & 0xfffff) | 0x100000, dl = y.w.lo, qh = 0, ql = 0;
	if (rh < dh || (rh == dh && rl < dl)) { rh = rh + rh + (rl >> 31); rl += rl; e--; }
	for (int i = 0; i < 54; i++) {                /* 53 bits and the rounding one */
		qh = qh + qh + (ql >> 31); ql += ql;
		if (rh > dh || (rh == dh && rl >= dl)) { rh -= dh + (rl < dl); rl -= dl; ql |= 1; }
		rh = rh + rh + (rl >> 31); rl += rl;
	}
	ul r = ql & 1; ql = (ql >> 1) | (qh << 31); qh >>= 1;
	if (r && ((rh | rl) || (ql & 1))) if (++ql == 0) qh++;
	x.w.hi = s | (((ul)(e - 1) << 20) + qh); x.w.lo = ql;
	return x.d;
}
