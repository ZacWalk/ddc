/* Character constants of several characters, and division of -32768 where int is
   16 bits. 'ab' keeps both characters, and 'RIFF' keeps its last two. int cannot
   hold -32768 / -1, so the quotient is a long here, and the one computed while the
   program runs agrees with the one folded at compile time. */
#include "dostest.h"

static long quotient_of(int value)
{
    return (long)value / -1;
}

static const long folded = -32768 / -1;

int main(void)
{
    int minimum = -32768;
    CHECK('ab' == 0x6162);
    CHECK('RIFF' == 0x4646);
    CHECK('\377' == -1);
    CHECK(folded == 32768L);
    CHECK(quotient_of(minimum) == 32768L);
    CHECK((long)minimum / -1 == 32768L);
    return test_result();
}
