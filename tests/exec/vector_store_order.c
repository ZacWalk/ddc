/* A vectorised loop that both reads and clears an element must read it first. */
int cells[37];

static int drain(void)
{
	int sum = 0;
	int index;
	for (index = 0; index < 37; index += 1)
	{
		sum += cells[index];
		cells[index] = 0;
	}
	return sum;
}

static int swap_out(int* to, int* from, int value, int count)
{
	int sum = 0;
	int index;
	for (index = 0; index < count; index += 1)
	{
		int old = from[index];
		to[index] = value;
		sum += old;
	}
	return sum;
}

static int store_then_read(int* to, int value, int count)
{
	int sum = 0;
	int index;
	for (index = 0; index < count; index += 1)
	{
		int old = to[index];
		to[index] = old + value;
		sum += to[index] - old;
	}
	return sum;
}

int main(void)
{
	int index;
	int total = 0;
	for (index = 0; index < 37; index += 1) cells[index] = index;
	if (drain() != 666) return 1;
	for (index = 0; index < 37; index += 1) total += cells[index];
	if (total != 0) return 2;
	for (index = 0; index < 37; index += 1) cells[index] = index;
	if (swap_out(cells, cells, 5, 37) != 666) return 3;
	if (swap_out(cells + 1, cells, 5, 36) != 180) return 4;
	if (store_then_read(cells, 3, 37) != 111 || cells[36] != 8) return 5;
	return 0;
}
