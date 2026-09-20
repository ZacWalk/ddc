/* Small utility layer: arena allocation, growable vectors, string building and
   file IO, kept to the source subset AGENTS.md sets out. */
#ifndef DDC_UTIL_H
#define DDC_UTIL_H

#include <setjmp.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

typedef struct ArenaBlock ArenaBlock;

struct ArenaBlock
{
	ArenaBlock* next;
	size_t capacity;
	size_t used;
	char* memory;
};

typedef struct
{
	ArenaBlock* head;
} Arena;

void arena_init(Arena* arena);
void* arena_alloc(Arena* arena, size_t size);
char* arena_strndup(Arena* arena, const char* text, size_t length);
char* arena_strdup(Arena* arena, const char* text);
void arena_free(Arena* arena);

/* Growable array of 32-bit identifiers. The IR, e-graph and register allocator
   all address entities by index, so this covers most containers in the code. */
typedef struct
{
	int* data;
	int count;
	int capacity;
} IntVec;

void intvec_init(IntVec* vec);
void intvec_push(IntVec* vec, int value);
void intvec_reserve(IntVec* vec, int capacity);
void intvec_clear(IntVec* vec);
void intvec_free(IntVec* vec);
int intvec_contains(const IntVec* vec, int value);
void intvec_push_unique(IntVec* vec, int value);
void intvec_remove_at(IntVec* vec, int index);

typedef struct
{
	void** data;
	int count;
	int capacity;
} PtrVec;

void ptrvec_init(PtrVec* vec);
void ptrvec_push(PtrVec* vec, void* value);
void ptrvec_clear(PtrVec* vec);
void ptrvec_free(PtrVec* vec);

/* Dynamically sized text buffer used for assembly output and message building. */
typedef struct
{
	char* data;
	size_t count;
	size_t capacity;
} StrBuf;

void sb_init(StrBuf* buffer);
void sb_addch(StrBuf* buffer, char value);
void sb_add(StrBuf* buffer, const char* text);
void sb_addn(StrBuf* buffer, const char* text, size_t length);
void sb_addf(StrBuf* buffer, const char* format, ...);
void sb_clear(StrBuf* buffer);
void sb_free(StrBuf* buffer);

void* xmalloc(size_t size);
void* xcalloc(size_t count, size_t size);
void* xrealloc(void* pointer, size_t size);
void xfree(void* pointer);
/* Host paths inside the compiler use UTF-8. */
FILE* open_path(const char* path, const char* mode);
int remove_path(const char* path);
#ifdef _WIN32
wchar_t* wide_from_utf8(const char* text);
char* utf8_from_wide(const wchar_t* text);
#endif
/* The caller owns the returned CRT allocation. On failure errno describes why. */
char* read_entire_file(const char* path, size_t* length_out);
int write_entire_file(const char* path, const char* data, size_t length);
/* OS file identity, not spelling: aliases, links and relative paths to the
   same physical file compare equal. Returns 0 if the identity cannot be read. */
int read_file_identity(const char* path, unsigned long long* device, unsigned long long* number);
_Noreturn void fatal(const char* format, ...);

typedef struct
{
	jmp_buf env;
} OomJump;

/* Installs an out-of-memory recovery handler and returns the previous one.
   While non-NULL, allocation failure longjmps instead of calling exit(70). */
OomJump* util_set_oom_handler(OomJump* handler);
/* During one library compilation, all compiler heap allocations belong to
   this scope and must be released with xfree. Ending it also frees any
   temporaries skipped by the OOM jump. */
void util_begin_allocations(void);
void util_end_allocations(void);
/* Test fault injection: fails the Nth subsequent xmalloc, xcalloc or xrealloc
   call (1 fails the very next allocation); 0 disables fault injection. */
void util_fail_allocation_after(size_t allocations);

/* Rounds up to the next power of two, used for hash table growth. */
uint32_t next_power_of_two(uint32_t value);
uint32_t hash_bytes(const void* data, size_t length, uint32_t seed);
uint32_t hash_mix(uint32_t accumulator, uint32_t value);

#endif
