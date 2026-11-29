/* Memory: pointers and their arithmetic, arrays, structures packed to the
   byte, unions, copies, strings, static and global data with addresses in it. */
#include "dostest.h"

struct packed
{
	char tag;
	int value;
	long total;
	char name[3];
};

struct node
{
	struct node* next;
	int key;
};

union overlay
{
	unsigned long whole;
	unsigned int words[2];
	unsigned char bytes[4];
};

struct grid
{
	int cells[3][4];
	struct packed inner;
};

static const char greeting[] = "Hello, DOS";
static const char* const words[] = {"zero", "one", "two", "three"};
static int numbers[8] = {5, 3, 9, 1};
static int* const middle = &numbers[4];
static struct node chain[3] = {{&chain[1], 1}, {&chain[2], 2}, {0, 3}};
static struct packed sample = {'s', -2, 70000L, {'a', 'b', 'c'}};
static char buffer[40];
static long zeroed[20];
static volatile int five = 5;

static int length(const char* text)
{
	const char* end = text;
	while (*end) end++;
	return (int)(end - text);
}

static void copy(char* to, const char* from)
{
	while ((*to++ = *from++) != '\0')
	{
	}
}

static int compare(const char* left, const char* right)
{
	while (*left && *left == *right)
	{
		left++;
		right++;
	}
	return (unsigned char)*left - (unsigned char)*right;
}

static int counter(void)
{
	static int calls = 100;
	return calls++;
}

static void fill(void* to, int value, unsigned size)
{
	unsigned char* bytes = (unsigned char*)to;
	while (size--) *bytes++ = (unsigned char)value;
}

static long sum_long(const long* values, int count)
{
	long total = 0;
	while (count-- > 0) total += *values++;
	return total;
}

static void swap(int* left, int* right)
{
	int held = *left;
	*left = *right;
	*right = held;
}

int main(void)
{
	struct packed local;
	struct packed copy_of;
	struct grid grid;
	union overlay overlay;
	struct node* walk;
	int keys = 0;
	int i;
	int j;
	char text[16];
	int pair[2];
	long longs[5];
	unsigned char bytes[300];

	CHECK(sizeof(int) == 2 && sizeof(long) == 4 && sizeof(long long) == 8 && sizeof(void*) == 2);
	CHECK(sizeof(struct packed) == 10 && sizeof(union overlay) == 4 && sizeof(struct node) == 4);
	CHECK(sizeof(struct grid) == 34 && sizeof(greeting) == 11);
	CHECK((char*)&sample.total - (char*)&sample == 3 && (char*)&sample.name - (char*)&sample == 7);

	CHECK(length(greeting) == 10 && greeting[7] == 'D');
	CHECK(compare(words[2], "two") == 0 && compare(words[1], words[3]) < 0 && compare(words[3], "thre") > 0);
	copy(buffer, greeting);
	copy(buffer + length(buffer), "!");
	CHECK(compare(buffer, "Hello, DOS!") == 0);

	CHECK(numbers[0] + numbers[2] == 14 && numbers[5] == 0 && middle - numbers == 4);
	middle[1] = 77;
	CHECK(numbers[5] == 77 && *(middle + 1) == 77 && middle[-1] == 1);
	swap(&numbers[0], &numbers[1]);
	CHECK(numbers[0] == 3 && numbers[1] == 5);

	for (walk = chain; walk != 0; walk = walk->next) keys = keys * 10 + walk->key;
	CHECK(keys == 123);

	CHECK(sample.tag == 's' && sample.value == -2 && sample.total == 70000L && sample.name[2] == 'c');
	local = sample;
	local.value = 1234;
	copy_of = local;
	CHECK(copy_of.value == 1234 && copy_of.total == 70000L && copy_of.name[0] == 'a' && sample.value == -2);
	{
		struct packed initialised = copy_of;
		CHECK(initialised.value == 1234 && initialised.name[2] == 'c' && initialised.tag == 's');
	}

	for (i = 0; i < 3; i++)
		for (j = 0; j < 4; j++) grid.cells[i][j] = i * 10 + j;
	grid.inner = sample;
	CHECK(grid.cells[2][3] == 23 && grid.cells[1][0] == 10 && grid.inner.total == 70000L);
	CHECK(&grid.cells[1][0] - &grid.cells[0][0] == 4);

	overlay.whole = 0x12345678UL;
	CHECK(overlay.words[0] == 0x5678 && overlay.words[1] == 0x1234);
	CHECK(overlay.bytes[0] == 0x78 && overlay.bytes[3] == 0x12);
	overlay.bytes[1] = 0xff;
	CHECK(overlay.whole == 0x1234ff78UL);

	CHECK(counter() == 100 && counter() == 101 && counter() == 102);

	for (i = 0; i < 20; i++) CHECK(zeroed[i] == 0);
	fill(bytes, 0xa5, sizeof(bytes));
	CHECK(bytes[0] == 0xa5 && bytes[299] == 0xa5);
	fill(bytes + 10, 0, 5);
	CHECK(bytes[9] == 0xa5 && bytes[10] == 0 && bytes[14] == 0 && bytes[15] == 0xa5);

	for (i = 0; i < 5; i++) longs[i] = 100000L * (i + 1);
	CHECK(sum_long(longs, five) == 1500000L);
	CHECK(&longs[4] - &longs[1] == 3 && (char*)&longs[4] - (char*)&longs[1] == 12);

	{
		struct packed array[4];
		struct packed* cursor = array;
		int total = 0;
		for (i = 0; i < 4; i++)
		{
			array[i].tag = (char)('A' + i);
			array[i].value = i * 100;
		}
		cursor += 2;
		CHECK(cursor->tag == 'C' && cursor[1].value == 300 && (char*)cursor - (char*)array == 20);
		for (cursor = &array[3]; cursor >= array; cursor--) total += cursor->value;
		CHECK(total == 600);
	}

	{
		char* p = text;
		const char* q = "abc";
		int offset = five;
		*p++ = 'x';
		*p = *q;
		p[offset - 4] = q[2];
		p[2] = '\0';
		CHECK(compare(text, "xac") == 0);
		pair[0] = 1;
		pair[1] = 2;
		CHECK(*(pair + 1) == 2 && 1[pair] == 2);
	}

	{
		/* A local initialised from a string and an aggregate with gaps. */
		char word[8] = "dos";
		int partial[6] = {1, 2};
		struct packed filled = {'f'};
		CHECK(word[0] == 'd' && word[3] == 0 && word[7] == 0);
		CHECK(partial[1] == 2 && partial[2] == 0 && partial[5] == 0);
		CHECK(filled.tag == 'f' && filled.value == 0 && filled.total == 0 && filled.name[2] == 0);
	}
	return test_result();
}
