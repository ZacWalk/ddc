#include "util.h"

#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#else
#include <sys/stat.h>
#endif

#define ARENA_MIN_BLOCK (256 * 1024)
#define ARENA_ALIGN 16

int read_file_identity(const char* path, unsigned long long* device, unsigned long long* number)
{
#ifdef _WIN32
	BY_HANDLE_FILE_INFORMATION information;
	HANDLE handle = CreateFileA(path, 0, FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE, NULL, OPEN_EXISTING,
	                            FILE_ATTRIBUTE_NORMAL, NULL);
	int ok;
	if (handle == INVALID_HANDLE_VALUE) return 0;
	ok = GetFileInformationByHandle(handle, &information) != 0;
	CloseHandle(handle);
	if (!ok) return 0;
	*device = information.dwVolumeSerialNumber;
	*number = ((unsigned long long)information.nFileIndexHigh << 32) | information.nFileIndexLow;
#else
	struct stat information;
	if (stat(path, &information) != 0) return 0;
	*device = (unsigned long long)information.st_dev;
	*number = (unsigned long long)information.st_ino;
#endif
	return 1;
}

void arena_init(Arena* arena)
{
	arena->head = NULL;
}

static void arena_add_block(Arena* arena, size_t minimum)
{
	size_t capacity = ARENA_MIN_BLOCK;
	ArenaBlock* block;
	char* memory;
	while (capacity < minimum)
	{
		if (capacity > (size_t)-1 / 2)
		{
			capacity = minimum;
			break;
		}
		capacity *= 2;
	}
	block = (ArenaBlock*)xmalloc(sizeof(ArenaBlock));
	block->memory = NULL;
	block->capacity = 0;
	block->used = 0;
	block->next = arena->head;
	arena->head = block;
	memory = (char*)xmalloc(capacity);
	block->memory = memory;
	block->capacity = capacity;
}

void* arena_alloc(Arena* arena, size_t size)
{
	ArenaBlock* block;
	size_t aligned = (size + (ARENA_ALIGN - 1)) & ~((size_t)(ARENA_ALIGN - 1));
	void* result;
	if (aligned == 0) aligned = ARENA_ALIGN;
	if (arena->head == NULL || arena->head->used + aligned > arena->head->capacity)
	{
		arena_add_block(arena, aligned);
	}
	block = arena->head;
	result = block->memory + block->used;
	block->used += aligned;
	memset(result, 0, aligned);
	return result;
}

char* arena_strndup(Arena* arena, const char* text, size_t length)
{
	char* copy = (char*)arena_alloc(arena, length + 1);
	if (length != 0) memcpy(copy, text, length);
	copy[length] = '\0';
	return copy;
}

char* arena_strdup(Arena* arena, const char* text)
{
	return arena_strndup(arena, text, strlen(text));
}

void arena_free(Arena* arena)
{
	ArenaBlock* block = arena->head;
	while (block != NULL)
	{
		ArenaBlock* next = block->next;
		free(block->memory);
		free(block);
		block = next;
	}
	arena->head = NULL;
}

void intvec_init(IntVec* vec)
{
	vec->data = NULL;
	vec->count = 0;
	vec->capacity = 0;
}

void intvec_reserve(IntVec* vec, int capacity)
{
	int next_capacity;
	if (capacity <= vec->capacity) return;
	next_capacity = vec->capacity == 0 ? 8 : vec->capacity;
	while (next_capacity < capacity)
	{
		next_capacity = next_capacity > INT_MAX / 2 ? capacity : next_capacity * 2;
	}
	if ((size_t)next_capacity > (size_t)-1 / sizeof(int)) fatal("integer vector is too large");
	vec->data = (int*)xrealloc(vec->data, (size_t)next_capacity * sizeof(int));
	vec->capacity = next_capacity;
}

void intvec_push(IntVec* vec, int value)
{
	if (vec->count == INT_MAX) fatal("integer vector is too large");
	intvec_reserve(vec, vec->count + 1);
	/* NOLINTNEXTLINE(clang-analyzer-security.ArrayBound): intvec_reserve made room for count + 1 */
	vec->data[vec->count] = value;
	vec->count += 1;
}

void intvec_clear(IntVec* vec)
{
	vec->count = 0;
}

void intvec_free(IntVec* vec)
{
	free(vec->data);
	vec->data = NULL;
	vec->count = 0;
	vec->capacity = 0;
}

int intvec_contains(const IntVec* vec, int value)
{
	int index;
	for (index = 0; index < vec->count; index += 1)
	{
		if (vec->data[index] == value) return 1;
	}
	return 0;
}

void intvec_push_unique(IntVec* vec, int value)
{
	if (!intvec_contains(vec, value)) intvec_push(vec, value);
}

void intvec_remove_at(IntVec* vec, int index)
{
	int cursor;
	for (cursor = index; cursor + 1 < vec->count; cursor += 1)
	{
		vec->data[cursor] = vec->data[cursor + 1];
	}
	if (vec->count > index) vec->count -= 1;
}

void ptrvec_init(PtrVec* vec)
{
	vec->data = NULL;
	vec->count = 0;
	vec->capacity = 0;
}

void ptrvec_push(PtrVec* vec, void* value)
{
	if (vec->count == INT_MAX) fatal("pointer vector is too large");
	if (vec->count + 1 > vec->capacity)
	{
		int next_capacity = vec->capacity == 0 ? 8 : vec->capacity;
		while (next_capacity < vec->count + 1)
		{
			next_capacity = next_capacity > INT_MAX / 2 ? vec->count + 1 : next_capacity * 2;
		}
		if ((size_t)next_capacity > (size_t)-1 / sizeof(void*)) fatal("pointer vector is too large");
		vec->data = (void**)xrealloc(vec->data, (size_t)next_capacity * sizeof(void*));
		vec->capacity = next_capacity;
	}
	/* NOLINTNEXTLINE(clang-analyzer-security.ArrayBound): growth above made room for count + 1 */
	vec->data[vec->count] = value;
	vec->count += 1;
}

void ptrvec_clear(PtrVec* vec)
{
	vec->count = 0;
}

void ptrvec_free(PtrVec* vec)
{
	free(vec->data);
	vec->data = NULL;
	vec->count = 0;
	vec->capacity = 0;
}

void sb_init(StrBuf* buffer)
{
	buffer->data = NULL;
	buffer->count = 0;
	buffer->capacity = 0;
}

static void sb_reserve(StrBuf* buffer, size_t needed)
{
	size_t required;
	size_t next_capacity;
	if (needed > (size_t)-1 - buffer->count - 1) fatal("string buffer is too large");
	required = buffer->count + needed + 1;
	if (required <= buffer->capacity) return;
	next_capacity = buffer->capacity == 0 ? 256 : buffer->capacity;
	while (next_capacity < required)
	{
		next_capacity = next_capacity > (size_t)-1 / 2 ? required : next_capacity * 2;
	}
	buffer->data = (char*)xrealloc(buffer->data, next_capacity);
	buffer->capacity = next_capacity;
}

void sb_addch(StrBuf* buffer, char value)
{
	sb_reserve(buffer, 1);
	buffer->data[buffer->count] = value;
	buffer->count += 1;
	buffer->data[buffer->count] = '\0';
}

void sb_addn(StrBuf* buffer, const char* text, size_t length)
{
	sb_reserve(buffer, length);
	memcpy(buffer->data + buffer->count, text, length);
	buffer->count += length;
	buffer->data[buffer->count] = '\0';
}

void sb_add(StrBuf* buffer, const char* text)
{
	sb_addn(buffer, text, strlen(text));
}

void sb_addf(StrBuf* buffer, const char* format, ...)
{
	va_list arguments;
	va_list retry;
	int needed;
	va_start(arguments, format);
	va_copy(retry, arguments);
	needed = vsnprintf(NULL, 0, format, arguments);
	va_end(arguments);
	if (needed > 0)
	{
		sb_reserve(buffer, (size_t)needed);
		vsnprintf(buffer->data + buffer->count, (size_t)needed + 1, format, retry);
		buffer->count += (size_t)needed;
	}
	va_end(retry);
}

void sb_clear(StrBuf* buffer)
{
	buffer->count = 0;
	if (buffer->data != NULL) buffer->data[0] = '\0';
}

void sb_free(StrBuf* buffer)
{
	free(buffer->data);
	buffer->data = NULL;
	buffer->count = 0;
	buffer->capacity = 0;
}

static OomJump* oom_handler = NULL;
static size_t oom_fail_countdown = 0;

OomJump* util_set_oom_handler(OomJump* handler)
{
	OomJump* previous = oom_handler;
	oom_handler = handler;
	return previous;
}

void util_fail_allocation_after(size_t allocations)
{
	oom_fail_countdown = allocations;
}

static int should_fail_allocation(void)
{
	if (oom_fail_countdown == 0) return 0;
	oom_fail_countdown -= 1;
	return oom_fail_countdown == 0;
}

void* xmalloc(size_t size)
{
	void* result = should_fail_allocation() ? NULL : malloc(size != 0 ? size : 1);
	if (result == NULL) fatal("out of memory allocating %zu bytes", size);
	return result;
}

void* xcalloc(size_t count, size_t size)
{
	void* result = should_fail_allocation() ? NULL : calloc(count != 0 ? count : 1, size != 0 ? size : 1);
	if (result == NULL) fatal("out of memory allocating %zu elements", count);
	return result;
}

void* xrealloc(void* pointer, size_t size)
{
	void* result = should_fail_allocation() ? NULL : realloc(pointer, size != 0 ? size : 1);
	if (result == NULL) fatal("out of memory reallocating %zu bytes", size);
	return result;
}

char* read_entire_file(const char* path, size_t* length_out)
{
	FILE* stream = fopen(path, "rb");
	long size;
	char* buffer;
	size_t got;
	if (stream == NULL) return NULL;
	fseek(stream, 0, SEEK_END);
	size = ftell(stream);
	fseek(stream, 0, SEEK_SET);
	if (size < 0)
	{
		fclose(stream);
		return NULL;
	}
	buffer = (char*)xmalloc((size_t)size + 1);
	got = fread(buffer, 1, (size_t)size, stream);
	fclose(stream);
	/* NOLINTNEXTLINE(clang-analyzer-security.ArrayBound): fread reads at most size, and buffer holds size + 1 */
	buffer[got] = '\0';
	if (length_out != NULL) *length_out = got;
	return buffer;
}

int write_entire_file(const char* path, const char* data, size_t length)
{
	FILE* stream = fopen(path, "wb");
	size_t written;
	if (stream == NULL) return 0;
	written = length != 0 ? fwrite(data, 1, length, stream) : 0;
	fclose(stream);
	return written == length;
}

void fatal(const char* format, ...)
{
	va_list arguments;
	if (oom_handler != NULL) longjmp(oom_handler->env, 1);
	va_start(arguments, format);
	fprintf(stderr, "ddc: fatal: ");
	vfprintf(stderr, format, arguments);
	fprintf(stderr, "\n");
	va_end(arguments);
	exit(70);
}

uint32_t next_power_of_two(uint32_t value)
{
	uint32_t result = 1;
	while (result < value) result <<= 1;
	return result;
}

uint32_t hash_mix(uint32_t accumulator, uint32_t value)
{
	accumulator ^= value + 0x9e3779b9u + (accumulator << 6) + (accumulator >> 2);
	return accumulator;
}

uint32_t hash_bytes(const void* data, size_t length, uint32_t seed)
{
	const unsigned char* bytes = (const unsigned char*)data;
	uint32_t hash = seed ^ 2166136261u;
	size_t index;
	for (index = 0; index < length; index += 1)
	{
		hash ^= bytes[index];
		hash *= 16777619u;
	}
	return hash;
}
