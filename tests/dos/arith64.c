/* 64-bit arithmetic. Generated, with every expected value worked out under the DOS
   data model (char 8 bits, short and int 16, long 32, long long 64); the
   operands come from volatile arrays so that none of it folds. */
#include "dostest.h"

static volatile int v_i[] = {
	(int)17LL, (int)0LL, (int)3LL, (int)7LL, (int)100LL, (int)2LL,
	(int)-16LL, (int)-323LL, (int)-1LL, (int)32766LL, (int)-13LL, (int)-2LL,
	(int)-7LL, (int)9188LL, (int)5120LL, (int)-3162LL, (int)333LL, (int)-10LL,
	(int)-32767LL, (int)52LL, (int)18LL, (int)21LL, (int)46LL, (int)47LL,
	(int)43LL, (int)9LL, (int)54LL, (int)-208LL, (int)15133LL, (int)-100LL,
	(int)1LL, (int)-18LL, (int)-16216LL, (int)24826LL, (int)206LL, (int)256LL,
	(int)77LL, (int)-256LL, (int)15738LL, (int)-7134LL, (int)-18123LL, (int)19LL,
	(int)39LL, (int)26LL, (int)49LL, (int)15141LL, (int)13514LL, (int)(-32767LL - 1),
	(int)-11042LL, (int)-240LL, (int)-3LL, (int)13LL, (int)24LL,
};
static volatile unsigned long v_ul[] = {
	(unsigned long)923949832ULL, (unsigned long)37593ULL, (unsigned long)74565ULL, (unsigned long)29550ULL, (unsigned long)0ULL, (unsigned long)3ULL,
	(unsigned long)59719ULL, (unsigned long)65535ULL, (unsigned long)2383685705ULL, (unsigned long)10ULL, (unsigned long)1000ULL, (unsigned long)1ULL,
	(unsigned long)819569116ULL, (unsigned long)65536ULL, (unsigned long)407511581ULL, (unsigned long)2147483649ULL, (unsigned long)11401ULL, (unsigned long)52742ULL,
	(unsigned long)37ULL, (unsigned long)30ULL, (unsigned long)38ULL, (unsigned long)21ULL, (unsigned long)48ULL, (unsigned long)2147483648ULL,
	(unsigned long)31ULL, (unsigned long)16455ULL, (unsigned long)100ULL, (unsigned long)117332ULL, (unsigned long)23778ULL, (unsigned long)28563ULL,
	(unsigned long)125134ULL,
};
static volatile long long v_ll[] = {
	(long long)4886718345LL, (long long)-3167581781101031808LL, (long long)-3615654279334458391LL, (long long)-4091641380319439538LL, (long long)7LL, (long long)9223372036854775806LL,
	(long long)-1LL, (long long)4294967295LL, (long long)74565LL, (long long)(-9223372036854775807LL - 1), (long long)0LL, (long long)-2LL,
	(long long)956815842LL, (long long)29LL, (long long)-19LL, (long long)-3044742970LL, (long long)10LL, (long long)-74565LL,
	(long long)-6LL, (long long)-8464687784LL, (long long)-4LL, (long long)3LL, (long long)1LL, (long long)-7121761261066469621LL,
	(long long)-100LL, (long long)-5492706509LL, (long long)65536LL, (long long)16LL, (long long)-26LL, (long long)-4662838284LL,
	(long long)-65536LL, (long long)8536696955LL, (long long)-2234381797892894022LL, (long long)20LL, (long long)-1836421070970114666LL, (long long)100LL,
	(long long)2LL, (long long)49LL, (long long)2237858889LL, (long long)31LL, (long long)3893423843LL, (long long)21LL,
	(long long)65535LL, (long long)41LL, (long long)46LL, (long long)-2656229554553182332LL, (long long)11LL, (long long)1428140896976798486LL,
	(long long)14LL, (long long)-8513879984LL, (long long)2094423983122359968LL, (long long)-4294967296LL, (long long)-1892829371LL, (long long)-3LL,
	(long long)-9223372036854775807LL, (long long)-1122593440LL, (long long)-7LL, (long long)-5353975504LL, (long long)-22LL, (long long)-4469193961224480413LL,
	(long long)-7667765692LL, (long long)4294967296LL, (long long)-5LL, (long long)-1859347573LL, (long long)-24LL, (long long)-454798855LL,
	(long long)-3738580477LL, (long long)-6969553732201844856LL, (long long)4LL, (long long)2474286264LL, (long long)6164017578LL, (long long)-2533095164848934420LL,
	(long long)-2057731261LL, (long long)5204285560969285187LL, (long long)-4189877017040329198LL, (long long)-3991450119056384235LL, (long long)3725105731LL, (long long)-1455704926116661814LL,
	(long long)22LL, (long long)9132698134473165461LL, (long long)3800978020355627426LL, (long long)27LL, (long long)174644085LL, (long long)-2970719348LL,
	(long long)1614877570LL, (long long)-1931117134LL, (long long)-10LL, (long long)681286052LL, (long long)12LL,
};
static volatile unsigned long long v_ull[] = {
	(unsigned long long)202300493ULL, (unsigned long long)1ULL, (unsigned long long)1149690228081168114ULL, (unsigned long long)7ULL, (unsigned long long)2193281195565630326ULL, (unsigned long long)11ULL,
	(unsigned long long)1938736827ULL, (unsigned long long)7808345856ULL, (unsigned long long)18446744073709551614ULL, (unsigned long long)4088001006ULL, (unsigned long long)0ULL, (unsigned long long)5060112452ULL,
	(unsigned long long)13ULL, (unsigned long long)74565ULL, (unsigned long long)18446744073709551615ULL, (unsigned long long)2967768122ULL, (unsigned long long)7971691710705687831ULL, (unsigned long long)2794691510ULL,
	(unsigned long long)9223372036854775808ULL, (unsigned long long)9223372036854775809ULL, (unsigned long long)2414149120ULL, (unsigned long long)3618788801906378943ULL, (unsigned long long)3008697075ULL, (unsigned long long)1107605149719136172ULL,
	(unsigned long long)2388126884ULL, (unsigned long long)4052123088ULL, (unsigned long long)2ULL, (unsigned long long)3ULL, (unsigned long long)8201175985038622867ULL, (unsigned long long)841167751ULL,
	(unsigned long long)1530470200993048672ULL, (unsigned long long)4886718345ULL, (unsigned long long)15044113197415035990ULL, (unsigned long long)2574998480ULL, (unsigned long long)4952077909764260477ULL, (unsigned long long)4ULL,
	(unsigned long long)1298528258ULL, (unsigned long long)3402739838131840160ULL, (unsigned long long)38ULL, (unsigned long long)4294967295ULL, (unsigned long long)18ULL, (unsigned long long)57ULL,
	(unsigned long long)5081262275ULL, (unsigned long long)20ULL, (unsigned long long)39ULL, (unsigned long long)51ULL, (unsigned long long)2635826506ULL, (unsigned long long)44ULL,
	(unsigned long long)27ULL, (unsigned long long)292339596ULL, (unsigned long long)13314632648863939239ULL, (unsigned long long)2695561215ULL, (unsigned long long)1236624032556963995ULL, (unsigned long long)5ULL,
	(unsigned long long)1910685882ULL, (unsigned long long)17114776398022609768ULL, (unsigned long long)49856942ULL, (unsigned long long)443610057ULL, (unsigned long long)100ULL, (unsigned long long)2514842843285191611ULL,
	(unsigned long long)2223104880ULL, (unsigned long long)657173668153458598ULL, (unsigned long long)31ULL, (unsigned long long)1493972184430888442ULL, (unsigned long long)10098107508463432395ULL, (unsigned long long)4726273482ULL,
	(unsigned long long)30ULL, (unsigned long long)65536ULL, (unsigned long long)2766572297366431727ULL, (unsigned long long)65535ULL, (unsigned long long)13239929676693991978ULL, (unsigned long long)22ULL,
	(unsigned long long)1676523363366429337ULL, (unsigned long long)148497430ULL, (unsigned long long)1828241509ULL, (unsigned long long)2964689190390993632ULL, (unsigned long long)4518262021ULL, (unsigned long long)2790670966313375045ULL,
	(unsigned long long)511279720ULL, (unsigned long long)7944230079ULL, (unsigned long long)14ULL, (unsigned long long)2409343057638401494ULL, (unsigned long long)3292846462ULL, (unsigned long long)6939687077ULL,
	(unsigned long long)1074585349840226925ULL, (unsigned long long)2417380948042020469ULL, (unsigned long long)11244583517170057043ULL, (unsigned long long)15485811332995251627ULL, (unsigned long long)1173894915105746470ULL,
};

static void test_0(void)
{
	{ long long r = v_ll[0] + v_ll[1]; CHECK(r == (long long)-3167581776214313463LL); }
	{ long long r = v_ll[2] + v_ll[3]; CHECK(r == (long long)-7707295659653897929LL); }
	{ long long r = v_ll[4] + (long long)(-9223372036854775807LL - 1); CHECK(r == (long long)-9223372036854775801LL); }
	{ long long r = v_ll[5] - v_ll[6]; CHECK(r == (long long)9223372036854775807LL); }
	{ long long r = v_ll[7] - v_ll[8]; CHECK(r == (long long)4294892730LL); }
	{ long long r = v_ll[9] - (long long)-3829557971LL; CHECK(r == (long long)-9223372033025217837LL); }
	{ long long r = v_ll[4] * v_ll[10]; CHECK(r == (long long)0LL); }
	{ long long r = v_ll[11] * v_ll[6]; CHECK(r == (long long)2LL); }
	{ long long r = v_ll[11] * (long long)5LL; CHECK(r == (long long)-10LL); }
	{ long long r = (long long)-74565LL * v_ll[12]; CHECK(r == (long long)-71344973258730LL); }
	{ long long r = v_ll[13] * v_ll[14]; CHECK(r == (long long)-551LL); }
	{ long long r = v_ll[15] / v_ll[16]; CHECK(r == (long long)-304474297LL); }
	{ long long r = v_ll[17] / v_ll[18]; CHECK(r == (long long)12427LL); }
	{ long long r = v_ll[19] / (long long)32767LL; CHECK(r == (long long)-258329LL); }
	{ long long r = (long long)26LL / v_ll[20]; CHECK(r == (long long)-6LL); }
	{ long long r = v_ll[21] / v_ll[22]; CHECK(r == (long long)3LL); }
	{ long long r = v_ll[23] % v_ll[24]; CHECK(r == (long long)-21LL); }
	{ long long r = v_ll[25] % v_ll[26]; CHECK(r == (long long)-3277LL); }
	{ long long r = v_ll[18] % (long long)3LL; CHECK(r == (long long)0LL); }
	{ long long r = (long long)4294967296LL % v_ll[27]; CHECK(r == (long long)0LL); }
	{ long long r = v_ll[28] % v_ll[22]; CHECK(r == (long long)0LL); }
	{ long long r = v_ll[29] & v_ll[9]; CHECK(r == (long long)(-9223372036854775807LL - 1)); }
	{ long long r = v_ll[10] & v_ll[30]; CHECK(r == (long long)0LL); }
	{ long long r = v_ll[22] & (long long)1823354456LL; CHECK(r == (long long)0LL); }
	{ long long r = v_ll[31] | v_ll[8]; CHECK(r == (long long)8536697727LL); }
	{ long long r = v_ll[6] | v_ll[32]; CHECK(r == (long long)-1LL); }
	{ long long r = v_ll[9] | (long long)9223372036854775806LL; CHECK(r == (long long)-2LL); }
	{ long long r = v_ll[0] ^ v_ll[33]; CHECK(r == (long long)4886718365LL); }
	{ long long r = v_ll[34] ^ v_ll[4]; CHECK(r == (long long)-1836421070970114671LL); }
	{ long long r = v_ll[35] ^ (long long)123444192LL; CHECK(r == (long long)123444100LL); }
	{ long long r = v_ll[36] << v_ll[37]; CHECK(r == (long long)1125899906842624LL); }
	{ long long r = v_ll[38] << v_ll[27]; CHECK(r == (long long)146660320149504LL); }
	{ long long r = v_ll[21] << (long long)30LL; CHECK(r == (long long)3221225472LL); }
	{ long long r = (long long)31LL << v_ll[13]; CHECK(r == (long long)16642998272LL); }
	{ long long r = v_ll[10] << v_ll[39]; CHECK(r == (long long)0LL); }
	{ long long r = v_ll[40] >> v_ll[41]; CHECK(r == (long long)1856LL); }
	{ long long r = v_ll[11] >> v_ll[4]; CHECK(r == (long long)-1LL); }
	{ long long r = v_ll[42] >> (long long)35LL; CHECK(r == (long long)0LL); }
	{ long long r = (long long)-15LL >> v_ll[43]; CHECK(r == (long long)-1LL); }
	{ long long r = v_ll[17] >> v_ll[44]; CHECK(r == (long long)-1LL); }
}

static void test_1(void)
{
	{ int r = v_ll[45] < v_ll[46]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ll[47] < v_ll[6]) r = 1; CHECK(r == 0); }
	{ int r = v_ll[26] < (long long)9223372036854775807LL; CHECK(r == (int)1LL); }
	{ int r = v_ll[9] <= v_ll[35]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ll[5] <= v_ll[24]) r = 1; CHECK(r == 0); }
	{ int r = v_ll[48] <= (long long)-9223372036854775807LL; CHECK(r == (int)0LL); }
	{ int r = v_ll[49] > v_ll[50]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_ll[51] > v_ll[52]) r = 1; CHECK(r == 0); }
	{ int r = v_ll[53] > (long long)4294967296LL; CHECK(r == (int)0LL); }
	{ int r = v_ll[21] >= v_ll[54]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ll[48] >= v_ll[55]) r = 1; CHECK(r == 1); }
	{ int r = v_ll[42] >= (long long)-7LL; CHECK(r == (int)1LL); }
	{ int r = v_ll[0] == v_ll[11]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_ll[42] == v_ll[56]) r = 1; CHECK(r == 0); }
	{ int r = v_ll[57] == (long long)4886718345LL; CHECK(r == (int)0LL); }
	{ int r = v_ll[10] != v_ll[8]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ll[58] != v_ll[4]) r = 1; CHECK(r == 1); }
	{ int r = v_ll[59] != (long long)1200136800143478006LL; CHECK(r == (int)1LL); }
	{ unsigned long long r = v_ull[0] + v_ull[1]; CHECK(r == (unsigned long long)202300494ULL); }
	{ unsigned long long r = v_ull[2] + v_ull[3]; CHECK(r == (unsigned long long)1149690228081168121ULL); }
	{ unsigned long long r = v_ull[4] + (unsigned long long)2297503099ULL; CHECK(r == (unsigned long long)2193281197863133425ULL); }
	{ unsigned long long r = v_ull[5] - v_ull[6]; CHECK(r == (unsigned long long)18446744071770814800ULL); }
	{ unsigned long long r = v_ull[7] - v_ull[8]; CHECK(r == (unsigned long long)7808345858ULL); }
	{ unsigned long long r = v_ull[9] - (unsigned long long)265502521ULL; CHECK(r == (unsigned long long)3822498485ULL); }
	{ unsigned long long r = v_ull[10] * v_ull[11]; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = v_ull[12] * v_ull[13]; CHECK(r == (unsigned long long)969345ULL); }
	{ unsigned long long r = v_ull[14] * (unsigned long long)18446744073709551614ULL; CHECK(r == (unsigned long long)2ULL); }
	{ unsigned long long r = (unsigned long long)2412451863ULL * v_ull[15]; CHECK(r == (unsigned long long)7159597734870911286ULL); }
	{ unsigned long long r = v_ull[16] * v_ull[17]; CHECK(r == (unsigned long long)14512768357412182874ULL); }
	{ unsigned long long r = v_ull[18] / v_ull[19]; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = v_ull[20] / v_ull[19]; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = v_ull[21] / (unsigned long long)4294967296ULL; CHECK(r == (unsigned long long)842564925ULL); }
	{ unsigned long long r = (unsigned long long)7ULL / v_ull[22]; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = v_ull[1] / v_ull[23]; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = v_ull[14] % v_ull[24]; CHECK(r == (unsigned long long)112639399ULL); }
	{ unsigned long long r = v_ull[25] % v_ull[14]; CHECK(r == (unsigned long long)4052123088ULL); }
	{ unsigned long long r = v_ull[26] % (unsigned long long)16ULL; CHECK(r == (unsigned long long)2ULL); }
	{ unsigned long long r = (unsigned long long)18446744073709551614ULL % v_ull[13]; CHECK(r == (unsigned long long)19544ULL); }
	{ unsigned long long r = v_ull[27] % v_ull[13]; CHECK(r == (unsigned long long)3ULL); }
	{ unsigned long long r = v_ull[28] & v_ull[19]; CHECK(r == (unsigned long long)1ULL); }
}

static void test_2(void)
{
	{ unsigned long long r = v_ull[29] & v_ull[30]; CHECK(r == (unsigned long long)805445632ULL); }
	{ unsigned long long r = v_ull[31] & (unsigned long long)0ULL; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = v_ull[8] | v_ull[13]; CHECK(r == (unsigned long long)18446744073709551615ULL); }
	{ unsigned long long r = v_ull[3] | v_ull[32]; CHECK(r == (unsigned long long)15044113197415035991ULL); }
	{ unsigned long long r = v_ull[33] | (unsigned long long)18446744073709551614ULL; CHECK(r == (unsigned long long)18446744073709551614ULL); }
	{ unsigned long long r = v_ull[34] ^ v_ull[3]; CHECK(r == (unsigned long long)4952077909764260474ULL); }
	{ unsigned long long r = v_ull[31] ^ v_ull[35]; CHECK(r == (unsigned long long)4886718349ULL); }
	{ unsigned long long r = v_ull[36] ^ (unsigned long long)4750563385ULL; CHECK(r == (unsigned long long)5742141499ULL); }
	{ unsigned long long r = v_ull[37] << v_ull[38]; CHECK(r == (unsigned long long)13459332941838548992ULL); }
	{ unsigned long long r = v_ull[39] << v_ull[40]; CHECK(r == (unsigned long long)1125899906580480ULL); }
	{ unsigned long long r = v_ull[14] << (unsigned long long)42ULL; CHECK(r == (unsigned long long)18446739675663040512ULL); }
	{ unsigned long long r = (unsigned long long)1401202710714367139ULL << v_ull[41]; CHECK(r == (unsigned long long)5044031582654955520ULL); }
	{ unsigned long long r = v_ull[42] << v_ull[43]; CHECK(r == (unsigned long long)5328089671270400ULL); }
	{ unsigned long long r = v_ull[1] >> v_ull[44]; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = v_ull[1] >> v_ull[45]; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = v_ull[46] >> (unsigned long long)49ULL; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = (unsigned long long)0ULL >> v_ull[47]; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = v_ull[27] >> v_ull[48]; CHECK(r == (unsigned long long)0ULL); }
	{ int r = v_ull[27] < v_ull[27]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_ull[49] < v_ull[14]) r = 1; CHECK(r == 1); }
	{ int r = v_ull[1] < (unsigned long long)1359577890ULL; CHECK(r == (int)1LL); }
	{ int r = v_ull[14] <= v_ull[18]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_ull[26] <= v_ull[50]) r = 1; CHECK(r == 1); }
	{ int r = v_ull[51] <= (unsigned long long)4294967295ULL; CHECK(r == (int)1LL); }
	{ int r = v_ull[27] > v_ull[52]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_ull[53] > v_ull[54]) r = 1; CHECK(r == 0); }
	{ int r = v_ull[40] > (unsigned long long)1846310409ULL; CHECK(r == (int)0LL); }
	{ int r = v_ull[55] >= v_ull[56]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ull[57] >= v_ull[13]) r = 1; CHECK(r == 1); }
	{ int r = v_ull[3] >= (unsigned long long)4025887106082267328ULL; CHECK(r == (int)0LL); }
	{ int r = v_ull[58] == v_ull[18]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_ull[59] == v_ull[18]) r = 1; CHECK(r == 0); }
	{ int r = v_ull[3] == (unsigned long long)31ULL; CHECK(r == (int)0LL); }
	{ int r = v_ull[14] != v_ull[27]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ull[60] != v_ull[8]) r = 1; CHECK(r == 1); }
	{ int r = v_ull[8] != (unsigned long long)18446744073709551615ULL; CHECK(r == (int)1LL); }
	{ long long r = v_ll[60] + v_ul[0]; CHECK(r == (long long)-6743815860LL); }
	{ long long r = v_ll[61] + v_ul[1]; CHECK(r == (long long)4295004889LL); }
	{ long long r = v_ll[9] + (unsigned long)20ULL; CHECK(r == (long long)-9223372036854775788LL); }
	{ long long r = v_ll[51] - v_ul[2]; CHECK(r == (long long)-4295041861LL); }
}

static void test_3(void)
{
	{ long long r = v_ll[62] - v_ul[3]; CHECK(r == (long long)-29555LL); }
	{ long long r = v_ll[36] - (unsigned long)2147483648ULL; CHECK(r == (long long)-2147483646LL); }
	{ long long r = v_ll[56] * v_ul[4]; CHECK(r == (long long)0LL); }
	{ long long r = v_ll[42] * v_ul[2]; CHECK(r == (long long)4886617275LL); }
	{ long long r = v_ll[63] * (unsigned long)74565ULL; CHECK(r == (long long)-138642251780745LL); }
	{ long long r = (long long)2398882693878945225LL * v_ul[5]; CHECK(r == (long long)7196648081636835675LL); }
	{ long long r = v_ll[64] * v_ul[6]; CHECK(r == (long long)-1433256LL); }
	{ long long r = v_ll[35] / v_ul[7]; CHECK(r == (long long)0LL); }
	{ long long r = v_ll[61] / v_ul[8]; CHECK(r == (long long)1LL); }
	{ long long r = v_ll[65] / (unsigned long)555444697ULL; CHECK(r == (long long)0LL); }
	{ long long r = (long long)30LL / v_ul[9]; CHECK(r == (long long)3LL); }
	{ long long r = v_ll[10] / v_ul[10]; CHECK(r == (long long)0LL); }
	{ long long r = v_ll[54] % v_ul[11]; CHECK(r == (long long)0LL); }
	{ long long r = v_ll[7] % v_ul[12]; CHECK(r == (long long)197121715LL); }
	{ long long r = v_ll[66] % (unsigned long)2ULL; CHECK(r == (long long)-1LL); }
	{ long long r = (long long)-2LL % v_ul[9]; CHECK(r == (long long)-2LL); }
	{ long long r = v_ll[67] % v_ul[13]; CHECK(r == (long long)-36984LL); }
	{ long long r = v_ll[68] & v_ul[13]; CHECK(r == (long long)0LL); }
	{ long long r = v_ll[69] & v_ul[14]; CHECK(r == (long long)273285144LL); }
	{ long long r = v_ll[10] & (unsigned long)4294967295ULL; CHECK(r == (long long)0LL); }
	{ long long r = v_ll[10] | v_ul[15]; CHECK(r == (long long)2147483649LL); }
	{ long long r = v_ll[70] | v_ul[16]; CHECK(r == (long long)6164020651LL); }
	{ long long r = v_ll[71] | (unsigned long)4ULL; CHECK(r == (long long)-2533095164848934420LL); }
	{ long long r = v_ll[5] ^ v_ul[17]; CHECK(r == (long long)9223372036854723064LL); }
	{ long long r = v_ll[21] ^ v_ul[4]; CHECK(r == (long long)3LL); }
	{ long long r = v_ll[72] ^ (unsigned long)7ULL; CHECK(r == (long long)-2057731260LL); }
	{ long long r = v_ll[26] << v_ul[18]; CHECK(r == (long long)9007199254740992LL); }
	{ long long r = v_ll[35] << v_ul[19]; CHECK(r == (long long)107374182400LL); }
	{ long long r = v_ll[4] << (unsigned long)24ULL; CHECK(r == (long long)117440512LL); }
	{ long long r = (long long)74565LL << v_ul[5]; CHECK(r == (long long)596520LL); }
	{ long long r = v_ll[8] << v_ul[20]; CHECK(r == (long long)20496271131279360LL); }
	{ long long r = v_ll[73] >> v_ul[21]; CHECK(r == (long long)2481596737370LL); }
	{ long long r = v_ll[10] >> v_ul[22]; CHECK(r == (long long)0LL); }
	{ long long r = v_ll[74] >> (unsigned long)11ULL; CHECK(r == (long long)-2045838387226724LL); }
	{ long long r = (long long)100LL >> v_ul[5]; CHECK(r == (long long)12LL); }
	{ long long r = v_ll[75] >> v_ul[5]; CHECK(r == (long long)-498931264882048030LL); }
	{ int r = v_ll[35] < v_ul[13]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ll[76] < v_ul[23]) r = 1; CHECK(r == 0); }
	{ int r = v_ll[11] < (unsigned long)7ULL; CHECK(r == (int)1LL); }
	{ int r = v_ll[77] <= v_ul[4]; CHECK(r == (int)1LL); }
}

static void test_4(void)
{
	{ int r = 0; if (v_ll[78] <= v_ul[24]) r = 1; CHECK(r == 1); }
	{ int r = v_ll[79] <= (unsigned long)0ULL; CHECK(r == (int)0LL); }
	{ int r = v_ll[4] > v_ul[25]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_ll[10] > v_ul[26]) r = 1; CHECK(r == 0); }
	{ int r = v_ll[22] > (unsigned long)20ULL; CHECK(r == (int)0LL); }
	{ int r = v_ll[9] >= v_ul[27]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_ll[36] >= v_ul[23]) r = 1; CHECK(r == 0); }
	{ int r = v_ll[8] >= (unsigned long)4ULL; CHECK(r == (int)1LL); }
	{ int r = v_ll[80] == v_ul[28]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_ll[81] == v_ul[29]) r = 1; CHECK(r == 0); }
	{ int r = v_ll[22] == (unsigned long)4209102ULL; CHECK(r == (int)0LL); }
	{ int r = v_ll[61] != v_ul[23]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ll[82] != v_ul[30]) r = 1; CHECK(r == 1); }
	{ int r = v_ll[83] != (unsigned long)0ULL; CHECK(r == (int)1LL); }
	{ unsigned long long r = v_ull[1] + v_i[0]; CHECK(r == (unsigned long long)18ULL); }
	{ unsigned long long r = v_ull[26] + v_i[1]; CHECK(r == (unsigned long long)2ULL); }
	{ unsigned long long r = v_ull[27] + (int)100LL; CHECK(r == (unsigned long long)103ULL); }
	{ unsigned long long r = v_ull[10] - v_i[2]; CHECK(r == (unsigned long long)18446744073709551613ULL); }
	{ unsigned long long r = v_ull[13] - v_i[3]; CHECK(r == (unsigned long long)74558ULL); }
	{ unsigned long long r = v_ull[61] - (int)-14LL; CHECK(r == (unsigned long long)657173668153458612ULL); }
	{ unsigned long long r = v_ull[3] * v_i[1]; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = v_ull[62] * v_i[4]; CHECK(r == (unsigned long long)3100ULL); }
	{ unsigned long long r = v_ull[3] * (int)32767LL; CHECK(r == (unsigned long long)229369ULL); }
	{ unsigned long long r = (unsigned long long)807176156ULL * v_i[5]; CHECK(r == (unsigned long long)1614352312ULL); }
	{ unsigned long long r = v_ull[63] * v_i[6]; CHECK(r == (unsigned long long)12989933196524888160ULL); }
	{ unsigned long long r = v_ull[13] / v_i[7]; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = v_ull[8] / v_i[8]; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = v_ull[64] / (int)-2280LL; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = (unsigned long long)18446744073709551615ULL / v_i[9]; CHECK(r == (unsigned long long)562984315256960ULL); }
	{ unsigned long long r = v_ull[8] / v_i[10]; CHECK(r == (unsigned long long)1ULL); }
	{ unsigned long long r = v_ull[65] % v_i[11]; CHECK(r == (unsigned long long)4726273482ULL); }
	{ unsigned long long r = v_ull[26] % v_i[12]; CHECK(r == (unsigned long long)2ULL); }
	{ unsigned long long r = v_ull[66] % (int)32767LL; CHECK(r == (unsigned long long)30ULL); }
	{ unsigned long long r = (unsigned long long)65535ULL % v_i[13]; CHECK(r == (unsigned long long)1219ULL); }
	{ unsigned long long r = v_ull[31] % v_i[5]; CHECK(r == (unsigned long long)1ULL); }
	{ unsigned long long r = v_ull[67] & v_i[14]; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = v_ull[68] & v_i[15]; CHECK(r == (unsigned long long)2766572297366430630ULL); }
	{ unsigned long long r = v_ull[14] & (int)1LL; CHECK(r == (unsigned long long)1ULL); }
	{ unsigned long long r = v_ull[18] | v_i[16]; CHECK(r == (unsigned long long)9223372036854776141ULL); }
	{ unsigned long long r = v_ull[69] | v_i[17]; CHECK(r == (unsigned long long)18446744073709551615ULL); }
}

static void test_5(void)
{
	{ unsigned long long r = v_ull[18] | (int)2LL; CHECK(r == (unsigned long long)9223372036854775810ULL); }
	{ unsigned long long r = v_ull[1] ^ v_i[18]; CHECK(r == (unsigned long long)18446744073709518848ULL); }
	{ unsigned long long r = v_ull[39] ^ v_i[8]; CHECK(r == (unsigned long long)18446744069414584320ULL); }
	{ unsigned long long r = v_ull[70] ^ (int)-362LL; CHECK(r == (unsigned long long)5206814397015559356ULL); }
	{ unsigned long long r = v_ull[18] << v_i[19]; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = v_ull[71] << v_i[20]; CHECK(r == (unsigned long long)5767168ULL); }
	{ unsigned long long r = v_ull[72] << (int)6LL; CHECK(r == (unsigned long long)15063774886903719488ULL); }
	{ unsigned long long r = (unsigned long long)4445732094891983469ULL << v_i[21]; CHECK(r == (unsigned long long)4117788557628669952ULL); }
	{ unsigned long long r = v_ull[13] << v_i[22]; CHECK(r == (unsigned long long)5247045409607516160ULL); }
	{ unsigned long long r = v_ull[73] >> v_i[23]; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = v_ull[74] >> v_i[24]; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = v_ull[75] >> (int)5LL; CHECK(r == (unsigned long long)92646537199718551ULL); }
	{ unsigned long long r = (unsigned long long)3ULL >> v_i[25]; CHECK(r == (unsigned long long)0ULL); }
	{ unsigned long long r = v_ull[76] >> v_i[26]; CHECK(r == (unsigned long long)0ULL); }
	{ int r = v_ull[77] < v_i[27]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ull[58] < v_i[28]) r = 1; CHECK(r == 1); }
	{ int r = v_ull[69] < (int)-300LL; CHECK(r == (int)1LL); }
	{ int r = v_ull[13] <= v_i[29]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ull[78] <= v_i[12]) r = 1; CHECK(r == 1); }
	{ int r = v_ull[1] <= (int)32767LL; CHECK(r == (int)1LL); }
	{ int r = v_ull[27] > v_i[30]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ull[79] > v_i[31]) r = 1; CHECK(r == 0); }
	{ int r = v_ull[8] > (int)-7LL; CHECK(r == (int)1LL); }
	{ int r = v_ull[39] >= v_i[32]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_ull[69] >= v_i[11]) r = 1; CHECK(r == 0); }
	{ int r = v_ull[58] >= (int)0LL; CHECK(r == (int)1LL); }
	{ int r = v_ull[8] == v_i[11]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ull[80] == v_i[4]) r = 1; CHECK(r == 0); }
	{ int r = v_ull[3] == (int)7LL; CHECK(r == (int)1LL); }
	{ int r = v_ull[35] != v_i[33]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ull[81] != v_i[34]) r = 1; CHECK(r == 1); }
	{ int r = v_ull[82] != (int)30613LL; CHECK(r == (int)1LL); }
	{ long long r = -v_ll[42]; CHECK(r == (long long)-65535LL); }
	{ long long r = ~v_ll[42]; CHECK(r == (long long)-65536LL); }
	{ int r = !v_ll[42]; CHECK(r == 0); }
	{ long long r = -v_ll[53]; CHECK(r == (long long)3LL); }
	{ long long r = ~v_ll[53]; CHECK(r == (long long)2LL); }
	{ int r = !v_ll[53]; CHECK(r == 0); }
	{ long long r = -v_ll[18]; CHECK(r == (long long)6LL); }
	{ long long r = ~v_ll[18]; CHECK(r == (long long)5LL); }
}

static void test_6(void)
{
	{ int r = !v_ll[18]; CHECK(r == 0); }
	{ long long x = v_ll[54]; x += v_i[20]; CHECK(x == (long long)-9223372036854775789LL); }
	{ long long x = v_ll[22]; x += v_i[30]; CHECK(x == (long long)2LL); }
	{ long long x = v_ll[8]; x -= v_i[1]; CHECK(x == (long long)74565LL); }
	{ long long x = v_ll[17]; x -= v_i[20]; CHECK(x == (long long)-74583LL); }
	{ long long x = v_ll[84]; x *= v_i[35]; CHECK(x == (long long)413408657920LL); }
	{ long long x = v_ll[26]; x *= v_i[36]; CHECK(x == (long long)5046272LL); }
	{ long long x = v_ll[20]; x /= v_i[37]; CHECK(x == (long long)0LL); }
	{ long long x = v_ll[85]; x /= v_i[38]; CHECK(x == (long long)-122704LL); }
	{ long long x = v_ll[61]; x %= v_i[39]; CHECK(x == (long long)6802LL); }
	{ long long x = v_ll[86]; x %= v_i[40]; CHECK(x == (long long)-10LL); }
	{ long long x = v_ll[35]; x <<= v_i[41]; CHECK(x == (long long)52428800LL); }
	{ long long x = v_ll[36]; x <<= v_i[42]; CHECK(x == (long long)1099511627776LL); }
	{ long long x = v_ll[87]; x >>= v_i[43]; CHECK(x == (long long)10LL); }
	{ long long x = v_ll[88]; x >>= v_i[44]; CHECK(x == (long long)0LL); }
	{ unsigned long long r = -v_ull[58]; CHECK(r == (unsigned long long)18446744073709551516ULL); }
	{ unsigned long long r = ~v_ull[58]; CHECK(r == (unsigned long long)18446744073709551515ULL); }
	{ int r = !v_ull[58]; CHECK(r == 0); }
	{ unsigned long long r = -v_ull[83]; CHECK(r == (unsigned long long)18446744066769864539ULL); }
	{ unsigned long long r = ~v_ull[83]; CHECK(r == (unsigned long long)18446744066769864538ULL); }
	{ int r = !v_ull[83]; CHECK(r == 0); }
	{ unsigned long long r = -v_ull[84]; CHECK(r == (unsigned long long)17372158723869324691ULL); }
	{ unsigned long long r = ~v_ull[84]; CHECK(r == (unsigned long long)17372158723869324690ULL); }
	{ int r = !v_ull[84]; CHECK(r == 0); }
	{ unsigned long long x = v_ull[19]; x += v_i[45]; CHECK(x == (unsigned long long)9223372036854790950ULL); }
	{ unsigned long long x = v_ull[1]; x += v_i[18]; CHECK(x == (unsigned long long)18446744073709518850ULL); }
	{ unsigned long long x = v_ull[8]; x -= v_i[46]; CHECK(x == (unsigned long long)18446744073709538100ULL); }
	{ unsigned long long x = v_ull[31]; x -= v_i[47]; CHECK(x == (unsigned long long)4886751113ULL); }
	{ unsigned long long x = v_ull[85]; x *= v_i[1]; CHECK(x == (unsigned long long)0ULL); }
	{ unsigned long long x = v_ull[86]; x *= v_i[48]; CHECK(x == (unsigned long long)2343163547222058490ULL); }
	{ unsigned long long x = v_ull[58]; x /= v_i[49]; CHECK(x == (unsigned long long)0ULL); }
	{ unsigned long long x = v_ull[43]; x /= v_i[11]; CHECK(x == (unsigned long long)0ULL); }
	{ unsigned long long x = v_ull[87]; x %= v_i[50]; CHECK(x == (unsigned long long)15485811332995251627ULL); }
	{ unsigned long long x = v_ull[1]; x %= v_i[9]; CHECK(x == (unsigned long long)1ULL); }
	{ unsigned long long x = v_ull[18]; x <<= v_i[51]; CHECK(x == (unsigned long long)0ULL); }
	{ unsigned long long x = v_ull[26]; x <<= v_i[52]; CHECK(x == (unsigned long long)33554432ULL); }
	{ unsigned long long x = v_ull[69]; x >>= v_i[1]; CHECK(x == (unsigned long long)65535ULL); }
	{ unsigned long long x = v_ull[88]; x >>= v_i[41]; CHECK(x == (unsigned long long)2239026861392ULL); }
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
	return test_result();
}
