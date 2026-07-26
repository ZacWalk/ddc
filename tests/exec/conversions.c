/* Integer conversions, sign extension and truncation. */
int main(void) {
    {
        char c = -1;
        unsigned char uc = 255;
        if ((int)c != -1) return 1;
        if ((int)uc != 255) return 2;
        if ((int)(char)300 != 44) return 3;
    }

    {
        short s = -1000;
        unsigned short us = 65535;
        if ((int)s != -1000) return 4;
        if ((int)us != 65535) return 5;
        if ((int)(short)70000 != 4464) return 6;
    }

    {
        int i = -1;
        unsigned int u = (unsigned int)i;
        long long l = i;
        unsigned long long ul = (unsigned long long)(unsigned int)i;
        if (u != 4294967295u) return 7;
        if (l != -1LL) return 8;
        if (ul != 4294967295ULL) return 9;
    }

    {
        long long big = 0x123456789ABCDEFLL;
        if ((int)big != (int)0x89ABCDEF) return 10;
        if ((char)big != (char)0xEF) return 11;
        if ((short)big != (short)0xCDEF) return 12;
    }

    {
        int values[3];
        char *bytes = (char *)values;
        values[0] = 0x01020304;
        if (bytes[0] != 4) return 13;
        if (bytes[3] != 1) return 14;
    }

    {
        double d = 3.75;
        float f = 2.5f;
        if ((int)d != 3) return 15;
        if ((int)(d * 4.0) != 15) return 16;
        if ((double)f != 2.5) return 17;
        if ((int)(f + 0.5f) != 3) return 18;
        if (d + (double)f != 6.25) return 19;
        if (d > 4.0) return 20;
        if (!(d < 4.0)) return 21;
        if (-d != -3.75) return 22;
    }

    {
        int n = 7;
        double q = (double)n / 2.0;
        if (q != 3.5) return 23;
    }

    {
        _Bool flag = 5;
        if (flag != 1) return 24;
        flag = 0;
        if (flag != 0) return 25;
    }

    return 0;
}
