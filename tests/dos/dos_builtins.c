/* Exercises __int21di (DOS rename), __int16 and __zf (BIOS keyboard buffer),
   __psp, __far_copy, and __inb. */
#include "dostest.h"

int main(void)
{
	int handle;
	int key;
	unsigned char buf[8];
	unsigned char copy[8];
	int i;
	int status;

	/* In a .COM, __psp() equals __seg(). */
	CHECK(__psp() == __seg() && __psp() != 0);

	/* __int16: drain buffer, verify ZF=1 when empty, push a key via AH=05h,
	   verify AH=01h sees ZF=0, then read it with AH=00h. */
	for (;;)
	{
		__int16(0x0100, 0, 0, 0);
		if (__zf != 0) break;
		__int16(0x0000, 0, 0, 0);
	}
	__int16(0x0100, 0, 0, 0);
	CHECK(__zf == 1);

	__int16(0x0500, 0, 0x1e61, 0); /* scan 1Eh, ASCII 'a' */
	key = __int16(0x0100, 0, 0, 0);
	CHECK(__zf == 0 && key == 0x1e61);
	key = __int16(0x0000, 0, 0, 0);
	CHECK(key == 0x1e61);
	__int16(0x0100, 0, 0, 0);
	CHECK(__zf == 1);

	/* __int21di: create a file, rename it with AH=56h, open the new name, clean up. */
	__int21(0x4100, 0, 0, (int)"DDCOLD.TMP");
	__int21(0x4100, 0, 0, (int)"DDCNEW.TMP");
	handle = __int21(0x3c00, 0, 0, (int)"DDCOLD.TMP");
	CHECK(__cf == 0);
	__int21(0x4000, handle, 4, (int)"TEST");
	__int21(0x3e00, handle, 0, 0);

	__int21di(0x5600, 0, 0, (int)"DDCOLD.TMP", (int)"DDCNEW.TMP");
	CHECK(__cf == 0);

	handle = __int21(0x3d00, 0, 0, (int)"DDCNEW.TMP");
	CHECK(__cf == 0);
	i = __int21(0x3f00, handle, 4, (int)buf);
	CHECK(__cf == 0 && i == 4 && buf[0] == 'T' && buf[3] == 'T');
	__int21(0x3e00, handle, 0, 0);
	__int21(0x4100, 0, 0, (int)"DDCNEW.TMP");
	CHECK(__cf == 0);

	/* __far_copy within DS and __inb on VGA input status port 3DAh. */
	for (i = 0; i < 8; i = i + 1)
	{
		buf[i] = (unsigned char)(10 + i);
		copy[i] = 0;
	}
	__far_copy(__seg(), (unsigned int)copy, __seg(), (unsigned int)buf, 7);
	for (i = 0; i < 7; i = i + 1) CHECK(copy[i] == buf[i]);
	CHECK(copy[7] == 0);

	status = __inb(0x3da);
	CHECK(status >= 0 && status <= 255);

	return test_result();
}
