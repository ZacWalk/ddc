#ifndef _DDC_STDDEF_H
#define _DDC_STDDEF_H
typedef unsigned long long size_t;
typedef long long ptrdiff_t;
typedef unsigned short wchar_t;
typedef struct { _Alignas(16) char _bytes[16]; } max_align_t;
#define NULL ((void*)0)
#define offsetof(type, member) ((size_t)&((type*)0)->member)
#if __STDC_VERSION__ >= 202311L
typedef typeof(nullptr) nullptr_t;
#endif
#endif
