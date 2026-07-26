/* Integer operators, precedence, unsigned behaviour and shifts. */
int main(void) {
    if (2 + 3 * 4 != 14) return 1;
    if ((2 + 3) * 4 != 20) return 2;
    if (17 / 5 != 3) return 3;
    if (17 % 5 != 2) return 4;
    if (-17 / 5 != -3) return 5;
    if (-17 % 5 != -2) return 6;

    {
        unsigned int u = 4294967295u;
        if (u / 3u != 1431655765u) return 7;
        if (u % 7u != 3u) return 8;
        if ((int)(u + 1u) != 0) return 9;
    }

    {
        int x = -8;
        unsigned int y = 0xF0000000u;
        if (x >> 1 != -4) return 10;
        if (y >> 4 != 0x0F000000u) return 11;
        if (1 << 20 != 1048576) return 12;
    }

    if ((0xF0 & 0x3C) != 0x30) return 13;
    if ((0xF0 | 0x0F) != 0xFF) return 14;
    if ((0xFF ^ 0x0F) != 0xF0) return 15;
    if (~0 != -1) return 16;

    {
        long long big = 1000000007LL;
        if (big * 3LL != 3000000021LL) return 17;
        if (big / 7LL != 142857143LL) return 18;
    }

    {
        int a = 5;
        int b = 3;
        if (!(a > b)) return 19;
        if (a >= b == 0) return 20;
        if ((a < b) != 0) return 21;
        if ((a == 5 && b == 3) != 1) return 22;
        if ((a == 9 || b == 3) != 1) return 23;
        if ((a == 9 && b == 3) != 0) return 24;
    }

    {
        int n = 10;
        n += 5;
        if (n != 15) return 25;
        n -= 3;
        if (n != 12) return 26;
        n *= 2;
        if (n != 24) return 27;
        n /= 4;
        if (n != 6) return 28;
        n %= 4;
        if (n != 2) return 29;
        n <<= 4;
        if (n != 32) return 30;
        n >>= 2;
        if (n != 8) return 31;
        n |= 1;
        if (n != 9) return 32;
        n &= 12;
        if (n != 8) return 33;
        n ^= 15;
        if (n != 7) return 34;
    }

    {
        int i = 5;
        int j = i++;
        if (j != 5 || i != 6) return 35;
        j = ++i;
        if (j != 7 || i != 7) return 36;
        j = i--;
        if (j != 7 || i != 6) return 37;
        j = --i;
        if (j != 5 || i != 5) return 38;
    }

    {
        int c = 3;
        if ((c > 2 ? 100 : 200) != 100) return 39;
        if ((c > 5 ? 100 : 200) != 200) return 40;
    }

    return 0;
}
