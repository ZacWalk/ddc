/* Conversions between every pair of integer types. Generated, with every expected value worked out under the DOS
   data model (char 8 bits, short and int 16, long 32, long long 64); the
   operands come from volatile arrays so that none of it folds. */
#include "dostest.h"

static volatile signed char v_sc[] = {
	(signed char)-1LL, (signed char)-7LL, (signed char)15LL, (signed char)119LL, (signed char)13LL, (signed char)-13LL,
	(signed char)14LL, (signed char)1LL, (signed char)-3LL, (signed char)(-127LL - 1), (signed char)7LL, (signed char)-5LL,
	(signed char)29LL, (signed char)41LL, (signed char)-2LL, (signed char)-45LL, (signed char)126LL, (signed char)2LL,
	(signed char)9LL, (signed char)28LL, (signed char)11LL, (signed char)-127LL, (signed char)4LL,
};
static volatile unsigned char v_uc[] = {
	(unsigned char)12ULL, (unsigned char)3ULL, (unsigned char)6ULL, (unsigned char)21ULL, (unsigned char)7ULL, (unsigned char)0ULL,
	(unsigned char)16ULL, (unsigned char)15ULL, (unsigned char)28ULL, (unsigned char)24ULL, (unsigned char)20ULL, (unsigned char)172ULL,
	(unsigned char)9ULL, (unsigned char)1ULL, (unsigned char)30ULL, (unsigned char)4ULL, (unsigned char)254ULL, (unsigned char)17ULL,
	(unsigned char)42ULL,
};
static volatile short v_s[] = {
	(short)-1LL, (short)7LL, (short)28LL, (short)1LL, (short)-16211LL, (short)0LL,
	(short)32767LL, (short)-2LL, (short)-477LL, (short)-27317LL, (short)12580LL, (short)51LL,
	(short)19LL, (short)-153LL, (short)-27001LL, (short)-100LL, (short)204LL, (short)3LL,
	(short)-7LL, (short)19541LL, (short)-11720LL, (short)256LL, (short)-25077LL, (short)293LL,
	(short)-340LL, (short)-252LL, (short)2LL,
};
static volatile unsigned short v_us[] = {
	(unsigned short)5227ULL, (unsigned short)2ULL, (unsigned short)0ULL, (unsigned short)3ULL, (unsigned short)40ULL, (unsigned short)5ULL,
	(unsigned short)25ULL, (unsigned short)256ULL, (unsigned short)7ULL, (unsigned short)4ULL, (unsigned short)2844ULL, (unsigned short)62911ULL,
	(unsigned short)8237ULL, (unsigned short)17ULL, (unsigned short)32768ULL, (unsigned short)11ULL, (unsigned short)15175ULL, (unsigned short)2639ULL,
	(unsigned short)28582ULL, (unsigned short)15ULL, (unsigned short)11971ULL, (unsigned short)12ULL, (unsigned short)6ULL, (unsigned short)18ULL,
	(unsigned short)32769ULL,
};
static volatile int v_i[] = {
	(int)-24LL, (int)-32767LL, (int)2LL, (int)(-32767LL - 1), (int)-4845LL, (int)-256LL,
	(int)-2LL, (int)-216LL, (int)1LL, (int)2469LL, (int)262LL, (int)-16LL,
	(int)0LL, (int)26LL, (int)28LL, (int)7LL, (int)255LL, (int)-37LL,
	(int)32766LL, (int)-100LL, (int)-1LL, (int)-4LL,
};
static volatile unsigned v_u[] = {
	(unsigned)32768ULL, (unsigned)15025ULL, (unsigned)1265ULL, (unsigned)65535ULL, (unsigned)8ULL, (unsigned)32769ULL,
	(unsigned)3ULL, (unsigned)65534ULL, (unsigned)0ULL, (unsigned)100ULL, (unsigned)16706ULL, (unsigned)2ULL,
	(unsigned)4266ULL, (unsigned)255ULL, (unsigned)17ULL, (unsigned)1ULL, (unsigned)5ULL,
};
static volatile long v_l[] = {
	(long)-65536LL, (long)5LL, (long)55541LL, (long)2147483646LL, (long)21435LL, (long)-34810LL,
	(long)-8LL, (long)1LL, (long)-6LL, (long)(-2147483647LL - 1), (long)5087LL, (long)65535LL,
	(long)2LL, (long)19LL, (long)-7LL, (long)4LL, (long)65536LL, (long)-74565LL,
	(long)-4LL, (long)100LL, (long)2147483647LL, (long)0LL, (long)12003LL, (long)1231973886LL,
	(long)-82812LL, (long)74565LL,
};
static volatile unsigned long v_ul[] = {
	(unsigned long)4294967294ULL, (unsigned long)7ULL, (unsigned long)5ULL, (unsigned long)2ULL, (unsigned long)520065094ULL, (unsigned long)4294967295ULL,
	(unsigned long)33067ULL, (unsigned long)791852724ULL, (unsigned long)74565ULL, (unsigned long)100ULL, (unsigned long)1ULL, (unsigned long)18ULL,
	(unsigned long)76116ULL, (unsigned long)3ULL, (unsigned long)65536ULL, (unsigned long)0ULL, (unsigned long)12561ULL, (unsigned long)1647ULL,
	(unsigned long)9ULL, (unsigned long)2147483649ULL,
};
static volatile long long v_ll[] = {
	(long long)-6623962076LL, (long long)-9223372036854775807LL, (long long)-8239923830384716551LL, (long long)25LL, (long long)3085321534LL, (long long)3359560682826140108LL,
	(long long)-88236347LL, (long long)-4LL, (long long)1LL, (long long)-3846179159407264369LL, (long long)-4185660945444680569LL, (long long)141405072LL,
	(long long)-7LL, (long long)7LL, (long long)1718433016807992250LL, (long long)1112243392LL, (long long)-578162582LL, (long long)-2LL,
	(long long)2787376214485840075LL, (long long)-1LL, (long long)-65536LL, (long long)9223372036854775807LL, (long long)4LL, (long long)74565LL,
	(long long)0LL, (long long)3LL, (long long)2LL,
};
static volatile unsigned long long v_ull[] = {
	(unsigned long long)18446744073709551615ULL, (unsigned long long)2ULL, (unsigned long long)4294967295ULL, (unsigned long long)1ULL, (unsigned long long)594736276049689871ULL, (unsigned long long)3331946921ULL,
	(unsigned long long)0ULL, (unsigned long long)65535ULL, (unsigned long long)3ULL, (unsigned long long)18446744073709551614ULL, (unsigned long long)31ULL, (unsigned long long)28ULL,
	(unsigned long long)601755458892233091ULL, (unsigned long long)3912819880993840333ULL, (unsigned long long)2464800348ULL, (unsigned long long)7ULL, (unsigned long long)6ULL, (unsigned long long)4886718345ULL,
	(unsigned long long)21ULL, (unsigned long long)74565ULL, (unsigned long long)9223372036854775809ULL,
};

static void test_0(void)
{
	{ signed char r = (signed char)v_sc[0]; CHECK(r == (signed char)-1LL); }
	{ signed char r = (signed char)v_sc[1]; CHECK(r == (signed char)-7LL); }
	{ _Bool r = (_Bool)v_sc[2]; CHECK(r == 1); }
	{ unsigned char r = (unsigned char)v_sc[3]; CHECK(r == (unsigned char)119ULL); }
	{ unsigned char r = (unsigned char)v_sc[4]; CHECK(r == (unsigned char)13ULL); }
	{ _Bool r = (_Bool)v_sc[5]; CHECK(r == 1); }
	{ short r = (short)v_sc[6]; CHECK(r == (short)14LL); }
	{ short r = (short)v_sc[7]; CHECK(r == (short)1LL); }
	{ _Bool r = (_Bool)v_sc[8]; CHECK(r == 1); }
	{ unsigned short r = (unsigned short)v_sc[9]; CHECK(r == (unsigned short)65408ULL); }
	{ unsigned short r = (unsigned short)v_sc[10]; CHECK(r == (unsigned short)7ULL); }
	{ _Bool r = (_Bool)v_sc[11]; CHECK(r == 1); }
	{ int r = (int)v_sc[12]; CHECK(r == (int)29LL); }
	{ int r = (int)v_sc[0]; CHECK(r == (int)-1LL); }
	{ _Bool r = (_Bool)v_sc[13]; CHECK(r == 1); }
	{ unsigned r = (unsigned)v_sc[14]; CHECK(r == (unsigned)65534ULL); }
	{ unsigned r = (unsigned)v_sc[15]; CHECK(r == (unsigned)65491ULL); }
	{ _Bool r = (_Bool)v_sc[16]; CHECK(r == 1); }
	{ long r = (long)v_sc[17]; CHECK(r == (long)2LL); }
	{ long r = (long)v_sc[18]; CHECK(r == (long)9LL); }
	{ _Bool r = (_Bool)v_sc[1]; CHECK(r == 1); }
	{ unsigned long r = (unsigned long)v_sc[19]; CHECK(r == (unsigned long)28ULL); }
	{ unsigned long r = (unsigned long)v_sc[0]; CHECK(r == (unsigned long)4294967295ULL); }
	{ _Bool r = (_Bool)v_sc[2]; CHECK(r == 1); }
	{ long long r = (long long)v_sc[20]; CHECK(r == (long long)11LL); }
	{ long long r = (long long)v_sc[21]; CHECK(r == (long long)-127LL); }
	{ _Bool r = (_Bool)v_sc[1]; CHECK(r == 1); }
	{ unsigned long long r = (unsigned long long)v_sc[8]; CHECK(r == (unsigned long long)18446744073709551613ULL); }
	{ unsigned long long r = (unsigned long long)v_sc[14]; CHECK(r == (unsigned long long)18446744073709551614ULL); }
	{ _Bool r = (_Bool)v_sc[22]; CHECK(r == 1); }
	{ signed char r = (signed char)v_uc[0]; CHECK(r == (signed char)12LL); }
	{ signed char r = (signed char)v_uc[1]; CHECK(r == (signed char)3LL); }
	{ _Bool r = (_Bool)v_uc[2]; CHECK(r == 1); }
	{ unsigned char r = (unsigned char)v_uc[3]; CHECK(r == (unsigned char)21ULL); }
	{ unsigned char r = (unsigned char)v_uc[4]; CHECK(r == (unsigned char)7ULL); }
	{ _Bool r = (_Bool)v_uc[5]; CHECK(r == 0); }
	{ short r = (short)v_uc[6]; CHECK(r == (short)16LL); }
	{ short r = (short)v_uc[6]; CHECK(r == (short)16LL); }
	{ _Bool r = (_Bool)v_uc[7]; CHECK(r == 1); }
	{ unsigned short r = (unsigned short)v_uc[8]; CHECK(r == (unsigned short)28ULL); }
}

static void test_1(void)
{
	{ unsigned short r = (unsigned short)v_uc[7]; CHECK(r == (unsigned short)15ULL); }
	{ _Bool r = (_Bool)v_uc[9]; CHECK(r == 1); }
	{ int r = (int)v_uc[4]; CHECK(r == (int)7LL); }
	{ int r = (int)v_uc[10]; CHECK(r == (int)20LL); }
	{ _Bool r = (_Bool)v_uc[2]; CHECK(r == 1); }
	{ unsigned r = (unsigned)v_uc[1]; CHECK(r == (unsigned)3ULL); }
	{ unsigned r = (unsigned)v_uc[11]; CHECK(r == (unsigned)172ULL); }
	{ _Bool r = (_Bool)v_uc[12]; CHECK(r == 1); }
	{ long r = (long)v_uc[13]; CHECK(r == (long)1LL); }
	{ long r = (long)v_uc[14]; CHECK(r == (long)30LL); }
	{ _Bool r = (_Bool)v_uc[15]; CHECK(r == 1); }
	{ unsigned long r = (unsigned long)v_uc[16]; CHECK(r == (unsigned long)254ULL); }
	{ unsigned long r = (unsigned long)v_uc[17]; CHECK(r == (unsigned long)17ULL); }
	{ _Bool r = (_Bool)v_uc[4]; CHECK(r == 1); }
	{ long long r = (long long)v_uc[4]; CHECK(r == (long long)7LL); }
	{ long long r = (long long)v_uc[16]; CHECK(r == (long long)254LL); }
	{ _Bool r = (_Bool)v_uc[12]; CHECK(r == 1); }
	{ unsigned long long r = (unsigned long long)v_uc[16]; CHECK(r == (unsigned long long)254ULL); }
	{ unsigned long long r = (unsigned long long)v_uc[18]; CHECK(r == (unsigned long long)42ULL); }
	{ _Bool r = (_Bool)v_uc[0]; CHECK(r == 1); }
	{ signed char r = (signed char)v_s[0]; CHECK(r == (signed char)-1LL); }
	{ signed char r = (signed char)v_s[1]; CHECK(r == (signed char)7LL); }
	{ _Bool r = (_Bool)v_s[2]; CHECK(r == 1); }
	{ unsigned char r = (unsigned char)v_s[3]; CHECK(r == (unsigned char)1ULL); }
	{ unsigned char r = (unsigned char)v_s[4]; CHECK(r == (unsigned char)173ULL); }
	{ _Bool r = (_Bool)v_s[1]; CHECK(r == 1); }
	{ short r = (short)v_s[5]; CHECK(r == (short)0LL); }
	{ short r = (short)v_s[6]; CHECK(r == (short)32767LL); }
	{ _Bool r = (_Bool)v_s[7]; CHECK(r == 1); }
	{ unsigned short r = (unsigned short)v_s[8]; CHECK(r == (unsigned short)65059ULL); }
	{ unsigned short r = (unsigned short)v_s[9]; CHECK(r == (unsigned short)38219ULL); }
	{ _Bool r = (_Bool)v_s[10]; CHECK(r == 1); }
	{ int r = (int)v_s[11]; CHECK(r == (int)51LL); }
	{ int r = (int)v_s[12]; CHECK(r == (int)19LL); }
	{ _Bool r = (_Bool)v_s[13]; CHECK(r == 1); }
	{ unsigned r = (unsigned)v_s[14]; CHECK(r == (unsigned)38535ULL); }
	{ unsigned r = (unsigned)v_s[15]; CHECK(r == (unsigned)65436ULL); }
	{ _Bool r = (_Bool)v_s[16]; CHECK(r == 1); }
	{ long r = (long)v_s[17]; CHECK(r == (long)3LL); }
	{ long r = (long)v_s[18]; CHECK(r == (long)-7LL); }
}

static void test_2(void)
{
	{ _Bool r = (_Bool)v_s[19]; CHECK(r == 1); }
	{ unsigned long r = (unsigned long)v_s[20]; CHECK(r == (unsigned long)4294955576ULL); }
	{ unsigned long r = (unsigned long)v_s[21]; CHECK(r == (unsigned long)256ULL); }
	{ _Bool r = (_Bool)v_s[22]; CHECK(r == 1); }
	{ long long r = (long long)v_s[23]; CHECK(r == (long long)293LL); }
	{ long long r = (long long)v_s[24]; CHECK(r == (long long)-340LL); }
	{ _Bool r = (_Bool)v_s[5]; CHECK(r == 0); }
	{ unsigned long long r = (unsigned long long)v_s[25]; CHECK(r == (unsigned long long)18446744073709551364ULL); }
	{ unsigned long long r = (unsigned long long)v_s[26]; CHECK(r == (unsigned long long)2ULL); }
	{ _Bool r = (_Bool)v_s[3]; CHECK(r == 1); }
	{ signed char r = (signed char)v_us[0]; CHECK(r == (signed char)107LL); }
	{ signed char r = (signed char)v_us[1]; CHECK(r == (signed char)2LL); }
	{ _Bool r = (_Bool)v_us[2]; CHECK(r == 0); }
	{ unsigned char r = (unsigned char)v_us[2]; CHECK(r == (unsigned char)0ULL); }
	{ unsigned char r = (unsigned char)v_us[3]; CHECK(r == (unsigned char)3ULL); }
	{ _Bool r = (_Bool)v_us[4]; CHECK(r == 1); }
	{ short r = (short)v_us[5]; CHECK(r == (short)5LL); }
	{ short r = (short)v_us[6]; CHECK(r == (short)25LL); }
	{ _Bool r = (_Bool)v_us[7]; CHECK(r == 1); }
	{ unsigned short r = (unsigned short)v_us[8]; CHECK(r == (unsigned short)7ULL); }
	{ unsigned short r = (unsigned short)v_us[9]; CHECK(r == (unsigned short)4ULL); }
	{ _Bool r = (_Bool)v_us[10]; CHECK(r == 1); }
	{ int r = (int)v_us[11]; CHECK(r == (int)-2625LL); }
	{ int r = (int)v_us[5]; CHECK(r == (int)5LL); }
	{ _Bool r = (_Bool)v_us[12]; CHECK(r == 1); }
	{ unsigned r = (unsigned)v_us[13]; CHECK(r == (unsigned)17ULL); }
	{ unsigned r = (unsigned)v_us[14]; CHECK(r == (unsigned)32768ULL); }
	{ _Bool r = (_Bool)v_us[15]; CHECK(r == 1); }
	{ long r = (long)v_us[16]; CHECK(r == (long)15175LL); }
	{ long r = (long)v_us[17]; CHECK(r == (long)2639LL); }
	{ _Bool r = (_Bool)v_us[2]; CHECK(r == 0); }
	{ unsigned long r = (unsigned long)v_us[18]; CHECK(r == (unsigned long)28582ULL); }
	{ unsigned long r = (unsigned long)v_us[1]; CHECK(r == (unsigned long)2ULL); }
	{ _Bool r = (_Bool)v_us[19]; CHECK(r == 1); }
	{ long long r = (long long)v_us[20]; CHECK(r == (long long)11971LL); }
	{ long long r = (long long)v_us[21]; CHECK(r == (long long)12LL); }
	{ _Bool r = (_Bool)v_us[22]; CHECK(r == 1); }
	{ unsigned long long r = (unsigned long long)v_us[23]; CHECK(r == (unsigned long long)18ULL); }
	{ unsigned long long r = (unsigned long long)v_us[24]; CHECK(r == (unsigned long long)32769ULL); }
	{ _Bool r = (_Bool)v_us[8]; CHECK(r == 1); }
}

static void test_3(void)
{
	{ signed char r = (signed char)v_i[0]; CHECK(r == (signed char)-24LL); }
	{ signed char r = (signed char)v_i[1]; CHECK(r == (signed char)1LL); }
	{ _Bool r = (_Bool)v_i[2]; CHECK(r == 1); }
	{ unsigned char r = (unsigned char)v_i[3]; CHECK(r == (unsigned char)0ULL); }
	{ unsigned char r = (unsigned char)v_i[4]; CHECK(r == (unsigned char)19ULL); }
	{ _Bool r = (_Bool)v_i[5]; CHECK(r == 1); }
	{ short r = (short)v_i[6]; CHECK(r == (short)-2LL); }
	{ short r = (short)v_i[7]; CHECK(r == (short)-216LL); }
	{ _Bool r = (_Bool)v_i[1]; CHECK(r == 1); }
	{ unsigned short r = (unsigned short)v_i[8]; CHECK(r == (unsigned short)1ULL); }
	{ unsigned short r = (unsigned short)v_i[9]; CHECK(r == (unsigned short)2469ULL); }
	{ _Bool r = (_Bool)v_i[2]; CHECK(r == 1); }
	{ int r = (int)v_i[10]; CHECK(r == (int)262LL); }
	{ int r = (int)v_i[11]; CHECK(r == (int)-16LL); }
	{ _Bool r = (_Bool)v_i[12]; CHECK(r == 0); }
	{ unsigned r = (unsigned)v_i[13]; CHECK(r == (unsigned)26ULL); }
	{ unsigned r = (unsigned)v_i[3]; CHECK(r == (unsigned)32768ULL); }
	{ _Bool r = (_Bool)v_i[14]; CHECK(r == 1); }
	{ long r = (long)v_i[15]; CHECK(r == (long)7LL); }
	{ long r = (long)v_i[16]; CHECK(r == (long)255LL); }
	{ _Bool r = (_Bool)v_i[1]; CHECK(r == 1); }
	{ unsigned long r = (unsigned long)v_i[17]; CHECK(r == (unsigned long)4294967259ULL); }
	{ unsigned long r = (unsigned long)v_i[16]; CHECK(r == (unsigned long)255ULL); }
	{ _Bool r = (_Bool)v_i[5]; CHECK(r == 1); }
	{ long long r = (long long)v_i[6]; CHECK(r == (long long)-2LL); }
	{ long long r = (long long)v_i[18]; CHECK(r == (long long)32766LL); }
	{ _Bool r = (_Bool)v_i[19]; CHECK(r == 1); }
	{ unsigned long long r = (unsigned long long)v_i[20]; CHECK(r == (unsigned long long)18446744073709551615ULL); }
	{ unsigned long long r = (unsigned long long)v_i[21]; CHECK(r == (unsigned long long)18446744073709551612ULL); }
	{ _Bool r = (_Bool)v_i[13]; CHECK(r == 1); }
	{ signed char r = (signed char)v_u[0]; CHECK(r == (signed char)0LL); }
	{ signed char r = (signed char)v_u[1]; CHECK(r == (signed char)-79LL); }
	{ _Bool r = (_Bool)v_u[2]; CHECK(r == 1); }
	{ unsigned char r = (unsigned char)v_u[0]; CHECK(r == (unsigned char)0ULL); }
	{ unsigned char r = (unsigned char)v_u[3]; CHECK(r == (unsigned char)255ULL); }
	{ _Bool r = (_Bool)v_u[0]; CHECK(r == 1); }
	{ short r = (short)v_u[4]; CHECK(r == (short)8LL); }
	{ short r = (short)v_u[5]; CHECK(r == (short)-32767LL); }
	{ _Bool r = (_Bool)v_u[6]; CHECK(r == 1); }
	{ unsigned short r = (unsigned short)v_u[7]; CHECK(r == (unsigned short)65534ULL); }
}

static void test_4(void)
{
	{ unsigned short r = (unsigned short)v_u[8]; CHECK(r == (unsigned short)0ULL); }
	{ _Bool r = (_Bool)v_u[9]; CHECK(r == 1); }
	{ int r = (int)v_u[8]; CHECK(r == (int)0LL); }
	{ int r = (int)v_u[4]; CHECK(r == (int)8LL); }
	{ _Bool r = (_Bool)v_u[10]; CHECK(r == 1); }
	{ unsigned r = (unsigned)v_u[0]; CHECK(r == (unsigned)32768ULL); }
	{ unsigned r = (unsigned)v_u[3]; CHECK(r == (unsigned)65535ULL); }
	{ _Bool r = (_Bool)v_u[11]; CHECK(r == 1); }
	{ long r = (long)v_u[11]; CHECK(r == (long)2LL); }
	{ long r = (long)v_u[12]; CHECK(r == (long)4266LL); }
	{ _Bool r = (_Bool)v_u[8]; CHECK(r == 0); }
	{ unsigned long r = (unsigned long)v_u[11]; CHECK(r == (unsigned long)2ULL); }
	{ unsigned long r = (unsigned long)v_u[5]; CHECK(r == (unsigned long)32769ULL); }
	{ _Bool r = (_Bool)v_u[13]; CHECK(r == 1); }
	{ long long r = (long long)v_u[9]; CHECK(r == (long long)100LL); }
	{ long long r = (long long)v_u[14]; CHECK(r == (long long)17LL); }
	{ _Bool r = (_Bool)v_u[15]; CHECK(r == 1); }
	{ unsigned long long r = (unsigned long long)v_u[11]; CHECK(r == (unsigned long long)2ULL); }
	{ unsigned long long r = (unsigned long long)v_u[9]; CHECK(r == (unsigned long long)100ULL); }
	{ _Bool r = (_Bool)v_u[16]; CHECK(r == 1); }
	{ signed char r = (signed char)v_l[0]; CHECK(r == (signed char)0LL); }
	{ signed char r = (signed char)v_l[1]; CHECK(r == (signed char)5LL); }
	{ _Bool r = (_Bool)v_l[2]; CHECK(r == 1); }
	{ unsigned char r = (unsigned char)v_l[3]; CHECK(r == (unsigned char)254ULL); }
	{ unsigned char r = (unsigned char)v_l[4]; CHECK(r == (unsigned char)187ULL); }
	{ _Bool r = (_Bool)v_l[5]; CHECK(r == 1); }
	{ short r = (short)v_l[6]; CHECK(r == (short)-8LL); }
	{ short r = (short)v_l[7]; CHECK(r == (short)1LL); }
	{ _Bool r = (_Bool)v_l[8]; CHECK(r == 1); }
	{ unsigned short r = (unsigned short)v_l[9]; CHECK(r == (unsigned short)0ULL); }
	{ unsigned short r = (unsigned short)v_l[10]; CHECK(r == (unsigned short)5087ULL); }
	{ _Bool r = (_Bool)v_l[9]; CHECK(r == 1); }
	{ int r = (int)v_l[11]; CHECK(r == (int)-1LL); }
	{ int r = (int)v_l[12]; CHECK(r == (int)2LL); }
	{ _Bool r = (_Bool)v_l[13]; CHECK(r == 1); }
	{ unsigned r = (unsigned)v_l[14]; CHECK(r == (unsigned)65529ULL); }
	{ unsigned r = (unsigned)v_l[15]; CHECK(r == (unsigned)4ULL); }
	{ _Bool r = (_Bool)v_l[16]; CHECK(r == 1); }
	{ long r = (long)v_l[17]; CHECK(r == (long)-74565LL); }
	{ long r = (long)v_l[18]; CHECK(r == (long)-4LL); }
}

static void test_5(void)
{
	{ _Bool r = (_Bool)v_l[19]; CHECK(r == 1); }
	{ unsigned long r = (unsigned long)v_l[20]; CHECK(r == (unsigned long)2147483647ULL); }
	{ unsigned long r = (unsigned long)v_l[21]; CHECK(r == (unsigned long)0ULL); }
	{ _Bool r = (_Bool)v_l[0]; CHECK(r == 1); }
	{ long long r = (long long)v_l[19]; CHECK(r == (long long)100LL); }
	{ long long r = (long long)v_l[22]; CHECK(r == (long long)12003LL); }
	{ _Bool r = (_Bool)v_l[23]; CHECK(r == 1); }
	{ unsigned long long r = (unsigned long long)v_l[12]; CHECK(r == (unsigned long long)2ULL); }
	{ unsigned long long r = (unsigned long long)v_l[24]; CHECK(r == (unsigned long long)18446744073709468804ULL); }
	{ _Bool r = (_Bool)v_l[25]; CHECK(r == 1); }
	{ signed char r = (signed char)v_ul[0]; CHECK(r == (signed char)-2LL); }
	{ signed char r = (signed char)v_ul[1]; CHECK(r == (signed char)7LL); }
	{ _Bool r = (_Bool)v_ul[2]; CHECK(r == 1); }
	{ unsigned char r = (unsigned char)v_ul[3]; CHECK(r == (unsigned char)2ULL); }
	{ unsigned char r = (unsigned char)v_ul[3]; CHECK(r == (unsigned char)2ULL); }
	{ _Bool r = (_Bool)v_ul[4]; CHECK(r == 1); }
	{ short r = (short)v_ul[5]; CHECK(r == (short)-1LL); }
	{ short r = (short)v_ul[6]; CHECK(r == (short)-32469LL); }
	{ _Bool r = (_Bool)v_ul[7]; CHECK(r == 1); }
	{ unsigned short r = (unsigned short)v_ul[3]; CHECK(r == (unsigned short)2ULL); }
	{ unsigned short r = (unsigned short)v_ul[8]; CHECK(r == (unsigned short)9029ULL); }
	{ _Bool r = (_Bool)v_ul[8]; CHECK(r == 1); }
	{ int r = (int)v_ul[9]; CHECK(r == (int)100LL); }
	{ int r = (int)v_ul[10]; CHECK(r == (int)1LL); }
	{ _Bool r = (_Bool)v_ul[11]; CHECK(r == 1); }
	{ unsigned r = (unsigned)v_ul[0]; CHECK(r == (unsigned)65534ULL); }
	{ unsigned r = (unsigned)v_ul[12]; CHECK(r == (unsigned)10580ULL); }
	{ _Bool r = (_Bool)v_ul[13]; CHECK(r == 1); }
	{ long r = (long)v_ul[14]; CHECK(r == (long)65536LL); }
	{ long r = (long)v_ul[15]; CHECK(r == (long)0LL); }
	{ _Bool r = (_Bool)v_ul[10]; CHECK(r == 1); }
	{ unsigned long r = (unsigned long)v_ul[16]; CHECK(r == (unsigned long)12561ULL); }
	{ unsigned long r = (unsigned long)v_ul[0]; CHECK(r == (unsigned long)4294967294ULL); }
	{ _Bool r = (_Bool)v_ul[1]; CHECK(r == 1); }
	{ long long r = (long long)v_ul[8]; CHECK(r == (long long)74565LL); }
	{ long long r = (long long)v_ul[3]; CHECK(r == (long long)2LL); }
	{ _Bool r = (_Bool)v_ul[17]; CHECK(r == 1); }
	{ unsigned long long r = (unsigned long long)v_ul[18]; CHECK(r == (unsigned long long)9ULL); }
	{ unsigned long long r = (unsigned long long)v_ul[8]; CHECK(r == (unsigned long long)74565ULL); }
	{ _Bool r = (_Bool)v_ul[19]; CHECK(r == 1); }
}

static void test_6(void)
{
	{ signed char r = (signed char)v_ll[0]; CHECK(r == (signed char)36LL); }
	{ signed char r = (signed char)v_ll[1]; CHECK(r == (signed char)1LL); }
	{ _Bool r = (_Bool)v_ll[2]; CHECK(r == 1); }
	{ unsigned char r = (unsigned char)v_ll[3]; CHECK(r == (unsigned char)25ULL); }
	{ unsigned char r = (unsigned char)v_ll[4]; CHECK(r == (unsigned char)62ULL); }
	{ _Bool r = (_Bool)v_ll[5]; CHECK(r == 1); }
	{ short r = (short)v_ll[6]; CHECK(r == (short)-24891LL); }
	{ short r = (short)v_ll[7]; CHECK(r == (short)-4LL); }
	{ _Bool r = (_Bool)v_ll[8]; CHECK(r == 1); }
	{ unsigned short r = (unsigned short)v_ll[9]; CHECK(r == (unsigned short)64911ULL); }
	{ unsigned short r = (unsigned short)v_ll[10]; CHECK(r == (unsigned short)19591ULL); }
	{ _Bool r = (_Bool)v_ll[11]; CHECK(r == 1); }
	{ int r = (int)v_ll[12]; CHECK(r == (int)-7LL); }
	{ int r = (int)v_ll[8]; CHECK(r == (int)1LL); }
	{ _Bool r = (_Bool)v_ll[13]; CHECK(r == 1); }
	{ unsigned r = (unsigned)v_ll[14]; CHECK(r == (unsigned)43962ULL); }
	{ unsigned r = (unsigned)v_ll[15]; CHECK(r == (unsigned)31936ULL); }
	{ _Bool r = (_Bool)v_ll[16]; CHECK(r == 1); }
	{ long r = (long)v_ll[17]; CHECK(r == (long)-2LL); }
	{ long r = (long)v_ll[18]; CHECK(r == (long)533541067LL); }
	{ _Bool r = (_Bool)v_ll[19]; CHECK(r == 1); }
	{ unsigned long r = (unsigned long)v_ll[20]; CHECK(r == (unsigned long)4294901760ULL); }
	{ unsigned long r = (unsigned long)v_ll[20]; CHECK(r == (unsigned long)4294901760ULL); }
	{ _Bool r = (_Bool)v_ll[21]; CHECK(r == 1); }
	{ long long r = (long long)v_ll[22]; CHECK(r == (long long)4LL); }
	{ long long r = (long long)v_ll[17]; CHECK(r == (long long)-2LL); }
	{ _Bool r = (_Bool)v_ll[23]; CHECK(r == 1); }
	{ unsigned long long r = (unsigned long long)v_ll[24]; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = (unsigned long long)v_ll[25]; CHECK(r == (unsigned long long)3ULL); }
	{ _Bool r = (_Bool)v_ll[26]; CHECK(r == 1); }
	{ signed char r = (signed char)v_ull[0]; CHECK(r == (signed char)-1LL); }
	{ signed char r = (signed char)v_ull[1]; CHECK(r == (signed char)2LL); }
	{ _Bool r = (_Bool)v_ull[2]; CHECK(r == 1); }
	{ unsigned char r = (unsigned char)v_ull[3]; CHECK(r == (unsigned char)1ULL); }
	{ unsigned char r = (unsigned char)v_ull[1]; CHECK(r == (unsigned char)2ULL); }
	{ _Bool r = (_Bool)v_ull[4]; CHECK(r == 1); }
	{ short r = (short)v_ull[5]; CHECK(r == (short)31145LL); }
	{ short r = (short)v_ull[6]; CHECK(r == (short)0LL); }
	{ _Bool r = (_Bool)v_ull[7]; CHECK(r == 1); }
	{ unsigned short r = (unsigned short)v_ull[8]; CHECK(r == (unsigned short)3ULL); }
}

static void test_7(void)
{
	{ unsigned short r = (unsigned short)v_ull[9]; CHECK(r == (unsigned short)65534ULL); }
	{ _Bool r = (_Bool)v_ull[6]; CHECK(r == 0); }
	{ int r = (int)v_ull[3]; CHECK(r == (int)1LL); }
	{ int r = (int)v_ull[10]; CHECK(r == (int)31LL); }
	{ _Bool r = (_Bool)v_ull[11]; CHECK(r == 1); }
	{ unsigned r = (unsigned)v_ull[9]; CHECK(r == (unsigned)65534ULL); }
	{ unsigned r = (unsigned)v_ull[6]; CHECK(r == (unsigned)0ULL); }
	{ _Bool r = (_Bool)v_ull[12]; CHECK(r == 1); }
	{ long r = (long)v_ull[3]; CHECK(r == (long)1LL); }
	{ long r = (long)v_ull[13]; CHECK(r == (long)1689869517LL); }
	{ _Bool r = (_Bool)v_ull[0]; CHECK(r == 1); }
	{ unsigned long r = (unsigned long)v_ull[14]; CHECK(r == (unsigned long)2464800348ULL); }
	{ unsigned long r = (unsigned long)v_ull[15]; CHECK(r == (unsigned long)7ULL); }
	{ _Bool r = (_Bool)v_ull[16]; CHECK(r == 1); }
	{ long long r = (long long)v_ull[17]; CHECK(r == (long long)4886718345LL); }
	{ long long r = (long long)v_ull[18]; CHECK(r == (long long)21LL); }
	{ _Bool r = (_Bool)v_ull[19]; CHECK(r == 1); }
	{ unsigned long long r = (unsigned long long)v_ull[19]; CHECK(r == (unsigned long long)74565ULL); }
	{ unsigned long long r = (unsigned long long)v_ull[1]; CHECK(r == (unsigned long long)2ULL); }
	{ _Bool r = (_Bool)v_ull[20]; CHECK(r == 1); }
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
	return test_result();
}
