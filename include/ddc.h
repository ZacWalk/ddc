/* ddc as a library: compiles C for 16-bit DOS into a .COM image in memory.

   It opens no files and starts no processes. Every source, the translation
   units and what they #include, comes from the caller through DdcSources, and
   the image and the diagnostics come back in a DdcDosResult. A process may
   compile any number of times; one compilation runs at a time.
   docs/dos.md describes the target and what it accepts. */
#ifndef DDC_H
#define DDC_H

#include <stddef.h>

#ifdef __cplusplus
extern "C"
{
#endif

typedef struct DdcSources DdcSources;

/* `load` returns non-zero and the file's bytes when `path` names a file. The
   bytes are copied before `load` is called again, so one buffer may serve
   every file. A translation unit is asked for by the name it was given; an
   #include "name" is looked for beside the including file, then in each
   include directory, then as written, and <name> skips the first of those.
   Candidates are joined with '/'. A caller embeds this as the first member of
   its own structure to carry state. */
struct DdcSources
{
	int (*load)(DdcSources* self, const char* path, const void** bytes, size_t* size);
};

typedef enum
{
	DDC_CPU_8086 = 0, /* the 8086's instructions only */
	DDC_CPU_386 = 1   /* a 386's: still 16-bit code, with more to say it with */
} DdcCpu;

typedef enum
{
	DDC_DOS_COM = 0, /* tiny model: code, data and stack in one 64 KiB segment, loaded at 100h */
	DDC_DOS_EXE = 1  /* small model: separate 64 KiB code and data segments, MZ executable */
} DdcDosFormat;

typedef struct
{
	const char* const* include_dirs;
	int include_dir_count;
	const char* const* defines; /* NAME or NAME=VALUE, as -D spells them */
	int define_count;
	const char* const* warnings; /* -W arguments without the -W: "all", "error", "no-unused" */
	int warning_count;
	int suppress_warnings; /* -w */
	int optimisation;      /* 0 to 3; 2 unless set */
	DdcCpu cpu;
	DdcDosFormat format;
	int standard;   /* 11, 17 or 23; 23 unless set */
	int defer;      /* the defer statement, as -fdefer enables it */
	int stack_size; /* bytes of stack above the program; 2048 unless set */
	int emit_ir;    /* stop once the IR is optimised and return it in DdcDosResult.ir, linking nothing */
} DdcDosOptions;

typedef struct
{
	const char* name;
	int address; /* its offset in the code segment: from 100h in a .COM, from 0 in an .EXE */
	int size;
} DdcFunction;

typedef struct
{
	int ok;
	unsigned char* image; /* the .COM (loaded at 100h) or MZ .EXE image */
	size_t image_size;
	int code_size;
	int data_size;
	int bss_size;                 /* storage the startup zeroes, above the image */
	int stack_top;                /* where the stack starts, at the top of what the program keeps */
	const DdcFunction* functions; /* the functions kept, in address order */
	int function_count;
	char* diagnostics;      /* as ddc prints them: file(line,column): severity: message */
	char* diagnostics_json; /* one JSON object a line; docs/diagnostics.md has the format */
	int error_count;
	int warning_count;
	char* ir; /* with emit_ir, the optimised IR of every translation unit; otherwise NULL */
} DdcDosResult;

void ddc_dos_options_init(DdcDosOptions* options);

/* Compiles each named source as a translation unit and links them with the
   DOS runtime. Returns result->ok; whatever the outcome, the result is to be
   freed. */
int ddc_dos_compile(const char* const* sources, int source_count, DdcSources* files, const DdcDosOptions* options,
                    DdcDosResult* result);

void ddc_dos_result_free(DdcDosResult* result);

#ifdef __cplusplus
}
#endif

#endif
