/* Integer control flow and calls shared by the MASM and direct-object tests. */
int printf(const char *format, ...);

int compare_signed(long long a, long long b) {
    return (a == b) + 2 * (a != b) + 4 * (a < b) + 8 * (a <= b)
           + 16 * (a > b) + 32 * (a >= b);
}

int compare_unsigned(unsigned long long a, unsigned long long b) {
    return (a == b) + 2 * (a != b) + 4 * (a < b) + 8 * (a <= b)
           + 16 * (a > b) + 32 * (a >= b);
}

int compare_int(int a, int b) {
    return (a == b) + 2 * (a != b) + 4 * (a < b) + 8 * (a <= b);
}

int compare_uint(unsigned int a, unsigned int b) {
    return (a == b) + 2 * (a != b) + 4 * (a < b) + 8 * (a <= b);
}

int truth(long long x) {
    if (x) return 7;
    return 9;
}

int rotate(int count, int a, int b, int c) {
    int i;
    for (i = 0; i < count; i = i + 1) {
        int old = a;
        a = b;
        b = c;
        c = old;
    }
    return a * 100 + b * 10 + c;
}

int conditional_loop(int count) {
    int i;
    int total = 0;
    for (i = 0; i < count; i = i + 1) {
        if (i == 7) break;
        if ((i & 1) == 0) continue;
        total = total + i;
    }
    return total;
}

int choose(int selector) {
    int result = 0;
    switch (selector) {
    case 0: result = 1;
    case 1: result = result + 2; break;
    case 2: return -3;
    default: result = 4;
    }
    return result;
}

int backward(int n) {
    int total = 0;
again:
    if (n <= 0) return total;
    total = total + n;
    n = n - 1;
    goto again;
}

static long long weighted(long long a, long long b, long long c, long long d,
                          long long e, long long f) {
    return a + b * 2 + c * 3 + d * 4 + e * 5 + f * 6;
}

long long indirect(long long (*fn)(long long, long long, long long, long long,
                                  long long, long long), long long x) {
    return fn(x, x + 1, x + 2, x + 3, x + 4, x + 5);
}

int recurse(int n) {
    if (n < 2) return 1;
    return n * recurse(n - 1);
}

int loop_calls(int n) {
    int total = 0;
    while (n > 0) {
        total = total + recurse(n);
        n = n - 1;
    }
    return total;
}

/* More than 64 live phis must all be copied on the loop backedge. */
int wide_phi(int count) {
    int v1=1, v2=2, v3=3, v4=4, v5=5, v6=6, v7=7, v8=8, v9=9, v10=10;
    int v11=11, v12=12, v13=13, v14=14, v15=15, v16=16, v17=17, v18=18, v19=19, v20=20;
    int v21=21, v22=22, v23=23, v24=24, v25=25, v26=26, v27=27, v28=28, v29=29, v30=30;
    int v31=31, v32=32, v33=33, v34=34, v35=35, v36=36, v37=37, v38=38, v39=39, v40=40;
    int v41=41, v42=42, v43=43, v44=44, v45=45, v46=46, v47=47, v48=48, v49=49, v50=50;
    int v51=51, v52=52, v53=53, v54=54, v55=55, v56=56, v57=57, v58=58, v59=59, v60=60;
    int v61=61, v62=62, v63=63, v64=64, v65=65, v66=66, v67=67, v68=68, v69=69, v70=70;
    while (count > 0) {
        v1++; v2++; v3++; v4++; v5++; v6++; v7++; v8++; v9++; v10++;
        v11++; v12++; v13++; v14++; v15++; v16++; v17++; v18++; v19++; v20++;
        v21++; v22++; v23++; v24++; v25++; v26++; v27++; v28++; v29++; v30++;
        v31++; v32++; v33++; v34++; v35++; v36++; v37++; v38++; v39++; v40++;
        v41++; v42++; v43++; v44++; v45++; v46++; v47++; v48++; v49++; v50++;
        v51++; v52++; v53++; v54++; v55++; v56++; v57++; v58++; v59++; v60++;
        v61++; v62++; v63++; v64++; v65++; v66++; v67++; v68++; v69++; v70++;
        count--;
    }
    return v1+v2+v3+v4+v5+v6+v7+v8+v9+v10
           +v11+v12+v13+v14+v15+v16+v17+v18+v19+v20
           +v21+v22+v23+v24+v25+v26+v27+v28+v29+v30
           +v31+v32+v33+v34+v35+v36+v37+v38+v39+v40
           +v41+v42+v43+v44+v45+v46+v47+v48+v49+v50
           +v51+v52+v53+v54+v55+v56+v57+v58+v59+v60
           +v61+v62+v63+v64+v65+v66+v67+v68+v69+v70;
}

int main(void) {
    if (compare_signed(-9, 3) != 14 || compare_signed(9, -3) != 50 ||
        compare_signed(-3, -3) != 41) return 1;
    if (compare_unsigned(0x8000000000000000ULL, 3) != 50 ||
        compare_unsigned(3, 0x8000000000000000ULL) != 14 ||
        compare_unsigned(0xffffffffffffffffULL, 0xffffffffffffffffULL) != 41) return 2;
    if (compare_int(-9, 3) != 14 || compare_int(3, -9) != 2 || compare_int(3, 3) != 9) return 3;
    if (compare_uint(0xffffffffu, 3) != 2 || compare_uint(3, 0xffffffffu) != 14 ||
        compare_uint(0x80000000u, 0x80000000u) != 9) return 4;
    if (truth(0x100000000LL) != 7 || truth(0) != 9) return 5;
    if (rotate(0, 1, 2, 3) != 123 || rotate(1, 1, 2, 3) != 231 ||
        rotate(2, 1, 2, 3) != 312 || rotate(30, 1, 2, 3) != 123) return 6;
    if (conditional_loop(0) != 0 || conditional_loop(5) != 4 || conditional_loop(20) != 9) return 7;
    if (choose(0) != 3 || choose(1) != 2 || choose(2) != -3 || choose(10) != 4) return 8;
    if (backward(10) != 55 || backward(-1) != 0) return 9;
    if (weighted(-1, 2, -3, 4, -5, 6) != 21 || indirect(weighted, 1) != 91) return 10;
    if (loop_calls(5) != 153) return 11;
    if (wide_phi(0) != 2485 || wide_phi(5) != 2835) return 12;
    printf("control=%d calls=%d\n", rotate(20, 1, 2, 3), loop_calls(5));
    return 0;
}
