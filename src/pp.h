/* C preprocessor.

   Operates on the token stream the lexer produces rather than on raw text, so
   macro bodies and arguments are already tokenised. The result is a new token
   stream with directives removed and macros expanded, which the parser consumes
   without knowing the preprocessor exists.

   Diagnostics from included files work because every SourceFile is registered
   with the Diagnostics object at a distinct base offset, so a token's offset
   still identifies its position uniquely. */
#ifndef DDC_PP_H
#define DDC_PP_H

#include "diag.h"
#include "lex.h"
#include "util.h"

typedef struct {
    const char **paths; /* -I directories, searched in order */
    int count;
} IncludePaths;

/* Expands input from lex_preprocessing_file into out, validating surviving
   numeric tokens as C literals. Returns 0 when an error was reported. The primary
   source file is needed to resolve quoted includes relative to it. #pragma once
   identities and macros are scoped to this call. #line mappings are retained on
   each physical SourceFile for diagnostic rendering, never by moving offsets. */
int pp_run(TokenStream *input, SourceFile *primary, Diagnostics *diagnostics, Arena *arena,
           const LangOptions *options, const IncludePaths *includes, TokenStream *out);

#endif
