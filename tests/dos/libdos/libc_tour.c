/* A program on libdos's C library, dos/lib/libc.c, which it includes as libdos
   programs may: formatted output, strings, memory, files and the allocator.
   run_dos_libdos_tests.cmake builds it with ddc's driver and with libdos's
   demu --cc and compares what the two print. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <limits.h>
#include <stdint.h>
#include <libc.c>

struct record
{
	char tag;
	int16_t count;
	int32_t total;
	char name[9];
};

static int compare_records(const struct record* left, const struct record* right)
{
	if (left->total != right->total) return left->total < right->total ? -1 : 1;
	return strcmp(left->name, right->name);
}

static void sort_records(struct record* records, int count)
{
	int i;
	int j;
	for (i = 1; i < count; i++)
	{
		struct record held;
		memcpy(&held, &records[i], sizeof(held));
		for (j = i - 1; j >= 0 && compare_records(&records[j], &held) > 0; j--)
		{
			memcpy(&records[j + 1], &records[j], sizeof(held));
		}
		memcpy(&records[j + 1], &held, sizeof(held));
	}
}

int main(void)
{
	static const char* const names[] = {"delta", "alpha", "echo", "charlie", "bravo"};
	static const long totals[] = {70000L, -5L, 70000L, 123456789L, 0L};
	char buffer[80];
	struct record* records;
	FILE* file;
	char* text;
	long size;
	int count;
	int i;

	printf("printf: %d %i %u %x %X %c %s %%\n", -42, 32767, 40000u, 0xbeef, 0xbeef, 'Z', "text");
	printf("long: %ld %lu %lx %ld\n", -100000L, 3000000000ul, 0xdeadbeeful, LONG_MIN);
	printf("limits: %d %d %u %ld\n", INT_MIN, INT_MAX, UINT_MAX, LONG_MAX);

	count = sprintf(buffer, "%d-%s-%c", 7, "seven", '!');
	printf("sprintf: %s %d %d\n", buffer, count, (int)strlen(buffer));
	count = snprintf(buffer, 6, "%s", "truncated");
	printf("snprintf: %s %d\n", buffer, count);

	strcpy(buffer, "abcdef");
	memmove(buffer + 2, buffer, 4);
	printf("memmove up: %s\n", buffer);
	strcpy(buffer, "abcdef");
	memmove(buffer, buffer + 2, 4);
	printf("memmove down: %s\n", buffer);
	strcpy(buffer, "Hello");
	strcat(buffer, ", World");
	printf("strcat: %s %d\n", buffer, (int)strlen(buffer));
	printf("strchr: %s strrchr: %s\n", strchr(buffer, 'o'), strrchr(buffer, 'o'));
	printf("compare: %d %d %d %d %d\n", strcmp("abc", "abd"), strcmp("abc", "abc"), strncmp("abcx", "abcy", 3),
	       strcasecmp("HeLLo", "hello"), memcmp("ab", "aa", 2));
	strncpy(buffer, "xy", 5);
	printf("strncpy: %s %d\n", buffer, buffer[4]);

	printf("atoi: %d %d %ld %ld\n", atoi("  -1234"), atoi("+77x"), atol("2147483647"), atol("-65536"));
	printf("abs: %d %ld\n", abs(-300), labs(-70000L));
	srand(1);
	printf("rand:");
	for (i = 0; i < 5; i++) printf(" %d", rand());
	printf("\n");

	records = (struct record*)calloc(5, sizeof(struct record));
	for (i = 0; i < 5; i++)
	{
		records[i].tag = (char)('A' + i);
		records[i].count = (int16_t)(i * 3);
		records[i].total = totals[i];
		strcpy(records[i].name, names[i]);
	}
	sort_records(records, 5);
	printf("sorted:");
	for (i = 0; i < 5; i++) printf(" %c:%s:%ld", records[i].tag, records[i].name, (long)records[i].total);
	printf(" (%d bytes each)\n", (int)sizeof(struct record));

	file = fopen("LIBCTOUR.TMP", "w");
	if (file == NULL) return 10;
	for (i = 0; i < 3; i++)
	{
		count = sprintf(buffer, "line %d of %s\r\n", i + 1, names[i]);
		fwrite(buffer, 1, (size_t)count, file);
	}
	fclose(file);
	file = fopen("LIBCTOUR.TMP", "a");
	if (file == NULL) return 11;
	fwrite("appended\r\n", 1, 10, file);
	fclose(file);
	file = fopen("LIBCTOUR.TMP", "r");
	if (file == NULL) return 12;
	fseek(file, 0, SEEK_END);
	size = ftell(file);
	fseek(file, 5, SEEK_SET);
	text = (char*)malloc((size_t)size);
	count = (int)fread(text, 1, (size_t)size - 1, file);
	text[count] = 0;
	fclose(file);
	printf("file: %ld bytes, %d read from 5:\n%s", size, count, text);
	__int21(0x4100, 0, 0, (int)"LIBCTOUR.TMP");
	if (fopen("LIBCTOUR.TMP", "r") != NULL) return 13;

	printf("heap: %d\n", malloc(5000) == NULL);
	puts("done");
	return 42;
}
