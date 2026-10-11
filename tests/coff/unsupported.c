int function(int x)
{
	volatile char storage[2147483600];
	storage[x] = 1;
	return storage[x / 2];
}
