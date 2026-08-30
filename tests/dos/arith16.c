/* 16-bit arithmetic. Generated, with every expected value worked out under the DOS
   data model (char 8 bits, short and int 16, long 32, long long 64); the
   operands come from volatile arrays so that none of it folds. */
#include "dostest.h"

static volatile signed char v_sc[] = {
	(signed char)-12LL, (signed char)16LL, (signed char)11LL, (signed char)10LL, (signed char)126LL, (signed char)-13LL,
	(signed char)-21LL, (signed char)(-127LL - 1), (signed char)76LL, (signed char)7LL, (signed char)100LL, (signed char)-9LL,
	(signed char)5LL, (signed char)1LL, (signed char)0LL, (signed char)42LL, (signed char)-7LL, (signed char)17LL,
	(signed char)-1LL, (signed char)-25LL, (signed char)-100LL, (signed char)63LL, (signed char)26LL, (signed char)-2LL,
	(signed char)4LL, (signed char)2LL, (signed char)9LL, (signed char)-39LL, (signed char)6LL, (signed char)-27LL,
	(signed char)3LL,
};
static volatile short v_s[] = {
	(short)-6127LL, (short)-3LL, (short)-24LL, (short)100LL, (short)-2541LL, (short)3LL,
	(short)1LL, (short)(-32767LL - 1), (short)7LL, (short)-117LL, (short)-100LL, (short)0LL,
	(short)-228LL, (short)-32767LL, (short)32766LL, (short)2LL, (short)5LL, (short)6LL,
	(short)10308LL, (short)-1LL, (short)3756LL, (short)4LL, (short)22LL, (short)-256LL,
	(short)256LL, (short)32767LL, (short)-2LL, (short)-2710LL, (short)-14047LL, (short)251LL,
	(short)-287LL, (short)-23LL, (short)-29903LL,
};
static volatile unsigned short v_us[] = {
	(unsigned short)65535ULL, (unsigned short)111ULL, (unsigned short)1ULL, (unsigned short)32769ULL, (unsigned short)32768ULL, (unsigned short)6ULL,
	(unsigned short)17771ULL, (unsigned short)26ULL, (unsigned short)32767ULL, (unsigned short)36835ULL, (unsigned short)100ULL, (unsigned short)2ULL,
	(unsigned short)12121ULL, (unsigned short)4ULL, (unsigned short)31ULL, (unsigned short)3ULL, (unsigned short)7ULL, (unsigned short)256ULL,
	(unsigned short)51575ULL, (unsigned short)159ULL, (unsigned short)13ULL, (unsigned short)502ULL, (unsigned short)296ULL, (unsigned short)255ULL,
	(unsigned short)0ULL, (unsigned short)65534ULL, (unsigned short)2131ULL, (unsigned short)28445ULL, (unsigned short)3882ULL, (unsigned short)169ULL,
	(unsigned short)62ULL, (unsigned short)52719ULL, (unsigned short)5ULL, (unsigned short)14785ULL, (unsigned short)136ULL, (unsigned short)29ULL,
	(unsigned short)45882ULL, (unsigned short)34106ULL, (unsigned short)259ULL, (unsigned short)22446ULL, (unsigned short)59070ULL, (unsigned short)235ULL,
	(unsigned short)2605ULL, (unsigned short)15618ULL, (unsigned short)11459ULL, (unsigned short)1008ULL, (unsigned short)64358ULL, (unsigned short)56927ULL,
	(unsigned short)130ULL, (unsigned short)12094ULL, (unsigned short)380ULL,
};
static volatile int v_i[] = {
	(int)32766LL, (int)0LL, (int)255LL, (int)-16964LL, (int)2LL, (int)-4153LL,
	(int)-92LL, (int)-126LL, (int)4800LL, (int)-256LL, (int)-4LL, (int)-2LL,
	(int)-100LL, (int)-5232LL, (int)7LL, (int)1LL, (int)-5LL, (int)-32767LL,
	(int)-235LL, (int)256LL, (int)10LL, (int)-21LL, (int)-10LL, (int)-283LL,
	(int)7033LL, (int)100LL, (int)-1LL, (int)(-32767LL - 1), (int)10036LL, (int)15LL,
	(int)-3LL, (int)-12201LL, (int)-11LL, (int)3LL, (int)5LL, (int)155LL,
	(int)9LL, (int)-273LL, (int)14LL, (int)19LL, (int)-17088LL, (int)-12879LL,
	(int)139LL, (int)-6LL, (int)-29LL, (int)646LL, (int)10375LL, (int)-40LL,
	(int)-247LL, (int)178LL, (int)-261LL, (int)2319LL, (int)-7LL, (int)-184LL,
	(int)-448LL, (int)14973LL, (int)-13289LL, (int)-152LL, (int)10085LL, (int)-51LL,
	(int)-71LL, (int)-405LL, (int)-276LL, (int)-125LL, (int)217LL, (int)-69LL,
	(int)493LL, (int)6247LL, (int)5708LL, (int)10086LL, (int)18LL, (int)6LL,
	(int)11LL, (int)465LL, (int)-15722LL, (int)266LL, (int)-195LL, (int)5736LL,
	(int)54LL, (int)32767LL, (int)1723LL, (int)-8843LL, (int)16953LL, (int)4LL,
	(int)29LL, (int)-11923LL, (int)22LL, (int)237LL, (int)25594LL, (int)27LL,
	(int)-196LL, (int)238LL, (int)1310LL, (int)25LL, (int)14056LL, (int)30323LL,
	(int)14680LL, (int)-14LL, (int)212LL, (int)-15008LL, (int)12701LL, (int)-14203LL,
	(int)24LL, (int)8LL, (int)12LL, (int)-29130LL, (int)15033LL, (int)-45LL,
	(int)13LL, (int)-29567LL, (int)2458LL, (int)26069LL, (int)4593LL, (int)-194LL,
	(int)-16586LL, (int)-27LL,
};
static volatile unsigned v_u[] = {
	(unsigned)32769ULL, (unsigned)32768ULL, (unsigned)3ULL, (unsigned)140ULL, (unsigned)0ULL, (unsigned)1ULL,
	(unsigned)37ULL, (unsigned)211ULL, (unsigned)6ULL, (unsigned)93ULL, (unsigned)7ULL, (unsigned)2164ULL,
	(unsigned)282ULL, (unsigned)271ULL, (unsigned)65535ULL, (unsigned)20ULL, (unsigned)4ULL, (unsigned)2ULL,
	(unsigned)38810ULL, (unsigned)367ULL, (unsigned)255ULL, (unsigned)292ULL, (unsigned)11794ULL, (unsigned)6149ULL,
	(unsigned)60110ULL, (unsigned)100ULL, (unsigned)13811ULL, (unsigned)153ULL, (unsigned)21ULL, (unsigned)13ULL,
	(unsigned)11ULL, (unsigned)132ULL, (unsigned)526ULL, (unsigned)65534ULL, (unsigned)14ULL, (unsigned)162ULL,
	(unsigned)172ULL, (unsigned)158ULL, (unsigned)166ULL, (unsigned)220ULL, (unsigned)256ULL, (unsigned)207ULL,
	(unsigned)84ULL, (unsigned)328ULL, (unsigned)226ULL, (unsigned)97ULL, (unsigned)21772ULL, (unsigned)156ULL,
	(unsigned)125ULL, (unsigned)6284ULL, (unsigned)30ULL, (unsigned)15ULL, (unsigned)150ULL, (unsigned)4258ULL,
	(unsigned)16ULL, (unsigned)385ULL, (unsigned)175ULL, (unsigned)45ULL, (unsigned)29ULL, (unsigned)5ULL,
	(unsigned)12ULL, (unsigned)39104ULL, (unsigned)13055ULL, (unsigned)8ULL, (unsigned)8300ULL, (unsigned)14561ULL,
	(unsigned)404ULL, (unsigned)19ULL, (unsigned)31ULL, (unsigned)14080ULL, (unsigned)193ULL, (unsigned)25ULL,
	(unsigned)12991ULL, (unsigned)1226ULL, (unsigned)9ULL, (unsigned)40248ULL, (unsigned)19121ULL, (unsigned)58315ULL,
	(unsigned)7350ULL, (unsigned)259ULL, (unsigned)13476ULL, (unsigned)32623ULL, (unsigned)35ULL, (unsigned)1845ULL,
	(unsigned)270ULL, (unsigned)127ULL,
};

static void test_0(void)
{
	{ int r = v_i[0] + v_i[1]; CHECK(r == (int)32766LL); }
	{ int r = v_i[2] + v_i[3]; CHECK(r == (int)-16709LL); }
	{ int r = v_i[4] + (int)3LL; CHECK(r == (int)5LL); }
	{ int r = (int)26077LL + v_i[5]; CHECK(r == (int)21924LL); }
	{ int r = v_i[6] - v_i[7]; CHECK(r == (int)34LL); }
	{ int r = v_i[8] - v_i[9]; CHECK(r == (int)5056LL); }
	{ int r = v_i[10] - (int)2LL; CHECK(r == (int)-6LL); }
	{ int r = (int)256LL - v_i[11]; CHECK(r == (int)258LL); }
	{ int r = v_i[12] * v_i[9]; CHECK(r == (int)25600LL); }
	{ int r = v_i[10] * v_i[13]; CHECK(r == (int)20928LL); }
	{ int r = v_i[9] * (int)0LL; CHECK(r == (int)0LL); }
	{ int r = (int)-100LL * v_i[14]; CHECK(r == (int)-700LL); }
	{ int r = v_i[15] / v_i[2]; CHECK(r == (int)0LL); }
	{ int r = v_i[16] / v_i[17]; CHECK(r == (int)0LL); }
	{ int r = v_i[18] / (int)-1LL; CHECK(r == (int)235LL); }
	{ int r = (int)32767LL / v_i[14]; CHECK(r == (int)4681LL); }
	{ int r = v_i[19] % v_i[20]; CHECK(r == (int)6LL); }
	{ int r = v_i[9] % v_i[0]; CHECK(r == (int)-256LL); }
	{ int r = v_i[21] % (int)2LL; CHECK(r == (int)-1LL); }
	{ int r = (int)6LL % v_i[22]; CHECK(r == (int)6LL); }
	{ int r = v_i[19] & v_i[23]; CHECK(r == (int)0LL); }
	{ int r = v_i[24] & v_i[19]; CHECK(r == (int)256LL); }
	{ int r = v_i[0] & (int)-4LL; CHECK(r == (int)32764LL); }
	{ int r = (int)7LL & v_i[25]; CHECK(r == (int)4LL); }
	{ int r = v_i[26] | v_i[27]; CHECK(r == (int)-1LL); }
	{ int r = v_i[22] | v_i[4]; CHECK(r == (int)-10LL); }
	{ int r = v_i[17] | (int)0LL; CHECK(r == (int)-32767LL); }
	{ int r = (int)1LL | v_i[28]; CHECK(r == (int)10037LL); }
	{ int r = v_i[29] ^ v_i[19]; CHECK(r == (int)271LL); }
	{ int r = v_i[30] ^ v_i[14]; CHECK(r == (int)-6LL); }
	{ int r = v_i[31] ^ (int)-32767LL; CHECK(r == (int)20566LL); }
	{ int r = (int)-100LL ^ v_i[32]; CHECK(r == (int)105LL); }
	{ int r = v_i[14] << v_i[33]; CHECK(r == (int)56LL); }
	{ int r = v_i[33] << v_i[34]; CHECK(r == (int)96LL); }
	{ int r = v_i[25] << (int)1LL; CHECK(r == (int)200LL); }
	{ int r = (int)0LL << v_i[1]; CHECK(r == (int)0LL); }
	{ int r = v_i[35] >> v_i[36]; CHECK(r == (int)0LL); }
	{ int r = v_i[2] >> v_i[36]; CHECK(r == (int)0LL); }
	{ int r = v_i[37] >> (int)4LL; CHECK(r == (int)-18LL); }
	{ int r = (int)-67LL >> v_i[38]; CHECK(r == (int)-1LL); }
}

static void test_1(void)
{
	{ int r = v_i[39] < v_i[40]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_i[41] < v_i[33]) r = 1; CHECK(r == 1); }
	{ int r = v_i[42] < (int)-1LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((int)(-32767LL - 1) < v_i[27]) r = 1; CHECK(r == 0); }
	{ int r = v_i[43] <= v_i[44]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_i[34] <= v_i[27]) r = 1; CHECK(r == 0); }
	{ int r = v_i[11] <= (int)2LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((int)-1LL <= v_i[26]) r = 1; CHECK(r == 1); }
	{ int r = v_i[45] > v_i[27]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_i[46] > v_i[0]) r = 1; CHECK(r == 0); }
	{ int r = v_i[27] > (int)-256LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((int)27501LL > v_i[0]) r = 1; CHECK(r == 0); }
	{ int r = v_i[1] >= v_i[47]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_i[25] >= v_i[48]) r = 1; CHECK(r == 1); }
	{ int r = v_i[26] >= (int)-27047LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((int)2LL >= v_i[49]) r = 1; CHECK(r == 0); }
	{ int r = v_i[12] == v_i[27]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_i[19] == v_i[50]) r = 1; CHECK(r == 0); }
	{ int r = v_i[51] == (int)-1LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((int)7LL == v_i[17]) r = 1; CHECK(r == 0); }
	{ int r = v_i[52] != v_i[22]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_i[53] != v_i[27]) r = 1; CHECK(r == 1); }
	{ int r = v_i[54] != (int)23368LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((int)-1LL != v_i[55]) r = 1; CHECK(r == 1); }
	{ unsigned r = v_u[0] + v_u[1]; CHECK(r == (unsigned)1ULL); }
	{ unsigned r = v_u[2] + v_u[3]; CHECK(r == (unsigned)143ULL); }
	{ unsigned r = v_u[4] + (unsigned)20282ULL; CHECK(r == (unsigned)20282ULL); }
	{ unsigned r = (unsigned)100ULL + v_u[5]; CHECK(r == (unsigned)101ULL); }
	{ unsigned r = v_u[6] - v_u[7]; CHECK(r == (unsigned)65362ULL); }
	{ unsigned r = v_u[2] - v_u[4]; CHECK(r == (unsigned)3ULL); }
	{ unsigned r = v_u[2] - (unsigned)266ULL; CHECK(r == (unsigned)65273ULL); }
	{ unsigned r = (unsigned)7ULL - v_u[8]; CHECK(r == (unsigned)1ULL); }
	{ unsigned r = v_u[4] * v_u[5]; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = v_u[9] * v_u[10]; CHECK(r == (unsigned)651ULL); }
	{ unsigned r = v_u[0] * (unsigned)19ULL; CHECK(r == (unsigned)32787ULL); }
	{ unsigned r = (unsigned)10550ULL * v_u[11]; CHECK(r == (unsigned)23672ULL); }
	{ unsigned r = v_u[12] / v_u[1]; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = v_u[0] / v_u[2]; CHECK(r == (unsigned)10923ULL); }
	{ unsigned r = v_u[13] / (unsigned)2ULL; CHECK(r == (unsigned)135ULL); }
	{ unsigned r = (unsigned)1ULL / v_u[14]; CHECK(r == (unsigned)0ULL); }
}

static void test_2(void)
{
	{ unsigned r = v_u[1] % v_u[15]; CHECK(r == (unsigned)8ULL); }
	{ unsigned r = v_u[16] % v_u[5]; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = v_u[17] % (unsigned)223ULL; CHECK(r == (unsigned)2ULL); }
	{ unsigned r = (unsigned)2ULL % v_u[14]; CHECK(r == (unsigned)2ULL); }
	{ unsigned r = v_u[18] & v_u[2]; CHECK(r == (unsigned)2ULL); }
	{ unsigned r = v_u[19] & v_u[14]; CHECK(r == (unsigned)367ULL); }
	{ unsigned r = v_u[20] & (unsigned)100ULL; CHECK(r == (unsigned)100ULL); }
	{ unsigned r = (unsigned)3ULL & v_u[0]; CHECK(r == (unsigned)1ULL); }
	{ unsigned r = v_u[21] | v_u[22]; CHECK(r == (unsigned)12086ULL); }
	{ unsigned r = v_u[1] | v_u[23]; CHECK(r == (unsigned)38917ULL); }
	{ unsigned r = v_u[4] | (unsigned)14ULL; CHECK(r == (unsigned)14ULL); }
	{ unsigned r = (unsigned)206ULL | v_u[0]; CHECK(r == (unsigned)32975ULL); }
	{ unsigned r = v_u[24] ^ v_u[5]; CHECK(r == (unsigned)60111ULL); }
	{ unsigned r = v_u[25] ^ v_u[26]; CHECK(r == (unsigned)13719ULL); }
	{ unsigned r = v_u[27] ^ (unsigned)3ULL; CHECK(r == (unsigned)154ULL); }
	{ unsigned r = (unsigned)7ULL ^ v_u[28]; CHECK(r == (unsigned)18ULL); }
	{ unsigned r = v_u[8] << v_u[29]; CHECK(r == (unsigned)49152ULL); }
	{ unsigned r = v_u[2] << v_u[30]; CHECK(r == (unsigned)6144ULL); }
	{ unsigned r = v_u[31] << (unsigned)10ULL; CHECK(r == (unsigned)4096ULL); }
	{ unsigned r = (unsigned)1ULL << v_u[10]; CHECK(r == (unsigned)128ULL); }
	{ unsigned r = v_u[32] >> v_u[10]; CHECK(r == (unsigned)4ULL); }
	{ unsigned r = v_u[33] >> v_u[34]; CHECK(r == (unsigned)3ULL); }
	{ unsigned r = v_u[1] >> (unsigned)11ULL; CHECK(r == (unsigned)16ULL); }
	{ unsigned r = (unsigned)100ULL >> v_u[17]; CHECK(r == (unsigned)25ULL); }
	{ int r = v_u[35] < v_u[16]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_u[36] < v_u[37]) r = 1; CHECK(r == 0); }
	{ int r = v_u[25] < (unsigned)7ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned)32768ULL < v_u[38]) r = 1; CHECK(r == 0); }
	{ int r = v_u[17] <= v_u[20]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_u[17] <= v_u[39]) r = 1; CHECK(r == 1); }
	{ int r = v_u[40] <= (unsigned)256ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((unsigned)142ULL <= v_u[41]) r = 1; CHECK(r == 1); }
	{ int r = v_u[8] > v_u[42]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_u[25] > v_u[4]) r = 1; CHECK(r == 1); }
	{ int r = v_u[40] > (unsigned)0ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((unsigned)402ULL > v_u[43]) r = 1; CHECK(r == 1); }
	{ int r = v_u[2] >= v_u[44]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_u[45] >= v_u[46]) r = 1; CHECK(r == 0); }
	{ int r = v_u[5] >= (unsigned)78ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned)32768ULL >= v_u[20]) r = 1; CHECK(r == 1); }
}

static void test_3(void)
{
	{ int r = v_u[40] == v_u[2]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_u[20] == v_u[47]) r = 1; CHECK(r == 0); }
	{ int r = v_u[48] == (unsigned)29292ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned)241ULL == v_u[34]) r = 1; CHECK(r == 0); }
	{ int r = v_u[49] != v_u[16]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_u[25] != v_u[2]) r = 1; CHECK(r == 1); }
	{ int r = v_u[0] != (unsigned)256ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((unsigned)65534ULL != v_u[4]) r = 1; CHECK(r == 1); }
	{ unsigned r = v_s[0] + v_us[0]; CHECK(r == (unsigned)59408ULL); }
	{ unsigned r = v_s[1] + v_us[1]; CHECK(r == (unsigned)108ULL); }
	{ unsigned r = v_s[2] + (unsigned short)37288ULL; CHECK(r == (unsigned)37264ULL); }
	{ unsigned r = (short)(-32767LL - 1) + v_us[2]; CHECK(r == (unsigned)32769ULL); }
	{ unsigned r = v_s[3] - v_us[2]; CHECK(r == (unsigned)99ULL); }
	{ unsigned r = v_s[4] - v_us[3]; CHECK(r == (unsigned)30226ULL); }
	{ unsigned r = v_s[5] - (unsigned short)3ULL; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = (short)-3LL - v_us[4]; CHECK(r == (unsigned)32765ULL); }
	{ unsigned r = v_s[6] * v_us[5]; CHECK(r == (unsigned)6ULL); }
	{ unsigned r = v_s[7] * v_us[6]; CHECK(r == (unsigned)32768ULL); }
	{ unsigned r = v_s[8] * (unsigned short)0ULL; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = (short)31061LL * v_us[7]; CHECK(r == (unsigned)21154ULL); }
	{ unsigned r = v_s[9] / v_us[8]; CHECK(r == (unsigned)1ULL); }
	{ unsigned r = v_s[6] / v_us[9]; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = v_s[10] / (unsigned short)256ULL; CHECK(r == (unsigned)255ULL); }
	{ unsigned r = (short)6005LL / v_us[10]; CHECK(r == (unsigned)60ULL); }
	{ unsigned r = v_s[11] % v_us[11]; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = v_s[12] % v_us[12]; CHECK(r == (unsigned)4703ULL); }
	{ unsigned r = v_s[13] % (unsigned short)33ULL; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = (short)-1LL % v_us[13]; CHECK(r == (unsigned)3ULL); }
	{ unsigned r = v_s[14] & v_us[14]; CHECK(r == (unsigned)30ULL); }
	{ unsigned r = v_s[7] & v_us[0]; CHECK(r == (unsigned)32768ULL); }
	{ unsigned r = v_s[10] & (unsigned short)7ULL; CHECK(r == (unsigned)4ULL); }
	{ unsigned r = (short)127LL & v_us[15]; CHECK(r == (unsigned)3ULL); }
	{ unsigned r = v_s[15] | v_us[15]; CHECK(r == (unsigned)3ULL); }
	{ unsigned r = v_s[16] | v_us[16]; CHECK(r == (unsigned)7ULL); }
	{ unsigned r = v_s[17] | (unsigned short)100ULL; CHECK(r == (unsigned)102ULL); }
	{ unsigned r = (short)76LL | v_us[17]; CHECK(r == (unsigned)332ULL); }
	{ unsigned r = v_s[18] ^ v_us[18]; CHECK(r == (unsigned)57651ULL); }
	{ unsigned r = v_s[19] ^ v_us[13]; CHECK(r == (unsigned)65531ULL); }
	{ unsigned r = v_s[20] ^ (unsigned short)9644ULL; CHECK(r == (unsigned)11008ULL); }
	{ unsigned r = (short)-104LL ^ v_us[19]; CHECK(r == (unsigned)65287ULL); }
}

static void test_4(void)
{
	{ int r = v_s[21] << v_us[15]; CHECK(r == (int)32LL); }
	{ int r = v_s[17] << v_us[13]; CHECK(r == (int)96LL); }
	{ int r = v_s[22] << (unsigned short)2ULL; CHECK(r == (int)88LL); }
	{ int r = (short)3LL << v_us[20]; CHECK(r == (int)24576LL); }
	{ int r = v_s[3] >> v_us[20]; CHECK(r == (int)0LL); }
	{ int r = v_s[5] >> v_us[20]; CHECK(r == (int)0LL); }
	{ int r = v_s[15] >> (unsigned short)7ULL; CHECK(r == (int)0LL); }
	{ int r = (short)-1LL >> v_us[5]; CHECK(r == (int)-1LL); }
	{ int r = v_s[8] < v_us[0]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_s[23] < v_us[16]) r = 1; CHECK(r == 0); }
	{ int r = v_s[24] < (unsigned short)7ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((short)7LL < v_us[21]) r = 1; CHECK(r == 1); }
	{ int r = v_s[15] <= v_us[22]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_s[25] <= v_us[17]) r = 1; CHECK(r == 0); }
	{ int r = v_s[8] <= (unsigned short)32769ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((short)24LL <= v_us[16]) r = 1; CHECK(r == 0); }
	{ int r = v_s[26] > v_us[23]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_s[7] > v_us[24]) r = 1; CHECK(r == 1); }
	{ int r = v_s[8] > (unsigned short)20ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((short)-3LL > v_us[25]) r = 1; CHECK(r == 0); }
	{ int r = v_s[23] >= v_us[3]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_s[15] >= v_us[23]) r = 1; CHECK(r == 0); }
	{ int r = v_s[24] >= (unsigned short)0ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((short)19LL >= v_us[16]) r = 1; CHECK(r == 1); }
	{ int r = v_s[24] == v_us[24]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_s[6] == v_us[5]) r = 1; CHECK(r == 0); }
	{ int r = v_s[1] == (unsigned short)0ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((short)221LL == v_us[11]) r = 1; CHECK(r == 0); }
	{ int r = v_s[8] != v_us[4]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_s[8] != v_us[26]) r = 1; CHECK(r == 1); }
	{ int r = v_s[6] != (unsigned short)40788ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((short)2LL != v_us[15]) r = 1; CHECK(r == 1); }
	{ unsigned r = v_us[15] + v_i[14]; CHECK(r == (unsigned)10ULL); }
	{ unsigned r = v_us[25] + v_i[56]; CHECK(r == (unsigned)52245ULL); }
	{ unsigned r = v_us[17] + (int)-21742LL; CHECK(r == (unsigned)44050ULL); }
	{ unsigned r = (unsigned short)65534ULL + v_i[57]; CHECK(r == (unsigned)65382ULL); }
	{ unsigned r = v_us[11] - v_i[58]; CHECK(r == (unsigned)55453ULL); }
	{ unsigned r = v_us[15] - v_i[59]; CHECK(r == (unsigned)54ULL); }
	{ unsigned r = v_us[16] - (int)-2LL; CHECK(r == (unsigned)9ULL); }
	{ unsigned r = (unsigned short)1ULL - v_i[60]; CHECK(r == (unsigned)72ULL); }
}

static void test_5(void)
{
	{ unsigned r = v_us[4] * v_i[61]; CHECK(r == (unsigned)32768ULL); }
	{ unsigned r = v_us[25] * v_i[62]; CHECK(r == (unsigned)552ULL); }
	{ unsigned r = v_us[3] * (int)-2LL; CHECK(r == (unsigned)65534ULL); }
	{ unsigned r = (unsigned short)23380ULL * v_i[63]; CHECK(r == (unsigned)26620ULL); }
	{ unsigned r = v_us[24] / v_i[64]; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = v_us[2] / v_i[15]; CHECK(r == (unsigned)1ULL); }
	{ unsigned r = v_us[27] / (int)-10LL; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = (unsigned short)4ULL / v_i[4]; CHECK(r == (unsigned)2ULL); }
	{ unsigned r = v_us[11] % v_i[65]; CHECK(r == (unsigned)2ULL); }
	{ unsigned r = v_us[28] % v_i[25]; CHECK(r == (unsigned)82ULL); }
	{ unsigned r = v_us[24] % (int)256LL; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = (unsigned short)32769ULL % v_i[4]; CHECK(r == (unsigned)1ULL); }
	{ unsigned r = v_us[15] & v_i[66]; CHECK(r == (unsigned)1ULL); }
	{ unsigned r = v_us[29] & v_i[52]; CHECK(r == (unsigned)169ULL); }
	{ unsigned r = v_us[3] & (int)7LL; CHECK(r == (unsigned)1ULL); }
	{ unsigned r = (unsigned short)49608ULL & v_i[67]; CHECK(r == (unsigned)64ULL); }
	{ unsigned r = v_us[24] | v_i[1]; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = v_us[30] | v_i[1]; CHECK(r == (unsigned)62ULL); }
	{ unsigned r = v_us[31] | (int)-251LL; CHECK(r == (unsigned)65519ULL); }
	{ unsigned r = (unsigned short)65534ULL | v_i[68]; CHECK(r == (unsigned)65534ULL); }
	{ unsigned r = v_us[15] ^ v_i[16]; CHECK(r == (unsigned)65528ULL); }
	{ unsigned r = v_us[23] ^ v_i[69]; CHECK(r == (unsigned)10137ULL); }
	{ unsigned r = v_us[32] ^ (int)-100LL; CHECK(r == (unsigned)65433ULL); }
	{ unsigned r = (unsigned short)0ULL ^ v_i[70]; CHECK(r == (unsigned)18ULL); }
	{ unsigned r = v_us[33] << v_i[36]; CHECK(r == (unsigned)33280ULL); }
	{ unsigned r = v_us[3] << v_i[71]; CHECK(r == (unsigned)64ULL); }
	{ unsigned r = v_us[34] << (int)9LL; CHECK(r == (unsigned)4096ULL); }
	{ unsigned r = (unsigned short)0ULL << v_i[14]; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = v_us[2] >> v_i[72]; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = v_us[35] >> v_i[4]; CHECK(r == (unsigned)7ULL); }
	{ unsigned r = v_us[15] >> (int)10LL; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = (unsigned short)508ULL >> v_i[15]; CHECK(r == (unsigned)254ULL); }
	{ int r = v_us[4] < v_i[52]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_us[36] < v_i[73]) r = 1; CHECK(r == 0); }
	{ int r = v_us[37] < (int)369LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned short)0ULL < v_i[74]) r = 1; CHECK(r == 1); }
	{ int r = v_us[3] <= v_i[16]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_us[38] <= v_i[1]) r = 1; CHECK(r == 0); }
	{ int r = v_us[17] <= (int)0LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned short)107ULL <= v_i[2]) r = 1; CHECK(r == 1); }
}

static void test_6(void)
{
	{ int r = v_us[39] > v_i[33]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_us[10] > v_i[25]) r = 1; CHECK(r == 0); }
	{ int r = v_us[17] > (int)10LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((unsigned short)0ULL > v_i[27]) r = 1; CHECK(r == 0); }
	{ int r = v_us[40] >= v_i[11]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_us[25] >= v_i[75]) r = 1; CHECK(r == 1); }
	{ int r = v_us[41] >= (int)32766LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned short)255ULL >= v_i[1]) r = 1; CHECK(r == 1); }
	{ int r = v_us[0] == v_i[76]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_us[4] == v_i[77]) r = 1; CHECK(r == 0); }
	{ int r = v_us[42] == (int)255LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned short)11893ULL == v_i[78]) r = 1; CHECK(r == 0); }
	{ int r = v_us[43] != v_i[79]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_us[44] != v_i[4]) r = 1; CHECK(r == 1); }
	{ int r = v_us[16] != (int)-415LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((unsigned short)0ULL != v_i[33]) r = 1; CHECK(r == 1); }
	{ unsigned r = v_i[9] + v_u[50]; CHECK(r == (unsigned)65310ULL); }
	{ unsigned r = v_i[15] + v_u[51]; CHECK(r == (unsigned)16ULL); }
	{ unsigned r = v_i[80] + (unsigned)446ULL; CHECK(r == (unsigned)2169ULL); }
	{ unsigned r = (int)-4225LL + v_u[1]; CHECK(r == (unsigned)28543ULL); }
	{ unsigned r = v_i[30] - v_u[1]; CHECK(r == (unsigned)32765ULL); }
	{ unsigned r = v_i[2] - v_u[52]; CHECK(r == (unsigned)105ULL); }
	{ unsigned r = v_i[26] - (unsigned)100ULL; CHECK(r == (unsigned)65435ULL); }
	{ unsigned r = (int)22743LL - v_u[1]; CHECK(r == (unsigned)55511ULL); }
	{ unsigned r = v_i[71] * v_u[14]; CHECK(r == (unsigned)65530ULL); }
	{ unsigned r = v_i[11] * v_u[16]; CHECK(r == (unsigned)65528ULL); }
	{ unsigned r = v_i[81] * (unsigned)65534ULL; CHECK(r == (unsigned)17686ULL); }
	{ unsigned r = (int)0LL * v_u[53]; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = v_i[82] / v_u[25]; CHECK(r == (unsigned)169ULL); }
	{ unsigned r = v_i[83] / v_u[54]; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = v_i[26] / (unsigned)2ULL; CHECK(r == (unsigned)32767ULL); }
	{ unsigned r = (int)-14LL / v_u[10]; CHECK(r == (unsigned)9360ULL); }
	{ unsigned r = v_i[34] % v_u[55]; CHECK(r == (unsigned)5ULL); }
	{ unsigned r = v_i[84] % v_u[0]; CHECK(r == (unsigned)29ULL); }
	{ unsigned r = v_i[25] % (unsigned)255ULL; CHECK(r == (unsigned)100ULL); }
	{ unsigned r = (int)-1LL % v_u[5]; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = v_i[33] & v_u[56]; CHECK(r == (unsigned)3ULL); }
	{ unsigned r = v_i[14] & v_u[50]; CHECK(r == (unsigned)6ULL); }
	{ unsigned r = v_i[12] & (unsigned)8ULL; CHECK(r == (unsigned)8ULL); }
	{ unsigned r = (int)144LL & v_u[14]; CHECK(r == (unsigned)144ULL); }
}

static void test_7(void)
{
	{ unsigned r = v_i[11] | v_u[40]; CHECK(r == (unsigned)65534ULL); }
	{ unsigned r = v_i[85] | v_u[57]; CHECK(r == (unsigned)53613ULL); }
	{ unsigned r = v_i[12] | (unsigned)53ULL; CHECK(r == (unsigned)65469ULL); }
	{ unsigned r = (int)-25LL | v_u[58]; CHECK(r == (unsigned)65535ULL); }
	{ unsigned r = v_i[1] ^ v_u[10]; CHECK(r == (unsigned)7ULL); }
	{ unsigned r = v_i[86] ^ v_u[4]; CHECK(r == (unsigned)22ULL); }
	{ unsigned r = v_i[30] ^ (unsigned)65534ULL; CHECK(r == (unsigned)3ULL); }
	{ unsigned r = (int)0LL ^ v_u[33]; CHECK(r == (unsigned)65534ULL); }
	{ int r = v_i[4] << v_u[10]; CHECK(r == (int)256LL); }
	{ int r = v_i[25] << v_u[5]; CHECK(r == (int)200LL); }
	{ int r = v_i[87] << (unsigned)7ULL; CHECK(r == (int)30336LL); }
	{ int r = (int)215LL << v_u[16]; CHECK(r == (int)3440LL); }
	{ int r = v_i[15] >> v_u[5]; CHECK(r == (int)0LL); }
	{ int r = v_i[88] >> v_u[59]; CHECK(r == (int)799LL); }
	{ int r = v_i[89] >> (unsigned)1ULL; CHECK(r == (int)13LL); }
	{ int r = (int)14066LL >> v_u[60]; CHECK(r == (int)3LL); }
	{ int r = v_i[1] < v_u[1]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_i[1] < v_u[61]) r = 1; CHECK(r == 1); }
	{ int r = v_i[17] < (unsigned)2ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((int)40LL < v_u[62]) r = 1; CHECK(r == 1); }
	{ int r = v_i[11] <= v_u[20]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_i[90] <= v_u[2]) r = 1; CHECK(r == 0); }
	{ int r = v_i[14] <= (unsigned)256ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((int)-256LL <= v_u[5]) r = 1; CHECK(r == 0); }
	{ int r = v_i[17] > v_u[2]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_i[2] > v_u[10]) r = 1; CHECK(r == 1); }
	{ int r = v_i[91] > (unsigned)478ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((int)-8740LL > v_u[63]) r = 1; CHECK(r == 1); }
	{ int r = v_i[92] >= v_u[64]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_i[16] >= v_u[65]) r = 1; CHECK(r == 1); }
	{ int r = v_i[1] >= (unsigned)7ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((int)-256LL >= v_u[10]) r = 1; CHECK(r == 1); }
	{ int r = v_i[79] == v_u[20]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_i[14] == v_u[66]) r = 1; CHECK(r == 0); }
	{ int r = v_i[15] == (unsigned)65535ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((int)-256LL == v_u[1]) r = 1; CHECK(r == 0); }
	{ int r = v_i[93] != v_u[10]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_i[26] != v_u[25]) r = 1; CHECK(r == 1); }
	{ int r = v_i[94] != (unsigned)256ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((int)255LL != v_u[2]) r = 1; CHECK(r == 1); }
}

static void test_8(void)
{
	{ unsigned r = v_sc[0] + v_u[0]; CHECK(r == (unsigned)32757ULL); }
	{ unsigned r = v_sc[1] + v_u[10]; CHECK(r == (unsigned)23ULL); }
	{ unsigned r = v_sc[2] + (unsigned)42862ULL; CHECK(r == (unsigned)42873ULL); }
	{ unsigned r = (signed char)-6LL + v_u[5]; CHECK(r == (unsigned)65531ULL); }
	{ unsigned r = v_sc[3] - v_u[67]; CHECK(r == (unsigned)65527ULL); }
	{ unsigned r = v_sc[4] - v_u[17]; CHECK(r == (unsigned)124ULL); }
	{ unsigned r = v_sc[5] - (unsigned)65535ULL; CHECK(r == (unsigned)65524ULL); }
	{ unsigned r = (signed char)-127LL - v_u[25]; CHECK(r == (unsigned)65309ULL); }
	{ unsigned r = v_sc[6] * v_u[10]; CHECK(r == (unsigned)65389ULL); }
	{ unsigned r = v_sc[7] * v_u[0]; CHECK(r == (unsigned)65408ULL); }
	{ unsigned r = v_sc[8] * (unsigned)2ULL; CHECK(r == (unsigned)152ULL); }
	{ unsigned r = (signed char)4LL * v_u[4]; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = v_sc[9] / v_u[2]; CHECK(r == (unsigned)2ULL); }
	{ unsigned r = v_sc[10] / v_u[10]; CHECK(r == (unsigned)14ULL); }
	{ unsigned r = v_sc[1] / (unsigned)255ULL; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = (signed char)-22LL / v_u[68]; CHECK(r == (unsigned)2113ULL); }
	{ unsigned r = v_sc[11] % v_u[25]; CHECK(r == (unsigned)27ULL); }
	{ unsigned r = v_sc[5] % v_u[69]; CHECK(r == (unsigned)9203ULL); }
	{ unsigned r = v_sc[12] % (unsigned)6ULL; CHECK(r == (unsigned)5ULL); }
	{ unsigned r = (signed char)-6LL % v_u[5]; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = v_sc[13] & v_u[70]; CHECK(r == (unsigned)1ULL); }
	{ unsigned r = v_sc[14] & v_u[71]; CHECK(r == (unsigned)0ULL); }
	{ unsigned r = v_sc[15] & (unsigned)245ULL; CHECK(r == (unsigned)32ULL); }
	{ unsigned r = (signed char)-14LL & v_u[50]; CHECK(r == (unsigned)18ULL); }
	{ unsigned r = v_sc[16] | v_u[40]; CHECK(r == (unsigned)65529ULL); }
	{ unsigned r = v_sc[17] | v_u[40]; CHECK(r == (unsigned)273ULL); }
	{ unsigned r = v_sc[18] | (unsigned)256ULL; CHECK(r == (unsigned)65535ULL); }
	{ unsigned r = (signed char)4LL | v_u[72]; CHECK(r == (unsigned)12991ULL); }
	{ unsigned r = v_sc[19] ^ v_u[15]; CHECK(r == (unsigned)65523ULL); }
	{ unsigned r = v_sc[20] ^ v_u[10]; CHECK(r == (unsigned)65435ULL); }
	{ unsigned r = v_sc[15] ^ (unsigned)255ULL; CHECK(r == (unsigned)213ULL); }
	{ unsigned r = (signed char)(-127LL - 1) ^ v_u[73]; CHECK(r == (unsigned)64330ULL); }
	{ int r = v_sc[21] << v_u[63]; CHECK(r == (int)16128LL); }
	{ int r = v_sc[3] << v_u[63]; CHECK(r == (int)2560LL); }
	{ int r = v_sc[22] << (unsigned)10ULL; CHECK(r == (int)26624LL); }
	{ int r = (signed char)3LL << v_u[74]; CHECK(r == (int)1536LL); }
	{ int r = v_sc[11] >> v_u[63]; CHECK(r == (int)-1LL); }
	{ int r = v_sc[23] >> v_u[16]; CHECK(r == (int)-1LL); }
	{ int r = v_sc[20] >> (unsigned)5ULL; CHECK(r == (int)-4LL); }
	{ int r = (signed char)126LL >> v_u[4]; CHECK(r == (int)126LL); }
}

static void test_9(void)
{
	{ int r = v_sc[24] < v_u[40]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_sc[25] < v_u[25]) r = 1; CHECK(r == 1); }
	{ int r = v_sc[20] < (unsigned)7ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((signed char)6LL < v_u[2]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[16] <= v_u[17]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_sc[26] <= v_u[15]) r = 1; CHECK(r == 1); }
	{ int r = v_sc[25] <= (unsigned)6ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((signed char)-2LL <= v_u[2]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[7] > v_u[75]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_sc[4] > v_u[59]) r = 1; CHECK(r == 1); }
	{ int r = v_sc[22] > (unsigned)100ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((signed char)-16LL > v_u[76]) r = 1; CHECK(r == 1); }
	{ int r = v_sc[27] >= v_u[77]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_sc[28] >= v_u[78]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[11] >= (unsigned)35587ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((signed char)28LL >= v_u[4]) r = 1; CHECK(r == 1); }
	{ int r = v_sc[29] == v_u[79]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_sc[18] == v_u[27]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[30] == (unsigned)32769ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((signed char)-113LL == v_u[25]) r = 1; CHECK(r == 0); }
	{ int r = v_sc[13] != v_u[2]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_sc[20] != v_u[25]) r = 1; CHECK(r == 1); }
	{ int r = v_sc[13] != (unsigned)100ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((signed char)-3LL != v_u[2]) r = 1; CHECK(r == 1); }
	{ int r = -v_i[1]; CHECK(r == (int)0LL); }
	{ int r = ~v_i[1]; CHECK(r == (int)-1LL); }
	{ int r = !v_i[1]; CHECK(r == 1); }
	{ int r = -v_i[36]; CHECK(r == (int)-9LL); }
	{ int r = ~v_i[36]; CHECK(r == (int)-10LL); }
	{ int r = !v_i[36]; CHECK(r == 0); }
	{ int r = -v_i[0]; CHECK(r == (int)-32766LL); }
	{ int r = ~v_i[0]; CHECK(r == (int)-32767LL); }
	{ int r = !v_i[0]; CHECK(r == 0); }
	{ int x = v_i[33]; x += v_i[52]; CHECK(x == (int)-4LL); }
	{ int x = v_i[21]; x += v_i[25]; CHECK(x == (int)79LL); }
	{ int x = v_i[33]; x -= v_i[95]; CHECK(x == (int)-30320LL); }
	{ int x = v_i[25]; x -= v_i[96]; CHECK(x == (int)-14580LL); }
	{ int x = v_i[1]; x *= v_i[97]; CHECK(x == (int)0LL); }
	{ int x = v_i[25]; x *= v_i[25]; CHECK(x == (int)10000LL); }
	{ int x = v_i[98]; x /= v_i[99]; CHECK(x == (int)0LL); }
}

static void test_10(void)
{
	{ int x = v_i[100]; x /= v_i[9]; CHECK(x == (int)-49LL); }
	{ int x = v_i[101]; x %= v_i[102]; CHECK(x == (int)-19LL); }
	{ int x = v_i[2]; x %= v_i[26]; CHECK(x == (int)0LL); }
	{ int x = v_i[33]; x <<= v_i[103]; CHECK(x == (int)768LL); }
	{ int x = v_i[1]; x <<= v_i[15]; CHECK(x == (int)0LL); }
	{ int x = v_i[57]; x >>= v_i[104]; CHECK(x == (int)-1LL); }
	{ int x = v_i[105]; x >>= v_i[72]; CHECK(x == (int)-15LL); }
	{ unsigned r = -v_u[33]; CHECK(r == (unsigned)2ULL); }
	{ unsigned r = ~v_u[33]; CHECK(r == (unsigned)1ULL); }
	{ int r = !v_u[33]; CHECK(r == 0); }
	{ unsigned r = -v_u[31]; CHECK(r == (unsigned)65404ULL); }
	{ unsigned r = ~v_u[31]; CHECK(r == (unsigned)65403ULL); }
	{ int r = !v_u[31]; CHECK(r == 0); }
	{ unsigned r = -v_u[25]; CHECK(r == (unsigned)65436ULL); }
	{ unsigned r = ~v_u[25]; CHECK(r == (unsigned)65435ULL); }
	{ int r = !v_u[25]; CHECK(r == 0); }
	{ unsigned x = v_u[5]; x += v_i[1]; CHECK(x == (unsigned)1ULL); }
	{ unsigned x = v_u[80]; x += v_i[106]; CHECK(x == (unsigned)28509ULL); }
	{ unsigned x = v_u[81]; x -= v_i[33]; CHECK(x == (unsigned)32620ULL); }
	{ unsigned x = v_u[82]; x -= v_i[17]; CHECK(x == (unsigned)32802ULL); }
	{ unsigned x = v_u[33]; x *= v_i[1]; CHECK(x == (unsigned)0ULL); }
	{ unsigned x = v_u[20]; x *= v_i[107]; CHECK(x == (unsigned)54061ULL); }
	{ unsigned x = v_u[83]; x /= v_i[17]; CHECK(x == (unsigned)0ULL); }
	{ unsigned x = v_u[17]; x /= v_i[16]; CHECK(x == (unsigned)0ULL); }
	{ unsigned x = v_u[10]; x %= v_i[26]; CHECK(x == (unsigned)7ULL); }
	{ unsigned x = v_u[84]; x %= v_i[17]; CHECK(x == (unsigned)270ULL); }
	{ unsigned x = v_u[85]; x <<= v_i[14]; CHECK(x == (unsigned)16256ULL); }
	{ unsigned x = v_u[25]; x <<= v_i[104]; CHECK(x == (unsigned)16384ULL); }
	{ unsigned x = v_u[17]; x >>= v_i[20]; CHECK(x == (unsigned)0ULL); }
	{ unsigned x = v_u[1]; x >>= v_i[108]; CHECK(x == (unsigned)4ULL); }
	{ int r = -v_s[27]; CHECK(r == (int)2710LL); }
	{ int r = ~v_s[27]; CHECK(r == (int)2709LL); }
	{ int r = !v_s[27]; CHECK(r == 0); }
	{ int r = -v_s[15]; CHECK(r == (int)-2LL); }
	{ int r = ~v_s[15]; CHECK(r == (int)-3LL); }
	{ int r = !v_s[15]; CHECK(r == 0); }
	{ int r = -v_s[23]; CHECK(r == (int)256LL); }
	{ int r = ~v_s[23]; CHECK(r == (int)255LL); }
	{ int r = !v_s[23]; CHECK(r == 0); }
	{ short x = v_s[6]; x += v_i[109]; CHECK(x == (short)-29566LL); }
}

static void test_11(void)
{
	{ short x = v_s[28]; x += v_i[110]; CHECK(x == (short)-11589LL); }
	{ short x = v_s[14]; x -= v_i[111]; CHECK(x == (short)6697LL); }
	{ short x = v_s[29]; x -= v_i[12]; CHECK(x == (short)351LL); }
	{ short x = v_s[30]; x *= v_i[14]; CHECK(x == (short)-2009LL); }
	{ short x = v_s[31]; x *= v_i[26]; CHECK(x == (short)23LL); }
	{ short x = v_s[21]; x /= v_i[20]; CHECK(x == (short)0LL); }
	{ short x = v_s[32]; x /= v_i[27]; CHECK(x == (short)0LL); }
	{ short x = v_s[16]; x %= v_i[112]; CHECK(x == (short)5LL); }
	{ short x = v_s[24]; x %= v_i[113]; CHECK(x == (short)62LL); }
	{ short x = v_s[25]; x <<= v_i[1]; CHECK(x == (short)32767LL); }
	{ short x = v_s[8]; x <<= v_i[20]; CHECK(x == (short)7168LL); }
	{ short x = v_s[8]; x >>= v_i[15]; CHECK(x == (short)3LL); }
	{ short x = v_s[5]; x >>= v_i[15]; CHECK(x == (short)1LL); }
	{ unsigned r = -v_us[45]; CHECK(r == (unsigned)64528ULL); }
	{ unsigned r = ~v_us[45]; CHECK(r == (unsigned)64527ULL); }
	{ int r = !v_us[45]; CHECK(r == 0); }
	{ unsigned r = -v_us[16]; CHECK(r == (unsigned)65529ULL); }
	{ unsigned r = ~v_us[16]; CHECK(r == (unsigned)65528ULL); }
	{ int r = !v_us[16]; CHECK(r == 0); }
	{ unsigned r = -v_us[16]; CHECK(r == (unsigned)65529ULL); }
	{ unsigned r = ~v_us[16]; CHECK(r == (unsigned)65528ULL); }
	{ int r = !v_us[16]; CHECK(r == 0); }
	{ unsigned short x = v_us[46]; x += v_i[26]; CHECK(x == (unsigned short)64357ULL); }
	{ unsigned short x = v_us[47]; x += v_i[11]; CHECK(x == (unsigned short)56925ULL); }
	{ unsigned short x = v_us[25]; x -= v_i[52]; CHECK(x == (unsigned short)5ULL); }
	{ unsigned short x = v_us[48]; x -= v_i[17]; CHECK(x == (unsigned short)32897ULL); }
	{ unsigned short x = v_us[15]; x *= v_i[27]; CHECK(x == (unsigned short)32768ULL); }
	{ unsigned short x = v_us[5]; x *= v_i[114]; CHECK(x == (unsigned short)31556ULL); }
	{ unsigned short x = v_us[2]; x /= v_i[11]; CHECK(x == (unsigned short)0ULL); }
	{ unsigned short x = v_us[49]; x /= v_i[115]; CHECK(x == (unsigned short)0ULL); }
	{ unsigned short x = v_us[15]; x %= v_i[52]; CHECK(x == (unsigned short)3ULL); }
	{ unsigned short x = v_us[50]; x %= v_i[27]; CHECK(x == (unsigned short)380ULL); }
	{ unsigned short x = v_us[16]; x <<= v_i[4]; CHECK(x == (unsigned short)28ULL); }
	{ unsigned short x = v_us[15]; x <<= v_i[36]; CHECK(x == (unsigned short)1536ULL); }
	{ unsigned short x = v_us[0]; x >>= v_i[33]; CHECK(x == (unsigned short)8191ULL); }
	{ unsigned short x = v_us[25]; x >>= v_i[104]; CHECK(x == (unsigned short)15ULL); }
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
	test_9();
	test_10();
	test_11();
	return test_result();
}
