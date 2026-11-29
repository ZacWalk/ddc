/* The 16-bit DOS backend: instruction selection and register allocation for
   the 8086, from optimised SSA IR into the code and data atoms of a DosObject.
   docs/design.md#the-dos-backend describes it. */
#ifndef DDC_I86_H
#define DDC_I86_H

#include "ast.h"
#include "diag.h"
#include "dos_link.h"
#include "i86_encode.h"
#include "ir.h"

/* Generates every function and global object of a translation unit. Returns 0
   when a diagnostic was reported. */
int i86_generate(IrModule* module, TranslationUnit* unit, Diagnostics* diagnostics, I86Cpu cpu, DosObject* out);

#endif
