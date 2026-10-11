/* Declarations, initialisers and labels in the forms C allows and that ddc once
   read wrongly. */
typedef int Numbers[];
struct Point
{
	int x;
	int y;
};
struct Box
{
	struct Point corner[2];
	int tag;
	const char* name;
};
struct Text
{
	char text[8];
	int after;
};

int tentative;
int tentative = 5;
int tentative;
static int hidden(void);
int completed[];
int completed[3];
extern int pair[2];
int pair[] = {7, 8};
Numbers three = {1, 2, 3};
Numbers two = {1, 2};
int target;
int* pointers[3] = {&target, [0] = 0, [1] = &target, [1] = &tentative};
struct Box box = {.corner[0].y = 2, 3, 4, 9, "box"};
struct Text joined = {"ab" "cd", 6};
char wide_tail[] = {"xy" "z",};
unsigned short joined_wide[] = L"a" "bc";
int matrix[2][3] = {[0][1] = 5, 6, 7, 8};
struct Point replaced[2] = {{1, 2}, [0].x = 9, [0] = {3}};
int absolute_check = (char*)8 - (char*)4;
int (*unnamed_parameter)(int(int), int);

static int apply(int (*f)(int), int value) { return (*f)(value) + (***f)(value) + (&*f)(value); }
static int twice(int value) { return value * 2; }
static int takes_function(int function(int), int value) { return function(value); }
static int first_of(int values[static 2]) { return values[0]; }

static int hidden(void)
{
	extern int late;
	return late;
}
int late = 11;

static int name_length(void)
{
	const char* name = __func__;
	int length = 0;
	while (name[length] != 0) length += 1;
	return length + (int)sizeof __func__;
}

static int labels(int value)
{
	switch (value)
	{
	case 1:
		int inside = 40;
		return inside + 2;
	default:
	}
	goto end;
end:
	int last = 7;
	return last;
}

int main(void)
{
	Numbers local = {4, 5, 6, 7};
	Numbers other = {4};
	struct Text text = {"abc" "de", 3};
	struct Box inner = {.corner = {{1, 2}, {3, 4}}, .corner[1].x = 8, 6, 5, "in"};
	char picked[2] = {"abc"[1], "abc"[2]};
	const char* chosen = (0, "comma");
	if (tentative != 5 || completed[2] != 0 || sizeof completed != 12) return 1;
	if (pair[1] != 8 || sizeof three != 12 || sizeof two != 8) return 2;
	if (sizeof local != 16 || sizeof other != 4 || local[3] != 7) return 3;
	if (pointers[0] != 0 || pointers[1] != &tentative || pointers[2] != 0) return 4;
	if (box.corner[0].x != 0 || box.corner[0].y != 2 || box.corner[1].x != 3 || box.corner[1].y != 4) return 5;
	if (box.tag != 9 || box.name[0] != 'b') return 6;
	if (joined.text[3] != 'd' || joined.text[4] != 0 || joined.after != 6) return 7;
	if (sizeof wide_tail != 4 || wide_tail[2] != 'z' || sizeof joined_wide != 8 || joined_wide[2] != 'c') return 8;
	if (picked[0] != 'b' || picked[1] != 'c') return 9;
	if (matrix[0][1] != 5 || matrix[0][2] != 6 || matrix[1][0] != 7 || matrix[1][1] != 8) return 10;
	if (replaced[0].x != 3 || replaced[0].y != 0) return 11;
	if (absolute_check != 4) return 12;
	if (apply(twice, 3) != 18 || takes_function(twice, 4) != 8 || first_of(pair) != 7) return 13;
	if (hidden() != 11) return 14;
	if (name_length() != 11 + 12) return 15;
	if (labels(1) != 42 || labels(2) != 7) return 16;
	if (text.text[4] != 'e' || text.text[5] != 0 || text.after != 3) return 17;
	if (inner.corner[0].x != 1 || inner.corner[1].x != 8 || inner.corner[1].y != 6 || inner.tag != 5) return 18;
	if (chosen[4] != 'a') return 19;
	if (sizeof(int[]){1, 2, 3} != 12) return 20;
	return 0;
}
