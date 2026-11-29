/* Two translation units linked into one image: data and functions shared by
   name, static names private to each unit, and a function pointer passed
   across. The other unit is units/linked_other.c. */
#include "dostest.h"

extern int shared_counter;
extern long shared_table[4];
extern const char* shared_name;
int bump(int by);
long table_sum(void);
int call_back(int (*function)(int), int value);

int local_value = 40;

static int helper(int value)
{
	return value + 1000;
}

static int doubled(int value)
{
	return value * 2;
}

int unit_main_value(void)
{
	return local_value + 2;
}

int main(void)
{
	CHECK(shared_counter == 7);
	CHECK(bump(3) == 10 && shared_counter == 10);
	shared_table[3] = 400000L;
	CHECK(table_sum() == 100000L + 200000L + 400000L);
	CHECK(helper(1) == 1001);
	CHECK(call_back(doubled, 21) == 42 + 1);
	CHECK(shared_name[0] == 'o' && shared_name[4] == 'r');
	return test_result();
}
