#include "x64.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- registers */

enum {
    R_RAX = 0, R_RCX, R_RDX, R_RBX, R_RSP, R_RBP, R_RSI, R_RDI,
    R_R8, R_R9, R_R10, R_R11, R_R12, R_R13, R_R14, R_R15,
    R_XMM0 = 16, R_XMM1, R_XMM2, R_XMM3, R_XMM4, R_XMM5, R_XMM6, R_XMM7,
    R_XMM8, R_XMM9, R_XMM10, R_XMM11, R_XMM12, R_XMM13, R_XMM14, R_XMM15,
    R_COUNT = 32
};

static const char *name64[16] = {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
                                 "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15"};
static const char *name32[16] = {"eax", "ecx", "edx", "ebx", "esp", "ebp", "esi", "edi",
                                 "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d"};
static const char *name16[16] = {"ax", "cx", "dx", "bx", "sp", "bp", "si", "di",
                                 "r8w", "r9w", "r10w", "r11w", "r12w", "r13w", "r14w", "r15w"};
static const char *name8[16] = {"al", "cl", "dl", "bl", "spl", "bpl", "sil", "dil",
                                "r8b", "r9b", "r10b", "r11b", "r12b", "r13b", "r14b", "r15b"};
static const char *name_xmm[16] = {"xmm0", "xmm1", "xmm2",  "xmm3",  "xmm4",  "xmm5",
                                   "xmm6", "xmm7", "xmm8",  "xmm9",  "xmm10", "xmm11",
                                   "xmm12", "xmm13", "xmm14", "xmm15"};

/* R10, R11, XMM4 and XMM5 stay out of the allocator so spilled operands always
   have somewhere to land. */
static const int int_allocatable[] = {R_RAX, R_RCX, R_RDX, R_R8,  R_R9,  R_RBX,
                                      R_RSI, R_RDI, R_R12, R_R13, R_R14, R_R15};
static const int int_allocatable_count = 12;
static const int xmm_allocatable[] = {R_XMM0, R_XMM1,  R_XMM2,  R_XMM3,  R_XMM6,  R_XMM7,  R_XMM8,
                                      R_XMM9, R_XMM10, R_XMM11, R_XMM12, R_XMM13, R_XMM14, R_XMM15};
static const int xmm_allocatable_count = 14;

static const int int_arg_regs[4] = {R_RCX, R_RDX, R_R8, R_R9};
static const int xmm_arg_regs[4] = {R_XMM0, R_XMM1, R_XMM2, R_XMM3};

#define SCRATCH_INT0 R_R10
#define SCRATCH_INT1 R_R11
#define SCRATCH_XMM0 R_XMM4
#define SCRATCH_XMM1 R_XMM5

static int is_xmm(int reg) { return reg >= R_XMM0; }

/* MASM treats its directives, operators and instruction mnemonics as reserved,
   so a C identifier such as `name`, `size` or `add` cannot be written directly.
   Colliding names are rewritten deterministically, which keeps definitions and
   references consistent across translation units compiled by ddc. */
static const char *masm_reserved_words[] = {
    "abs", "addr", "align", "alias", "assume", "at", "byte", "carry", "casemap", "catstr", "code",
    "comm", "comment", "const", "cref", "data", "db", "dd", "df", "dosseg", "dq", "dt", "dup", "dw",
    "dword", "echo", "else", "elseif", "end", "endif", "endm", "endp", "ends", "eq", "equ", "err",
    "even", "exit", "extern", "externdef", "far", "fardata", "for", "forc", "fword", "ge", "goto",
    "group", "gt", "high", "highword", "if", "ifdef", "ifdif", "ife", "ifidn", "ifnb", "ifndef",
    "imagerel", "include", "includelib", "instr", "invoke", "irp", "irpc", "label", "le", "length",
    "lengthof", "local", "low", "lowword", "lroffset", "lt", "macro", "mask", "model", "name",
    "ne", "near", "nothing", "offset", "opattr", "option", "org", "oword", "page", "para", "proc",
    "proto", "ptr", "public", "purge", "pushcontext", "qword", "real4", "real8", "real10", "record",
    "repeat", "rept", "sbyte", "sdword", "seg", "segment", "short", "size", "sizeof", "sizestr",
    "sqword", "stack", "struct", "sword", "subtitle", "substr", "tbyte", "textequ", "this", "title",
    "type", "typedef", "union", "unknown", "uses", "while", "width", "word", "xmmword", "ymmword",
    /* Instruction mnemonics that are plausible C identifiers. */
    "aaa", "aad", "aam", "aas", "adc", "add", "and", "bound", "bt", "btc", "btr", "bts", "call",
    "cbw", "cdq", "clc", "cld", "cli", "cmc", "cmp", "cwd", "daa", "das", "dec", "div", "enter",
    "hlt", "idiv", "imul", "in", "inc", "ins", "int", "into", "iret", "jmp", "lahf", "lds", "lea",
    "leave", "les", "lock", "lods", "loop", "mov", "movs", "mul", "neg", "nop", "not", "or", "out",
    "outs", "pop", "popa", "popf", "push", "pusha", "pushf", "rcl", "rcr", "rep", "ret", "rol",
    "ror", "sahf", "sal", "sar", "sbb", "scas", "shl", "shr", "stc", "std", "sti", "stos", "sub",
    "test", "wait", "xchg", "xlat", "xor",
    NULL};

static int is_masm_reserved(const char *name) {
    int index;
    for (index = 0; masm_reserved_words[index] != NULL; index += 1) {
        const char *candidate = masm_reserved_words[index];
        int cursor = 0;
        for (;;) {
            char left = name[cursor];
            char right = candidate[cursor];
            if (left >= 'A' && left <= 'Z') left = (char)(left - 'A' + 'a');
            if (left != right) break;
            if (left == '\0') return 1;
            cursor += 1;
        }
    }
    return 0;
}

/* Returns an assembly-safe spelling of a C symbol. The rotating buffer lets
   several symbols appear in one formatted line. */
static const char *masm_symbol(const char *name) {
    static char buffers[8][160];
    static int cursor = 0;
    char *slot;
    if (name == NULL) return "?";
    if (!is_masm_reserved(name)) return name;
    slot = buffers[cursor];
    cursor = (cursor + 1) % 8;
    snprintf(slot, sizeof(buffers[0]), "__ddc_k_%s", name);
    return slot;
}

static int is_callee_saved(int reg) {
    switch (reg) {
    case R_RBX: case R_RBP: case R_RSI: case R_RDI:
    case R_R12: case R_R13: case R_R14: case R_R15: return 1;
    default: return reg >= R_XMM6 && reg <= R_XMM15;
    }
}

static const char *reg_name(int reg, int size) {
    if (reg < 0) return "<none>";
    if (is_xmm(reg)) return name_xmm[reg - R_XMM0];
    switch (size) {
    case 1: return name8[reg];
    case 2: return name16[reg];
    case 4: return name32[reg];
    default: return name64[reg];
    }
}

static const char *size_word(int size) {
    switch (size) {
    case 1: return "BYTE PTR";
    case 2: return "WORD PTR";
    case 4: return "DWORD PTR";
    default: return "QWORD PTR";
    }
}

/* ------------------------------------------------------------- code layout */

typedef struct {
    long long bits;
    int size;
    int label;
} FloatConst;

typedef struct {
    IrFunc *func;
    TranslationUnit *unit;
    StrBuf *out;
    Diagnostics *diagnostics;

    IntVec order;       /* instruction ids in layout order */
    int *pos_of;        /* instruction id -> position, -1 when not laid out */
    int *block_start;
    int *block_end;
    IntVec layout;      /* block ids in layout order */

    int *reg_of;        /* value -> physical register, or -1 */
    int *spill_of;      /* value -> frame offset (negative), or 0 */
    unsigned char *folded;

    IntVec *clobbers;   /* per physical register: sorted clobber positions */

    int *slot_offset;   /* IR stack slot -> offset from rbp */
    int frame_size;
    int outgoing_size;
    int locals_size;
    int spill_cursor;
    unsigned char used_reg[R_COUNT];

    FloatConst *float_pool;
    int float_count;
    int float_capacity;
    int label_counter;
    int saves_base;          /* frame offset where callee-saved slots begin */
    const char *label_prefix; /* keeps block labels unique across functions */
} Backend;

/* ------------------------------------------------------ IR pre-conditioning */

/* Splits every critical edge so phi copies always have a private landing pad. */
static void split_critical_edges(IrFunc *function) {
    int block;
    int limit = function->block_count;
    for (block = 0; block < limit; block += 1) {
        IrBlock *info = &function->blocks[block];
        int terminator;
        int edge;
        if (info->instructions.count == 0) continue;
        terminator = info->instructions.data[info->instructions.count - 1];
        if (function->insts[terminator].op != IR_BRANCH) continue;
        for (edge = 0; edge < 2; edge += 1) {
            int successor = edge == 0 ? function->insts[terminator].target0
                                      : function->insts[terminator].target1;
            int fresh;
            int cursor;
            if (successor == IR_NONE) continue;
            if (function->blocks[successor].preds.count <= 1) continue;
            fresh = ir_block_new(function, "edge");
            ir_emit_jump(function, fresh, successor);
            if (edge == 0) {
                function->insts[terminator].target0 = fresh;
            } else {
                function->insts[terminator].target1 = fresh;
            }
            for (cursor = 0; cursor < function->blocks[successor].instructions.count; cursor += 1) {
                int id = function->blocks[successor].instructions.data[cursor];
                int input;
                if (function->insts[id].op != IR_PHI) break;
                for (input = 0; input < ir_arg_count(function, id); input += 1) {
                    if (ir_phi_pred(function, id, input) == block) {
                        ir_phi_set_pred(function, id, input, fresh);
                    }
                }
            }
        }
    }
    ir_analyze(function);
}

/* Moves parameter reads to the top of the entry block so the prologue can set
   them all up with one parallel copy. */
static void hoist_arguments(IrFunc *function) {
    IrBlock *entry = &function->blocks[function->entry];
    IntVec ordered;
    int index;
    intvec_init(&ordered);
    for (index = 0; index < entry->instructions.count; index += 1) {
        int id = entry->instructions.data[index];
        if (function->insts[id].op == IR_ARG) intvec_push(&ordered, id);
    }
    for (index = 0; index < entry->instructions.count; index += 1) {
        int id = entry->instructions.data[index];
        if (function->insts[id].op != IR_ARG) intvec_push(&ordered, id);
    }
    intvec_clear(&entry->instructions);
    for (index = 0; index < ordered.count; index += 1) intvec_push(&entry->instructions, ordered.data[index]);
    intvec_free(&ordered);
}

/* ----------------------------------------------------- constant folding aid */

static int fits_int32(long long value) { return value >= -2147483648LL && value <= 2147483647LL; }

static int use_accepts_immediate(IrFunc *function, int user, int operand_index) {
    switch (function->insts[user].op) {
    case IR_ADD: case IR_SUB: case IR_AND: case IR_OR: case IR_XOR: case IR_MUL:
    case IR_EQ: case IR_NE: case IR_SLT: case IR_SLE: case IR_ULT: case IR_ULE:
        return operand_index == 1;
    case IR_SHL: case IR_SHR: case IR_SAR: return operand_index == 1;
    case IR_STORE: return operand_index == 1;
    default: return 0;
    }
}

/* Marks constants that every user can encode as an immediate, so they never
   occupy a register. */
static void mark_folded_constants(Backend *backend) {
    IrFunc *function = backend->func;
    int index;
    int *use_count = (int *)xcalloc((size_t)(function->inst_count > 0 ? function->inst_count : 1), sizeof(int));
    int *bad = (int *)xcalloc((size_t)(function->inst_count > 0 ? function->inst_count : 1), sizeof(int));

    for (index = 0; index < backend->order.count; index += 1) {
        int id = backend->order.data[index];
        int count = ir_arg_count(function, id);
        int argument;
        for (argument = 0; argument < count; argument += 1) {
            int operand = ir_arg(function, id, argument);
            if (operand == IR_NONE) continue;
            use_count[operand] += 1;
            if (!use_accepts_immediate(function, id, argument)) bad[operand] = 1;
        }
    }
    for (index = 0; index < function->inst_count; index += 1) {
        IrInst *inst = &function->insts[index];
        if (inst->op != IR_CONST) continue;
        if (bad[index] || use_count[index] == 0) continue;
        if (!fits_int32(inst->imm)) continue;
        backend->folded[index] = 1;
    }
    free(use_count);
    free(bad);
}

/* ------------------------------------------------------------ liveness sets */

typedef struct {
    unsigned int *live_in;
    unsigned int *live_out;
    int words;
} Liveness;

static int bitset_test(const unsigned int *set, int index) {
    return (set[index >> 5] >> (index & 31)) & 1u;
}

static int bitset_set(unsigned int *set, int index) {
    unsigned int mask = 1u << (index & 31);
    if (set[index >> 5] & mask) return 0;
    set[index >> 5] |= mask;
    return 1;
}

static void compute_liveness(Backend *backend, Liveness *liveness) {
    IrFunc *function = backend->func;
    int words = (function->inst_count + 31) / 32;
    int changed = 1;
    if (words == 0) words = 1;
    liveness->words = words;
    liveness->live_in = (unsigned int *)xcalloc((size_t)function->block_count * (size_t)words, sizeof(unsigned int));
    liveness->live_out = (unsigned int *)xcalloc((size_t)function->block_count * (size_t)words, sizeof(unsigned int));

    while (changed) {
        int order;
        changed = 0;
        for (order = function->rpo.count - 1; order >= 0; order -= 1) {
            int block = function->rpo.data[order];
            IrBlock *info = &function->blocks[block];
            unsigned int *out = liveness->live_out + (size_t)block * (size_t)words;
            unsigned int *in = liveness->live_in + (size_t)block * (size_t)words;
            int edge;
            int cursor;
            unsigned int *scratch = (unsigned int *)xcalloc((size_t)words, sizeof(unsigned int));

            for (edge = 0; edge < info->succs.count; edge += 1) {
                int successor = info->succs.data[edge];
                unsigned int *successor_in = liveness->live_in + (size_t)successor * (size_t)words;
                int word;
                int phi_cursor;
                for (word = 0; word < words; word += 1) scratch[word] |= successor_in[word];
                for (phi_cursor = 0;
                     phi_cursor < function->blocks[successor].instructions.count; phi_cursor += 1) {
                    int id = function->blocks[successor].instructions.data[phi_cursor];
                    int input;
                    if (function->insts[id].op != IR_PHI) break;
                    /* The phi result is defined in the successor, not live out here. */
                    scratch[id >> 5] &= ~(1u << (id & 31));
                    for (input = 0; input < ir_arg_count(function, id); input += 1) {
                        if (ir_phi_pred(function, id, input) != block) continue;
                        {
                            int value = ir_arg(function, id, input);
                            if (value != IR_NONE && !backend->folded[value]) {
                                scratch[value >> 5] |= 1u << (value & 31);
                            }
                        }
                    }
                }
            }
            {
                int word;
                for (word = 0; word < words; word += 1) {
                    if (scratch[word] != out[word]) {
                        out[word] = scratch[word];
                        changed = 1;
                    }
                }
            }
            memcpy(scratch, out, (size_t)words * sizeof(unsigned int));
            for (cursor = info->instructions.count - 1; cursor >= 0; cursor -= 1) {
                int id = info->instructions.data[cursor];
                int count;
                int argument;
                scratch[id >> 5] &= ~(1u << (id & 31));
                if (function->insts[id].op == IR_PHI) continue;
                count = ir_arg_count(function, id);
                for (argument = 0; argument < count; argument += 1) {
                    int operand = ir_arg(function, id, argument);
                    if (operand == IR_NONE || backend->folded[operand]) continue;
                    scratch[operand >> 5] |= 1u << (operand & 31);
                }
            }
            {
                int word;
                for (word = 0; word < words; word += 1) {
                    if (scratch[word] != in[word]) {
                        in[word] = scratch[word];
                        changed = 1;
                    }
                }
            }
            free(scratch);
        }
    }
}

/* -------------------------------------------------- intervals and allocation */

typedef struct {
    int value;
    int start;
    int end;
    int reg;
    unsigned char is_float;
} Interval;

static void record_clobber(Backend *backend, int reg, int position) {
    intvec_push(&backend->clobbers[reg], position);
}

static void collect_clobbers(Backend *backend) {
    IrFunc *function = backend->func;
    int index;
    for (index = 0; index < backend->order.count; index += 1) {
        int id = backend->order.data[index];
        IrInst *inst = &function->insts[id];
        switch (inst->op) {
        case IR_SDIV: case IR_UDIV: case IR_SREM: case IR_UREM:
            record_clobber(backend, R_RAX, index);
            record_clobber(backend, R_RDX, index);
            break;
        case IR_SHL: case IR_SHR: case IR_SAR:
            if (!backend->folded[inst->arg1]) record_clobber(backend, R_RCX, index);
            break;
        case IR_MEMCPY:
            record_clobber(backend, R_RCX, index);
            record_clobber(backend, R_RSI, index);
            record_clobber(backend, R_RDI, index);
            backend->used_reg[R_RSI] = 1;
            backend->used_reg[R_RDI] = 1;
            break;
        case IR_CALL: {
            int reg;
            for (reg = 0; reg < R_COUNT; reg += 1) {
                if (!is_callee_saved(reg) && reg != R_RSP) record_clobber(backend, reg, index);
            }
            break;
        }
        default: break;
        }
    }
}

static int register_is_blocked(Backend *backend, int reg, int start, int end) {
    IntVec *positions = &backend->clobbers[reg];
    int index;
    for (index = 0; index < positions->count; index += 1) {
        int position = positions->data[index];
        if (position > start && position < end) return 1;
    }
    return 0;
}

static int compare_intervals(const void *left, const void *right) {
    const Interval *a = (const Interval *)left;
    const Interval *b = (const Interval *)right;
    if (a->start != b->start) return a->start < b->start ? -1 : 1;
    return a->value < b->value ? -1 : 1;
}

static int new_spill_slot(Backend *backend, int size) {
    int aligned = size <= 8 ? 8 : ((size + 15) / 16) * 16;
    backend->spill_cursor += aligned;
    return -backend->spill_cursor;
}

/* Widens an interval to include a position. Using a minimum for the start keeps
   loop-carried phi inputs, which are mentioned before their definition in
   layout order, from truncating the interval. */
static void touch_interval(Interval *intervals, int value, int position) {
    if (intervals[value].start < 0 || intervals[value].start > position) {
        intervals[value].start = position;
    }
    if (intervals[value].end < position) intervals[value].end = position;
}

static void allocate_registers(Backend *backend) {
    IrFunc *function = backend->func;
    Liveness liveness;
    Interval *intervals;
    int count = 0;
    int index;
    int active_capacity;
    int *active;
    int active_count = 0;

    compute_liveness(backend, &liveness);

    intervals = (Interval *)xcalloc((size_t)(function->inst_count > 0 ? function->inst_count : 1), sizeof(Interval));
    for (index = 0; index < function->inst_count; index += 1) {
        intervals[index].value = index;
        intervals[index].start = -1;
        intervals[index].end = -1;
        intervals[index].reg = -1;
    }

    /* Definitions and uses. */
    for (index = 0; index < backend->order.count; index += 1) {
        int id = backend->order.data[index];
        IrInst *inst = &function->insts[id];
        int arguments;
        int argument;
        if (inst->type != IRT_VOID && !backend->folded[id]) touch_interval(intervals, id, index);
        if (inst->op == IR_PHI) {
            for (argument = 0; argument < ir_arg_count(function, id); argument += 1) {
                int operand = ir_arg(function, id, argument);
                int pred = ir_phi_pred(function, id, argument);
                if (operand == IR_NONE || backend->folded[operand]) continue;
                if (pred < 0 || pred >= function->block_count) continue;
                touch_interval(intervals, operand, backend->block_end[pred]);
            }
            continue;
        }
        arguments = ir_arg_count(function, id);
        for (argument = 0; argument < arguments; argument += 1) {
            int operand = ir_arg(function, id, argument);
            if (operand == IR_NONE || backend->folded[operand]) continue;
            touch_interval(intervals, operand, index);
        }
    }

    /* Extend across every block where the value is live. */
    for (index = 0; index < function->block_count; index += 1) {
        unsigned int *in = liveness.live_in + (size_t)index * (size_t)liveness.words;
        unsigned int *out = liveness.live_out + (size_t)index * (size_t)liveness.words;
        int value;
        if (function->blocks[index].rpo_index < 0) continue;
        for (value = 0; value < function->inst_count; value += 1) {
            if (backend->folded[value]) continue;
            if (bitset_test(in, value)) touch_interval(intervals, value, backend->block_start[index]);
            if (bitset_test(out, value)) touch_interval(intervals, value, backend->block_end[index]);
        }
    }

    for (index = 0; index < function->inst_count; index += 1) {
        if (intervals[index].start < 0) continue;
        intervals[index].is_float =
            (unsigned char)ir_type_is_float((IrType)function->insts[index].type);
        intervals[count] = intervals[index];
        count += 1;
    }
    qsort(intervals, (size_t)count, sizeof(Interval), compare_intervals);

    active_capacity = count > 0 ? count : 1;
    active = (int *)xcalloc((size_t)active_capacity, sizeof(int));

    for (index = 0; index < count; index += 1) {
        Interval *current = &intervals[index];
        const int *pool = current->is_float ? xmm_allocatable : int_allocatable;
        int pool_size = current->is_float ? xmm_allocatable_count : int_allocatable_count;
        unsigned char taken[R_COUNT];
        int cursor;
        int chosen = -1;
        int write = 0;

        for (cursor = 0; cursor < active_count; cursor += 1) {
            if (intervals[active[cursor]].end >= current->start) {
                active[write] = active[cursor];
                write += 1;
            }
        }
        active_count = write;

        memset(taken, 0, sizeof(taken));
        for (cursor = 0; cursor < active_count; cursor += 1) {
            int reg = intervals[active[cursor]].reg;
            if (reg >= 0) taken[reg] = 1;
        }
        for (cursor = 0; cursor < pool_size; cursor += 1) {
            int reg = pool[cursor];
            if (taken[reg]) continue;
            if (register_is_blocked(backend, reg, current->start, current->end)) continue;
            chosen = reg;
            break;
        }

        if (chosen >= 0) {
            current->reg = chosen;
            backend->used_reg[chosen] = 1;
            active[active_count] = index;
            active_count += 1;
        } else {
            /* Spill the interval that stays alive the longest. */
            int victim = -1;
            for (cursor = 0; cursor < active_count; cursor += 1) {
                int candidate = active[cursor];
                if (intervals[candidate].is_float != current->is_float) continue;
                if (victim < 0 || intervals[candidate].end > intervals[victim].end) victim = candidate;
            }
            if (victim >= 0 && intervals[victim].end > current->end &&
                !register_is_blocked(backend, intervals[victim].reg, current->start, current->end)) {
                current->reg = intervals[victim].reg;
                backend->spill_of[intervals[victim].value] =
                    new_spill_slot(backend, ir_type_size((IrType)function->insts[intervals[victim].value].type));
                intervals[victim].reg = -1;
                for (cursor = 0; cursor < active_count; cursor += 1) {
                    if (active[cursor] == victim) {
                        active[cursor] = index;
                        break;
                    }
                }
            } else {
                backend->spill_of[current->value] =
                    new_spill_slot(backend, ir_type_size((IrType)function->insts[current->value].type));
            }
        }
    }

    for (index = 0; index < count; index += 1) {
        backend->reg_of[intervals[index].value] = intervals[index].reg;
    }

    free(active);
    free(intervals);
    free(liveness.live_in);
    free(liveness.live_out);
}

/* ------------------------------------------------------------- emit helpers */

static void line(Backend *backend, const char *format, ...) {
    va_list arguments;
    char buffer[512];
    va_start(arguments, format);
    vsnprintf(buffer, sizeof(buffer), format, arguments);
    va_end(arguments);
    sb_add(backend->out, "    ");
    sb_add(backend->out, buffer);
    sb_add(backend->out, "\n");
}

static int value_size(IrFunc *function, int value) {
    int size = ir_type_size((IrType)function->insts[value].type);
    return size > 0 ? size : 8;
}

static int float_constant_label(Backend *backend, long long bits, int size) {
    int index;
    for (index = 0; index < backend->float_count; index += 1) {
        if (backend->float_pool[index].bits == bits && backend->float_pool[index].size == size) {
            return backend->float_pool[index].label;
        }
    }
    if (backend->float_count + 1 > backend->float_capacity) {
        backend->float_capacity = backend->float_capacity != 0 ? backend->float_capacity * 2 : 8;
        backend->float_pool = (FloatConst *)xrealloc(
            backend->float_pool, (size_t)backend->float_capacity * sizeof(FloatConst));
    }
    backend->float_pool[backend->float_count].bits = bits;
    backend->float_pool[backend->float_count].size = size;
    backend->float_pool[backend->float_count].label = backend->float_count;
    backend->float_count += 1;
    return backend->float_count - 1;
}

/* Loads a value into a register, using a scratch when it lives on the stack. */
static int operand(Backend *backend, int value, int scratch) {
    IrFunc *function = backend->func;
    int reg = backend->reg_of[value];
    int size = value_size(function, value);
    int is_float = ir_type_is_float((IrType)function->insts[value].type);
    if (reg >= 0) return reg;
    if (backend->spill_of[value] == 0) {
        /* A value with no location is only reachable from dead code. */
        return is_float ? scratch : scratch;
    }
    if (is_float) {
        line(backend, "%s %s, %s [rbp%+d]", size == 4 ? "movss" : "movsd", reg_name(scratch, size),
             size_word(size), backend->spill_of[value]);
    } else {
        line(backend, "mov %s, %s [rbp%+d]", reg_name(scratch, size), size_word(size),
             backend->spill_of[value]);
    }
    return scratch;
}

static int define_target(Backend *backend, int value, int scratch) {
    int reg = backend->reg_of[value];
    return reg >= 0 ? reg : scratch;
}

static void finish_define(Backend *backend, int value, int reg) {
    IrFunc *function = backend->func;
    int size = value_size(function, value);
    int is_float = ir_type_is_float((IrType)function->insts[value].type);
    if (backend->reg_of[value] >= 0) return;
    if (backend->spill_of[value] == 0) return;
    if (is_float) {
        line(backend, "%s %s [rbp%+d], %s", size == 4 ? "movss" : "movsd", size_word(size),
             backend->spill_of[value], reg_name(reg, size));
    } else {
        line(backend, "mov %s [rbp%+d], %s", size_word(size), backend->spill_of[value],
             reg_name(reg, size));
    }
}

/* --------------------------------------------------------- parallel copies */

typedef struct {
    int kind; /* 0 register, 1 stack, 2 immediate, 3 none */
    int reg;
    int offset;
    long long imm;
} Loc;

typedef struct {
    Loc destination;
    Loc source;
    int size;
    unsigned char is_float;
    unsigned char done;
} Copy;

static Loc loc_none(void) {
    Loc location;
    location.kind = 3;
    location.reg = -1;
    location.offset = 0;
    location.imm = 0;
    return location;
}

static Loc loc_reg(int reg) {
    Loc location = loc_none();
    location.kind = 0;
    location.reg = reg;
    return location;
}

static Loc loc_stack(int offset) {
    Loc location = loc_none();
    location.kind = 1;
    location.offset = offset;
    return location;
}

static Loc loc_imm(long long value) {
    Loc location = loc_none();
    location.kind = 2;
    location.imm = value;
    return location;
}

static int loc_equal(Loc a, Loc b) {
    if (a.kind != b.kind) return 0;
    if (a.kind == 0) return a.reg == b.reg;
    if (a.kind == 1) return a.offset == b.offset;
    if (a.kind == 2) return a.imm == b.imm;
    return 1;
}

static void emit_move(Backend *backend, Loc destination, Loc source, int size, int is_float) {
    if (loc_equal(destination, source)) return;
    if (destination.kind == 0 && source.kind == 0) {
        if (is_float) {
            line(backend, "movaps %s, %s", reg_name(destination.reg, size), reg_name(source.reg, size));
        } else {
            line(backend, "mov %s, %s", reg_name(destination.reg, size), reg_name(source.reg, size));
        }
        return;
    }
    if (destination.kind == 0 && source.kind == 1) {
        if (is_float) {
            line(backend, "%s %s, %s [rbp%+d]", size == 4 ? "movss" : "movsd",
                 reg_name(destination.reg, size), size_word(size), source.offset);
        } else {
            line(backend, "mov %s, %s [rbp%+d]", reg_name(destination.reg, size), size_word(size),
                 source.offset);
        }
        return;
    }
    if (destination.kind == 0 && source.kind == 2) {
        line(backend, "mov %s, %lld", reg_name(destination.reg, size < 4 ? 4 : size), source.imm);
        return;
    }
    if (destination.kind == 1 && source.kind == 0) {
        if (is_float) {
            line(backend, "%s %s [rbp%+d], %s", size == 4 ? "movss" : "movsd", size_word(size),
                 destination.offset, reg_name(source.reg, size));
        } else {
            line(backend, "mov %s [rbp%+d], %s", size_word(size), destination.offset,
                 reg_name(source.reg, size));
        }
        return;
    }
    if (destination.kind == 1 && source.kind == 2) {
        line(backend, "mov %s [rbp%+d], %lld", size_word(size), destination.offset, source.imm);
        return;
    }
    if (destination.kind == 1 && source.kind == 1) {
        int scratch = is_float ? SCRATCH_XMM0 : SCRATCH_INT0;
        emit_move(backend, loc_reg(scratch), source, size, is_float);
        emit_move(backend, destination, loc_reg(scratch), size, is_float);
        return;
    }
}

/* Emits `destination <- source` for all copies at once, breaking cycles with a
   scratch register. */
static void emit_parallel_copy(Backend *backend, Copy *copies, int count) {
    int remaining = count;
    while (remaining > 0) {
        int progressed = 0;
        int index;
        for (index = 0; index < count; index += 1) {
            int blocked = 0;
            int other;
            if (copies[index].done) continue;
            if (loc_equal(copies[index].destination, copies[index].source)) {
                copies[index].done = 1;
                remaining -= 1;
                progressed = 1;
                continue;
            }
            for (other = 0; other < count; other += 1) {
                if (copies[other].done || other == index) continue;
                if (loc_equal(copies[other].source, copies[index].destination)) {
                    blocked = 1;
                    break;
                }
            }
            if (blocked) continue;
            emit_move(backend, copies[index].destination, copies[index].source, copies[index].size,
                      copies[index].is_float);
            copies[index].done = 1;
            remaining -= 1;
            progressed = 1;
        }
        if (progressed) continue;
        /* Every remaining copy is part of a cycle: break one with a scratch. */
        for (index = 0; index < count; index += 1) {
            if (copies[index].done) continue;
            {
                int scratch = copies[index].is_float ? SCRATCH_XMM1 : SCRATCH_INT1;
                int other;
                emit_move(backend, loc_reg(scratch), copies[index].source, copies[index].size,
                          copies[index].is_float);
                for (other = 0; other < count; other += 1) {
                    if (copies[other].done) continue;
                    if (loc_equal(copies[other].source, copies[index].source)) {
                        copies[other].source = loc_reg(scratch);
                    }
                }
            }
            break;
        }
    }
}

static Loc value_location(Backend *backend, int value) {
    IrFunc *function = backend->func;
    if (backend->folded[value]) return loc_imm(function->insts[value].imm);
    if (backend->reg_of[value] >= 0) return loc_reg(backend->reg_of[value]);
    if (backend->spill_of[value] != 0) return loc_stack(backend->spill_of[value]);
    return loc_imm(0);
}

/* Copies phi inputs into the phi's own location at the end of a predecessor. */
static void emit_phi_copies(Backend *backend, int from_block, int to_block) {
    IrFunc *function = backend->func;
    IrBlock *target = &function->blocks[to_block];
    Copy copies[64];
    int count = 0;
    int cursor;
    for (cursor = 0; cursor < target->instructions.count && count < 64; cursor += 1) {
        int id = target->instructions.data[cursor];
        int input;
        if (function->insts[id].op != IR_PHI) break;
        for (input = 0; input < ir_arg_count(function, id); input += 1) {
            if (ir_phi_pred(function, id, input) != from_block) continue;
            {
                int source = ir_arg(function, id, input);
                if (source == IR_NONE) continue;
                copies[count].destination = value_location(backend, id);
                copies[count].source = value_location(backend, source);
                copies[count].size = value_size(function, id);
                copies[count].is_float =
                    (unsigned char)ir_type_is_float((IrType)function->insts[id].type);
                copies[count].done = 0;
                count += 1;
            }
        }
    }
    if (count > 0) emit_parallel_copy(backend, copies, count);
}

/* ------------------------------------------------------------- instructions */

static const char *condition_suffix(IrOp op) {
    switch (op) {
    case IR_EQ: return "e";
    case IR_NE: return "ne";
    case IR_SLT: return "l";
    case IR_SLE: return "le";
    case IR_ULT: return "b";
    case IR_ULE: return "be";
    default: return "e";
    }
}

static const char *binary_mnemonic(IrOp op) {
    switch (op) {
    case IR_ADD: return "add";
    case IR_SUB: return "sub";
    case IR_AND: return "and";
    case IR_OR: return "or";
    case IR_XOR: return "xor";
    case IR_SHL: return "shl";
    case IR_SHR: return "shr";
    case IR_SAR: return "sar";
    case IR_FADD: return "adds";
    case IR_FSUB: return "subs";
    case IR_FMUL: return "muls";
    case IR_FDIV: return "divs";
    default: return "?";
    }
}

static void emit_operand_text(Backend *backend, char *buffer, size_t capacity, int value, int scratch,
                              int size) {
    IrFunc *function = backend->func;
    if (backend->folded[value]) {
        snprintf(buffer, capacity, "%lld", function->insts[value].imm);
        return;
    }
    if (backend->reg_of[value] < 0 && backend->spill_of[value] != 0 &&
        !ir_type_is_float((IrType)function->insts[value].type)) {
        snprintf(buffer, capacity, "%s [rbp%+d]", size_word(size), backend->spill_of[value]);
        return;
    }
    snprintf(buffer, capacity, "%s", reg_name(operand(backend, value, scratch), size));
}

static void emit_binary(Backend *backend, int id) {
    IrFunc *function = backend->func;
    IrInst *inst = &function->insts[id];
    int size = value_size(function, id);
    int destination = define_target(backend, id, SCRATCH_INT0);
    char right[64];

    if (size < 4) size = 4;

    /* Two-address form: move the left operand into the destination first. */
    if (inst->op == IR_SHL || inst->op == IR_SHR || inst->op == IR_SAR) {
        if (backend->folded[inst->arg1]) {
            int left = operand(backend, inst->arg0, SCRATCH_INT0);
            if (left != destination) {
                line(backend, "mov %s, %s", reg_name(destination, size), reg_name(left, size));
            }
            line(backend, "%s %s, %lld", binary_mnemonic((IrOp)inst->op), reg_name(destination, size),
                 function->insts[inst->arg1].imm & (size == 8 ? 63 : 31));
            finish_define(backend, id, destination);
            return;
        }
        {
            /* A variable shift count has to reach cl, which may itself hold the
               left operand or be the destination, so both are staged first. */
            int amount = operand(backend, inst->arg1, SCRATCH_INT1);
            int left = operand(backend, inst->arg0, SCRATCH_INT0);
            int work = destination != R_RCX ? destination : SCRATCH_INT0;
            if (work == amount && amount != R_RCX) {
                line(backend, "mov %s, %s", reg_name(SCRATCH_INT1, 4), reg_name(amount, 4));
                amount = SCRATCH_INT1;
            }
            if (left != work) {
                line(backend, "mov %s, %s", reg_name(work, size), reg_name(left, size));
            }
            if (amount != R_RCX) line(backend, "mov cl, %s", reg_name(amount, 1));
            line(backend, "%s %s, cl", binary_mnemonic((IrOp)inst->op), reg_name(work, size));
            if (work != destination) {
                line(backend, "mov %s, %s", reg_name(destination, size), reg_name(work, size));
            }
            finish_define(backend, id, destination);
            return;
        }
    }

    {
        int right_reg = backend->folded[inst->arg1] ? -1 : backend->reg_of[inst->arg1];
        int commutative = ir_is_commutative((IrOp)inst->op);
        int left;

        /* Writing the destination first would destroy a right operand that
           happens to share the same register. */
        if (right_reg >= 0 && right_reg == destination && inst->arg0 != inst->arg1) {
            if (commutative) {
                left = operand(backend, inst->arg0, SCRATCH_INT0);
                line(backend, "%s %s, %s", binary_mnemonic((IrOp)inst->op),
                     reg_name(destination, size), reg_name(left, size));
                finish_define(backend, id, destination);
                return;
            }
            line(backend, "mov %s, %s", reg_name(SCRATCH_INT1, size), reg_name(right_reg, size));
            left = operand(backend, inst->arg0, SCRATCH_INT0);
            if (left != destination) {
                line(backend, "mov %s, %s", reg_name(destination, size), reg_name(left, size));
            }
            line(backend, "%s %s, %s", binary_mnemonic((IrOp)inst->op), reg_name(destination, size),
                 reg_name(SCRATCH_INT1, size));
            finish_define(backend, id, destination);
            return;
        }

        left = operand(backend, inst->arg0, SCRATCH_INT0);
        emit_operand_text(backend, right, sizeof(right), inst->arg1, SCRATCH_INT1, size);
        if (left != destination) {
            line(backend, "mov %s, %s", reg_name(destination, size), reg_name(left, size));
        }
        line(backend, "%s %s, %s", binary_mnemonic((IrOp)inst->op), reg_name(destination, size), right);
    }
    finish_define(backend, id, destination);
}

static void emit_multiply(Backend *backend, int id) {
    IrFunc *function = backend->func;
    IrInst *inst = &function->insts[id];
    int size = value_size(function, id);
    int destination = define_target(backend, id, SCRATCH_INT0);
    if (size < 4) size = 4;
    if (backend->folded[inst->arg1]) {
        int left = operand(backend, inst->arg0, SCRATCH_INT0);
        line(backend, "imul %s, %s, %lld", reg_name(destination, size), reg_name(left, size),
             function->insts[inst->arg1].imm);
    } else {
        int right_reg = backend->reg_of[inst->arg1];
        int left;
        if (right_reg >= 0 && right_reg == destination && inst->arg0 != inst->arg1) {
            left = operand(backend, inst->arg0, SCRATCH_INT0);
            line(backend, "imul %s, %s", reg_name(destination, size), reg_name(left, size));
            finish_define(backend, id, destination);
            return;
        }
        left = operand(backend, inst->arg0, SCRATCH_INT0);
        {
            int right = operand(backend, inst->arg1, SCRATCH_INT1);
            if (left != destination) {
                line(backend, "mov %s, %s", reg_name(destination, size), reg_name(left, size));
            }
            line(backend, "imul %s, %s", reg_name(destination, size), reg_name(right, size));
        }
    }
    finish_define(backend, id, destination);
}

static void emit_divide(Backend *backend, int id) {
    IrFunc *function = backend->func;
    IrInst *inst = &function->insts[id];
    int size = value_size(function, id);
    int is_signed = inst->op == IR_SDIV || inst->op == IR_SREM;
    int wants_remainder = inst->op == IR_SREM || inst->op == IR_UREM;
    int divisor;
    int dividend;
    int destination = define_target(backend, id, SCRATCH_INT0);
    if (size < 4) size = 4;

    /* Read the divisor before rax and rdx are overwritten. */
    divisor = operand(backend, inst->arg1, SCRATCH_INT1);
    if (divisor == R_RAX || divisor == R_RDX) {
        line(backend, "mov %s, %s", reg_name(SCRATCH_INT1, size), reg_name(divisor, size));
        divisor = SCRATCH_INT1;
    }
    dividend = operand(backend, inst->arg0, SCRATCH_INT0);
    if (dividend != R_RAX) {
        line(backend, "mov %s, %s", reg_name(R_RAX, size), reg_name(dividend, size));
    }
    if (is_signed) {
        line(backend, "%s", size == 8 ? "cqo" : "cdq");
        line(backend, "idiv %s", reg_name(divisor, size));
    } else {
        line(backend, "xor %s, %s", reg_name(R_RDX, 4), reg_name(R_RDX, 4));
        line(backend, "div %s", reg_name(divisor, size));
    }
    line(backend, "mov %s, %s", reg_name(destination, size),
         reg_name(wants_remainder ? R_RDX : R_RAX, size));
    finish_define(backend, id, destination);
}

static void emit_compare(Backend *backend, int id) {
    IrFunc *function = backend->func;
    IrInst *inst = &function->insts[id];
    int operand_size = value_size(function, inst->arg0);
    int destination = define_target(backend, id, SCRATCH_INT0);
    char right[64];
    int left;
    if (operand_size < 1) operand_size = 4;
    left = operand(backend, inst->arg0, SCRATCH_INT0);
    emit_operand_text(backend, right, sizeof(right), inst->arg1, SCRATCH_INT1, operand_size);
    line(backend, "cmp %s, %s", reg_name(left, operand_size), right);
    line(backend, "set%s %s", condition_suffix((IrOp)inst->op), reg_name(destination, 1));
    line(backend, "movzx %s, %s", reg_name(destination, 4), reg_name(destination, 1));
    finish_define(backend, id, destination);
}

static void emit_float_compare(Backend *backend, int id) {
    IrFunc *function = backend->func;
    IrInst *inst = &function->insts[id];
    int size = value_size(function, inst->arg0);
    int destination = define_target(backend, id, SCRATCH_INT0);
    int left = operand(backend, inst->arg0, SCRATCH_XMM0);
    int right = operand(backend, inst->arg1, SCRATCH_XMM1);
    const char *compare = size == 4 ? "ucomiss" : "ucomisd";

    switch (inst->op) {
    case IR_FEQ:
        line(backend, "%s %s, %s", compare, reg_name(left, size), reg_name(right, size));
        line(backend, "sete %s", reg_name(destination, 1));
        line(backend, "setnp %s", reg_name(SCRATCH_INT1, 1));
        line(backend, "and %s, %s", reg_name(destination, 1), reg_name(SCRATCH_INT1, 1));
        break;
    case IR_FNE:
        line(backend, "%s %s, %s", compare, reg_name(left, size), reg_name(right, size));
        line(backend, "setne %s", reg_name(destination, 1));
        line(backend, "setp %s", reg_name(SCRATCH_INT1, 1));
        line(backend, "or %s, %s", reg_name(destination, 1), reg_name(SCRATCH_INT1, 1));
        break;
    case IR_FLT:
        line(backend, "%s %s, %s", compare, reg_name(right, size), reg_name(left, size));
        line(backend, "seta %s", reg_name(destination, 1));
        break;
    default:
        line(backend, "%s %s, %s", compare, reg_name(right, size), reg_name(left, size));
        line(backend, "setae %s", reg_name(destination, 1));
        break;
    }
    line(backend, "movzx %s, %s", reg_name(destination, 4), reg_name(destination, 1));
    finish_define(backend, id, destination);
}

static void emit_call(Backend *backend, int id) {
    IrFunc *function = backend->func;
    IrInst *inst = &function->insts[id];
    int argument_count = inst->extra_count;
    Copy copies[32];
    int copy_count = 0;
    int index;
    int callee_reg = -1;

    /* Stack arguments beyond the fourth go into the outgoing area. */
    for (index = argument_count - 1; index >= 4; index -= 1) {
        int value = function->extra.data[inst->extra_start + index];
        int size = value_size(function, value);
        int is_float = ir_type_is_float((IrType)function->insts[value].type);
        int scratch = is_float ? SCRATCH_XMM0 : SCRATCH_INT0;
        if (backend->folded[value]) {
            line(backend, "mov QWORD PTR [rsp+%d], %lld", index * 8, function->insts[value].imm);
            continue;
        }
        {
            int reg = operand(backend, value, scratch);
            if (is_float) {
                line(backend, "%s %s [rsp+%d], %s", size == 4 ? "movss" : "movsd", size_word(size),
                     index * 8, reg_name(reg, size));
            } else {
                line(backend, "mov QWORD PTR [rsp+%d], %s", index * 8, reg_name(reg, 8));
            }
        }
    }

    /* Read an indirect callee before the argument registers are written. */
    if (inst->symbol == NULL && inst->arg0 != IR_NONE) {
        int reg = operand(backend, inst->arg0, SCRATCH_INT0);
        if (reg != SCRATCH_INT0) {
            line(backend, "mov %s, %s", reg_name(SCRATCH_INT0, 8), reg_name(reg, 8));
        }
        callee_reg = SCRATCH_INT0;
    }

    for (index = 0; index < argument_count && index < 4; index += 1) {
        int value = function->extra.data[inst->extra_start + index];
        int is_float = ir_type_is_float((IrType)function->insts[value].type);
        int size = value_size(function, value);
        copies[copy_count].destination =
            loc_reg(is_float ? xmm_arg_regs[index] : int_arg_regs[index]);
        copies[copy_count].source = value_location(backend, value);
        copies[copy_count].size = is_float ? size : 8;
        copies[copy_count].is_float = (unsigned char)is_float;
        copies[copy_count].done = 0;
        copy_count += 1;
    }
    if (copy_count > 0) emit_parallel_copy(backend, copies, copy_count);

    /* Variadic callees also expect floating arguments in the integer register. */
    if ((inst->flags & IR_FLAG_VARIADIC_CALL) != 0) {
        for (index = 0; index < argument_count && index < 4; index += 1) {
            int value = function->extra.data[inst->extra_start + index];
            if (!ir_type_is_float((IrType)function->insts[value].type)) continue;
            line(backend, "movq %s, %s", reg_name(int_arg_regs[index], 8),
                 reg_name(xmm_arg_regs[index], 8));
        }
    }

    if (inst->symbol != NULL) {
        line(backend, "call %s", masm_symbol(inst->symbol));
    } else {
        line(backend, "call %s", reg_name(callee_reg >= 0 ? callee_reg : SCRATCH_INT0, 8));
    }

    if (inst->type != IRT_VOID) {
        int is_float = ir_type_is_float((IrType)inst->type);
        int size = value_size(function, id);
        int destination = define_target(backend, id, is_float ? SCRATCH_XMM0 : SCRATCH_INT0);
        int source = is_float ? R_XMM0 : R_RAX;
        if (destination != source) {
            if (is_float) {
                line(backend, "movaps %s, %s", reg_name(destination, size), reg_name(source, size));
            } else {
                line(backend, "mov %s, %s", reg_name(destination, size < 4 ? 4 : size),
                     reg_name(source, size < 4 ? 4 : size));
            }
        }
        finish_define(backend, id, destination);
    }
}

static void emit_memcpy(Backend *backend, int id) {
    IrFunc *function = backend->func;
    IrInst *inst = &function->insts[id];
    int destination = operand(backend, inst->arg0, SCRATCH_INT0);
    int source;
    line(backend, "mov rdi, %s", reg_name(destination, 8));
    source = operand(backend, inst->arg1, SCRATCH_INT1);
    line(backend, "mov rsi, %s", reg_name(source, 8));
    line(backend, "mov rcx, %lld", inst->imm);
    line(backend, "rep movsb");
}

static void emit_convert(Backend *backend, int id) {
    IrFunc *function = backend->func;
    IrInst *inst = &function->insts[id];
    int source_size = value_size(function, inst->arg0);
    int result_size = value_size(function, id);
    int destination;

    switch (inst->op) {
    case IR_SEXT: {
        int source = operand(backend, inst->arg0, SCRATCH_INT0);
        destination = define_target(backend, id, SCRATCH_INT0);
        if (source_size == 4 && result_size == 8) {
            line(backend, "movsxd %s, %s", reg_name(destination, 8), reg_name(source, 4));
        } else {
            line(backend, "movsx %s, %s", reg_name(destination, result_size < 4 ? 4 : result_size),
                 reg_name(source, source_size));
        }
        break;
    }
    case IR_ZEXT: {
        int source = operand(backend, inst->arg0, SCRATCH_INT0);
        destination = define_target(backend, id, SCRATCH_INT0);
        if (source_size >= 4) {
            line(backend, "mov %s, %s", reg_name(destination, 4), reg_name(source, 4));
        } else {
            line(backend, "movzx %s, %s", reg_name(destination, result_size < 4 ? 4 : result_size),
                 reg_name(source, source_size));
        }
        break;
    }
    case IR_TRUNC: {
        int source = operand(backend, inst->arg0, SCRATCH_INT0);
        destination = define_target(backend, id, SCRATCH_INT0);
        line(backend, "mov %s, %s", reg_name(destination, result_size < 4 ? result_size : 4),
             reg_name(source, result_size < 4 ? result_size : 4));
        break;
    }
    case IR_FPEXT: {
        int source = operand(backend, inst->arg0, SCRATCH_XMM0);
        destination = define_target(backend, id, SCRATCH_XMM0);
        line(backend, "cvtss2sd %s, %s", reg_name(destination, 8), reg_name(source, 4));
        break;
    }
    case IR_FPTRUNC: {
        int source = operand(backend, inst->arg0, SCRATCH_XMM0);
        destination = define_target(backend, id, SCRATCH_XMM0);
        line(backend, "cvtsd2ss %s, %s", reg_name(destination, 4), reg_name(source, 8));
        break;
    }
    case IR_FPTOSI:
    case IR_FPTOUI: {
        int source = operand(backend, inst->arg0, SCRATCH_XMM0);
        destination = define_target(backend, id, SCRATCH_INT0);
        line(backend, "%s %s, %s", source_size == 4 ? "cvttss2si" : "cvttsd2si",
             reg_name(destination, result_size < 4 ? 4 : result_size), reg_name(source, source_size));
        break;
    }
    case IR_SITOFP:
    case IR_UITOFP: {
        int source = operand(backend, inst->arg0, SCRATCH_INT0);
        destination = define_target(backend, id, SCRATCH_XMM0);
        line(backend, "%s %s, %s", result_size == 4 ? "cvtsi2ss" : "cvtsi2sd",
             reg_name(destination, result_size), reg_name(source, source_size < 4 ? 4 : source_size));
        break;
    }
    default: {
        int source = operand(backend, inst->arg0, SCRATCH_INT0);
        destination = define_target(backend, id, SCRATCH_INT0);
        line(backend, "mov %s, %s", reg_name(destination, result_size), reg_name(source, result_size));
        break;
    }
    }
    finish_define(backend, id, destination);
}

static void emit_instruction(Backend *backend, int id, int block_index) {
    IrFunc *function = backend->func;
    IrInst *inst = &function->insts[id];

    switch (inst->op) {
    case IR_NOP:
    case IR_PHI:
    case IR_ARG: return;
    case IR_CONST: {
        int size = value_size(function, id);
        int destination;
        if (backend->folded[id]) return;
        destination = define_target(backend, id, SCRATCH_INT0);
        if (inst->imm == 0) {
            line(backend, "xor %s, %s", reg_name(destination, 4), reg_name(destination, 4));
        } else if (fits_int32(inst->imm) || size <= 4) {
            line(backend, "mov %s, %lld", reg_name(destination, size < 4 ? 4 : size), inst->imm);
        } else {
            line(backend, "mov %s, %lld", reg_name(destination, 8), inst->imm);
        }
        finish_define(backend, id, destination);
        return;
    }
    case IR_FCONST: {
        int size = value_size(function, id);
        int destination = define_target(backend, id, SCRATCH_XMM0);
        int label = float_constant_label(backend, inst->imm, size);
        line(backend, "%s %s, %s __ddc_fc%d", size == 4 ? "movss" : "movsd",
             reg_name(destination, size), size_word(size), label);
        finish_define(backend, id, destination);
        return;
    }
    case IR_GLOBAL_ADDR: {
        int destination = define_target(backend, id, SCRATCH_INT0);
        if (inst->imm != 0) {
            line(backend, "lea %s, %s+%lld", reg_name(destination, 8), masm_symbol(inst->symbol), inst->imm);
        } else {
            line(backend, "lea %s, %s", reg_name(destination, 8), masm_symbol(inst->symbol));
        }
        finish_define(backend, id, destination);
        return;
    }
    case IR_FRAME_ADDR: {
        int destination = define_target(backend, id, SCRATCH_INT0);
        line(backend, "lea %s, [rbp%+d]", reg_name(destination, 8),
             backend->slot_offset[(int)inst->imm]);
        finish_define(backend, id, destination);
        return;
    }
    case IR_ADD: case IR_SUB: case IR_AND: case IR_OR: case IR_XOR:
    case IR_SHL: case IR_SHR: case IR_SAR: emit_binary(backend, id); return;
    case IR_MUL: emit_multiply(backend, id); return;
    case IR_SDIV: case IR_UDIV: case IR_SREM: case IR_UREM: emit_divide(backend, id); return;
    case IR_NEG: {
        int size = value_size(function, id);
        int source = operand(backend, inst->arg0, SCRATCH_INT0);
        int destination = define_target(backend, id, SCRATCH_INT0);
        if (source != destination) line(backend, "mov %s, %s", reg_name(destination, size), reg_name(source, size));
        line(backend, "neg %s", reg_name(destination, size));
        finish_define(backend, id, destination);
        return;
    }
    case IR_NOT: {
        int size = value_size(function, id);
        int source = operand(backend, inst->arg0, SCRATCH_INT0);
        int destination = define_target(backend, id, SCRATCH_INT0);
        if (source != destination) line(backend, "mov %s, %s", reg_name(destination, size), reg_name(source, size));
        line(backend, "not %s", reg_name(destination, size));
        finish_define(backend, id, destination);
        return;
    }
    case IR_EQ: case IR_NE: case IR_SLT: case IR_SLE: case IR_ULT: case IR_ULE:
        emit_compare(backend, id);
        return;
    case IR_FEQ: case IR_FNE: case IR_FLT: case IR_FLE: emit_float_compare(backend, id); return;
    case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV: {
        int size = value_size(function, id);
        int left = operand(backend, inst->arg0, SCRATCH_XMM0);
        int right = operand(backend, inst->arg1, SCRATCH_XMM1);
        int destination = define_target(backend, id, SCRATCH_XMM0);
        if (left != destination) {
            line(backend, "movaps %s, %s", reg_name(destination, size), reg_name(left, size));
        }
        line(backend, "%s%s %s, %s", binary_mnemonic((IrOp)inst->op), size == 4 ? "s" : "d",
             reg_name(destination, size), reg_name(right, size));
        finish_define(backend, id, destination);
        return;
    }
    case IR_FNEG: {
        int size = value_size(function, id);
        int source = operand(backend, inst->arg0, SCRATCH_XMM0);
        int destination = define_target(backend, id, SCRATCH_XMM0);
        if (source != destination) {
            line(backend, "movaps %s, %s", reg_name(destination, size), reg_name(source, size));
        }
        if (size == 4) {
            line(backend, "mov %s, 080000000H", reg_name(SCRATCH_INT0, 4));
            line(backend, "movd %s, %s", reg_name(SCRATCH_XMM1, 4), reg_name(SCRATCH_INT0, 4));
            line(backend, "xorps %s, %s", reg_name(destination, size), reg_name(SCRATCH_XMM1, size));
        } else {
            line(backend, "mov %s, 08000000000000000H", reg_name(SCRATCH_INT0, 8));
            line(backend, "movq %s, %s", reg_name(SCRATCH_XMM1, 8), reg_name(SCRATCH_INT0, 8));
            line(backend, "xorpd %s, %s", reg_name(destination, size), reg_name(SCRATCH_XMM1, size));
        }
        finish_define(backend, id, destination);
        return;
    }
    case IR_SEXT: case IR_ZEXT: case IR_TRUNC: case IR_FPEXT: case IR_FPTRUNC:
    case IR_FPTOSI: case IR_FPTOUI: case IR_SITOFP: case IR_UITOFP: case IR_BITCAST:
        emit_convert(backend, id);
        return;
    case IR_SELECT: {
        int size = value_size(function, id);
        int condition = operand(backend, inst->arg0, SCRATCH_INT0);
        int if_true = operand(backend, inst->arg1, SCRATCH_INT1);
        int destination = define_target(backend, id, SCRATCH_INT0);
        int if_false = operand(backend, inst->arg2, SCRATCH_INT1);
        line(backend, "test %s, %s", reg_name(condition, 4), reg_name(condition, 4));
        if (destination != if_false) line(backend, "mov %s, %s", reg_name(destination, size), reg_name(if_false, size));
        line(backend, "cmovne %s, %s", reg_name(destination, size < 4 ? 4 : size), reg_name(if_true, size < 4 ? 4 : size));
        finish_define(backend, id, destination);
        return;
    }
    case IR_LOAD: {
        int size = value_size(function, id);
        int is_float = ir_type_is_float((IrType)inst->type);
        int address = operand(backend, inst->arg0, SCRATCH_INT0);
        int destination = define_target(backend, id, is_float ? SCRATCH_XMM0 : SCRATCH_INT0);
        if (is_float) {
            line(backend, "%s %s, %s [%s%+lld]", size == 4 ? "movss" : "movsd",
                 reg_name(destination, size), size_word(size), reg_name(address, 8), inst->imm);
        } else {
            line(backend, "mov %s, %s [%s%+lld]", reg_name(destination, size), size_word(size),
                 reg_name(address, 8), inst->imm);
        }
        finish_define(backend, id, destination);
        return;
    }
    case IR_STORE: {
        int size = ir_type_size((IrType)inst->type);
        int is_float = ir_type_is_float((IrType)inst->type);
        int address = operand(backend, inst->arg0, SCRATCH_INT0);
        if (size <= 0) size = 8;
        if (backend->folded[inst->arg1]) {
            line(backend, "mov %s [%s%+lld], %lld", size_word(size), reg_name(address, 8), inst->imm,
                 function->insts[inst->arg1].imm);
            return;
        }
        {
            int value = operand(backend, inst->arg1, is_float ? SCRATCH_XMM1 : SCRATCH_INT1);
            if (is_float) {
                line(backend, "%s %s [%s%+lld], %s", size == 4 ? "movss" : "movsd", size_word(size),
                     reg_name(address, 8), inst->imm, reg_name(value, size));
            } else {
                line(backend, "mov %s [%s%+lld], %s", size_word(size), reg_name(address, 8), inst->imm,
                     reg_name(value, size));
            }
        }
        return;
    }
    case IR_CALL: emit_call(backend, id); return;
    case IR_MEMCPY: emit_memcpy(backend, id); return;
    case IR_JUMP: {
        int target = inst->target0;
        emit_phi_copies(backend, function->insts[id].block, target);
        if (block_index + 1 >= backend->layout.count || backend->layout.data[block_index + 1] != target) {
            line(backend, "jmp __ddc_L%s_%d", backend->label_prefix, target);
        }
        return;
    }
    case IR_BRANCH: {
        int taken = inst->target0;
        int not_taken = inst->target1;
        int condition_value = inst->arg0;
        IrInst *producer = &function->insts[condition_value];
        int owner = function->insts[id].block;

        /* Fuse the comparison into the branch when it feeds only this branch. */
        if (!backend->folded[condition_value] && producer->block == owner &&
            (producer->op == IR_EQ || producer->op == IR_NE || producer->op == IR_SLT ||
             producer->op == IR_SLE || producer->op == IR_ULT || producer->op == IR_ULE) &&
            backend->reg_of[condition_value] < 0 && backend->spill_of[condition_value] == 0) {
            int operand_size = value_size(function, producer->arg0);
            char right[64];
            int left = operand(backend, producer->arg0, SCRATCH_INT0);
            emit_operand_text(backend, right, sizeof(right), producer->arg1, SCRATCH_INT1, operand_size);
            line(backend, "cmp %s, %s", reg_name(left, operand_size), right);
            emit_phi_copies(backend, owner, taken);
            line(backend, "j%s __ddc_L%s_%d", condition_suffix((IrOp)producer->op), backend->label_prefix, taken);
        } else {
            int size = value_size(function, condition_value);
            int condition = operand(backend, condition_value, SCRATCH_INT0);
            line(backend, "test %s, %s", reg_name(condition, size < 4 ? 4 : size),
                 reg_name(condition, size < 4 ? 4 : size));
            emit_phi_copies(backend, owner, taken);
            line(backend, "jne __ddc_L%s_%d", backend->label_prefix, taken);
        }
        emit_phi_copies(backend, owner, not_taken);
        if (block_index + 1 >= backend->layout.count ||
            backend->layout.data[block_index + 1] != not_taken) {
            line(backend, "jmp __ddc_L%s_%d", backend->label_prefix, not_taken);
        }
        return;
    }
    case IR_RETURN: {
        if (inst->arg0 != IR_NONE) {
            int size = value_size(function, inst->arg0);
            int is_float = ir_type_is_float((IrType)function->insts[inst->arg0].type);
            if (backend->folded[inst->arg0]) {
                line(backend, "mov %s, %lld", reg_name(R_RAX, size < 4 ? 4 : size),
                     function->insts[inst->arg0].imm);
            } else {
                int source = operand(backend, inst->arg0, is_float ? SCRATCH_XMM0 : SCRATCH_INT0);
                if (is_float) {
                    if (source != R_XMM0) {
                        line(backend, "%s xmm0, %s", size == 4 ? "movaps" : "movapd",
                             reg_name(source, size));
                    }
                } else if (source != R_RAX) {
                    line(backend, "mov %s, %s", reg_name(R_RAX, size < 4 ? 4 : size),
                         reg_name(source, size < 4 ? 4 : size));
                }
            }
        }
        line(backend, "jmp __ddc_epi_%s", backend->label_prefix);
        return;
    }
    case IR_UNREACHABLE:
        line(backend, "int 3");
        return;
    default:
        diag_error(backend->diagnostics, inst->source_offset, "internal: cannot emit '%s'",
                   ir_op_name((IrOp)inst->op));
        return;
    }
}

/* ------------------------------------------------------------- frame layout */

static void assign_frame(Backend *backend) {
    IrFunc *function = backend->func;
    int index;
    int cursor = backend->spill_cursor;

    backend->slot_offset = (int *)xcalloc((size_t)(function->slot_count > 0 ? function->slot_count : 1), sizeof(int));
    for (index = 0; index < function->slot_count; index += 1) {
        int align = function->slots[index].align > 0 ? function->slots[index].align : 1;
        cursor += function->slots[index].size;
        cursor = (cursor + align - 1) / align * align;
        backend->slot_offset[index] = -cursor;
    }

    /* Space for the callee-saved registers we actually used. */
    cursor = (cursor + 15) / 16 * 16;
    backend->saves_base = cursor;
    for (index = 0; index < R_COUNT; index += 1) {
        if (!backend->used_reg[index] || !is_callee_saved(index) || index == R_RBP) continue;
        cursor += is_xmm(index) ? 16 : 8;
    }

    backend->outgoing_size = 32;
    if (function->max_call_args > 4) backend->outgoing_size = function->max_call_args * 8;
    if (!function->calls_others) backend->outgoing_size = 0;

    backend->locals_size = cursor;
    backend->frame_size = ((cursor + backend->outgoing_size + 15) / 16) * 16;
}

static void emit_prologue(Backend *backend) {
    IrFunc *function = backend->func;
    Copy copies[8];
    int copy_count = 0;
    int index;
    int save_cursor = backend->saves_base;

    line(backend, "push rbp");
    line(backend, "mov rbp, rsp");
    if (backend->frame_size > 0) line(backend, "sub rsp, %d", backend->frame_size);

    for (index = 0; index < R_COUNT; index += 1) {
        if (!backend->used_reg[index] || !is_callee_saved(index) || index == R_RBP) continue;
        save_cursor += is_xmm(index) ? 16 : 8;
        if (is_xmm(index)) {
            line(backend, "movups XMMWORD PTR [rbp-%d], %s", save_cursor, reg_name(index, 8));
        } else {
            line(backend, "mov QWORD PTR [rbp-%d], %s", save_cursor, reg_name(index, 8));
        }
    }

    /* Move incoming parameters to wherever the allocator put them. The register
       arguments move first, as a single parallel copy, so that loading the
       stack arguments cannot clobber an incoming register. */
    for (index = 0; index < function->blocks[function->entry].instructions.count; index += 1) {
        int id = function->blocks[function->entry].instructions.data[index];
        IrInst *inst = &function->insts[id];
        int slot;
        int is_float;
        if (inst->op != IR_ARG) break;
        slot = (int)inst->imm;
        if (slot >= 4) continue;
        is_float = ir_type_is_float((IrType)inst->type);
        if (backend->reg_of[id] < 0 && backend->spill_of[id] == 0) continue;
        if (copy_count >= 8) continue;
        copies[copy_count].destination = value_location(backend, id);
        copies[copy_count].source = loc_reg(is_float ? xmm_arg_regs[slot] : int_arg_regs[slot]);
        copies[copy_count].size = value_size(function, id);
        copies[copy_count].is_float = (unsigned char)is_float;
        copies[copy_count].done = 0;
        copy_count += 1;
    }
    if (copy_count > 0) emit_parallel_copy(backend, copies, copy_count);

    for (index = 0; index < function->blocks[function->entry].instructions.count; index += 1) {
        int id = function->blocks[function->entry].instructions.data[index];
        IrInst *inst = &function->insts[id];
        int slot;
        int is_float;
        int size;
        int scratch;
        if (inst->op != IR_ARG) break;
        slot = (int)inst->imm;
        if (slot < 4) continue;
        if (backend->reg_of[id] < 0 && backend->spill_of[id] == 0) continue;
        is_float = ir_type_is_float((IrType)inst->type);
        size = value_size(function, id);
        scratch = is_float ? SCRATCH_XMM0 : SCRATCH_INT0;
        if (is_float) {
            line(backend, "%s %s, %s [rbp+%d]", size == 4 ? "movss" : "movsd",
                 reg_name(scratch, size), size_word(size), 16 + slot * 8);
        } else {
            line(backend, "mov %s, %s [rbp+%d]", reg_name(scratch, size), size_word(size),
                 16 + slot * 8);
        }
        emit_move(backend, value_location(backend, id), loc_reg(scratch), size, is_float);
    }
}

static void emit_epilogue(Backend *backend) {
    int index;
    int save_cursor = backend->saves_base;

    sb_addf(backend->out, "__ddc_epi_%s:\n", backend->label_prefix);
    for (index = 0; index < R_COUNT; index += 1) {
        if (!backend->used_reg[index] || !is_callee_saved(index) || index == R_RBP) continue;
        save_cursor += is_xmm(index) ? 16 : 8;
        if (is_xmm(index)) {
            line(backend, "movups %s, XMMWORD PTR [rbp-%d]", reg_name(index, 8), save_cursor);
        } else {
            line(backend, "mov %s, QWORD PTR [rbp-%d]", reg_name(index, 8), save_cursor);
        }
    }
    line(backend, "mov rsp, rbp");
    line(backend, "pop rbp");
    line(backend, "ret");
}

/* -------------------------------------------------------------- entry point */

static void build_layout(Backend *backend) {
    IrFunc *function = backend->func;
    int index;
    intvec_init(&backend->layout);
    intvec_init(&backend->order);
    backend->block_start = (int *)xcalloc((size_t)(function->block_count > 0 ? function->block_count : 1), sizeof(int));
    backend->block_end = (int *)xcalloc((size_t)(function->block_count > 0 ? function->block_count : 1), sizeof(int));

    for (index = 0; index < function->rpo.count; index += 1) {
        int block = function->rpo.data[index];
        int cursor;
        intvec_push(&backend->layout, block);
        backend->block_start[block] = backend->order.count;
        for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1) {
            intvec_push(&backend->order, function->blocks[block].instructions.data[cursor]);
        }
        backend->block_end[block] = backend->order.count - 1;
        if (backend->block_end[block] < backend->block_start[block]) {
            backend->block_end[block] = backend->block_start[block];
        }
    }
}

static void generate_function(Backend *backend, IrFunc *function) {
    int index;

    backend->func = function;
    split_critical_edges(function);
    hoist_arguments(function);
    ir_remove_dead_code(function);
    ir_analyze(function);

    backend->reg_of = (int *)xcalloc((size_t)(function->inst_count > 0 ? function->inst_count : 1), sizeof(int));
    backend->spill_of = (int *)xcalloc((size_t)(function->inst_count > 0 ? function->inst_count : 1), sizeof(int));
    backend->folded = (unsigned char *)xcalloc((size_t)(function->inst_count > 0 ? function->inst_count : 1), 1);
    for (index = 0; index < function->inst_count; index += 1) backend->reg_of[index] = -1;
    backend->clobbers = (IntVec *)xcalloc(R_COUNT, sizeof(IntVec));
    for (index = 0; index < R_COUNT; index += 1) intvec_init(&backend->clobbers[index]);
    memset(backend->used_reg, 0, sizeof(backend->used_reg));
    backend->spill_cursor = 0;

    build_layout(backend);
    mark_folded_constants(backend);
    collect_clobbers(backend);
    allocate_registers(backend);
    assign_frame(backend);

    sb_addf(backend->out, "%s PROC\n", masm_symbol(function->name));
    backend->label_prefix = function->name;
    emit_prologue(backend);
    for (index = 0; index < backend->layout.count; index += 1) {
        int block = backend->layout.data[index];
        int cursor;
        sb_addf(backend->out, "__ddc_L%s_%d:\n", backend->label_prefix, block);
        for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1) {
            emit_instruction(backend, function->blocks[block].instructions.data[cursor], index);
        }
    }
    emit_epilogue(backend);
    sb_addf(backend->out, "%s ENDP\n\n", masm_symbol(function->name));

    for (index = 0; index < R_COUNT; index += 1) intvec_free(&backend->clobbers[index]);
    free(backend->clobbers);
    free(backend->reg_of);
    free(backend->spill_of);
    free(backend->folded);
    free(backend->block_start);
    free(backend->block_end);
    free(backend->slot_offset);
    intvec_free(&backend->order);
    intvec_free(&backend->layout);
}

static int symbol_is_defined(TranslationUnit *unit, const char *name) {
    Obj *object;
    for (object = unit->globals; object != NULL; object = object->next) {
        if (object->name != NULL && strcmp(object->name, name) == 0 && object->is_definition) return 1;
    }
    return 0;
}

static void emit_data(Backend *backend, TranslationUnit *unit) {
    Obj *object;
    sb_add(backend->out, "_DATA SEGMENT\n");
    for (object = unit->globals; object != NULL; object = object->next) {
        Relocation *relocation;
        int offset = 0;
        if (object->kind != OBJ_GLOBAL || !object->is_definition) continue;
        if (!object->is_static) sb_addf(backend->out, "PUBLIC %s\n", masm_symbol(object->name));
        sb_addf(backend->out, "ALIGN %d\n", object->type->align > 16 ? 16 : object->type->align);
        sb_addf(backend->out, "%s LABEL BYTE\n", masm_symbol(object->name));
        while (offset < object->init_size) {
            int is_relocation = 0;
            for (relocation = object->relocations; relocation != NULL; relocation = relocation->next) {
                if (relocation->offset != offset) continue;
                if (relocation->addend != 0) {
                    sb_addf(backend->out, "    DQ %s + %lld\n", masm_symbol(relocation->symbol), relocation->addend);
                } else {
                    sb_addf(backend->out, "    DQ %s\n", masm_symbol(relocation->symbol));
                }
                offset += 8;
                is_relocation = 1;
                break;
            }
            if (is_relocation) continue;
            {
                int run = 0;
                sb_add(backend->out, "    DB ");
                while (offset < object->init_size && run < 16) {
                    sb_addf(backend->out, "%s0%02XH", run != 0 ? ", " : "",
                            (unsigned int)(unsigned char)object->init_bytes[offset]);
                    offset += 1;
                    run += 1;
                }
                sb_add(backend->out, "\n");
            }
        }
        if (object->init_size == 0) sb_add(backend->out, "    DB 000H\n");
    }
}

int x64_generate(IrModule *module, TranslationUnit *unit, Diagnostics *diagnostics, StrBuf *out) {
    Backend backend;
    IrFunc *function;
    Obj *object;
    StrBuf body;

    memset(&backend, 0, sizeof(backend));
    backend.unit = unit;
    backend.diagnostics = diagnostics;

    sb_init(&body);
    backend.out = &body;
    for (function = module->functions; function != NULL; function = function->next) {
        generate_function(&backend, function);
    }

    sb_add(out, "; generated by ddc\n");
    sb_add(out, "OPTION DOTNAME\n");
    sb_add(out, "OPTION CASEMAP:NONE\n\n");

    for (object = unit->globals; object != NULL; object = object->next) {
        Obj *earlier;
        int already = 0;
        if (object->name == NULL || object->is_definition) continue;
        if (symbol_is_defined(unit, object->name)) continue;
        for (earlier = unit->globals; earlier != object; earlier = earlier->next) {
            if (earlier->name != NULL && strcmp(earlier->name, object->name) == 0) already = 1;
        }
        if (already) continue;
        if (object->kind == OBJ_FUNCTION) {
            sb_addf(out, "EXTERN %s:PROC\n", masm_symbol(object->name));
        } else if (object->kind == OBJ_GLOBAL) {
            sb_addf(out, "EXTERN %s:BYTE\n", masm_symbol(object->name));
        }
    }
    sb_add(out, "\n");

    backend.out = out;
    emit_data(&backend, unit);
    {
        int index;
        for (index = 0; index < backend.float_count; index += 1) {
            sb_addf(out, "ALIGN 16\n__ddc_fc%d LABEL BYTE\n", backend.float_pool[index].label);
            if (backend.float_pool[index].size == 4) {
                sb_addf(out, "    DD 0%08XH\n", (unsigned int)backend.float_pool[index].bits);
            } else {
                sb_addf(out, "    DQ 0%016llXH\n", (unsigned long long)backend.float_pool[index].bits);
            }
        }
    }
    sb_add(out, "_DATA ENDS\n\n");

    sb_add(out, "_TEXT SEGMENT\n");
    for (function = module->functions; function != NULL; function = function->next) {
        if (!function->is_static) sb_addf(out, "PUBLIC %s\n", masm_symbol(function->name));
    }
    sb_addn(out, body.data != NULL ? body.data : "", body.count);
    sb_add(out, "_TEXT ENDS\n\nEND\n");

    sb_free(&body);
    free(backend.float_pool);
    return diagnostics->error_count == 0;
}
