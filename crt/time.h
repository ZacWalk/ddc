#ifndef _DDC_TIME_H
#define _DDC_TIME_H
#include <stddef.h>
typedef long clock_t;
typedef long long time_t;
struct timespec { time_t tv_sec; long tv_nsec; };
struct tm
{
	int tm_sec;
	int tm_min;
	int tm_hour;
	int tm_mday;
	int tm_mon;
	int tm_year;
	int tm_wday;
	int tm_yday;
	int tm_isdst;
};
#define CLOCKS_PER_SEC ((clock_t)1000)
#define TIME_UTC 1
clock_t clock(void);
time_t _time64(time_t* to);
double _difftime64(time_t end, time_t start);
time_t _mktime64(struct tm* from);
struct tm* _gmtime64(const time_t* from);
struct tm* _localtime64(const time_t* from);
char* _ctime64(const time_t* from);
int _timespec64_get(struct timespec* to, int base);
char* asctime(const struct tm* from);
size_t strftime(char* to, size_t size, const char* format, const struct tm* from);
#define time(to) _time64(to)
#define difftime(end, start) _difftime64((end), (start))
#define mktime(from) _mktime64(from)
#define gmtime(from) _gmtime64(from)
#define localtime(from) _localtime64(from)
#define ctime(from) _ctime64(from)
#define timespec_get(to, base) _timespec64_get((to), (base))
#endif
