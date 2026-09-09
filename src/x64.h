/* x86-64 backend for the Windows x64 ABI.

   The backend works directly on the SSA IR: phis are resolved into parallel
   copies on split edges, live intervals are built over a linear block layout,
   registers are assigned with a clobber-aware linear scan, and MASM compatible
   Intel assembly is emitted for ml64. */
#ifndef DDC_X64_H
#define DDC_X64_H

#include "ast.h"
#include "diag.h"
#include "ir.h"

typedef struct {
    int enable_avx2;    /* reserved: vectorisation is not implemented yet */
    int frame_pointers; /* reserved: ddc always keeps an rbp frame today */
} X64Options;

/* Generates assembly for the module and appends it to `out`. */
int x64_generate(IrModule *module, TranslationUnit *unit, Diagnostics *diagnostics, StrBuf *out);

#endif
