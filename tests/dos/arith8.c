/* 8-bit arithmetic. Generated, with every expected value worked out under the DOS
   data model (char 8 bits, short and int 16, long 32, long long 64); the
   operands come from volatile arrays so that none of it folds. */
#include "dostest.h"

static volatile signed char v_sc[] = {
	(signed char)15LL, (signed char)-127LL, (signed char)0LL, (signed char)-13LL, (signed char)126LL, (signed char)68LL,
	(signed char)-66LL, (signed char)19LL, (signed char)-100LL, (signed char)-1LL, (signed char)100LL, (signed char)9LL,
	(signed char)-4LL, (signed char)-44LL, (signed char)-42LL, (signed char)5LL, (signed char)16LL, (signed char)(-127LL - 1),
	(signed char)10LL, (signed char)13LL, (signed char)-16LL, (signed char)25LL, (signed char)-7LL, (signed char)7LL,
	(signed char)2LL, (signed char)-11LL, (signed char)-3LL, (signed char)112LL, (signed char)32LL, (signed char)-14LL,
	(signed char)127LL, (signed char)82LL, (signed char)-8LL, (signed char)12LL, (signed char)-122LL, (signed char)-2LL,
	(signed char)1LL, (signed char)53LL, (signed char)14LL, (signed char)6LL, (signed char)-23LL, (signed char)4LL,
	(signed char)-22LL, (signed char)-40LL, (signed char)-18LL, (signed char)43LL, (signed char)-112LL, (signed char)18LL,
	(signed char)-24LL, (signed char)-5LL, (signed char)-26LL, (signed char)-94LL, (signed char)22LL, (signed char)-15LL,
	(signed char)-96LL, (signed char)58LL, (signed char)3LL, (signed char)41LL, (signed char)97LL, (signed char)29LL,
	(signed char)-10LL, (signed char)-6LL, (signed char)-29LL, (signed char)-12LL, (signed char)-21LL, (signed char)-19LL,
	(signed char)-99LL, (signed char)23LL, (signed char)24LL, (signed char)30LL, (signed char)28LL, (signed char)-45LL,
	(signed char)8LL, (signed char)60LL,
};
static volatile unsigned char v_uc[] = {
	(unsigned char)169ULL, (unsigned char)0ULL, (unsigned char)3ULL, (unsigned char)11ULL, (unsigned char)2ULL, (unsigned char)73ULL,
	(unsigned char)7ULL, (unsigned char)6ULL, (unsigned char)21ULL, (unsigned char)28ULL, (unsigned char)17ULL, (unsigned char)52ULL,
	(unsigned char)128ULL, (unsigned char)32ULL, (unsigned char)100ULL, (unsigned char)255ULL, (unsigned char)254ULL, (unsigned char)43ULL,
	(unsigned char)9ULL, (unsigned char)23ULL, (unsigned char)10ULL, (unsigned char)49ULL, (unsigned char)129ULL, (unsigned char)16ULL,
	(unsigned char)219ULL, (unsigned char)15ULL, (unsigned char)14ULL, (unsigned char)5ULL, (unsigned char)203ULL, (unsigned char)8ULL,
	(unsigned char)12ULL, (unsigned char)30ULL, (unsigned char)40ULL, (unsigned char)59ULL, (unsigned char)75ULL, (unsigned char)102ULL,
	(unsigned char)1ULL, (unsigned char)53ULL, (unsigned char)120ULL, (unsigned char)18ULL, (unsigned char)133ULL, (unsigned char)19ULL,
	(unsigned char)24ULL, (unsigned char)20ULL, (unsigned char)4ULL, (unsigned char)36ULL, (unsigned char)42ULL, (unsigned char)13ULL,
	(unsigned char)62ULL, (unsigned char)25ULL, (unsigned char)31ULL, (unsigned char)250ULL, (unsigned char)64ULL, (unsigned char)209ULL,
	(unsigned char)29ULL, (unsigned char)33ULL, (unsigned char)242ULL,
};
static volatile int v_i[] = {
	(int)3LL, (int)-28LL, (int)81LL, (int)-2LL, (int)2LL, (int)-20LL,
	(int)1LL, (int)479LL, (int)255LL, (int)-105LL, (int)256LL, (int)-1LL,
	(int)-7LL, (int)-253LL, (int)32767LL, (int)499LL, (int)100LL, (int)9LL,
	(int)14LL, (int)12LL, (int)11LL, (int)-256LL, (int)24LL, (int)-222LL,
	(int)-41LL, (int)-244LL, (int)31LL, (int)6LL, (int)2514LL, (int)-100LL,
	(int)-182LL, (int)-32767LL, (int)7LL, (int)1342LL, (int)310LL, (int)0LL,
	(int)49LL, (int)-7836LL, (int)138LL, (int)5710LL, (int)-30047LL, (int)9837LL,
	(int)4LL, (int)10LL, (int)13LL, (int)45LL, (int)-506LL, (int)27LL,
	(int)94LL, (int)311LL, (int)40LL, (int)129LL,
};

static void test_0(void)
{
	{ int r = v_sc[0] + v_sc[1]; CHECK(r == (int)-112LL); }
	{ int r = v_sc[2] + v_sc[3]; CHECK(r == (int)-13LL); }
	{ int r = v_sc[4] + (signed char)126LL; CHECK(r == (int)252LL); }
	{ int r = (signed char)-2LL + v_sc[5]; CHECK(r == (int)66LL); }
	{ int r = v_sc[0] - v_sc[6]; CHECK(r == (int)81LL); }
	{ int r = v_sc[7] - v_sc[1]; CHECK(r == (int)146LL); }
	{ int r = v_sc[8] - (signed char)127LL; CHECK(r == (int)-227LL); }
	{ int r = (signed char)-51LL - v_sc[1]; CHECK(r == (int)76LL); }
	{ int r = v_sc[9] * v_sc[10]; CHECK(r == (int)-100LL); }
	{ int r = v_sc[11] * v_sc[12]; CHECK(r == (int)-36LL); }
	{ int r = v_sc[13] * (signed char)126LL; CHECK(r == (int)-5544LL); }
	{ int r = (signed char)-9LL * v_sc[14]; CHECK(r == (int)378LL); }
	{ int r = v_sc[15] / v_sc[16]; CHECK(r == (int)0LL); }
	{ int r = v_sc[17] / v_sc[18]; CHECK(r == (int)-12LL); }
	{ int r = v_sc[19] / (signed char)-100LL; CHECK(r == (int)0LL); }
	{ int r = (signed char)-16LL / v_sc[20]; CHECK(r == (int)1LL); }
	{ int r = v_sc[21] % v_sc[22]; CHECK(r == (int)4LL); }
	{ int r = v_sc[23] % v_sc[24]; CHECK(r == (int)1LL); }
	{ int r = v_sc[25] % (signed char)-3LL; CHECK(r == (int)-2LL); }
	{ int r = (signed char)126LL % v_sc[26]; CHECK(r == (int)0LL); }
	{ int r = v_sc[27] & v_sc[4]; CHECK(r == (int)112LL); }
	{ int r = v_sc[22] & v_sc[10]; CHECK(r == (int)96LL); }
	{ int r = v_sc[9] & (signed char)-103LL; CHECK(r == (int)-103LL); }
	{ int r = (signed char)7LL & v_sc[15]; CHECK(r == (int)5LL); }
	{ int r = v_sc[28] | v_sc[29]; CHECK(r == (int)-14LL); }
	{ int r = v_sc[30] | v_sc[24]; CHECK(r == (int)127LL); }
	{ int r = v_sc[31] | (signed char)-20LL; CHECK(r == (int)-2LL); }
	{ int r = (signed char)94LL | v_sc[32]; CHECK(r == (int)-2LL); }
	{ int r = v_sc[33] ^ v_sc[9]; CHECK(r == (int)-13LL); }
	{ int r = v_sc[24] ^ v_sc[0]; CHECK(r == (int)13LL); }
	{ int r = v_sc[34] ^ (signed char)-102LL; CHECK(r == (int)28LL); }
	{ int r = (signed char)15LL ^ v_sc[35]; CHECK(r == (int)-15LL); }
	{ int r = v_sc[36] << v_sc[19]; CHECK(r == (int)8192LL); }
	{ int r = v_sc[37] << v_sc[11]; CHECK(r == (int)27136LL); }
	{ int r = v_sc[30] << (signed char)8LL; CHECK(r == (int)32512LL); }
	{ int r = (signed char)16LL << v_sc[23]; CHECK(r == (int)2048LL); }
	{ int r = v_sc[2] >> v_sc[38]; CHECK(r == (int)0LL); }
	{ int r = v_sc[30] >> v_sc[39]; CHECK(r == (int)1LL); }
	{ int r = v_sc[20] >> (signed char)3LL; CHECK(r == (int)-2LL); }
	{ int r = (signed char)-2LL >> v_sc[19]; CHECK(r == (int)-1LL); }
}

static void test_1(void)
{
	{ int r = v_sc[2] < v_sc[2]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_sc[38] < v_sc[23]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[20] < (signed char)-100LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((signed char)51LL < v_sc[40]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[11] <= v_sc[41]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_sc[42] <= v_sc[0]) r = 1; CHECK(r == 1); }
	{ int r = v_sc[8] <= (signed char)0LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((signed char)-2LL <= v_sc[9]) r = 1; CHECK(r == 1); }
	{ int r = v_sc[1] > v_sc[35]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_sc[43] > v_sc[17]) r = 1; CHECK(r == 1); }
	{ int r = v_sc[22] > (signed char)-10LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((signed char)-7LL > v_sc[15]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[44] >= v_sc[45]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_sc[46] >= v_sc[23]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[25] >= (signed char)-26LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((signed char)20LL >= v_sc[47]) r = 1; CHECK(r == 1); }
	{ int r = v_sc[48] == v_sc[4]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_sc[0] == v_sc[23]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[49] == (signed char)-7LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((signed char)0LL == v_sc[22]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[47] != v_sc[24]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_sc[23] != v_sc[36]) r = 1; CHECK(r == 1); }
	{ int r = v_sc[50] != (signed char)7LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((signed char)12LL != v_sc[1]) r = 1; CHECK(r == 1); }
	{ int r = v_uc[0] + v_uc[1]; CHECK(r == (int)169LL); }
	{ int r = v_uc[2] + v_uc[3]; CHECK(r == (int)14LL); }
	{ int r = v_uc[4] + (unsigned char)254ULL; CHECK(r == (int)256LL); }
	{ int r = (unsigned char)0ULL + v_uc[5]; CHECK(r == (int)73LL); }
	{ int r = v_uc[6] - v_uc[7]; CHECK(r == (int)1LL); }
	{ int r = v_uc[8] - v_uc[9]; CHECK(r == (int)-7LL); }
	{ int r = v_uc[4] - (unsigned char)27ULL; CHECK(r == (int)-25LL); }
	{ int r = (unsigned char)129ULL - v_uc[6]; CHECK(r == (int)122LL); }
	{ int r = v_uc[10] * v_uc[3]; CHECK(r == (int)187LL); }
	{ int r = v_uc[11] * v_uc[12]; CHECK(r == (int)6656LL); }
	{ int r = v_uc[2] * (unsigned char)16ULL; CHECK(r == (int)48LL); }
	{ int r = (unsigned char)3ULL * v_uc[1]; CHECK(r == (int)0LL); }
	{ int r = v_uc[13] / v_uc[14]; CHECK(r == (int)0LL); }
	{ int r = v_uc[13] / v_uc[15]; CHECK(r == (int)0LL); }
	{ int r = v_uc[8] / (unsigned char)16ULL; CHECK(r == (int)1LL); }
	{ int r = (unsigned char)0ULL / v_uc[14]; CHECK(r == (int)0LL); }
}

static void test_2(void)
{
	{ int r = v_uc[1] % v_uc[15]; CHECK(r == (int)0LL); }
	{ int r = v_uc[6] % v_uc[14]; CHECK(r == (int)7LL); }
	{ int r = v_uc[16] % (unsigned char)4ULL; CHECK(r == (int)2LL); }
	{ int r = (unsigned char)254ULL % v_uc[3]; CHECK(r == (int)1LL); }
	{ int r = v_uc[17] & v_uc[14]; CHECK(r == (int)32LL); }
	{ int r = v_uc[18] & v_uc[4]; CHECK(r == (int)0LL); }
	{ int r = v_uc[2] & (unsigned char)9ULL; CHECK(r == (int)1LL); }
	{ int r = (unsigned char)15ULL & v_uc[19]; CHECK(r == (int)7LL); }
	{ int r = v_uc[20] | v_uc[21]; CHECK(r == (int)59LL); }
	{ int r = v_uc[14] | v_uc[22]; CHECK(r == (int)229LL); }
	{ int r = v_uc[2] | (unsigned char)26ULL; CHECK(r == (int)27LL); }
	{ int r = (unsigned char)15ULL | v_uc[6]; CHECK(r == (int)15LL); }
	{ int r = v_uc[23] ^ v_uc[24]; CHECK(r == (int)203LL); }
	{ int r = v_uc[22] ^ v_uc[25]; CHECK(r == (int)142LL); }
	{ int r = v_uc[1] ^ (unsigned char)155ULL; CHECK(r == (int)155LL); }
	{ int r = (unsigned char)5ULL ^ v_uc[7]; CHECK(r == (int)3LL); }
	{ int r = v_uc[1] << v_uc[26]; CHECK(r == (int)0LL); }
	{ int r = v_uc[12] << v_uc[1]; CHECK(r == (int)128LL); }
	{ int r = v_uc[16] << (unsigned char)2ULL; CHECK(r == (int)1016LL); }
	{ int r = (unsigned char)19ULL << v_uc[27]; CHECK(r == (int)608LL); }
	{ int r = v_uc[28] >> v_uc[29]; CHECK(r == (int)0LL); }
	{ int r = v_uc[2] >> v_uc[26]; CHECK(r == (int)0LL); }
	{ int r = v_uc[9] >> (unsigned char)1ULL; CHECK(r == (int)14LL); }
	{ int r = (unsigned char)41ULL >> v_uc[30]; CHECK(r == (int)0LL); }
	{ int r = v_uc[31] < v_uc[32]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_uc[33] < v_uc[17]) r = 1; CHECK(r == 0); }
	{ int r = v_uc[34] < (unsigned char)19ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned char)128ULL < v_uc[4]) r = 1; CHECK(r == 0); }
	{ int r = v_uc[27] <= v_uc[35]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_uc[36] <= v_uc[37]) r = 1; CHECK(r == 1); }
	{ int r = v_uc[38] <= (unsigned char)255ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((unsigned char)17ULL <= v_uc[36]) r = 1; CHECK(r == 0); }
	{ int r = v_uc[36] > v_uc[36]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_uc[27] > v_uc[18]) r = 1; CHECK(r == 0); }
	{ int r = v_uc[2] > (unsigned char)16ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned char)15ULL > v_uc[12]) r = 1; CHECK(r == 0); }
	{ int r = v_uc[4] >= v_uc[19]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_uc[25] >= v_uc[36]) r = 1; CHECK(r == 1); }
	{ int r = v_uc[39] >= (unsigned char)255ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned char)2ULL >= v_uc[14]) r = 1; CHECK(r == 0); }
}

static void test_3(void)
{
	{ int r = v_uc[40] == v_uc[41]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_uc[23] == v_uc[16]) r = 1; CHECK(r == 0); }
	{ int r = v_uc[42] == (unsigned char)2ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned char)3ULL == v_uc[12]) r = 1; CHECK(r == 0); }
	{ int r = v_uc[7] != v_uc[7]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_uc[36] != v_uc[43]) r = 1; CHECK(r == 1); }
	{ int r = v_uc[31] != (unsigned char)7ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((unsigned char)0ULL != v_uc[6]) r = 1; CHECK(r == 1); }
	{ int r = v_sc[35] + v_uc[18]; CHECK(r == (int)7LL); }
	{ int r = v_sc[48] + v_uc[2]; CHECK(r == (int)-21LL); }
	{ int r = v_sc[4] + (unsigned char)100ULL; CHECK(r == (int)226LL); }
	{ int r = (signed char)14LL + v_uc[17]; CHECK(r == (int)57LL); }
	{ int r = v_sc[23] - v_uc[1]; CHECK(r == (int)7LL); }
	{ int r = v_sc[51] - v_uc[44]; CHECK(r == (int)-98LL); }
	{ int r = v_sc[12] - (unsigned char)2ULL; CHECK(r == (int)-6LL); }
	{ int r = (signed char)7LL - v_uc[30]; CHECK(r == (int)-5LL); }
	{ int r = v_sc[52] * v_uc[16]; CHECK(r == (int)5588LL); }
	{ int r = v_sc[53] * v_uc[1]; CHECK(r == (int)0LL); }
	{ int r = v_sc[20] * (unsigned char)2ULL; CHECK(r == (int)-32LL); }
	{ int r = (signed char)-31LL * v_uc[25]; CHECK(r == (int)-465LL); }
	{ int r = v_sc[18] / v_uc[16]; CHECK(r == (int)0LL); }
	{ int r = v_sc[17] / v_uc[4]; CHECK(r == (int)-64LL); }
	{ int r = v_sc[32] / (unsigned char)2ULL; CHECK(r == (int)-4LL); }
	{ int r = (signed char)-34LL / v_uc[22]; CHECK(r == (int)0LL); }
	{ int r = v_sc[54] % v_uc[36]; CHECK(r == (int)0LL); }
	{ int r = v_sc[2] % v_uc[36]; CHECK(r == (int)0LL); }
	{ int r = v_sc[10] % (unsigned char)225ULL; CHECK(r == (int)100LL); }
	{ int r = (signed char)-5LL % v_uc[2]; CHECK(r == (int)-2LL); }
	{ int r = v_sc[55] & v_uc[45]; CHECK(r == (int)32LL); }
	{ int r = v_sc[38] & v_uc[12]; CHECK(r == (int)0LL); }
	{ int r = v_sc[0] & (unsigned char)16ULL; CHECK(r == (int)0LL); }
	{ int r = (signed char)126LL & v_uc[46]; CHECK(r == (int)42LL); }
	{ int r = v_sc[9] | v_uc[20]; CHECK(r == (int)-1LL); }
	{ int r = v_sc[56] | v_uc[12]; CHECK(r == (int)131LL); }
	{ int r = v_sc[30] | (unsigned char)7ULL; CHECK(r == (int)127LL); }
	{ int r = (signed char)15LL | v_uc[20]; CHECK(r == (int)15LL); }
	{ int r = v_sc[2] ^ v_uc[3]; CHECK(r == (int)11LL); }
	{ int r = v_sc[57] ^ v_uc[1]; CHECK(r == (int)41LL); }
	{ int r = v_sc[58] ^ (unsigned char)1ULL; CHECK(r == (int)96LL); }
	{ int r = (signed char)1LL ^ v_uc[4]; CHECK(r == (int)3LL); }
}

static void test_4(void)
{
	{ int r = v_sc[24] << v_uc[29]; CHECK(r == (int)512LL); }
	{ int r = v_sc[59] << v_uc[44]; CHECK(r == (int)464LL); }
	{ int r = v_sc[36] << (unsigned char)4ULL; CHECK(r == (int)16LL); }
	{ int r = (signed char)7LL << v_uc[3]; CHECK(r == (int)14336LL); }
	{ int r = v_sc[60] >> v_uc[47]; CHECK(r == (int)-1LL); }
	{ int r = v_sc[16] >> v_uc[4]; CHECK(r == (int)4LL); }
	{ int r = v_sc[56] >> (unsigned char)6ULL; CHECK(r == (int)0LL); }
	{ int r = (signed char)-1LL >> v_uc[6]; CHECK(r == (int)-1LL); }
	{ int r = v_sc[56] < v_uc[36]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_sc[16] < v_uc[27]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[20] < (unsigned char)3ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((signed char)-8LL < v_uc[15]) r = 1; CHECK(r == 1); }
	{ int r = v_sc[61] <= v_uc[1]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_sc[9] <= v_uc[6]) r = 1; CHECK(r == 1); }
	{ int r = v_sc[9] <= (unsigned char)0ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((signed char)28LL <= v_uc[23]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[62] > v_uc[8]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_sc[63] > v_uc[14]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[60] > (unsigned char)7ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((signed char)(-127LL - 1) > v_uc[4]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[1] >= v_uc[6]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_sc[9] >= v_uc[18]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[24] >= (unsigned char)4ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((signed char)100LL >= v_uc[6]) r = 1; CHECK(r == 1); }
	{ int r = v_sc[35] == v_uc[1]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_sc[2] == v_uc[23]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[11] == (unsigned char)6ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((signed char)1LL == v_uc[4]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[64] != v_uc[23]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_sc[65] != v_uc[7]) r = 1; CHECK(r == 1); }
	{ int r = v_sc[10] != (unsigned char)7ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((signed char)-100LL != v_uc[4]) r = 1; CHECK(r == 1); }
	{ int r = v_uc[20] + v_i[0]; CHECK(r == (int)13LL); }
	{ int r = v_uc[1] + v_i[1]; CHECK(r == (int)-28LL); }
	{ int r = v_uc[0] + (int)1LL; CHECK(r == (int)170LL); }
	{ int r = (unsigned char)255ULL + v_i[2]; CHECK(r == (int)336LL); }
	{ int r = v_uc[1] - v_i[3]; CHECK(r == (int)2LL); }
	{ int r = v_uc[4] - v_i[4]; CHECK(r == (int)0LL); }
	{ int r = v_uc[14] - (int)-7LL; CHECK(r == (int)107LL); }
	{ int r = (unsigned char)13ULL - v_i[5]; CHECK(r == (int)33LL); }
}

static void test_5(void)
{
	{ int r = v_uc[20] * v_i[6]; CHECK(r == (int)10LL); }
	{ int r = v_uc[48] * v_i[7]; CHECK(r == (int)29698LL); }
	{ int r = v_uc[49] * (int)-1LL; CHECK(r == (int)-25LL); }
	{ int r = (unsigned char)0ULL * v_i[6]; CHECK(r == (int)0LL); }
	{ int r = v_uc[8] / v_i[8]; CHECK(r == (int)0LL); }
	{ int r = v_uc[25] / v_i[9]; CHECK(r == (int)0LL); }
	{ int r = v_uc[1] / (int)7LL; CHECK(r == (int)0LL); }
	{ int r = (unsigned char)1ULL / v_i[10]; CHECK(r == (int)0LL); }
	{ int r = v_uc[20] % v_i[10]; CHECK(r == (int)10LL); }
	{ int r = v_uc[4] % v_i[0]; CHECK(r == (int)2LL); }
	{ int r = v_uc[22] % (int)-239LL; CHECK(r == (int)129LL); }
	{ int r = (unsigned char)128ULL % v_i[11]; CHECK(r == (int)0LL); }
	{ int r = v_uc[12] & v_i[12]; CHECK(r == (int)128LL); }
	{ int r = v_uc[21] & v_i[13]; CHECK(r == (int)1LL); }
	{ int r = v_uc[50] & (int)3LL; CHECK(r == (int)3LL); }
	{ int r = (unsigned char)2ULL & v_i[14]; CHECK(r == (int)2LL); }
	{ int r = v_uc[6] | v_i[15]; CHECK(r == (int)503LL); }
	{ int r = v_uc[16] | v_i[16]; CHECK(r == (int)254LL); }
	{ int r = v_uc[36] | (int)7LL; CHECK(r == (int)7LL); }
	{ int r = (unsigned char)2ULL | v_i[17]; CHECK(r == (int)11LL); }
	{ int r = v_uc[36] ^ v_i[3]; CHECK(r == (int)-1LL); }
	{ int r = v_uc[44] ^ v_i[8]; CHECK(r == (int)251LL); }
	{ int r = v_uc[43] ^ (int)32766LL; CHECK(r == (int)32746LL); }
	{ int r = (unsigned char)16ULL ^ v_i[12]; CHECK(r == (int)-23LL); }
	{ int r = v_uc[36] << v_i[18]; CHECK(r == (int)16384LL); }
	{ int r = v_uc[2] << v_i[19]; CHECK(r == (int)12288LL); }
	{ int r = v_uc[3] << (int)1LL; CHECK(r == (int)22LL); }
	{ int r = (unsigned char)128ULL << v_i[0]; CHECK(r == (int)1024LL); }
	{ int r = v_uc[22] >> v_i[20]; CHECK(r == (int)0LL); }
	{ int r = v_uc[4] >> v_i[18]; CHECK(r == (int)0LL); }
	{ int r = v_uc[1] >> (int)7LL; CHECK(r == (int)0LL); }
	{ int r = (unsigned char)3ULL >> v_i[17]; CHECK(r == (int)0LL); }
	{ int r = v_uc[15] < v_i[21]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_uc[12] < v_i[22]) r = 1; CHECK(r == 0); }
	{ int r = v_uc[22] < (int)-256LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned char)254ULL < v_i[12]) r = 1; CHECK(r == 0); }
	{ int r = v_uc[22] <= v_i[23]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_uc[51] <= v_i[16]) r = 1; CHECK(r == 0); }
	{ int r = v_uc[15] <= (int)-12853LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned char)129ULL <= v_i[24]) r = 1; CHECK(r == 0); }
}

static void test_6(void)
{
	{ int r = v_uc[1] > v_i[25]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_uc[52] > v_i[26]) r = 1; CHECK(r == 1); }
	{ int r = v_uc[53] > (int)-7LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((unsigned char)129ULL > v_i[21]) r = 1; CHECK(r == 1); }
	{ int r = v_uc[2] >= v_i[14]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_uc[27] >= v_i[0]) r = 1; CHECK(r == 1); }
	{ int r = v_uc[15] >= (int)7LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((unsigned char)19ULL >= v_i[27]) r = 1; CHECK(r == 1); }
	{ int r = v_uc[6] == v_i[28]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_uc[30] == v_i[29]) r = 1; CHECK(r == 0); }
	{ int r = v_uc[16] == (int)2LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned char)128ULL == v_i[30]) r = 1; CHECK(r == 0); }
	{ int r = v_uc[31] != v_i[3]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_uc[36] != v_i[3]) r = 1; CHECK(r == 1); }
	{ int r = v_uc[4] != (int)-1LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((unsigned char)2ULL != v_i[31]) r = 1; CHECK(r == 1); }
	{ int r = -v_sc[4]; CHECK(r == (int)-126LL); }
	{ int r = ~v_sc[4]; CHECK(r == (int)-127LL); }
	{ int r = !v_sc[4]; CHECK(r == 0); }
	{ int r = -v_sc[36]; CHECK(r == (int)-1LL); }
	{ int r = ~v_sc[36]; CHECK(r == (int)-2LL); }
	{ int r = !v_sc[36]; CHECK(r == 0); }
	{ int r = -v_sc[9]; CHECK(r == (int)1LL); }
	{ int r = ~v_sc[9]; CHECK(r == (int)0LL); }
	{ int r = !v_sc[9]; CHECK(r == 0); }
	{ int r = -v_sc[24]; CHECK(r == (int)-2LL); }
	{ int r = ~v_sc[24]; CHECK(r == (int)-3LL); }
	{ int r = !v_sc[24]; CHECK(r == 0); }
	{ signed char x = v_sc[56]; x += v_i[32]; CHECK(x == (signed char)10LL); }
	{ signed char x = v_sc[33]; x += v_i[33]; CHECK(x == (signed char)74LL); }
	{ signed char x = v_sc[66]; x += (int)11LL; CHECK(x == (signed char)-88LL); }
	{ signed char x = v_sc[8]; x -= v_i[34]; CHECK(x == (signed char)102LL); }
	{ signed char x = v_sc[24]; x -= v_i[27]; CHECK(x == (signed char)-4LL); }
	{ signed char x = v_sc[67]; x -= (int)256LL; CHECK(x == (signed char)23LL); }
	{ signed char x = v_sc[42]; x *= v_i[35]; CHECK(x == (signed char)0LL); }
	{ signed char x = v_sc[35]; x *= v_i[36]; CHECK(x == (signed char)-98LL); }
	{ signed char x = v_sc[68]; x *= (int)-7LL; CHECK(x == (signed char)88LL); }
	{ signed char x = v_sc[2]; x /= v_i[14]; CHECK(x == (signed char)0LL); }
	{ signed char x = v_sc[69]; x /= v_i[37]; CHECK(x == (signed char)0LL); }
	{ signed char x = v_sc[24]; x /= (int)12LL; CHECK(x == (signed char)0LL); }
}

static void test_7(void)
{
	{ signed char x = v_sc[15]; x %= v_i[0]; CHECK(x == (signed char)2LL); }
	{ signed char x = v_sc[70]; x %= v_i[11]; CHECK(x == (signed char)0LL); }
	{ signed char x = v_sc[49]; x %= (int)5LL; CHECK(x == (signed char)0LL); }
	{ signed char x = v_sc[30]; x &= v_i[16]; CHECK(x == (signed char)100LL); }
	{ signed char x = v_sc[30]; x &= v_i[38]; CHECK(x == (signed char)10LL); }
	{ signed char x = v_sc[71]; x &= (int)-7068LL; CHECK(x == (signed char)64LL); }
	{ signed char x = v_sc[16]; x |= v_i[39]; CHECK(x == (signed char)94LL); }
	{ signed char x = v_sc[36]; x |= v_i[35]; CHECK(x == (signed char)1LL); }
	{ signed char x = v_sc[56]; x |= (int)0LL; CHECK(x == (signed char)3LL); }
	{ signed char x = v_sc[17]; x ^= v_i[40]; CHECK(x == (signed char)33LL); }
	{ signed char x = v_sc[61]; x ^= v_i[41]; CHECK(x == (signed char)-105LL); }
	{ signed char x = v_sc[22]; x ^= (int)7LL; CHECK(x == (signed char)-2LL); }
	{ signed char x = v_sc[36]; x <<= v_i[42]; CHECK(x == (signed char)16LL); }
	{ signed char x = v_sc[41]; x <<= v_i[43]; CHECK(x == (signed char)0LL); }
	{ signed char x = v_sc[72]; x <<= (int)4LL; CHECK(x == (signed char)(-127LL - 1)); }
	{ signed char x = v_sc[36]; x >>= v_i[43]; CHECK(x == (signed char)0LL); }
	{ signed char x = v_sc[24]; x >>= v_i[44]; CHECK(x == (signed char)0LL); }
	{ signed char x = v_sc[73]; x >>= (int)2LL; CHECK(x == (signed char)15LL); }
	{ int r = -v_uc[2]; CHECK(r == (int)-3LL); }
	{ int r = ~v_uc[2]; CHECK(r == (int)-4LL); }
	{ int r = !v_uc[2]; CHECK(r == 0); }
	{ int r = -v_uc[4]; CHECK(r == (int)-2LL); }
	{ int r = ~v_uc[4]; CHECK(r == (int)-3LL); }
	{ int r = !v_uc[4]; CHECK(r == 0); }
	{ int r = -v_uc[54]; CHECK(r == (int)-29LL); }
	{ int r = ~v_uc[54]; CHECK(r == (int)-30LL); }
	{ int r = !v_uc[54]; CHECK(r == 0); }
	{ int r = -v_uc[1]; CHECK(r == (int)0LL); }
	{ int r = ~v_uc[1]; CHECK(r == (int)-1LL); }
	{ int r = !v_uc[1]; CHECK(r == 1); }
	{ unsigned char x = v_uc[23]; x += v_i[12]; CHECK(x == (unsigned char)9ULL); }
	{ unsigned char x = v_uc[42]; x += v_i[45]; CHECK(x == (unsigned char)69ULL); }
	{ unsigned char x = v_uc[2]; x += (int)-13089LL; CHECK(x == (unsigned char)226ULL); }
	{ unsigned char x = v_uc[36]; x -= v_i[46]; CHECK(x == (unsigned char)251ULL); }
	{ unsigned char x = v_uc[15]; x -= v_i[4]; CHECK(x == (unsigned char)253ULL); }
	{ unsigned char x = v_uc[2]; x -= (int)21LL; CHECK(x == (unsigned char)238ULL); }
	{ unsigned char x = v_uc[15]; x *= v_i[32]; CHECK(x == (unsigned char)249ULL); }
	{ unsigned char x = v_uc[15]; x *= v_i[0]; CHECK(x == (unsigned char)253ULL); }
	{ unsigned char x = v_uc[10]; x *= (int)7LL; CHECK(x == (unsigned char)119ULL); }
	{ unsigned char x = v_uc[55]; x /= v_i[11]; CHECK(x == (unsigned char)223ULL); }
}

static void test_8(void)
{
	{ unsigned char x = v_uc[19]; x /= v_i[31]; CHECK(x == (unsigned char)0ULL); }
	{ unsigned char x = v_uc[15]; x /= (int)9145LL; CHECK(x == (unsigned char)0ULL); }
	{ unsigned char x = v_uc[2]; x %= v_i[47]; CHECK(x == (unsigned char)3ULL); }
	{ unsigned char x = v_uc[2]; x %= v_i[10]; CHECK(x == (unsigned char)3ULL); }
	{ unsigned char x = v_uc[4]; x %= (int)13822LL; CHECK(x == (unsigned char)2ULL); }
	{ unsigned char x = v_uc[36]; x &= v_i[48]; CHECK(x == (unsigned char)0ULL); }
	{ unsigned char x = v_uc[16]; x &= v_i[11]; CHECK(x == (unsigned char)254ULL); }
	{ unsigned char x = v_uc[15]; x &= (int)2LL; CHECK(x == (unsigned char)2ULL); }
	{ unsigned char x = v_uc[22]; x |= v_i[49]; CHECK(x == (unsigned char)183ULL); }
	{ unsigned char x = v_uc[39]; x |= v_i[50]; CHECK(x == (unsigned char)58ULL); }
	{ unsigned char x = v_uc[1]; x |= (int)32767LL; CHECK(x == (unsigned char)255ULL); }
	{ unsigned char x = v_uc[47]; x ^= v_i[51]; CHECK(x == (unsigned char)140ULL); }
	{ unsigned char x = v_uc[56]; x ^= v_i[3]; CHECK(x == (unsigned char)12ULL); }
	{ unsigned char x = v_uc[36]; x ^= (int)-2LL; CHECK(x == (unsigned char)255ULL); }
	{ unsigned char x = v_uc[16]; x <<= v_i[4]; CHECK(x == (unsigned char)248ULL); }
	{ unsigned char x = v_uc[2]; x <<= v_i[6]; CHECK(x == (unsigned char)6ULL); }
	{ unsigned char x = v_uc[14]; x <<= (int)8LL; CHECK(x == (unsigned char)0ULL); }
	{ unsigned char x = v_uc[49]; x >>= v_i[0]; CHECK(x == (unsigned char)3ULL); }
	{ unsigned char x = v_uc[6]; x >>= v_i[43]; CHECK(x == (unsigned char)0ULL); }
	{ unsigned char x = v_uc[19]; x >>= (int)15LL; CHECK(x == (unsigned char)0ULL); }
}

int main(void)
{
	test_0();
	test_1();
	test_2();
	test_3();
	test_4();
	test_5();
	test_6();
	test_7();
	test_8();
	return test_result();
}
