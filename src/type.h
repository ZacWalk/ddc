/* C type representation. Sizes follow the selected target's data model
   (target.h): LLP64 on Windows, where int and long are 32-bit and long long
   and pointers 64-bit, and on DOS 16-bit int and pointers with 32-bit long. */
#ifndef DDC_TYPE_H
#define DDC_TYPE_H

#include "util.h"

typedef enum
{
	TY_VOID = 0,
	TY_BOOL,
	TY_CHAR,
	TY_SCHAR,
	TY_UCHAR,
	TY_SHORT,
	TY_USHORT,
	TY_INT,
	TY_UINT,
	TY_LONG,
	TY_ULONG,
	TY_LLONG,
	TY_ULLONG,
	TY_FLOAT,
	TY_DOUBLE,
	TY_PTR,
	TY_ARRAY,
	TY_FUNC,
	TY_STRUCT,
	TY_UNION,
	TY_ENUM,
	TY_VECTOR, /* the opaque 128-, 256- and 512-bit vectors of the x64 intrinsics */
	TY_AUTO    /* placeholder for C23 `auto`, replaced by the initialiser's type */
} TypeKind;

typedef struct Type Type;
typedef struct Member Member;
typedef struct Param Param;

struct Member
{
	Member* next;
	Type* type;
	const char* name;
	int offset;
	int index;
	int align; /* alignas on the member, or 0 for the type's own alignment */
};

struct Param
{
	Param* next;
	Type* type;
	const char* name;
	int offset;                    /* source location of the parameter's name */
	unsigned char is_maybe_unused; /* [[maybe_unused]] on the parameter */
};

struct Type
{
	TypeKind kind;
	int size;
	int align;
	unsigned char is_unsigned;
	unsigned char is_const;
	unsigned char is_volatile;
	unsigned char is_complete;
	unsigned char is_variadic;
	unsigned char has_prototype;
	unsigned char has_fixed_underlying; /* C23 `enum E : T` */
	unsigned char awaits_enumerators;   /* `enum E : T;` seen, its list not yet */

	Type* base;       /* pointee, array element, or function return type */
	Type* underlying; /* TY_ENUM with a fixed underlying type: that type */
	long long length; /* array element count, -1 when unspecified */

	Param* params;
	int param_count;

	const char* tag;
	Member* members;
	int member_count;

	/* Each `const struct S`, or other variant of a record or enumeration, is
	   a copy of the one type its tag declared. `origin` is that type, NULL in
	   the type itself, and `next_copy` lists its copies from there. */
	Type* origin;
	Type* next_copy;
};

void types_init(Arena* arena);

Type* type_void(void);
Type* type_bool(void);
Type* type_char(void);
Type* type_schar(void);
Type* type_uchar(void);
Type* type_short(void);
Type* type_ushort(void);
Type* type_int(void);
Type* type_uint(void);
Type* type_long(void);
Type* type_ulong(void);
Type* type_llong(void);
Type* type_ullong(void);
Type* type_float(void);
Type* type_double(void);
Type* type_auto(void);
/* The vector of 16, 32 or 64 bytes. */
Type* type_vector(int size);
/* size_t and ptrdiff_t: the integer types as wide as a pointer. */
Type* type_size_t(void);
Type* type_ptrdiff_t(void);
/* char32_t, the unit of a U"" literal: the 32-bit unsigned integer type. */
Type* type_char32(void);

Type* type_pointer_to(Arena* arena, Type* base);
Type* type_array_of(Arena* arena, Type* base, long long length);
Type* type_function(Arena* arena, Type* return_type);
Type* type_new_record(Arena* arena, TypeKind kind, const char* tag);
Type* type_new_enum(Arena* arena, const char* tag);
/* A copy to qualify or complete separately. A copy of a record or enumeration
   is still the same type, and is completed with it. */
Type* type_clone(Arena* arena, Type* source);
/* Gives every copy of a record or enumeration the content just completed. */
void type_complete_copies(Type* type);

int type_is_integer(const Type* type);
int type_is_float(const Type* type);
int type_is_arithmetic(const Type* type);
int type_is_scalar(const Type* type);
int type_is_pointerish(const Type* type); /* pointer, array or function */
int type_is_record(const Type* type);
int type_is_signed(const Type* type);
int type_rank(const Type* type);

/* The element type used when an array or function decays in an expression. */
Type* type_decay(Arena* arena, Type* type);
/* Integer promotion applied to operands narrower than int. */
Type* type_promote(Type* type);
/* Usual arithmetic conversions for a binary operand pair. */
Type* type_usual_arithmetic(Type* left, Type* right);
int type_equal(const Type* left, const Type* right);
int type_compatible(const Type* left, const Type* right);

/* Finds the member called `name`. When it lives in an anonymous struct or union
   member, that anonymous member is returned: look again in its type for the
   next step of the path. */
Member* type_find_member(Type* type, const char* name);
/* Recomputes struct/union layout after all members have been added. No member's
   own alignment counts for more than `pack`, when that is not 0. Returns 0,
   leaving the record incomplete, when its size is more than an int holds. */
int type_finish_record(Type* type, int pack);

/* Human readable form used in diagnostics. Result is arena owned. */
const char* type_to_string(Arena* arena, const Type* type);

#endif
