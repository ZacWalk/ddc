/* Every argument takes one 8-byte slot; one that is not 1, 2, 4 or 8 bytes is
   passed as its address. */
#ifndef _DDC_STDARG_H
#define _DDC_STDARG_H
typedef char* va_list;
#if __STDC_VERSION__ >= 202311L
#define va_start(list, ...) ((void)((list) = __args(__VA_ARGS__)))
#else
#define va_start(list, last) ((void)((list) = __args(last)))
#endif
#define va_arg(list, type) \
	(*(type*)(sizeof(type) > 8 || (sizeof(type) & (sizeof(type) - 1)) != 0 \
	              ? *(void**)(((list) += 8) - 8) \
	              : (void*)(((list) += 8) - 8)))
#define va_copy(to, from) ((void)((to) = (from)))
#define va_end(list) ((void)((list) = 0))
#endif
