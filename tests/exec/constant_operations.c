/* Character constants of several characters, and division of -32768 at the width
   of int. On Win64 int is 32 bits, so -32768 / -1 is the int 32768, and the
   quotient computed while the program runs agrees with the one folded at compile
   time. A lone character is signed, as char is. */
int printf(const char *format, ...);

static int quotient_of(int value)
{
    return value / -1;
}

static const int folded = -32768 / -1;

int main(void)
{
    int runtime = quotient_of(-32768);
    printf("%d %d %d\n", folded, runtime, 'ab' == 0x6162);
    printf("%x %x %x\n", 'ab', 'RIFF', '\377');
    return 0;
}
