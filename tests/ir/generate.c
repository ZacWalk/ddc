/* SELECT and BITCAST have no C lowering, so construct their executable tests
   directly rather than depending on an optimizer to discover these opcodes. */
#include "fixtures.h"
#include "ir.h"
#include "opt.h"
#include "x64.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static int emit_argument(IrFunc* function, int block, int index, IrType type)
{
	int value = ir_emit(function, block, IR_ARG, type, IR_NONE, IR_NONE, IR_NONE);
	function->param_types[index] = type;
	function->insts[value].imm = index;
	return value;
}

static IrFunc* begin_fixture(IrModule* module, const char* prefix, const char* tag, int* block, int* input, int* output)
{
	char name[64];
	IrFunc* function;
	snprintf(name, sizeof(name), "%s%s", prefix, tag);
	function = ir_func_new(module, arena_strdup(module->arena, name), IRT_VOID, 2);
	*block = ir_block_new(function, "entry");
	*input = emit_argument(function, *block, 0, IRT_I64);
	*output = emit_argument(function, *block, 1, IRT_I64);
	return function;
}

static int emit_constant(IrFunc* function, int block, IrType type, IrTestWord bits)
{
	IrOp op = ir_type_is_float(type) ? IR_FCONST : IR_CONST;
	int value = ir_emit(function, block, op, type, IR_NONE, IR_NONE, IR_NONE);
	memcpy(&function->insts[value].imm, &bits, sizeof(bits));
	return value;
}

static void store_select(IrFunc* function, int block, IrType type, int output, int slot, int condition, int when_true,
                         int when_false)
{
	int result = ir_emit(function, block, IR_SELECT, type, condition, when_true, when_false);
	ir_emit_store(function, block, type, output, result, slot * 8);
}

static void make_select(IrModule* module, const IrScalarCase* test, IrType type)
{
	int block;
	int input;
	int output;
	int conditions[4];
	int index;
	int when_true;
	int when_false;
	int true_constant;
	int false_constant;
	int zero;
	int upper_bit;
	IrFunc* function = begin_fixture(module, "ir_select_", test->tag, &block, &input, &output);
	when_true = ir_emit_load(function, block, type, input, 8);
	when_false = ir_emit_load(function, block, type, input, 16);
	for (index = 0; index < 4; index += 1)
	{
		conditions[index] = ir_emit_load(function, block, (IrType)(IRT_I8 + index), input, 0);
		store_select(function, block, type, output, index, conditions[index], when_true, when_false);
	}
	true_constant = emit_constant(function, block, type, test->true_constant);
	false_constant = emit_constant(function, block, type, test->false_constant);
	store_select(function, block, type, output, 4, conditions[3], true_constant, when_false);
	store_select(function, block, type, output, 5, conditions[3], when_true, false_constant);
	store_select(function, block, type, output, 6, conditions[3], true_constant, false_constant);
	zero = ir_emit_const(function, block, IRT_I64, 0);
	upper_bit = ir_emit_const(function, block, IRT_I64, 0x100000000LL);
	store_select(function, block, type, output, 7, zero, when_true, when_false);
	store_select(function, block, type, output, 8, upper_bit, when_true, when_false);
	/* Keep both alternatives and the full-width condition alive after selects. */
	ir_emit_store(function, block, type, output, when_true, 9 * 8);
	ir_emit_store(function, block, type, output, when_false, 10 * 8);
	ir_emit_store(function, block, IRT_I64, output, conditions[3], 11 * 8);
	ir_emit_return(function, block, IR_NONE);
}

static int pressure_load(IrFunc* function, int block, IrType type, int input, int slot)
{
	int value = ir_emit_load(function, block, type, input, slot * 8);
	function->insts[value].flags |= IR_FLAG_VOLATILE;
	return value;
}

static void make_pressure(IrModule* module, const IrScalarCase* test, IrType type)
{
	int block;
	int input;
	int output;
	int values[IR_PRESSURE_VALUES];
	int guards[IR_PRESSURE_GUARDS];
	int condition;
	int when_true;
	int when_false;
	int result;
	int index;
	int repeat;
	IrFunc* function = begin_fixture(module, "ir_pressure_", test->tag, &block, &input, &output);
	condition = pressure_load(function, block, IRT_I64, input, 0);
	when_true = pressure_load(function, block, type, input, 1);
	when_false = pressure_load(function, block, type, input, 2);
	/* Pinned loads saturate both register classes even after -O2 scheduling.
	   Each pressure value is stored three times, so it outweighs the select's
	   four values, which are read fewer times: the allocator spills the
	   cheapest, putting condition, alternatives and result on the stack. */
	for (index = 0; index < IR_PRESSURE_VALUES; index += 1)
	{
		values[index] = pressure_load(function, block, type, input, 3 + index);
	}
	for (index = 0; index < IR_PRESSURE_GUARDS; index += 1)
	{
		guards[index] = pressure_load(function, block, IRT_I64, input, 3 + IR_PRESSURE_VALUES + index);
	}
	result = ir_emit(function, block, IR_SELECT, type, condition, when_true, when_false);
	ir_emit_store(function, block, type, output, result, 0);
	for (repeat = 0; repeat < 3; repeat += 1)
	{
		for (index = 0; index < IR_PRESSURE_VALUES; index += 1)
		{
			ir_emit_store(function, block, type, output, values[index], (1 + index) * 8);
		}
		for (index = 0; index < IR_PRESSURE_GUARDS; index += 1)
		{
			ir_emit_store(function, block, IRT_I64, output, guards[index], (1 + IR_PRESSURE_VALUES + index) * 8);
		}
	}
	ir_emit_store(function, block, type, output, when_true, IR_PRESSURE_TRUE * 8);
	ir_emit_store(function, block, type, output, when_false, IR_PRESSURE_FALSE * 8);
	ir_emit_store(function, block, IRT_I64, output, condition, IR_PRESSURE_CONDITION * 8);
	ir_emit_store(function, block, type, output, result, IR_PRESSURE_RESULT * 8);
	/* Keep the input pointer, and so its register, live past the select. */
	pressure_load(function, block, IRT_I64, input, 0);
	ir_emit_return(function, block, IR_NONE);
}

/* Narrow division over operands truncated from 64-bit loads, so the registers
   holding them carry unrelated upper bits that the divide must not see. */
static void make_divide(IrModule* module, const char* tag, IrType type)
{
	static const IrOp operations[] = {IR_SDIV, IR_SREM, IR_UDIV, IR_UREM};
	int block;
	int input;
	int output;
	int dividend;
	int divisor;
	int index;
	IrFunc* function = begin_fixture(module, "ir_divide_", tag, &block, &input, &output);
	dividend = ir_emit(function, block, IR_TRUNC, type, ir_emit_load(function, block, IRT_I64, input, 0), IR_NONE,
	                   IR_NONE);
	divisor = ir_emit(function, block, IR_TRUNC, type, ir_emit_load(function, block, IRT_I64, input, 8), IR_NONE,
	                  IR_NONE);
	for (index = 0; index < 4; index += 1)
	{
		int result = ir_emit(function, block, operations[index], type, dividend, divisor, IR_NONE);
		ir_emit_store(function, block, type, output, result, index * 8);
	}
	ir_emit_return(function, block, IR_NONE);
}

static void make_bitcast(IrModule* module, const char* name, IrType from, IrType to)
{
	IrFunc* function = ir_func_new(module, name, to, 1);
	int block = ir_block_new(function, "entry");
	int argument = emit_argument(function, block, 0, from);
	int result = ir_emit(function, block, IR_BITCAST, to, argument, IR_NONE, IR_NONE);
	ir_emit_return(function, block, result);
}

static int verify_module(IrModule* module)
{
	IrFunc* function;
	int selects = 0;
	int bitcasts = 0;
	int traps = 0;
	for (function = module->functions; function != NULL; function = function->next)
	{
		const char* message = NULL;
		int block;
		ir_analyze(function);
		if (!ir_verify(function, &message))
		{
			fprintf(stderr, "%s: %s\n", function->name, message != NULL ? message : "invalid IR");
			return 0;
		}
		for (block = 0; block < function->block_count; block += 1)
		{
			IntVec* instructions = &function->blocks[block].instructions;
			int index;
			for (index = 0; index < instructions->count; index += 1)
			{
				IrOp op = (IrOp)function->insts[instructions->data[index]].op;
				if (op == IR_SELECT) selects += 1;
				if (op == IR_BITCAST) bitcasts += 1;
				if (op == IR_UNREACHABLE) traps += 1;
			}
		}
	}
	if (selects < 48 || bitcasts != 4 || traps != 1)
	{
		fprintf(stderr, "Fixture lost IR coverage: %d selects, %d bitcasts, %d traps\n", selects, bitcasts, traps);
		return 0;
	}
	return 1;
}

static void free_module(IrModule* module)
{
	IrFunc* function;
	for (function = module->functions; function != NULL; function = function->next)
	{
		int index;
		for (index = 0; index < function->block_count; index += 1)
		{
			intvec_free(&function->blocks[index].instructions);
			intvec_free(&function->blocks[index].preds);
			intvec_free(&function->blocks[index].succs);
		}
		free(function->insts);
		free(function->blocks);
		free(function->slots);
		intvec_free(&function->extra);
		intvec_free(&function->rpo);
	}
}

int main(int argc, char** argv)
{
	Arena arena;
	IrModule module;
	TranslationUnit unit;
	Diagnostics diagnostics;
	OptOptions options;
	StrBuf output;
	IrFunc* trap;
	int index;
	int ok;
	int direct;
	if (argc != 4 || (strcmp(argv[1], "-O0") != 0 && strcmp(argv[1], "-O2") != 0) ||
	    (strcmp(argv[2], "masm") != 0 && strcmp(argv[2], "direct") != 0))
	{
		fprintf(stderr, "Usage: ir_generate <-O0|-O2> <masm|direct> OUTPUT\n");
		return 2;
	}
	direct = strcmp(argv[2], "direct") == 0;
	arena_init(&arena);
	ir_module_init(&module, &arena);
	memset(&unit, 0, sizeof(unit));
	unit.arena = &arena;
	diag_init(&diagnostics, NULL);
	sb_init(&output);
	for (index = 0; index < 6; index += 1)
	{
		make_select(&module, &ir_scalar_cases[index], (IrType)(IRT_I8 + index));
		make_pressure(&module, &ir_scalar_cases[index], (IrType)(IRT_I8 + index));
	}
	make_divide(&module, "i8", IRT_I8);
	make_divide(&module, "i16", IRT_I16);
	make_bitcast(&module, "ir_i32_to_f32", IRT_I32, IRT_F32);
	make_bitcast(&module, "ir_f32_to_i32", IRT_F32, IRT_I32);
	make_bitcast(&module, "ir_i64_to_f64", IRT_I64, IRT_F64);
	make_bitcast(&module, "ir_f64_to_i64", IRT_F64, IRT_I64);
	trap = ir_func_new(&module, "ir_unreachable", IRT_VOID, 0);
	ir_emit(trap, ir_block_new(trap, "entry"), IR_UNREACHABLE, IRT_VOID, IR_NONE, IR_NONE, IR_NONE);
	ok = verify_module(&module);
	if (ok)
	{
		opt_defaults(&options, strcmp(argv[1], "-O2") == 0 ? 2 : 0);
		opt_module(&module, &options, NULL);
		ok = verify_module(&module);
	}
	if (ok)
	{
		ok = direct ? x64_generate_object(&module, &unit, &diagnostics, &output)
		            : x64_generate(&module, &unit, &diagnostics, &output);
		ok = ok && diagnostics.error_count == 0;
	}
	if (ok && !write_entire_file(argv[3], output.data, output.count))
	{
		fprintf(stderr, "Cannot write fixture: %s\n", argv[3]);
		ok = 0;
	}
	sb_free(&output);
	free_module(&module);
	arena_free(&arena);
	return ok ? 0 : 1;
}
