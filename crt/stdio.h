#ifndef _DDC_STDIO_H
#define _DDC_STDIO_H
#include <stdarg.h>
#include <stddef.h>
typedef struct _iobuf { void* _Placeholder; } FILE;
typedef long long fpos_t;
FILE* __acrt_iob_func(unsigned int index);
#define stdin (__acrt_iob_func(0))
#define stdout (__acrt_iob_func(1))
#define stderr (__acrt_iob_func(2))
#define EOF (-1)
#define BUFSIZ 512
#define FILENAME_MAX 260
#define FOPEN_MAX 20
#define L_tmpnam 260
#define TMP_MAX 2147483647
#define SEEK_SET 0
#define SEEK_CUR 1
#define SEEK_END 2
#define _IOFBF 0
#define _IOLBF 0x40
#define _IONBF 4
int printf(const char* format, ...);
int fprintf(FILE* file, const char* format, ...);
int sprintf(char* to, const char* format, ...);
int snprintf(char* to, size_t size, const char* format, ...);
int vprintf(const char* format, va_list list);
int vfprintf(FILE* file, const char* format, va_list list);
int vsprintf(char* to, const char* format, va_list list);
int vsnprintf(char* to, size_t size, const char* format, va_list list);
int scanf(const char* format, ...);
int fscanf(FILE* file, const char* format, ...);
int sscanf(const char* text, const char* format, ...);
FILE* fopen(const char* name, const char* mode);
FILE* freopen(const char* name, const char* mode, FILE* file);
FILE* tmpfile(void);
FILE* _wfopen(const wchar_t* name, const wchar_t* mode);
int fclose(FILE* file);
int fflush(FILE* file);
int setvbuf(FILE* file, char* buffer, int mode, size_t size);
void setbuf(FILE* file, char* buffer);
size_t fread(void* to, size_t size, size_t count, FILE* file);
size_t fwrite(const void* from, size_t size, size_t count, FILE* file);
int fseek(FILE* file, long offset, int origin);
long ftell(FILE* file);
int _fseeki64(FILE* file, long long offset, int origin);
long long _ftelli64(FILE* file);
int fgetpos(FILE* file, fpos_t* position);
int fsetpos(FILE* file, const fpos_t* position);
void rewind(FILE* file);
int feof(FILE* file);
int ferror(FILE* file);
void clearerr(FILE* file);
int fgetc(FILE* file);
int getc(FILE* file);
int getchar(void);
int ungetc(int c, FILE* file);
char* fgets(char* to, int size, FILE* file);
int fputc(int c, FILE* file);
int putc(int c, FILE* file);
int putchar(int c);
int fputs(const char* text, FILE* file);
int puts(const char* text);
void perror(const char* text);
int remove(const char* name);
int rename(const char* from, const char* to);
char* tmpnam(char* to);
int _wremove(const wchar_t* name);
int _fileno(FILE* file);
#endif
