/* One row of z = A * sin(r) * e^(-r/8), r = sqrt(x2 + y2). The SAME source twice:
   -DSOFT -msoft-float (no FPU) and -m68881 (FSQRT, FSIN, FETOX of the 68882). */
#ifdef SOFT
double s_sin(double), s_exp(double), s_sqrt(double);
#define SQRT s_sqrt
#define SIN  s_sin
#define EXP  s_exp
#define ROW  row_soft
#else
static inline double SQRT(double x) { double r; __asm__("fsqrt%.x %1,%0" : "=f"(r) : "f"(x)); return r; }
static inline double SIN(double x)  { double r; __asm__("fsin%.x %1,%0"  : "=f"(r) : "f"(x)); return r; }
static inline double EXP(double x)  { double r; __asm__("fetox%.x %1,%0" : "=f"(r) : "f"(x)); return r; }
#define ROW  row_fpu
#endif
void ROW(int j, int w, int d, short *out) {
	double y = (j - d / 2) * (26.0 / d), y2 = y * y, st = 34.0 / w;
	for (int i = 0; i < w; i++) {
		double x = (i - w / 2) * st, r = SQRT(x * x + y2);
		out[i] = (short)(int)(1024.0 * SIN(r) * EXP(r * -0.125));
	}
}
