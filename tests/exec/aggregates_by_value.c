/* Structures and unions passed and returned by value, in registers and by
   address, directly, through a pointer, and past the fourth argument. */

int printf(const char *format, ...);

typedef struct { char c; } One;
typedef struct { short a; } Two;
typedef struct { char a, b, c; } Three;
typedef struct { int a; } Four;
typedef struct { int a, b; } Eight;
typedef struct { float f; } Single;
typedef struct { double d; } Double;
typedef struct { long long a; int b; } Twelve;
typedef struct { int values[40]; } Large;
typedef union { long long whole; unsigned char bytes[8]; } Mixed;
typedef struct { const char *text; long long length; } Text;

static One one(char c) { One r; r.c = c; return r; }
Two two(int a) { Two r = { (short)a }; return r; }
Three three(int a) { Three r = { (char)a, (char)(a + 1), (char)(a + 2) }; return r; }
Four four(int a) { return (Four){ a }; }
Eight eight(int a, int b) { Eight r; r.a = a; r.b = b; return r; }
Single single(float f) { Single r = { f }; return r; }
Double twice(Double d) { d.d *= 2.0; return d; }
Twelve twelve(long long a, int b) { return (Twelve){ a, b }; }
Mixed mixed(long long whole) { Mixed r; r.whole = whole; return r; }

Large large(int start)
{
	Large r;
	int i;
	for (i = 0; i < 40; i += 1) r.values[i] = start + i;
	return r;
}

/* Writes to its parameter, which must not reach the caller's object. */
int total(Large l)
{
	int i, sum = 0;
	for (i = 0; i < 40; i += 1) { sum += l.values[i]; l.values[i] = -1; }
	return sum;
}

int many(int a, Eight b, Three c, double d, Twelve e, Four f, Large g, One h, Double i)
{
	return a + b.a + b.b + c.a + c.b + c.c + (int)d + (int)e.a + e.b + f.a + g.values[3] + h.c + (int)i.d;
}

Large recurse(Large l, int depth)
{
	if (depth == 0) return l;
	l.values[depth] += depth;
	return recurse(l, depth - 1);
}

Eight swap(Eight e) { return eight(e.b, e.a); }

static Twelve choose(int which, Twelve a, Twelve b) { return which ? a : b; }

static int counter;
static Four counted(void) { counter += 1; return four(counter); }

Eight (*indirect)(int, int) = eight;
Large (*indirect_large)(int) = large;

int main(void)
{
	Eight e = eight(3, 4);
	Large l = large(100);
	Large m;
	Twelve t = { 7, 8 };
	Twelve u = { 9, 10 };
	Three h;
	int i, sum;

	if (one('x').c != 'x' || two(-5).a != -5) return 1;
	h = three(5);
	if (h.a != 5 || h.b != 6 || h.c != 7) return 2;
	if (four(9).a != 9 || e.a != 3 || e.b != 4) return 3;
	if (single(1.5f).f != 1.5f || twice((Double){ 2.25 }).d != 4.5) return 4;
	if (twelve(1LL << 40, 6).a != 1LL << 40 || twelve(5, 6).b != 6) return 5;
	if (mixed(0x0102030405060708LL).bytes[7] != 1) return 6;
	if (large(10).values[39] != 49) return 7;
	if (total(l) != 100 * 40 + 780 || l.values[0] != 100) return 8;
	if (total(large(0)) != 780) return 9;
	if (many(1, e, h, 2.9, t, four(4), l, one(2), twice((Double){ 5 })) != 1 + 7 + 18 + 2 + 15 + 4 + 103 + 2 + 10) return 10;
	m = recurse(l, 20);
	for (i = 0, sum = 0; i < 40; i += 1) sum += m.values[i] - l.values[i];
	if (sum != 210) return 11;
	e = swap(e);
	if (e.a != 4 || e.b != 3) return 12;
	e = swap(swap(e));
	if (e.a != 4 || e.b != 3) return 13;
	if (choose(1, t, u).a != 7 || choose(0, t, u).b != 10) return 14;
	if ((e.a > 3 ? t : u).a != 7 || (e.a < 3 ? t : u).a != 9) return 15;
	if ((t = u).b != 10 || t.a != 9) return 16;
	if ((counted(), counted()).a != 2 || counter != 2) return 17;
	if (indirect(8, 9).b != 9 || indirect_large(1).values[1] != 2) return 18;
	l = large(l.values[5]);
	if (l.values[0] != 105 || l.values[39] != 144) return 19;
	for (i = 0, sum = 0; i < 10; i += 1) sum += eight(i, 1).a * eight(1, i).b;
	if (sum != 285) return 20;
	printf("%d %d\n", e.a, large(3).values[2]);
	return 0;
}
