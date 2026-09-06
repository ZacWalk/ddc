/* Small-model MZ .EXE: separate code and data segments, large BSS that would
   not leave room in a tiny .COM, non-null addresses for the first global and
   function, function pointers, __seg != __psp, PSP reads via __far_copy, and
   DOS memory allocation after startup shrinks the program block. */
#include "dostest.h"

int first_global = 123;
char large_bss[50000];

static int add_seven(int x)
{
	return x + 7;
}

static int mul_three(int x)
{
	return x * 3;
}

typedef int (*op_fn)(int);
op_fn ops[2] = {add_seven, mul_three};

int main(void)
{
	unsigned int data_seg = __seg();
	unsigned int psp_seg = __psp();
	unsigned int dos_seg;
	unsigned char psp_sig[2];
	unsigned char src[11];
	unsigned char dst[11];
	int i;

	CHECK((unsigned int)&first_global != 0);
	CHECK((unsigned int)&add_seven != 0);
	CHECK(first_global == 123);

	/* Verify BSS was zeroed across the whole 50 KiB array. */
	CHECK(large_bss[0] == 0 && large_bss[25000] == 0 && large_bss[49999] == 0);
	large_bss[0] = 0x5a;
	large_bss[49999] = 0x3c;
	CHECK(large_bss[0] == 0x5a && large_bss[49999] == 0x3c);

	/* Indirect function calls via global table in DS into CS. */
	CHECK(ops[0](10) == 17);
	CHECK(ops[1](10) == 30);

	/* In an .EXE, DS is above the PSP and code segments, and PSP:0000 holds INT 20h (CD 20). */
	CHECK(data_seg != 0 && psp_seg != 0 && data_seg > psp_seg);
	__int21(0x6200, 0, 0, 0);
	CHECK((unsigned int)__bx == psp_seg);
	__far_copy(data_seg, (unsigned int)psp_sig, psp_seg, 0, 2);
	CHECK(psp_sig[0] == 0xcd && psp_sig[1] == 0x20);

	/* Startup shrunk our block with AH=4Ah, so DOS AH=48h can allocate a far block. */
	dos_seg = (unsigned int)__int21(0x4800, 16, 0, 0);
	CHECK(__cf == 0 && dos_seg != 0);
	for (i = 0; i < 11; i = i + 1)
	{
		src[i] = (unsigned char)(0x41 + i);
		dst[i] = 0;
	}
	__far_copy(dos_seg, 0, data_seg, (unsigned int)src, 11);
	__far_copy(data_seg, (unsigned int)dst, dos_seg, 0, 11);
	for (i = 0; i < 11; i = i + 1) CHECK(dst[i] == src[i]);

	/* Edge counts for __far_copy: 0 bytes and 1 byte. */
	dst[0] = 0x99;
	__far_copy(data_seg, (unsigned int)dst, dos_seg, 0, 0);
	CHECK(dst[0] == 0x99);
	__far_copy(data_seg, (unsigned int)dst, dos_seg, 5, 1);
	CHECK(dst[0] == src[5]);

	/* Free the DOS block (ES must be set? No, we leave it to DOS exit or keep it simple). */
	return test_result();
}
