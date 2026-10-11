/* The frame argument is 0: longjmp restores the registers and does not unwind,
   so it runs no __finally blocks in C compiled by another compiler. */
#ifndef _DDC_SETJMP_H
#define _DDC_SETJMP_H
typedef struct { _Alignas(16) unsigned long long _part[2]; } _JBTYPE;
typedef _JBTYPE jmp_buf[16];
int _setjmp(_JBTYPE* buffer, void* frame);
_Noreturn void longjmp(_JBTYPE* buffer, int value);
#define setjmp(buffer) _setjmp((buffer), (void*)0)
#endif
