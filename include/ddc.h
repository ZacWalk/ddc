/* ddc as a library: compiles C for 16-bit DOS into a .COM or MZ .EXE image in
   memory.

   It opens no files and starts no processes. Every source, the translation
   units and what they #include, comes from the caller through ddc_sources, and
   the image and the diagnostics come back in one ddc_dos_result, a block from
   the caller's allocator. Its interface speaks dd.h's shared vocabulary:
   strings and bytes as dd_string and dd_view_u8, memory as a dd_allocator,
   failures as a dd_status with a dd_error. A process may compile any number of
   times; one compilation runs at a time. docs/dos.md describes the target and
   what it accepts. */
#ifndef DDC_H
#define DDC_H

#include "dd.h"

#ifdef __cplusplus
extern "C"
{
#endif

/* Where the sources come from. `load` finds the file `path` names, which is
   followed by a zero byte: it sets *bytes to the file's contents and returns
   DD_OK, or returns DD_NOT_FOUND when there is no such file. Any other status
   stops the compilation, which returns it with the words `load` put in *error.
   The bytes are copied before `load` is called again, so one buffer may serve
   every file. A translation unit is asked for by the name it was given; an
   #include "name" is looked for beside the including file, then in each
   include directory, then as written, and <name> skips the first of those.
   Candidates are joined with '/'. #pragma once compares names after folding
   ASCII case and slashes and removing redundant separators and '.' components. */
typedef struct ddc_sources
{
	dd_status (*load)(void* ctx, const dd_string* path, dd_view_u8* bytes, dd_error* error);
	void* ctx;
} ddc_sources;

typedef enum ddc_cpu
{
	DDC_CPU_8086 = 0, /* the 8086's instructions only */
	DDC_CPU_386 = 1   /* a 386's: still 16-bit code, with more to say it with */
} ddc_cpu;

typedef enum ddc_dos_format
{
	DDC_DOS_COM = 0, /* tiny model: code, data and stack in one 64 KiB segment, loaded at 100h */
	DDC_DOS_EXE = 1  /* small model: separate 64 KiB code and data segments, MZ executable */
} ddc_dos_format;

/* What the command line says. The views are read during the call alone. */
typedef struct ddc_dos_options
{
	dd_view_string include_dirs;
	dd_view_string defines;  /* NAME or NAME=VALUE, as -D spells them */
	dd_view_string warnings; /* -W arguments without the -W: "all", "error", "no-unused" */
	bool suppress_warnings;  /* -w */
	int32_t optimisation;    /* 0 to 3; 2 unless set */
	ddc_cpu cpu;
	ddc_dos_format format;
	int32_t standard;    /* 11, 17 or 23; 23 unless set */
	bool defer;          /* the defer statement, as -fdefer enables it */
	uint32_t stack_size; /* bytes of stack above the program; 2048 unless set, or when 0 */
	bool emit_ir;        /* stop once the IR is optimised and return it in ddc_dos_result.ir, linking nothing */
} ddc_dos_options;

typedef struct ddc_function
{
	dd_string name;
	uint32_t address; /* its offset in the code segment: from 100h in a .COM, from 0 in an .EXE */
	uint32_t size;
} ddc_function;

typedef struct ddc_view_function
{
	const ddc_function* p;
	size_t len;
} ddc_view_function;

/* One packed block: everything it points at is inside it, and every string in
   it is followed by a zero byte. */
typedef struct ddc_dos_result
{
	size_t block_size; /* the block's size, which ddc_dos_result_free gives back */
	dd_view_u8 image;  /* the .COM (loaded at 100h) or MZ .EXE image; empty when nothing was linked */
	uint32_t code_size;
	uint32_t data_size;
	uint32_t bss_size;           /* storage the startup zeroes, above the image */
	uint32_t stack_top;          /* where the stack starts, at the top of what the program keeps */
	ddc_view_function functions; /* the functions kept, in address order */
	dd_string diagnostics;       /* as ddc prints them: file(line,column): severity: message */
	dd_string diagnostics_json;  /* one JSON object a line; docs/diagnostics.md has the format */
	dd_string ir;                /* with emit_ir, the optimised IR of every translation unit; otherwise empty */
	uint32_t error_count;
	uint32_t warning_count;
} ddc_dos_result;

void ddc_dos_options_init(ddc_dos_options* options);

/* Compiles each of `units` as a translation unit and links them with the DOS
   runtime; options may be null for the defaults. *result is set to a result
   from `alloc` - the image, or the IR, and the diagnostics - or to null when
   none could be made, and is to be freed with ddc_dos_result_free whatever the
   status. Returns:

   DD_OK               it built; the diagnostics hold its warnings
   DD_MALFORMED        the program has errors, the first of them in *error
   DD_NOT_FOUND        `sources` has no file of a translation unit's name
   DD_INVALID_ARGUMENT no units, an invalid argument, or a recursive call
   DD_NO_MEMORY        ddc's working memory, or alloc, ran out
   another             what `sources->load` returned, with its words

   *error, which may be null, is written only when the status is not DD_OK.
   Calls must be serialized by the caller; neither callback may reenter the compiler. */
dd_status ddc_dos_compile(const dd_view_string* units, const ddc_sources* sources, const ddc_dos_options* options,
                          const dd_allocator* alloc, ddc_dos_result** result, dd_error* error);

/* Gives the result back to the allocator it came from. Null is ignored. */
void ddc_dos_result_free(ddc_dos_result* result, const dd_allocator* alloc);

#ifdef __cplusplus
}
#endif

#endif
