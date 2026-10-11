#ifndef _DDC_STRING_H
#define _DDC_STRING_H
#include <stddef.h>
void* memchr(const void* block, int c, size_t size);
int memcmp(const void* left, const void* right, size_t size);
void* memcpy(void* to, const void* from, size_t size);
void* memmove(void* to, const void* from, size_t size);
void* memset(void* block, int c, size_t size);
char* strcat(char* to, const char* from);
char* strchr(const char* text, int c);
int strcmp(const char* left, const char* right);
int strcoll(const char* left, const char* right);
char* strcpy(char* to, const char* from);
size_t strcspn(const char* text, const char* set);
char* strerror(int number);
size_t strlen(const char* text);
char* strncat(char* to, const char* from, size_t count);
int strncmp(const char* left, const char* right, size_t count);
char* strncpy(char* to, const char* from, size_t count);
size_t strnlen(const char* text, size_t size);
char* strpbrk(const char* text, const char* set);
char* strrchr(const char* text, int c);
size_t strspn(const char* text, const char* set);
char* strstr(const char* text, const char* find);
char* strtok(char* text, const char* set);
size_t strxfrm(char* to, const char* from, size_t count);
char* _strdup(const char* text);
int _stricmp(const char* left, const char* right);
int _strnicmp(const char* left, const char* right, size_t count);
#endif
