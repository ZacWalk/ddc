#ifndef _DDC_STDLIB_H
#define _DDC_STDLIB_H
#include <stddef.h>
#define EXIT_SUCCESS 0
#define EXIT_FAILURE 1
#define RAND_MAX 0x7fff
typedef struct { int quot; int rem; } div_t;
typedef struct { long quot; long rem; } ldiv_t;
typedef struct { long long quot; long long rem; } lldiv_t;
void* malloc(size_t size);
void* calloc(size_t count, size_t size);
void* realloc(void* block, size_t size);
void free(void* block);
void* _aligned_malloc(size_t size, size_t alignment);
void _aligned_free(void* block);
_Noreturn void abort(void);
_Noreturn void exit(int code);
_Noreturn void _exit(int code);
_Noreturn void _Exit(int code);
int atexit(void (*function)(void));
int system(const char* command);
char* getenv(const char* name);
double atof(const char* text);
int atoi(const char* text);
long atol(const char* text);
long long atoll(const char* text);
double strtod(const char* text, char** end);
float strtof(const char* text, char** end);
long strtol(const char* text, char** end, int base);
long long strtoll(const char* text, char** end, int base);
unsigned long strtoul(const char* text, char** end, int base);
unsigned long long strtoull(const char* text, char** end, int base);
int rand(void);
void srand(unsigned int seed);
void qsort(void* base, size_t count, size_t size, int (*compare)(const void*, const void*));
void* bsearch(const void* key, const void* base, size_t count, size_t size, int (*compare)(const void*, const void*));
int abs(int value);
long labs(long value);
long long llabs(long long value);
div_t div(int numerator, int denominator);
ldiv_t ldiv(long numerator, long denominator);
lldiv_t lldiv(long long numerator, long long denominator);
#define _WRITE_ABORT_MSG 1
#define _CALL_REPORTFAULT 2
#define _OUT_TO_DEFAULT 0
#define _OUT_TO_STDERR 1
#define _OUT_TO_MSGBOX 2
typedef void (*_invalid_parameter_handler)(const wchar_t*, const wchar_t*, const wchar_t*, unsigned int,
                                           unsigned long long);
unsigned int _set_abort_behavior(unsigned int flags, unsigned int mask);
int _set_error_mode(int mode);
_invalid_parameter_handler _set_invalid_parameter_handler(_invalid_parameter_handler handler);
#endif
