#ifndef DDC_PARSE_H
#define DDC_PARSE_H

#include "ast.h"
#include "diag.h"
#include "lex.h"

/* Parses a whole translation unit into typed AST. Returns 1 on success. */
int parse_translation_unit(TokenStream *tokens, Diagnostics *diagnostics, Arena *arena,
                           TranslationUnit *unit);

#endif
