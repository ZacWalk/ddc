/* The headers ddc supplies for Windows programs: the C library, the parts of the
   Windows SDK its own sources and tests use, and the x64 intrinsics. Their text
   is crt/, which the build compiles into the compiler, so that ddc.exe needs no
   files beside it. */
#ifndef DDC_CRT_H
#define DDC_CRT_H

#include <stddef.h>

typedef struct
{
	const char* name;
	const char* const* lines; /* ends with NULL */
} CrtHeader;

/* Ends with a NULL name. Generated from crt/ by cmake/embed_headers.cmake. */
extern const CrtHeader crt_headers[];

/* The text of a header, from xmalloc, or NULL when ddc supplies none of that
   name. As on Windows, case does not matter. */
char* crt_header(const char* name, size_t* length);

#endif
