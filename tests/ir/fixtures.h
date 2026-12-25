#ifndef DDC_IR_FIXTURES_H
#define DDC_IR_FIXTURES_H

typedef unsigned long long IrTestWord;
typedef void (*IrSelectFixture)(const IrTestWord* input, IrTestWord* output);

#define IR_SELECT_OUTPUTS 12
#define IR_PRESSURE_VALUES 32
#define IR_PRESSURE_GUARDS 16
#define IR_PRESSURE_INPUTS (3 + IR_PRESSURE_VALUES + IR_PRESSURE_GUARDS)
#define IR_PRESSURE_TRUE (1 + IR_PRESSURE_VALUES + IR_PRESSURE_GUARDS)
#define IR_PRESSURE_FALSE (IR_PRESSURE_TRUE + 1)
#define IR_PRESSURE_CONDITION (IR_PRESSURE_TRUE + 2)
#define IR_PRESSURE_RESULT (IR_PRESSURE_TRUE + 3)
#define IR_PRESSURE_OUTPUTS (IR_PRESSURE_TRUE + 4)

typedef struct
{
	const char* tag;
	int width;
	IrTestWord true_constant;
	IrTestWord false_constant;
} IrScalarCase;

static const IrScalarCase ir_scalar_cases[] = {
	{"i8", 1, 0xd3, 0x69},
	{"i16", 2, 0x8123, 0x4567},
	{"i32", 4, 0x89abcdef, 0x76543210},
	{"i64", 8, 0x89abcdef01234567ULL, 0x76543210fedcba98ULL},
	{"f32", 4, 0x7fc00123, 0x80000000},
	{"f64", 8, 0x7ff8000000000123ULL, 0x8000000000000000ULL},
};

void ir_select_i8(const IrTestWord* input, IrTestWord* output);
void ir_select_i16(const IrTestWord* input, IrTestWord* output);
void ir_select_i32(const IrTestWord* input, IrTestWord* output);
void ir_select_i64(const IrTestWord* input, IrTestWord* output);
void ir_select_f32(const IrTestWord* input, IrTestWord* output);
void ir_select_f64(const IrTestWord* input, IrTestWord* output);
void ir_pressure_i8(const IrTestWord* input, IrTestWord* output);
void ir_pressure_i16(const IrTestWord* input, IrTestWord* output);
void ir_pressure_i32(const IrTestWord* input, IrTestWord* output);
void ir_pressure_i64(const IrTestWord* input, IrTestWord* output);
void ir_pressure_f32(const IrTestWord* input, IrTestWord* output);
void ir_pressure_f64(const IrTestWord* input, IrTestWord* output);
void ir_divide_i8(const IrTestWord* input, IrTestWord* output);
void ir_divide_i16(const IrTestWord* input, IrTestWord* output);

float ir_i32_to_f32(unsigned int value);
unsigned int ir_f32_to_i32(float value);
double ir_i64_to_f64(IrTestWord value);
IrTestWord ir_f64_to_i64(double value);
void ir_unreachable(void);

#endif
