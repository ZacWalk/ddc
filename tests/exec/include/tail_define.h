/* Deliberately ends with a #define and nothing after it. The EOF token the
   lexer appends does not start a line, so it must be excluded from the macro
   body explicitly; a body holding EOF ends the translation unit at the first
   use of the macro. */
int tail_helper(int value);

#define TAIL_VALUE 91
#define TAIL_ADD(a, b) ((a) + (b))
