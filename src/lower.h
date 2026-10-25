#ifndef DDC_LOWER_H
#define DDC_LOWER_H

#include "ast.h"
#include "diag.h"
#include "ir.h"

/* Translates the typed AST into SSA IR. Returns 1 on success. */
int lower_translation_unit(TranslationUnit *unit, Diagnostics *diagnostics, Arena *arena,
                           IrModule *module);

#endif
