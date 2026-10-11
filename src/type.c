#include "type.h"

#include "target.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static Type basic_types[TY_AUTO + 1];
static Type vector_types[3];

/* A scalar's alignment: its size, up to what the target aligns anything to. */
static int scalar_align(int size)
{
	int limit = target_model()->scalar_align;
	return size < limit ? size : limit;
}

static void set_basic(TypeKind kind, int size, int is_unsigned)
{
	Type* type = &basic_types[kind];
	memset(type, 0, sizeof(Type));
	type->kind = kind;
	type->size = size;
	type->align = scalar_align(size);
	type->is_unsigned = (unsigned char)is_unsigned;
	type->is_complete = 1;
	type->length = -1;
}

void types_init(Arena* arena)
{
	const TargetModel* model = target_model();
	int index;
	(void)arena;
	set_basic(TY_VOID, 1, 0);
	set_basic(TY_AUTO, 1, 0);
	set_basic(TY_BOOL, 1, 1);
	set_basic(TY_CHAR, 1, 0);
	set_basic(TY_SCHAR, 1, 0);
	set_basic(TY_UCHAR, 1, 1);
	set_basic(TY_SHORT, 2, 0);
	set_basic(TY_USHORT, 2, 1);
	set_basic(TY_INT, model->int_size, 0);
	set_basic(TY_UINT, model->int_size, 1);
	set_basic(TY_LONG, model->long_size, 0);
	set_basic(TY_ULONG, model->long_size, 1);
	set_basic(TY_LLONG, 8, 0);
	set_basic(TY_ULLONG, 8, 1);
	set_basic(TY_FLOAT, 4, 0);
	set_basic(TY_DOUBLE, 8, 0);
	for (index = 0; index < 3; index += 1)
	{
		set_basic(TY_VECTOR, 16 << index, 0);
		vector_types[index] = basic_types[TY_VECTOR];
		vector_types[index].align = 16 << index;
	}
}

// clang-format off
Type* type_void(void) { return &basic_types[TY_VOID]; }
Type* type_bool(void) { return &basic_types[TY_BOOL]; }
Type* type_char(void) { return &basic_types[TY_CHAR]; }
Type* type_schar(void) { return &basic_types[TY_SCHAR]; }
Type* type_uchar(void) { return &basic_types[TY_UCHAR]; }
Type* type_short(void) { return &basic_types[TY_SHORT]; }
Type* type_ushort(void) { return &basic_types[TY_USHORT]; }
Type* type_int(void) { return &basic_types[TY_INT]; }
Type* type_uint(void) { return &basic_types[TY_UINT]; }
Type* type_long(void) { return &basic_types[TY_LONG]; }
Type* type_ulong(void) { return &basic_types[TY_ULONG]; }
Type* type_llong(void) { return &basic_types[TY_LLONG]; }
Type* type_ullong(void) { return &basic_types[TY_ULLONG]; }
Type* type_float(void) { return &basic_types[TY_FLOAT]; }
Type* type_double(void) { return &basic_types[TY_DOUBLE]; }
Type* type_auto(void) { return &basic_types[TY_AUTO]; }
// clang-format on

Type* type_vector(int size)
{
	return &vector_types[size == 16 ? 0 : size == 32 ? 1 : 2];
}

/* The integer type of a given size: int, long or long long in that order, so
   the choice follows the data model rather than naming one. */
static Type* integer_of_size(int size, int is_unsigned)
{
	if (basic_types[TY_INT].size == size) return is_unsigned ? type_uint() : type_int();
	if (basic_types[TY_LONG].size == size) return is_unsigned ? type_ulong() : type_long();
	return is_unsigned ? type_ullong() : type_llong();
}

Type* type_size_t(void)
{
	return integer_of_size(target_model()->pointer_size, 1);
}

Type* type_ptrdiff_t(void)
{
	return integer_of_size(target_model()->pointer_size, 0);
}

Type* type_char32(void)
{
	return integer_of_size(4, 1);
}

Type* type_clone(Arena* arena, Type* source)
{
	Type* copy = (Type*)arena_alloc(arena, sizeof(Type));
	*copy = *source;
	if (source->kind == TY_STRUCT || source->kind == TY_UNION || source->kind == TY_ENUM)
	{
		Type* origin = source->origin != NULL ? source->origin : source;
		copy->origin = origin;
		copy->next_copy = origin->next_copy;
		origin->next_copy = copy;
	}
	return copy;
}

void type_complete_copies(Type* type)
{
	Type* copy;
	for (copy = type->next_copy; copy != NULL; copy = copy->next_copy)
	{
		copy->size = type->size;
		copy->align = type->align;
		copy->is_unsigned = type->is_unsigned;
		copy->is_complete = type->is_complete;
		copy->has_fixed_underlying = type->has_fixed_underlying;
		copy->awaits_enumerators = type->awaits_enumerators;
		copy->underlying = type->underlying;
		copy->members = type->members;
		copy->member_count = type->member_count;
	}
}

Type* type_pointer_to(Arena* arena, Type* base)
{
	Type* type = (Type*)arena_alloc(arena, sizeof(Type));
	type->kind = TY_PTR;
	type->size = target_model()->pointer_size;
	type->align = scalar_align(type->size);
	type->is_unsigned = 1;
	type->is_complete = 1;
	type->base = base;
	type->length = -1;
	return type;
}

Type* type_array_of(Arena* arena, Type* base, long long length)
{
	Type* type = (Type*)arena_alloc(arena, sizeof(Type));
	type->kind = TY_ARRAY;
	type->base = base;
	type->length = length;
	type->align = base != NULL ? base->align : 1;
	type->size = 0;
	type->is_complete = 0;
	/* An array whose size an int cannot hold stays incomplete, as does an array
	   of one: the parser reports it as beyond ddc's limit. */
	if (length >= 0 && base != NULL && !(base->kind == TY_ARRAY && !base->is_complete) &&
	    !(base->size > 0 && length > INT_MAX / base->size))
	{
		type->size = (int)(base->size * length);
		type->is_complete = 1;
	}
	return type;
}

Type* type_function(Arena* arena, Type* return_type)
{
	Type* type = (Type*)arena_alloc(arena, sizeof(Type));
	type->kind = TY_FUNC;
	type->base = return_type;
	type->size = 1;
	type->align = 1;
	type->is_complete = 1;
	type->length = -1;
	return type;
}

Type* type_new_record(Arena* arena, TypeKind kind, const char* tag)
{
	Type* type = (Type*)arena_alloc(arena, sizeof(Type));
	type->kind = kind;
	type->tag = tag;
	type->align = 1;
	type->size = 0;
	type->is_complete = 0;
	type->length = -1;
	return type;
}

Type* type_new_enum(Arena* arena, const char* tag)
{
	Type* type = (Type*)arena_alloc(arena, sizeof(Type));
	type->kind = TY_ENUM;
	type->tag = tag;
	type->size = basic_types[TY_INT].size;
	type->align = basic_types[TY_INT].align;
	type->is_complete = 0;
	type->length = -1;
	return type;
}

int type_is_integer(const Type* type)
{
	if (type == NULL) return 0;
	switch (type->kind)
	{
	case TY_BOOL:
	case TY_CHAR:
	case TY_SCHAR:
	case TY_UCHAR:
	case TY_SHORT:
	case TY_USHORT:
	case TY_INT:
	case TY_UINT:
	case TY_LONG:
	case TY_ULONG:
	case TY_LLONG:
	case TY_ULLONG:
	case TY_ENUM: return 1;
	default: return 0;
	}
}

int type_is_float(const Type* type)
{
	return type != NULL && (type->kind == TY_FLOAT || type->kind == TY_DOUBLE);
}

int type_is_arithmetic(const Type* type)
{
	return type_is_integer(type) || type_is_float(type);
}

int type_is_scalar(const Type* type)
{
	return type_is_arithmetic(type) || (type != NULL && type->kind == TY_PTR);
}

int type_is_pointerish(const Type* type)
{
	return type != NULL && (type->kind == TY_PTR || type->kind == TY_ARRAY || type->kind == TY_FUNC);
}

int type_is_record(const Type* type)
{
	return type != NULL && (type->kind == TY_STRUCT || type->kind == TY_UNION);
}

int type_is_signed(const Type* type)
{
	if (type == NULL) return 0;
	if (type_is_float(type)) return 1;
	/* An enumeration without a fixed underlying type is an int; one with a
	   fixed type carries that type's signedness. */
	return !type->is_unsigned;
}

int type_rank(const Type* type)
{
	switch (type->kind)
	{
	case TY_BOOL: return 0;
	case TY_CHAR:
	case TY_SCHAR:
	case TY_UCHAR: return 1;
	case TY_SHORT:
	case TY_USHORT: return 2;
	case TY_ENUM:
		if (type->has_fixed_underlying && type->underlying != NULL) return type_rank(type->underlying);
		if (type->has_fixed_underlying && type->size == 8) return 5;
		return 3;
	case TY_INT:
	case TY_UINT: return 3;
	case TY_LONG:
	case TY_ULONG: return 4;
	case TY_LLONG:
	case TY_ULLONG: return 5;
	case TY_FLOAT: return 6;
	case TY_DOUBLE: return 7;
	default: return 8;
	}
}

Type* type_decay(Arena* arena, Type* type)
{
	if (type == NULL) return NULL;
	if (type->kind == TY_ARRAY) return type_pointer_to(arena, type->base);
	if (type->kind == TY_FUNC) return type_pointer_to(arena, type);
	return type;
}

Type* type_promote(Type* type)
{
	int int_size = basic_types[TY_INT].size;
	if (type == NULL) return NULL;
	if (type->kind == TY_ENUM)
	{
		/* An enumeration with a C23 fixed underlying type promotes as that
		   type does, so a wide one must not be narrowed to int and an
		   unsigned int one stays unsigned. */
		if (type->has_fixed_underlying && type->size > int_size) return type;
		if (type->has_fixed_underlying && type->size == int_size && type->is_unsigned) return type_uint();
		return type_int();
	}
	if (type_is_integer(type) && type->size < int_size) return type_int();
	/* Where short is as wide as int, int cannot hold every unsigned short, so
	   that one promotes to unsigned int (C23 6.3.1.1). */
	if (type_is_integer(type) && type_rank(type) < type_rank(type_int()))
	{
		return type->is_unsigned ? type_uint() : type_int();
	}
	return type;
}

static Type* unsigned_counterpart(Type* type)
{
	if (type->kind == TY_ENUM && type->has_fixed_underlying && type->underlying != NULL)
	{
		return unsigned_counterpart(type->underlying);
	}
	switch (type->kind)
	{
	case TY_INT: return type_uint();
	case TY_LONG: return type_ulong();
	case TY_LLONG: return type_ullong();
	default: return type;
	}
}

Type* type_usual_arithmetic(Type* left, Type* right)
{
	Type* promoted_left;
	Type* promoted_right;
	Type* unsigned_type;
	Type* signed_type;
	if (left->kind == TY_DOUBLE || right->kind == TY_DOUBLE) return type_double();
	if (left->kind == TY_FLOAT || right->kind == TY_FLOAT) return type_float();
	promoted_left = type_promote(left);
	promoted_right = type_promote(right);
	if (promoted_left->kind == promoted_right->kind && promoted_left->is_unsigned == promoted_right->is_unsigned &&
	    promoted_left->size == promoted_right->size)
	{
		return promoted_left;
	}
	if (promoted_left->is_unsigned == promoted_right->is_unsigned)
	{
		return type_rank(promoted_left) >= type_rank(promoted_right) ? promoted_left : promoted_right;
	}
	unsigned_type = promoted_left->is_unsigned ? promoted_left : promoted_right;
	signed_type = promoted_left->is_unsigned ? promoted_right : promoted_left;
	if (type_rank(unsigned_type) >= type_rank(signed_type)) return unsigned_type;
	if (signed_type->size > unsigned_type->size) return signed_type;
	return unsigned_counterpart(signed_type);
}

int type_equal(const Type* left, const Type* right)
{
	if (left == right) return 1;
	if (left == NULL || right == NULL) return 0;
	if (left->kind != right->kind) return 0;
	switch (left->kind)
	{
	case TY_PTR: return type_equal(left->base, right->base);
	case TY_ARRAY:
		if (left->length != right->length) return 0;
		return type_equal(left->base, right->base);
	case TY_FUNC:
	{
		Param* lp = left->params;
		Param* rp = right->params;
		if (!type_equal(left->base, right->base)) return 0;
		if (left->is_variadic != right->is_variadic) return 0;
		while (lp != NULL && rp != NULL)
		{
			if (!type_equal(lp->type, rp->type)) return 0;
			lp = lp->next;
			rp = rp->next;
		}
		return lp == NULL && rp == NULL;
	}
	case TY_STRUCT:
	case TY_UNION:
	case TY_ENUM:
		return (left->origin != NULL ? left->origin : left) == (right->origin != NULL ? right->origin : right);
	default: return left->is_unsigned == right->is_unsigned && left->size == right->size;
	}
}

int type_compatible(const Type* left, const Type* right)
{
	if (type_equal(left, right)) return 1;
	if (left == NULL || right == NULL) return 0;
	/* void* converts freely, and a prototype-less function matches any signature. */
	if (left->kind == TY_PTR && right->kind == TY_PTR)
	{
		if (left->base->kind == TY_VOID || right->base->kind == TY_VOID) return 1;
		return type_compatible(left->base, right->base);
	}
	if (left->kind == TY_FUNC && right->kind == TY_FUNC)
	{
		if (!left->has_prototype || !right->has_prototype) return type_equal(left->base, right->base);
	}
	if (type_is_integer(left) && type_is_integer(right))
	{
		return left->size == right->size && left->is_unsigned == right->is_unsigned;
	}
	return 0;
}

Member* type_find_member(Type* type, const char* name)
{
	Member* member;
	if (type == NULL) return NULL;
	for (member = type->members; member != NULL; member = member->next)
	{
		if (member->name != NULL && strcmp(member->name, name) == 0) return member;
		/* A name inside an anonymous struct or union member is reached through
		   that member, so the anonymous member is what this level returns. */
		if (member->name == NULL && type_is_record(member->type) && type_find_member(member->type, name) != NULL)
		{
			return member;
		}
	}
	return NULL;
}

int type_finish_record(Type* type, int pack)
{
	Member* member;
	long long offset = 0;
	int align = 1;
	int target_pack = target_model()->record_pack;
	if (pack == 0 || (target_pack > 0 && target_pack < pack)) pack = target_pack;
	for (member = type->members; member != NULL; member = member->next)
	{
		/* alignas on a member strengthens where it sits, and with it the
		   alignment of the record that contains it. Packing caps a member's
		   own alignment, but not one it asked for. */
		int member_align = member->type->align > 0 ? member->type->align : 1;
		if (pack > 0 && member_align > pack) member_align = pack;
		if (member->align > 0) member_align = member->align;
		if (type->kind == TY_UNION)
		{
			member->offset = 0;
			if (member->type->size > offset) offset = member->type->size;
		}
		else
		{
			offset = (offset + member_align - 1) / member_align * member_align;
			if (offset > INT_MAX) break;
			member->offset = (int)offset;
			offset += member->type->size;
		}
		if (member_align > align) align = member_align;
	}
	offset = (offset + align - 1) / align * align;
	type->align = align;
	if (member != NULL || offset > INT_MAX)
	{
		type->size = 0;
		type->is_complete = 0;
		return 0;
	}
	type->size = (int)offset;
	type->is_complete = 1;
	type_complete_copies(type);
	return 1;
}

static void append_type(Arena* arena, StrBuf* buffer, const Type* type)
{
	if (type == NULL)
	{
		sb_add(buffer, "<null>");
		return;
	}
	switch (type->kind)
	{
	case TY_VOID: sb_add(buffer, "void"); break;
	case TY_BOOL: sb_add(buffer, "_Bool"); break;
	case TY_CHAR: sb_add(buffer, "char"); break;
	case TY_SCHAR: sb_add(buffer, "signed char"); break;
	case TY_UCHAR: sb_add(buffer, "unsigned char"); break;
	case TY_SHORT: sb_add(buffer, "short"); break;
	case TY_USHORT: sb_add(buffer, "unsigned short"); break;
	case TY_INT: sb_add(buffer, "int"); break;
	case TY_UINT: sb_add(buffer, "unsigned int"); break;
	case TY_LONG: sb_add(buffer, "long"); break;
	case TY_ULONG: sb_add(buffer, "unsigned long"); break;
	case TY_LLONG: sb_add(buffer, "long long"); break;
	case TY_ULLONG: sb_add(buffer, "unsigned long long"); break;
	case TY_FLOAT: sb_add(buffer, "float"); break;
	case TY_DOUBLE: sb_add(buffer, "double"); break;
	case TY_VECTOR: sb_addf(buffer, "__m%di", type->size * 8); break;
	case TY_PTR:
		append_type(arena, buffer, type->base);
		sb_add(buffer, "*");
		break;
	case TY_ARRAY:
		append_type(arena, buffer, type->base);
		if (type->length >= 0)
		{
			sb_addf(buffer, "[%lld]", type->length);
		}
		else
		{
			sb_add(buffer, "[]");
		}
		break;
	case TY_FUNC:
	{
		Param* param;
		int first = 1;
		append_type(arena, buffer, type->base);
		sb_add(buffer, "(");
		for (param = type->params; param != NULL; param = param->next)
		{
			if (!first) sb_add(buffer, ", ");
			append_type(arena, buffer, param->type);
			first = 0;
		}
		if (type->is_variadic) sb_add(buffer, first ? "..." : ", ...");
		sb_add(buffer, ")");
		break;
	}
	case TY_STRUCT: sb_addf(buffer, "struct %s", type->tag != NULL ? type->tag : "<anonymous>"); break;
	case TY_UNION: sb_addf(buffer, "union %s", type->tag != NULL ? type->tag : "<anonymous>"); break;
	case TY_ENUM: sb_addf(buffer, "enum %s", type->tag != NULL ? type->tag : "<anonymous>"); break;
	default: sb_add(buffer, "<type>"); break;
	}
}

const char* type_to_string(Arena* arena, const Type* type)
{
	StrBuf buffer;
	char* result;
	sb_init(&buffer);
	append_type(arena, &buffer, type);
	result = arena_strndup(arena, buffer.data != NULL ? buffer.data : "", buffer.count);
	sb_free(&buffer);
	return result;
}
