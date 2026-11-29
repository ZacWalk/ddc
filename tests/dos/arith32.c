/* 32-bit arithmetic. Generated, with every expected value worked out under the DOS
   data model (char 8 bits, short and int 16, long 32, long long 64); the
   operands come from volatile arrays so that none of it folds. */
#include "dostest.h"

static volatile int v_i[] = {
	(int)(-32767LL - 1), (int)2LL, (int)250LL, (int)-5LL, (int)-10114LL, (int)8692LL,
	(int)32766LL, (int)-2LL, (int)42LL, (int)-15LL, (int)0LL, (int)-1LL,
	(int)20LL, (int)5LL, (int)16LL, (int)-100LL, (int)-15207LL, (int)-92LL,
	(int)-4LL, (int)32767LL, (int)-27497LL, (int)35LL, (int)133LL, (int)-95LL,
	(int)24LL, (int)13LL, (int)29LL, (int)28LL, (int)27LL, (int)25LL,
	(int)12LL, (int)10LL, (int)409LL, (int)-7LL, (int)7LL, (int)1LL,
	(int)-398LL, (int)11LL, (int)100LL, (int)39LL, (int)-1189LL, (int)-32767LL,
	(int)3LL, (int)14119LL, (int)148LL, (int)-113LL, (int)508LL, (int)13212LL,
	(int)203LL, (int)-311LL, (int)-55LL, (int)255LL, (int)256LL, (int)-8403LL,
	(int)6LL, (int)-256LL, (int)-1054LL, (int)-31369LL, (int)-21LL, (int)248LL,
	(int)-344LL, (int)187LL, (int)179LL, (int)176LL, (int)150LL, (int)11892LL,
	(int)1031LL,
};
static volatile unsigned v_u[] = {
	(unsigned)65534ULL, (unsigned)256ULL, (unsigned)90ULL, (unsigned)104ULL, (unsigned)255ULL, (unsigned)3ULL,
	(unsigned)22525ULL, (unsigned)32769ULL, (unsigned)127ULL, (unsigned)32768ULL, (unsigned)7ULL, (unsigned)41ULL,
	(unsigned)5127ULL, (unsigned)6ULL, (unsigned)9605ULL, (unsigned)65535ULL, (unsigned)2ULL, (unsigned)209ULL,
	(unsigned)11498ULL, (unsigned)84ULL, (unsigned)43194ULL, (unsigned)19ULL, (unsigned)13ULL, (unsigned)12ULL,
	(unsigned)22ULL, (unsigned)0ULL, (unsigned)15ULL, (unsigned)28ULL, (unsigned)26ULL, (unsigned)29ULL,
	(unsigned)25ULL, (unsigned)51ULL, (unsigned)1ULL, (unsigned)6080ULL, (unsigned)43ULL, (unsigned)175ULL,
	(unsigned)27ULL, (unsigned)131ULL, (unsigned)100ULL, (unsigned)40760ULL, (unsigned)4ULL,
};
static volatile long v_l[] = {
	(long)-2LL, (long)-1LL, (long)-2147483647LL, (long)74565LL, (long)-26LL, (long)-10682LL,
	(long)-7LL, (long)100LL, (long)37258LL, (long)7LL, (long)27967LL, (long)-6LL,
	(long)-74565LL, (long)-21LL, (long)-62376LL, (long)613192357LL, (long)12795LL, (long)19LL,
	(long)255LL, (long)-3589LL, (long)2147483647LL, (long)3LL, (long)4LL, (long)-24730LL,
	(long)-19LL, (long)256LL, (long)49311LL, (long)-31LL, (long)-374448208LL, (long)-751LL,
	(long)-3LL, (long)-74394LL, (long)-951660144LL, (long)5779LL, (long)65535LL, (long)1LL,
	(long)-100LL, (long)30956LL, (long)-121937LL, (long)636369840LL, (long)-65536LL, (long)6LL,
	(long)17LL, (long)12LL, (long)11LL, (long)14LL, (long)2LL, (long)5LL,
	(long)-91512LL, (long)0LL, (long)22LL, (long)54836LL, (long)1006401841LL, (long)10LL,
	(long)-29878LL, (long)-176423300LL, (long)-681266176LL, (long)51968596LL, (long)54815LL, (long)2147483646LL,
	(long)1323497168LL, (long)41317915LL, (long)1031619253LL, (long)(-2147483647LL - 1), (long)701436082LL, (long)33380LL,
	(long)59844LL, (long)-17965LL, (long)832774431LL, (long)-25LL, (long)-481206244LL, (long)648332238LL,
	(long)56252LL, (long)38918LL, (long)-655397543LL, (long)-13408LL, (long)15LL, (long)112704LL,
	(long)-502707837LL, (long)786830404LL, (long)-822587744LL, (long)96248LL, (long)31LL, (long)52770LL,
	(long)-5964LL, (long)-8851LL, (long)-20463LL, (long)136996228LL, (long)-17376LL, (long)657612781LL,
	(long)-15LL, (long)29LL, (long)2088776384LL, (long)-655922906LL, (long)65536LL, (long)-588206512LL,
	(long)-638400274LL, (long)34302LL, (long)13LL, (long)9LL, (long)506204965LL, (long)-95338680LL,
	(long)43676LL, (long)-8LL, (long)-23LL, (long)-1122993891LL, (long)-122450LL, (long)-81446226LL,
	(long)-109520900LL, (long)62386LL, (long)46662LL, (long)19488LL, (long)60969LL, (long)-18083LL,
	(long)-24971LL, (long)-20326LL, (long)351316119LL, (long)36978LL, (long)70088LL, (long)-1576079821LL,
	(long)-1947659105LL, (long)-104391LL, (long)37847LL, (long)-12LL, (long)-4LL, (long)-29LL,
	(long)-116444LL, (long)96226LL,
};
static volatile unsigned long v_ul[] = {
	(unsigned long)743297445ULL, (unsigned long)3869896356ULL, (unsigned long)21ULL, (unsigned long)4294967294ULL, (unsigned long)65535ULL, (unsigned long)407708495ULL,
	(unsigned long)313904544ULL, (unsigned long)7ULL, (unsigned long)96926ULL, (unsigned long)28ULL, (unsigned long)4ULL, (unsigned long)100ULL,
	(unsigned long)33409ULL, (unsigned long)1536761307ULL, (unsigned long)30749ULL, (unsigned long)1ULL, (unsigned long)4244118223ULL, (unsigned long)2258654123ULL,
	(unsigned long)65536ULL, (unsigned long)3ULL, (unsigned long)5ULL, (unsigned long)2960700892ULL, (unsigned long)2ULL, (unsigned long)57286ULL,
	(unsigned long)90838ULL, (unsigned long)2147483648ULL, (unsigned long)0ULL, (unsigned long)255ULL, (unsigned long)2880763508ULL, (unsigned long)315187674ULL,
	(unsigned long)15ULL, (unsigned long)56339ULL, (unsigned long)2147483649ULL, (unsigned long)127269ULL, (unsigned long)74565ULL, (unsigned long)3464015454ULL,
	(unsigned long)20ULL, (unsigned long)35439ULL, (unsigned long)457663141ULL, (unsigned long)129026ULL, (unsigned long)924791967ULL, (unsigned long)237609368ULL,
	(unsigned long)116784ULL, (unsigned long)61512186ULL, (unsigned long)27ULL, (unsigned long)23ULL, (unsigned long)24ULL, (unsigned long)11ULL,
	(unsigned long)46894ULL, (unsigned long)6ULL, (unsigned long)26ULL, (unsigned long)4294967295ULL, (unsigned long)2602870770ULL, (unsigned long)13ULL,
	(unsigned long)19ULL, (unsigned long)996604883ULL, (unsigned long)1011296765ULL, (unsigned long)653873790ULL, (unsigned long)98179ULL, (unsigned long)31ULL,
	(unsigned long)661644544ULL, (unsigned long)3566980760ULL, (unsigned long)2031088300ULL, (unsigned long)1444183552ULL, (unsigned long)102923ULL, (unsigned long)28620ULL,
	(unsigned long)637284934ULL, (unsigned long)23490ULL, (unsigned long)41313ULL, (unsigned long)10ULL, (unsigned long)671169475ULL, (unsigned long)47014ULL,
	(unsigned long)30ULL, (unsigned long)609918355ULL, (unsigned long)366760360ULL, (unsigned long)17185ULL, (unsigned long)778186331ULL, (unsigned long)832941532ULL,
	(unsigned long)45429ULL, (unsigned long)719863782ULL, (unsigned long)568842615ULL, (unsigned long)69968ULL, (unsigned long)3548966723ULL, (unsigned long)40443ULL,
	(unsigned long)55634ULL, (unsigned long)17ULL, (unsigned long)50206ULL, (unsigned long)10770ULL, (unsigned long)101203ULL, (unsigned long)135033127ULL,
	(unsigned long)213708759ULL,
};

static void test_0(void)
{
	{ long r = v_l[0] + v_l[1]; CHECK(r == (long)-3LL); }
	{ long r = v_l[2] + v_l[3]; CHECK(r == (long)-2147409082LL); }
	{ long r = v_l[2] + (long)48622LL; CHECK(r == (long)-2147435025LL); }
	{ long r = (long)-16LL + v_l[4]; CHECK(r == (long)-42LL); }
	{ long r = v_l[5] - v_l[3]; CHECK(r == (long)-85247LL); }
	{ long r = v_l[6] - v_l[7]; CHECK(r == (long)-107LL); }
	{ long r = v_l[2] - (long)-5LL; CHECK(r == (long)-2147483642LL); }
	{ long r = (long)21952LL - v_l[8]; CHECK(r == (long)-15306LL); }
	{ long r = v_l[9] * v_l[10]; CHECK(r == (long)195769LL); }
	{ long r = v_l[11] * v_l[12]; CHECK(r == (long)447390LL); }
	{ long r = v_l[13] * (long)-12LL; CHECK(r == (long)252LL); }
	{ long r = (long)883LL * v_l[14]; CHECK(r == (long)-55078008LL); }
	{ long r = v_l[1] * v_l[15]; CHECK(r == (long)-613192357LL); }
	{ long r = v_l[9] * v_l[16]; CHECK(r == (long)89565LL); }
	{ long r = v_l[17] / v_l[18]; CHECK(r == (long)0LL); }
	{ long r = v_l[19] / v_l[6]; CHECK(r == (long)512LL); }
	{ long r = v_l[7] / (long)-52514LL; CHECK(r == (long)0LL); }
	{ long r = (long)3LL / v_l[3]; CHECK(r == (long)0LL); }
	{ long r = v_l[20] / v_l[21]; CHECK(r == (long)715827882LL); }
	{ long r = v_l[22] / v_l[7]; CHECK(r == (long)0LL); }
	{ long r = v_l[23] % v_l[0]; CHECK(r == (long)0LL); }
	{ long r = v_l[24] % v_l[25]; CHECK(r == (long)-19LL); }
	{ long r = v_l[12] % (long)-74565LL; CHECK(r == (long)0LL); }
	{ long r = (long)-1LL % v_l[26]; CHECK(r == (long)-1LL); }
	{ long r = v_l[27] % v_l[28]; CHECK(r == (long)-31LL); }
	{ long r = v_l[29] % v_l[30]; CHECK(r == (long)-1LL); }
	{ long r = v_l[31] & v_l[32]; CHECK(r == (long)-951660288LL); }
	{ long r = v_l[0] & v_l[33]; CHECK(r == (long)5778LL); }
	{ long r = v_l[0] & (long)-42584LL; CHECK(r == (long)-42584LL); }
	{ long r = (long)39608LL & v_l[3]; CHECK(r == (long)512LL); }
	{ long r = v_l[34] | v_l[35]; CHECK(r == (long)65535LL); }
	{ long r = v_l[1] | v_l[34]; CHECK(r == (long)-1LL); }
	{ long r = v_l[2] | (long)-31934LL; CHECK(r == (long)-31933LL); }
	{ long r = (long)734387696LL | v_l[36]; CHECK(r == (long)-4LL); }
	{ long r = v_l[3] ^ v_l[37]; CHECK(r == (long)89001LL); }
	{ long r = v_l[38] ^ v_l[39]; CHECK(r == (long)-636479457LL); }
	{ long r = v_l[40] ^ (long)-78856LL; CHECK(r == (long)117752LL); }
	{ long r = (long)5LL ^ v_l[21]; CHECK(r == (long)6LL); }
	{ long r = v_l[41] << v_l[42]; CHECK(r == (long)786432LL); }
	{ long r = v_l[7] << v_l[43]; CHECK(r == (long)409600LL); }
}

static void test_1(void)
{
	{ long r = v_l[21] << (long)4LL; CHECK(r == (long)48LL); }
	{ long r = (long)0LL << v_l[44]; CHECK(r == (long)0LL); }
	{ long r = v_l[34] << v_l[45]; CHECK(r == (long)1073725440LL); }
	{ long r = v_l[46] << v_l[47]; CHECK(r == (long)64LL); }
	{ long r = v_l[48] >> v_l[43]; CHECK(r == (long)-23LL); }
	{ long r = v_l[49] >> v_l[50]; CHECK(r == (long)0LL); }
	{ long r = v_l[40] >> (long)27LL; CHECK(r == (long)-1LL); }
	{ long r = (long)-2LL >> v_l[46]; CHECK(r == (long)-1LL); }
	{ long r = v_l[51] >> v_l[46]; CHECK(r == (long)13709LL); }
	{ long r = v_l[52] >> v_l[53]; CHECK(r == (long)982814LL); }
	{ int r = v_l[54] < v_l[49]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_l[0] < v_l[2]) r = 1; CHECK(r == 0); }
	{ int r = v_l[12] < (long)-2LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((long)-3203LL < v_l[12]) r = 1; CHECK(r == 0); }
	{ int r = v_l[1] <= v_l[49]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_l[55] <= v_l[56]) r = 1; CHECK(r == 0); }
	{ int r = v_l[57] <= (long)-124271LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((long)1LL <= v_l[0]) r = 1; CHECK(r == 0); }
	{ int r = v_l[58] > v_l[59]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_l[60] > v_l[49]) r = 1; CHECK(r == 1); }
	{ int r = v_l[61] > (long)-19LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((long)6LL > v_l[1]) r = 1; CHECK(r == 1); }
	{ int r = v_l[1] >= v_l[62]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_l[36] >= v_l[63]) r = 1; CHECK(r == 1); }
	{ int r = v_l[34] >= (long)109994LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((long)124393LL >= v_l[11]) r = 1; CHECK(r == 1); }
	{ int r = v_l[1] == v_l[1]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_l[34] == v_l[46]) r = 1; CHECK(r == 0); }
	{ int r = v_l[34] == (long)4LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((long)65536LL == v_l[64]) r = 1; CHECK(r == 0); }
	{ int r = v_l[6] != v_l[34]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_l[49] != v_l[65]) r = 1; CHECK(r == 1); }
	{ int r = v_l[34] != (long)-1413502758LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((long)48936LL != v_l[66]) r = 1; CHECK(r == 1); }
	{ unsigned long r = v_ul[0] + v_ul[1]; CHECK(r == (unsigned long)318226505ULL); }
	{ unsigned long r = v_ul[2] + v_ul[3]; CHECK(r == (unsigned long)19ULL); }
	{ unsigned long r = v_ul[4] + (unsigned long)255072553ULL; CHECK(r == (unsigned long)255138088ULL); }
	{ unsigned long r = (unsigned long)553417218ULL + v_ul[5]; CHECK(r == (unsigned long)961125713ULL); }
	{ unsigned long r = v_ul[6] - v_ul[7]; CHECK(r == (unsigned long)313904537ULL); }
	{ unsigned long r = v_ul[8] - v_ul[9]; CHECK(r == (unsigned long)96898ULL); }
}

static void test_2(void)
{
	{ unsigned long r = v_ul[10] - (unsigned long)1842989390ULL; CHECK(r == (unsigned long)2451977910ULL); }
	{ unsigned long r = (unsigned long)65535ULL - v_ul[11]; CHECK(r == (unsigned long)65435ULL); }
	{ unsigned long r = v_ul[12] * v_ul[13]; CHECK(r == (unsigned long)3914416475ULL); }
	{ unsigned long r = v_ul[14] * v_ul[4]; CHECK(r == (unsigned long)2015135715ULL); }
	{ unsigned long r = v_ul[11] * (unsigned long)25ULL; CHECK(r == (unsigned long)2500ULL); }
	{ unsigned long r = (unsigned long)10130ULL * v_ul[7]; CHECK(r == (unsigned long)70910ULL); }
	{ unsigned long r = v_ul[15] * v_ul[16]; CHECK(r == (unsigned long)4244118223ULL); }
	{ unsigned long r = v_ul[17] * v_ul[18]; CHECK(r == (unsigned long)1403715584ULL); }
	{ unsigned long r = v_ul[19] / v_ul[19]; CHECK(r == (unsigned long)1ULL); }
	{ unsigned long r = v_ul[11] / v_ul[20]; CHECK(r == (unsigned long)20ULL); }
	{ unsigned long r = v_ul[21] / (unsigned long)3ULL; CHECK(r == (unsigned long)986900297ULL); }
	{ unsigned long r = (unsigned long)936711715ULL / v_ul[22]; CHECK(r == (unsigned long)468355857ULL); }
	{ unsigned long r = v_ul[23] / v_ul[4]; CHECK(r == (unsigned long)0ULL); }
	{ unsigned long r = v_ul[24] / v_ul[25]; CHECK(r == (unsigned long)0ULL); }
	{ unsigned long r = v_ul[26] % v_ul[27]; CHECK(r == (unsigned long)0ULL); }
	{ unsigned long r = v_ul[28] % v_ul[29]; CHECK(r == (unsigned long)44074442ULL); }
	{ unsigned long r = v_ul[30] % (unsigned long)257194973ULL; CHECK(r == (unsigned long)15ULL); }
	{ unsigned long r = (unsigned long)3786262906ULL % v_ul[31]; CHECK(r == (unsigned long)411ULL); }
	{ unsigned long r = v_ul[4] % v_ul[32]; CHECK(r == (unsigned long)65535ULL); }
	{ unsigned long r = v_ul[19] % v_ul[20]; CHECK(r == (unsigned long)3ULL); }
	{ unsigned long r = v_ul[19] & v_ul[33]; CHECK(r == (unsigned long)1ULL); }
	{ unsigned long r = v_ul[34] & v_ul[10]; CHECK(r == (unsigned long)4ULL); }
	{ unsigned long r = v_ul[19] & (unsigned long)2579ULL; CHECK(r == (unsigned long)3ULL); }
	{ unsigned long r = (unsigned long)13633ULL & v_ul[35]; CHECK(r == (unsigned long)9280ULL); }
	{ unsigned long r = v_ul[15] | v_ul[36]; CHECK(r == (unsigned long)21ULL); }
	{ unsigned long r = v_ul[37] | v_ul[20]; CHECK(r == (unsigned long)35439ULL); }
	{ unsigned long r = v_ul[19] | (unsigned long)2ULL; CHECK(r == (unsigned long)3ULL); }
	{ unsigned long r = (unsigned long)65535ULL | v_ul[38]; CHECK(r == (unsigned long)457703423ULL); }
	{ unsigned long r = v_ul[39] ^ v_ul[15]; CHECK(r == (unsigned long)129027ULL); }
	{ unsigned long r = v_ul[40] ^ v_ul[41]; CHECK(r == (unsigned long)959878407ULL); }
	{ unsigned long r = v_ul[42] ^ (unsigned long)532082077ULL; CHECK(r == (unsigned long)532096429ULL); }
	{ unsigned long r = (unsigned long)6ULL ^ v_ul[32]; CHECK(r == (unsigned long)2147483655ULL); }
	{ unsigned long r = v_ul[43] << v_ul[44]; CHECK(r == (unsigned long)3489660928ULL); }
	{ unsigned long r = v_ul[15] << v_ul[45]; CHECK(r == (unsigned long)8388608ULL); }
	{ unsigned long r = v_ul[3] << (unsigned long)6ULL; CHECK(r == (unsigned long)4294967168ULL); }
	{ unsigned long r = (unsigned long)2ULL << v_ul[46]; CHECK(r == (unsigned long)33554432ULL); }
	{ unsigned long r = v_ul[19] << v_ul[47]; CHECK(r == (unsigned long)6144ULL); }
	{ unsigned long r = v_ul[48] << v_ul[45]; CHECK(r == (unsigned long)2533359616ULL); }
	{ unsigned long r = v_ul[49] >> v_ul[2]; CHECK(r == (unsigned long)0ULL); }
	{ unsigned long r = v_ul[15] >> v_ul[50]; CHECK(r == (unsigned long)0ULL); }
}

static void test_3(void)
{
	{ unsigned long r = v_ul[51] >> (unsigned long)21ULL; CHECK(r == (unsigned long)2047ULL); }
	{ unsigned long r = (unsigned long)2ULL >> v_ul[19]; CHECK(r == (unsigned long)0ULL); }
	{ unsigned long r = v_ul[52] >> v_ul[53]; CHECK(r == (unsigned long)317733ULL); }
	{ unsigned long r = v_ul[3] >> v_ul[54]; CHECK(r == (unsigned long)8191ULL); }
	{ int r = v_ul[55] < v_ul[56]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ul[57] < v_ul[15]) r = 1; CHECK(r == 0); }
	{ int r = v_ul[2] < (unsigned long)1ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned long)0ULL < v_ul[7]) r = 1; CHECK(r == 1); }
	{ int r = v_ul[22] <= v_ul[18]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ul[49] <= v_ul[7]) r = 1; CHECK(r == 1); }
	{ int r = v_ul[58] <= (unsigned long)25ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned long)100ULL <= v_ul[59]) r = 1; CHECK(r == 0); }
	{ int r = v_ul[2] > v_ul[32]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_ul[11] > v_ul[7]) r = 1; CHECK(r == 1); }
	{ int r = v_ul[54] > (unsigned long)3685988677ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned long)0ULL > v_ul[25]) r = 1; CHECK(r == 0); }
	{ int r = v_ul[18] >= v_ul[34]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_ul[22] >= v_ul[34]) r = 1; CHECK(r == 0); }
	{ int r = v_ul[4] >= (unsigned long)2147483648ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned long)3ULL >= v_ul[51]) r = 1; CHECK(r == 0); }
	{ int r = v_ul[11] == v_ul[60]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_ul[18] == v_ul[7]) r = 1; CHECK(r == 0); }
	{ int r = v_ul[19] == (unsigned long)51727ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned long)65535ULL == v_ul[61]) r = 1; CHECK(r == 0); }
	{ int r = v_ul[45] != v_ul[3]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ul[34] != v_ul[19]) r = 1; CHECK(r == 1); }
	{ int r = v_ul[19] != (unsigned long)3ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned long)487988343ULL != v_ul[26]) r = 1; CHECK(r == 1); }
	{ long r = v_l[67] + v_u[0]; CHECK(r == (long)47569LL); }
	{ long r = v_l[6] + v_u[1]; CHECK(r == (long)249LL); }
	{ long r = v_l[68] + (unsigned)7938ULL; CHECK(r == (long)832782369LL); }
	{ long r = (long)7LL + v_u[2]; CHECK(r == (long)97LL); }
	{ long r = v_l[69] - v_u[3]; CHECK(r == (long)-129LL); }
	{ long r = v_l[70] - v_u[4]; CHECK(r == (long)-481206499LL); }
	{ long r = v_l[71] - (unsigned)256ULL; CHECK(r == (long)648331982LL); }
	{ long r = (long)464500789LL - v_u[5]; CHECK(r == (long)464500786LL); }
	{ long r = v_l[72] * v_u[6]; CHECK(r == (long)1267076300LL); }
	{ long r = v_l[73] * v_u[7]; CHECK(r == (long)1275303942LL); }
	{ long r = v_l[74] * (unsigned)3ULL; CHECK(r == (long)-1966192629LL); }
	{ long r = (long)74565LL * v_u[8]; CHECK(r == (long)9469755LL); }
}

static void test_4(void)
{
	{ long r = v_l[75] * v_u[9]; CHECK(r == (long)-439353344LL); }
	{ long r = v_l[76] * v_u[10]; CHECK(r == (long)105LL); }
	{ long r = v_l[9] / v_u[11]; CHECK(r == (long)0LL); }
	{ long r = v_l[49] / v_u[12]; CHECK(r == (long)0LL); }
	{ long r = v_l[77] / (unsigned)2ULL; CHECK(r == (long)56352LL); }
	{ long r = (long)0LL / v_u[1]; CHECK(r == (long)0LL); }
	{ long r = v_l[78] / v_u[1]; CHECK(r == (long)-1963702LL); }
	{ long r = v_l[35] / v_u[5]; CHECK(r == (long)0LL); }
	{ long r = v_l[34] % v_u[13]; CHECK(r == (long)3LL); }
	{ long r = v_l[46] % v_u[1]; CHECK(r == (long)2LL); }
	{ long r = v_l[79] % (unsigned)256ULL; CHECK(r == (long)68LL); }
	{ long r = (long)-74565LL % v_u[14]; CHECK(r == (long)-7330LL); }
	{ long r = v_l[0] % v_u[5]; CHECK(r == (long)-2LL); }
	{ long r = v_l[80] % v_u[9]; CHECK(r == (long)-12640LL); }
	{ long r = v_l[49] & v_u[15]; CHECK(r == (long)0LL); }
	{ long r = v_l[12] & v_u[16]; CHECK(r == (long)2LL); }
	{ long r = v_l[81] & (unsigned)32769ULL; CHECK(r == (long)0LL); }
	{ long r = (long)-13786LL & v_u[17]; CHECK(r == (long)0LL); }
	{ long r = v_l[82] | v_u[18]; CHECK(r == (long)11519LL); }
	{ long r = v_l[35] | v_u[19]; CHECK(r == (long)85LL); }
	{ long r = v_l[30] | (unsigned)30ULL; CHECK(r == (long)-1LL); }
	{ long r = (long)7LL | v_u[4]; CHECK(r == (long)255LL); }
	{ long r = v_l[40] ^ v_u[20]; CHECK(r == (long)-22342LL); }
	{ long r = v_l[0] ^ v_u[4]; CHECK(r == (long)-255LL); }
	{ long r = v_l[34] ^ (unsigned)179ULL; CHECK(r == (long)65356LL); }
	{ long r = (long)-74565LL ^ v_u[21]; CHECK(r == (long)-74584LL); }
	{ long r = v_l[7] << v_u[10]; CHECK(r == (long)12800LL); }
	{ long r = v_l[83] << v_u[22]; CHECK(r == (long)432291840LL); }
	{ long r = v_l[35] << (unsigned)0ULL; CHECK(r == (long)1LL); }
	{ long r = (long)0LL << v_u[23]; CHECK(r == (long)0LL); }
	{ long r = v_l[35] << v_u[24]; CHECK(r == (long)4194304LL); }
	{ long r = v_l[41] << v_u[25]; CHECK(r == (long)6LL); }
	{ long r = v_l[59] >> v_u[26]; CHECK(r == (long)65535LL); }
	{ long r = v_l[20] >> v_u[27]; CHECK(r == (long)7LL); }
	{ long r = v_l[12] >> (unsigned)28ULL; CHECK(r == (long)-1LL); }
	{ long r = (long)-100LL >> v_u[28]; CHECK(r == (long)-1LL); }
	{ long r = v_l[41] >> v_u[29]; CHECK(r == (long)0LL); }
	{ long r = v_l[3] >> v_u[30]; CHECK(r == (long)0LL); }
	{ int r = v_l[49] < v_u[31]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_l[9] < v_u[9]) r = 1; CHECK(r == 1); }
}

static void test_5(void)
{
	{ int r = v_l[0] < (unsigned)24ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((long)316888922LL < v_u[32]) r = 1; CHECK(r == 0); }
	{ int r = v_l[84] <= v_u[32]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_l[22] <= v_u[9]) r = 1; CHECK(r == 1); }
	{ int r = v_l[85] <= (unsigned)256ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((long)5LL <= v_u[33]) r = 1; CHECK(r == 1); }
	{ int r = v_l[59] > v_u[10]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_l[20] > v_u[34]) r = 1; CHECK(r == 1); }
	{ int r = v_l[3] > (unsigned)65534ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((long)-1LL > v_u[35]) r = 1; CHECK(r == 0); }
	{ int r = v_l[1] >= v_u[13]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_l[86] >= v_u[10]) r = 1; CHECK(r == 0); }
	{ int r = v_l[11] >= (unsigned)32768ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((long)7LL >= v_u[36]) r = 1; CHECK(r == 0); }
	{ int r = v_l[6] == v_u[37]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_l[87] == v_u[32]) r = 1; CHECK(r == 0); }
	{ int r = v_l[88] == (unsigned)10698ULL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((long)2147483647LL == v_u[38]) r = 1; CHECK(r == 0); }
	{ int r = v_l[27] != v_u[39]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_l[12] != v_u[32]) r = 1; CHECK(r == 1); }
	{ int r = v_l[89] != (unsigned)65535ULL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((long)365261092LL != v_u[40]) r = 1; CHECK(r == 1); }
	{ unsigned long r = v_ul[19] + v_i[0]; CHECK(r == (unsigned long)4294934531ULL); }
	{ unsigned long r = v_ul[62] + v_i[1]; CHECK(r == (unsigned long)2031088302ULL); }
	{ unsigned long r = v_ul[63] + (int)-15LL; CHECK(r == (unsigned long)1444183537ULL); }
	{ unsigned long r = (unsigned long)15ULL + v_i[2]; CHECK(r == (unsigned long)265ULL); }
	{ unsigned long r = v_ul[22] - v_i[3]; CHECK(r == (unsigned long)7ULL); }
	{ unsigned long r = v_ul[20] - v_i[4]; CHECK(r == (unsigned long)10119ULL); }
	{ unsigned long r = v_ul[32] - (int)-180LL; CHECK(r == (unsigned long)2147483829ULL); }
	{ unsigned long r = (unsigned long)58796479ULL - v_i[5]; CHECK(r == (unsigned long)58787787ULL); }
	{ unsigned long r = v_ul[3] * v_i[6]; CHECK(r == (unsigned long)4294901764ULL); }
	{ unsigned long r = v_ul[64] * v_i[7]; CHECK(r == (unsigned long)4294761450ULL); }
	{ unsigned long r = v_ul[4] * (int)-256LL; CHECK(r == (unsigned long)4278190336ULL); }
	{ unsigned long r = (unsigned long)2147483648ULL * v_i[8]; CHECK(r == (unsigned long)0ULL); }
	{ unsigned long r = v_ul[10] * v_i[9]; CHECK(r == (unsigned long)4294967236ULL); }
	{ unsigned long r = v_ul[34] * v_i[10]; CHECK(r == (unsigned long)0ULL); }
	{ unsigned long r = v_ul[18] / v_i[11]; CHECK(r == (unsigned long)0ULL); }
	{ unsigned long r = v_ul[32] / v_i[0]; CHECK(r == (unsigned long)0ULL); }
	{ unsigned long r = v_ul[65] / (int)-4LL; CHECK(r == (unsigned long)0ULL); }
	{ unsigned long r = (unsigned long)5ULL / v_i[12]; CHECK(r == (unsigned long)0ULL); }
}

static void test_6(void)
{
	{ unsigned long r = v_ul[66] / v_i[13]; CHECK(r == (unsigned long)127456986ULL); }
	{ unsigned long r = v_ul[22] / v_i[14]; CHECK(r == (unsigned long)0ULL); }
	{ unsigned long r = v_ul[67] % v_i[7]; CHECK(r == (unsigned long)23490ULL); }
	{ unsigned long r = v_ul[4] % v_i[7]; CHECK(r == (unsigned long)65535ULL); }
	{ unsigned long r = v_ul[20] % (int)27LL; CHECK(r == (unsigned long)5ULL); }
	{ unsigned long r = (unsigned long)2640900938ULL % v_i[15]; CHECK(r == (unsigned long)2640900938ULL); }
	{ unsigned long r = v_ul[68] % v_i[16]; CHECK(r == (unsigned long)41313ULL); }
	{ unsigned long r = v_ul[69] % v_i[17]; CHECK(r == (unsigned long)10ULL); }
	{ unsigned long r = v_ul[70] & v_i[18]; CHECK(r == (unsigned long)671169472ULL); }
	{ unsigned long r = v_ul[71] & v_i[19]; CHECK(r == (unsigned long)14246ULL); }
	{ unsigned long r = v_ul[32] & (int)48LL; CHECK(r == (unsigned long)0ULL); }
	{ unsigned long r = (unsigned long)107443ULL & v_i[20]; CHECK(r == (unsigned long)98451ULL); }
	{ unsigned long r = v_ul[72] | v_i[10]; CHECK(r == (unsigned long)30ULL); }
	{ unsigned long r = v_ul[32] | v_i[21]; CHECK(r == (unsigned long)2147483683ULL); }
	{ unsigned long r = v_ul[73] | (int)-2LL; CHECK(r == (unsigned long)4294967295ULL); }
	{ unsigned long r = (unsigned long)4166604210ULL | v_i[11]; CHECK(r == (unsigned long)4294967295ULL); }
	{ unsigned long r = v_ul[15] ^ v_i[22]; CHECK(r == (unsigned long)132ULL); }
	{ unsigned long r = v_ul[74] ^ v_i[19]; CHECK(r == (unsigned long)366751319ULL); }
	{ unsigned long r = v_ul[34] ^ (int)-2LL; CHECK(r == (unsigned long)4294892731ULL); }
	{ unsigned long r = (unsigned long)28ULL ^ v_i[23]; CHECK(r == (unsigned long)4294967229ULL); }
	{ unsigned long r = v_ul[75] << v_i[24]; CHECK(r == (unsigned long)553648128ULL); }
	{ unsigned long r = v_ul[11] << v_i[25]; CHECK(r == (unsigned long)819200ULL); }
	{ unsigned long r = v_ul[11] << (int)16LL; CHECK(r == (unsigned long)6553600ULL); }
	{ unsigned long r = (unsigned long)1ULL << v_i[14]; CHECK(r == (unsigned long)65536ULL); }
	{ unsigned long r = v_ul[76] << v_i[26]; CHECK(r == (unsigned long)1610612736ULL); }
	{ unsigned long r = v_ul[15] << v_i[27]; CHECK(r == (unsigned long)268435456ULL); }
	{ unsigned long r = v_ul[77] >> v_i[28]; CHECK(r == (unsigned long)6ULL); }
	{ unsigned long r = v_ul[7] >> v_i[29]; CHECK(r == (unsigned long)0ULL); }
	{ unsigned long r = v_ul[22] >> (int)26LL; CHECK(r == (unsigned long)0ULL); }
	{ unsigned long r = (unsigned long)0ULL >> v_i[30]; CHECK(r == (unsigned long)0ULL); }
	{ unsigned long r = v_ul[34] >> v_i[31]; CHECK(r == (unsigned long)72ULL); }
	{ unsigned long r = v_ul[18] >> v_i[30]; CHECK(r == (unsigned long)16ULL); }
	{ int r = v_ul[11] < v_i[32]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ul[78] < v_i[33]) r = 1; CHECK(r == 1); }
	{ int r = v_ul[79] < (int)224LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned long)4294967294ULL < v_i[34]) r = 1; CHECK(r == 0); }
	{ int r = v_ul[15] <= v_i[35]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ul[51] <= v_i[24]) r = 1; CHECK(r == 0); }
	{ int r = v_ul[80] <= (int)2LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned long)986171535ULL <= v_i[36]) r = 1; CHECK(r == 1); }
}

static void test_7(void)
{
	{ int r = v_ul[15] > v_i[37]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_ul[44] > v_i[38]) r = 1; CHECK(r == 0); }
	{ int r = v_ul[7] > (int)27LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned long)2ULL > v_i[39]) r = 1; CHECK(r == 0); }
	{ int r = v_ul[81] >= v_i[7]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_ul[19] >= v_i[34]) r = 1; CHECK(r == 0); }
	{ int r = v_ul[18] >= (int)-10LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned long)996889620ULL >= v_i[40]) r = 1; CHECK(r == 0); }
	{ int r = v_ul[11] == v_i[41]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_ul[34] == v_i[42]) r = 1; CHECK(r == 0); }
	{ int r = v_ul[25] == (int)1LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((unsigned long)7ULL == v_i[43]) r = 1; CHECK(r == 0); }
	{ int r = v_ul[18] != v_i[30]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_ul[34] != v_i[30]) r = 1; CHECK(r == 1); }
	{ int r = v_ul[82] != (int)-5LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((unsigned long)3ULL != v_i[0]) r = 1; CHECK(r == 1); }
	{ long r = v_i[44] + v_l[6]; CHECK(r == (long)141LL); }
	{ long r = v_i[33] + v_l[90]; CHECK(r == (long)-22LL); }
	{ long r = v_i[45] + (long)-3LL; CHECK(r == (long)-116LL); }
	{ long r = (int)2LL + v_l[46]; CHECK(r == (long)4LL); }
	{ long r = v_i[46] - v_l[34]; CHECK(r == (long)-65027LL); }
	{ long r = v_i[47] - v_l[91]; CHECK(r == (long)13183LL); }
	{ long r = v_i[48] - (long)-577689197LL; CHECK(r == (long)577689400LL); }
	{ long r = (int)-179LL - v_l[7]; CHECK(r == (long)-279LL); }
	{ long r = v_i[34] * v_l[46]; CHECK(r == (long)14LL); }
	{ long r = v_i[10] * v_l[2]; CHECK(r == (long)0LL); }
	{ long r = v_i[19] * (long)100LL; CHECK(r == (long)3276700LL); }
	{ long r = (int)3LL * v_l[36]; CHECK(r == (long)-300LL); }
	{ long r = v_i[33] * v_l[49]; CHECK(r == (long)0LL); }
	{ long r = v_i[49] * v_l[0]; CHECK(r == (long)622LL); }
	{ long r = v_i[18] / v_l[30]; CHECK(r == (long)1LL); }
	{ long r = v_i[35] / v_l[1]; CHECK(r == (long)-1LL); }
	{ long r = v_i[50] / (long)3LL; CHECK(r == (long)-18LL); }
	{ long r = (int)405LL / v_l[12]; CHECK(r == (long)0LL); }
	{ long r = v_i[6] / v_l[59]; CHECK(r == (long)0LL); }
	{ long r = v_i[34] / v_l[2]; CHECK(r == (long)0LL); }
	{ long r = v_i[51] % v_l[92]; CHECK(r == (long)255LL); }
	{ long r = v_i[52] % v_l[35]; CHECK(r == (long)0LL); }
	{ long r = v_i[53] % (long)32767LL; CHECK(r == (long)-8403LL); }
	{ long r = (int)9LL % v_l[93]; CHECK(r == (long)9LL); }
}

static void test_8(void)
{
	{ long r = v_i[41] % v_l[46]; CHECK(r == (long)-1LL); }
	{ long r = v_i[41] % v_l[94]; CHECK(r == (long)-32767LL); }
	{ long r = v_i[42] & v_l[40]; CHECK(r == (long)0LL); }
	{ long r = v_i[6] & v_l[95]; CHECK(r == (long)11856LL); }
	{ long r = v_i[35] & (long)-65536LL; CHECK(r == (long)0LL); }
	{ long r = (int)42LL & v_l[12]; CHECK(r == (long)42LL); }
	{ long r = v_i[54] | v_l[96]; CHECK(r == (long)-638400274LL); }
	{ long r = v_i[0] | v_l[97]; CHECK(r == (long)-31234LL); }
	{ long r = v_i[42] | (long)(-2147483647LL - 1); CHECK(r == (long)-2147483645LL); }
	{ long r = (int)7LL | v_l[94]; CHECK(r == (long)65543LL); }
	{ long r = v_i[33] ^ v_l[2]; CHECK(r == (long)2147483640LL); }
	{ long r = v_i[55] ^ v_l[6]; CHECK(r == (long)249LL); }
	{ long r = v_i[56] ^ (long)5LL; CHECK(r == (long)-1049LL); }
	{ long r = (int)0LL ^ v_l[49]; CHECK(r == (long)0LL); }
	{ int r = v_i[1] << v_l[9]; CHECK(r == (int)256LL); }
	{ int r = v_i[51] << v_l[46]; CHECK(r == (int)1020LL); }
	{ int r = v_i[26] << (long)5LL; CHECK(r == (int)928LL); }
	{ int r = (int)0LL << v_l[43]; CHECK(r == (int)0LL); }
	{ int r = v_i[1] << v_l[44]; CHECK(r == (int)4096LL); }
	{ int r = v_i[52] << v_l[22]; CHECK(r == (int)4096LL); }
	{ int r = v_i[57] >> v_l[76]; CHECK(r == (int)-1LL); }
	{ int r = v_i[19] >> v_l[22]; CHECK(r == (int)2047LL); }
	{ int r = v_i[34] >> (long)13LL; CHECK(r == (int)0LL); }
	{ int r = (int)4LL >> v_l[98]; CHECK(r == (int)0LL); }
	{ int r = v_i[38] >> v_l[9]; CHECK(r == (int)0LL); }
	{ int r = v_i[58] >> v_l[99]; CHECK(r == (int)-1LL); }
	{ int r = v_i[59] < v_l[1]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_i[60] < v_l[100]) r = 1; CHECK(r == 1); }
	{ int r = v_i[61] < (long)-28LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((int)-2LL < v_l[46]) r = 1; CHECK(r == 1); }
	{ int r = v_i[7] <= v_l[101]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_i[10] <= v_l[36]) r = 1; CHECK(r == 0); }
	{ int r = v_i[52] <= (long)236387494LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((int)-100LL <= v_l[2]) r = 1; CHECK(r == 0); }
	{ int r = v_i[62] > v_l[30]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_i[55] > v_l[3]) r = 1; CHECK(r == 0); }
	{ int r = v_i[33] > (long)-2LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((int)(-32767LL - 1) > v_l[102]) r = 1; CHECK(r == 0); }
	{ int r = v_i[35] >= v_l[103]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_i[30] >= v_l[6]) r = 1; CHECK(r == 1); }
}

static void test_9(void)
{
	{ int r = v_i[63] >= (long)(-2147483647LL - 1); CHECK(r == (int)1LL); }
	{ int r = 0; if ((int)-32767LL >= v_l[21]) r = 1; CHECK(r == 0); }
	{ int r = v_i[10] == v_l[104]; CHECK(r == (int)0LL); }
	{ int r = 0; if (v_i[64] == v_l[105]) r = 1; CHECK(r == 0); }
	{ int r = v_i[51] == (long)2147483647LL; CHECK(r == (int)0LL); }
	{ int r = 0; if ((int)-52LL == v_l[21]) r = 1; CHECK(r == 0); }
	{ int r = v_i[65] != v_l[6]; CHECK(r == (int)1LL); }
	{ int r = 0; if (v_i[66] != v_l[106]) r = 1; CHECK(r == 1); }
	{ int r = v_i[38] != (long)-7LL; CHECK(r == (int)1LL); }
	{ int r = 0; if ((int)-7LL != v_l[59]) r = 1; CHECK(r == 1); }
	{ long r = -v_l[107]; CHECK(r == (long)81446226LL); }
	{ long r = ~v_l[107]; CHECK(r == (long)81446225LL); }
	{ int r = !v_l[107]; CHECK(r == 0); }
	{ long r = -v_l[108]; CHECK(r == (long)109520900LL); }
	{ long r = ~v_l[108]; CHECK(r == (long)109520899LL); }
	{ int r = !v_l[108]; CHECK(r == 0); }
	{ long r = -v_l[46]; CHECK(r == (long)-2LL); }
	{ long r = ~v_l[46]; CHECK(r == (long)-3LL); }
	{ int r = !v_l[46]; CHECK(r == 0); }
	{ long r = -v_l[109]; CHECK(r == (long)-62386LL); }
	{ long r = ~v_l[109]; CHECK(r == (long)-62387LL); }
	{ int r = !v_l[109]; CHECK(r == 0); }
	{ long x = v_l[110]; x += v_l[21]; CHECK(x == (long)46665LL); }
	{ long x = v_l[12]; x += v_l[41]; CHECK(x == (long)-74559LL); }
	{ long x = v_l[47]; x -= v_l[9]; CHECK(x == (long)-2LL); }
	{ long x = v_l[9]; x -= v_l[94]; CHECK(x == (long)-65529LL); }
	{ long x = v_l[1]; x *= v_l[111]; CHECK(x == (long)-19488LL); }
	{ long x = v_l[1]; x *= v_l[20]; CHECK(x == (long)-2147483647LL); }
	{ long x = v_l[9]; x /= v_l[21]; CHECK(x == (long)2LL); }
	{ long x = v_l[112]; x /= v_l[36]; CHECK(x == (long)-609LL); }
	{ long x = v_l[113]; x %= v_l[114]; CHECK(x == (long)-18083LL); }
	{ long x = v_l[115]; x %= v_l[116]; CHECK(x == (long)-20326LL); }
	{ long x = v_l[117]; x <<= v_l[46]; CHECK(x == (long)147912LL); }
	{ long x = v_l[118]; x <<= v_l[22]; CHECK(x == (long)1121408LL); }
	{ long x = v_l[119]; x >>= v_l[49]; CHECK(x == (long)-1576079821LL); }
	{ long x = v_l[0]; x >>= v_l[47]; CHECK(x == (long)-1LL); }
	{ long x = v_l[0]; x &= v_l[21]; CHECK(x == (long)2LL); }
	{ long x = v_l[7]; x &= v_l[120]; CHECK(x == (long)4LL); }
	{ long x = v_l[3]; x |= v_l[121]; CHECK(x == (long)-38019LL); }
	{ long x = v_l[21]; x |= v_l[122]; CHECK(x == (long)37847LL); }
}

static void test_10(void)
{
	{ long x = v_l[6]; x ^= v_l[35]; CHECK(x == (long)-8LL); }
	{ long x = v_l[123]; x ^= v_l[46]; CHECK(x == (long)-10LL); }
	{ unsigned long r = -v_ul[83]; CHECK(r == (unsigned long)4294926853ULL); }
	{ unsigned long r = ~v_ul[83]; CHECK(r == (unsigned long)4294926852ULL); }
	{ int r = !v_ul[83]; CHECK(r == 0); }
	{ unsigned long r = -v_ul[15]; CHECK(r == (unsigned long)4294967295ULL); }
	{ unsigned long r = ~v_ul[15]; CHECK(r == (unsigned long)4294967294ULL); }
	{ int r = !v_ul[15]; CHECK(r == 0); }
	{ unsigned long r = -v_ul[25]; CHECK(r == (unsigned long)2147483648ULL); }
	{ unsigned long r = ~v_ul[25]; CHECK(r == (unsigned long)2147483647ULL); }
	{ int r = !v_ul[25]; CHECK(r == 0); }
	{ unsigned long r = -v_ul[4]; CHECK(r == (unsigned long)4294901761ULL); }
	{ unsigned long r = ~v_ul[4]; CHECK(r == (unsigned long)4294901760ULL); }
	{ int r = !v_ul[4]; CHECK(r == 0); }
	{ unsigned long x = v_ul[19]; x += v_l[6]; CHECK(x == (unsigned long)4294967292ULL); }
	{ unsigned long x = v_ul[22]; x += v_l[9]; CHECK(x == (unsigned long)9ULL); }
	{ unsigned long x = v_ul[18]; x -= v_l[2]; CHECK(x == (unsigned long)2147549183ULL); }
	{ unsigned long x = v_ul[84]; x -= v_l[1]; CHECK(x == (unsigned long)55635ULL); }
	{ unsigned long x = v_ul[85]; x *= v_l[47]; CHECK(x == (unsigned long)85ULL); }
	{ unsigned long x = v_ul[51]; x *= v_l[1]; CHECK(x == (unsigned long)1ULL); }
	{ unsigned long x = v_ul[7]; x /= v_l[40]; CHECK(x == (unsigned long)0ULL); }
	{ unsigned long x = v_ul[7]; x /= v_l[45]; CHECK(x == (unsigned long)0ULL); }
	{ unsigned long x = v_ul[86]; x %= v_l[124]; CHECK(x == (unsigned long)50206ULL); }
	{ unsigned long x = v_ul[45]; x %= v_l[6]; CHECK(x == (unsigned long)23ULL); }
	{ unsigned long x = v_ul[11]; x <<= v_l[42]; CHECK(x == (unsigned long)13107200ULL); }
	{ unsigned long x = v_ul[19]; x <<= v_l[44]; CHECK(x == (unsigned long)6144ULL); }
	{ unsigned long x = v_ul[87]; x >>= v_l[82]; CHECK(x == (unsigned long)0ULL); }
	{ unsigned long x = v_ul[7]; x >>= v_l[50]; CHECK(x == (unsigned long)0ULL); }
	{ unsigned long x = v_ul[51]; x &= v_l[125]; CHECK(x == (unsigned long)4294967267ULL); }
	{ unsigned long x = v_ul[51]; x &= v_l[126]; CHECK(x == (unsigned long)4294850852ULL); }
	{ unsigned long x = v_ul[88]; x |= v_l[12]; CHECK(x == (unsigned long)4294959099ULL); }
	{ unsigned long x = v_ul[51]; x |= v_l[94]; CHECK(x == (unsigned long)4294967295ULL); }
	{ unsigned long x = v_ul[89]; x ^= v_l[6]; CHECK(x == (unsigned long)4159934174ULL); }
	{ unsigned long x = v_ul[90]; x ^= v_l[127]; CHECK(x == (unsigned long)213751861ULL); }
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
	return test_result();
}
