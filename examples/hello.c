#ifndef __DOS__
int puts(const char* text);
#endif

int main(void)
{
#ifdef __DOS__
	const char* text = "Hello from ddc!\r\n";
	while (*text != '\0')
	{
		__int21(0x0200, 0, 0, *text);
		text++;
	}
	return 0;
#else
	return puts("Hello from ddc!") < 0;
#endif
}
