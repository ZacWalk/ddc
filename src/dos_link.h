/* The DOS object model and linker. A translation unit becomes a DosObject: an
   atom of code or data per function and per object, each carrying the
   relocations that name other symbols. The linker resolves them across objects
   and the runtime, keeps only what the startup can reach, and lays out a .COM:
   code at 100h, then data, with zeroed storage and the stack above the image.
   docs/dos.md describes the result. */
#ifndef DDC_DOS_LINK_H
#define DDC_DOS_LINK_H

#include "diag.h"
#include "i86_encode.h"
#include "util.h"

typedef enum
{
	DOS_TEXT = 0,
	DOS_DATA,
	DOS_BSS
} DosSection;

typedef struct
{
	int offset;
	int kind; /* I86FixupKind */
	int symbol;
	int addend;
} DosReloc;

typedef struct
{
	int symbol; /* the symbol this atom defines */
	int section;
	int align;
	StrBuf bytes; /* code or data; empty for storage that starts zeroed */
	int size;
	DosReloc* relocs;
	int reloc_count;
	int reloc_capacity;
	/* Settled by the linker. */
	int reachable;
	int address;
} DosAtom;

typedef struct
{
	const char* name;
	int atom;     /* the atom this object defines it with, or -1 */
	int is_local; /* static: visible only inside this object */
} DosSymbol;

typedef struct
{
	Arena arena;
	DosAtom* atoms;
	int atom_count;
	int atom_capacity;
	DosSymbol* symbols;
	int symbol_count;
	int symbol_capacity;
} DosObject;

void dos_object_init(DosObject* object);
void dos_object_free(DosObject* object);
/* The symbol called `name` in this object, added as a reference when new. */
int dos_object_symbol(DosObject* object, const char* name);
/* Defines `name` with a new atom and returns the atom. */
int dos_object_define(DosObject* object, const char* name, DosSection section, int is_local, int align);
void dos_atom_relocate(DosObject* object, int atom, int offset, int kind, const char* symbol, int addend);
/* Adds an assembled routine as a code atom, its fixups as relocations. */
int dos_object_add_code(DosObject* object, const char* name, int is_local, const StrBuf* code, const I86Asm* assembler);

/* The runtime every program links against: the startup, the INT thunks and the
   arithmetic helpers, built afresh for the instruction set and format in use. */
void dos_runtime_build(DosObject* object, I86Cpu cpu, int exe);

typedef struct
{
	int stack_size;
	int exe; /* 0: tiny-model .COM, 1: small-model MZ .EXE */
} DosLinkOptions;

typedef struct
{
	const char* name;
	int address; /* its offset in the program's segment */
	int size;
} DosFunctionSize;

typedef struct
{
	StrBuf image;
	int code_size;
	int data_size;
	int bss_size;
	int stack_top;
	DosFunctionSize* functions; /* the code that was kept, in address order */
	int function_count;
	Arena names; /* the functions' names */
} DosImage;

void dos_image_init(DosImage* image);
void dos_image_free(DosImage* image);

/* Links the objects and the runtime into a .COM image. Returns 0 after
   reporting why the program cannot be linked. */
int dos_link(DosObject** objects, int count, const DosLinkOptions* options, I86Cpu cpu, Diagnostics* diagnostics,
             DosImage* out);

#endif
