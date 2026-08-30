/* The machine a translation unit is compiled for: the C data model the type
   system lays out, and what lowering may assume about it. One target is
   selected at a time, before a translation unit is parsed; docs/design.md
   describes both. */
#ifndef DDC_TARGET_H
#define DDC_TARGET_H

typedef enum
{
	TARGET_WIN64 = 0, /* Windows x86-64, LLP64; the default */
	TARGET_DOS        /* 16-bit real-mode DOS, a tiny-model .COM */
} TargetKind;

typedef struct
{
	TargetKind kind;
	int int_size;
	int long_size;
	int pointer_size;
	int scalar_align; /* a scalar is aligned to its size, up to this */
	int max_align;    /* the strictest alignas the target can honour */
	int record_pack;  /* 0: members at their own alignment; n: at most n */
	int has_floating; /* floating-point arithmetic at run time */
} TargetModel;

/* Selects the target and re-lays the basic types for it. */
void target_select(TargetKind kind);
TargetKind target_kind(void);
const TargetModel* target_model(void);

#endif
