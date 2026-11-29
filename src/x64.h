/* x86-64 backend for the Windows x64 ABI.

   The backend works directly on the SSA IR: phis are resolved into parallel
   copies on split edges, address expressions are selected into memory operands
   and LEAs, comparisons into the branches that test them, and live ranges with
   holes track the selected operands over a block layout that keeps loops
   together. Registers are assigned by a clobber-aware linear scan that follows
   copy-saving hints and spills by loop-weighted use, and MASM compatible Intel
   assembly is emitted for ml64, or a COFF object directly. */
#ifndef DDC_X64_H
#define DDC_X64_H

#include "ast.h"
#include "diag.h"
#include "ir.h"

typedef struct
{
	int enable_avx2;    /* reserved: vectorisation is not implemented yet */
	int frame_pointers; /* reserved: ddc always keeps an rbp frame today */
} X64Options;

/* Generates assembly for the module and appends it to `out`. */
int x64_generate(IrModule* module, TranslationUnit* unit, Diagnostics* diagnostics, StrBuf* out);
/* Experimental direct COFF path. Unsupported IR is diagnosed, never routed to MASM. */
int x64_generate_object(IrModule* module, TranslationUnit* unit, Diagnostics* diagnostics, StrBuf* out);

#endif
