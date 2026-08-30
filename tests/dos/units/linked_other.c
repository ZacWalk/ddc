/* The second unit of linked.c. */
int shared_counter = 7;
long shared_table[4] = {100000L, 200000L};
const char* shared_name = "other";
extern int local_value;
int unit_main_value(void);

static int helper(int value)
{
	return value - 1000;
}

int bump(int by)
{
	shared_counter += by;
	return shared_counter;
}

long table_sum(void)
{
	long total = 0;
	int i;
	for (i = 0; i < 4; i++) total += shared_table[i];
	return total;
}

int call_back(int (*function)(int), int value)
{
	return function(value) + helper(1001) + (unit_main_value() - local_value - 2);
}
