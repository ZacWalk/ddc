#include "x64.h"
#include "coff.h"
#include "intrin.h"
#include "x64_encode.h"

#include <limits.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/* ---------------------------------------------------------------- registers */

enum
{
	// clang-format off
	R_RAX = 0, R_RCX, R_RDX, R_RBX, R_RSP, R_RBP, R_RSI, R_RDI,
	R_R8, R_R9, R_R10, R_R11, R_R12, R_R13, R_R14, R_R15,
	R_XMM0 = 16, R_XMM1, R_XMM2, R_XMM3, R_XMM4, R_XMM5, R_XMM6, R_XMM7,
	R_XMM8, R_XMM9, R_XMM10, R_XMM11, R_XMM12, R_XMM13, R_XMM14, R_XMM15,
	R_COUNT = 32
	// clang-format on
};

static const char* name64[16] = {"rax", "rcx", "rdx", "rbx", "rsp", "rbp", "rsi", "rdi",
                                 "r8",  "r9",  "r10", "r11", "r12", "r13", "r14", "r15"};
static const char* name32[16] = {"eax", "ecx", "edx",  "ebx",  "esp",  "ebp",  "esi",  "edi",
                                 "r8d", "r9d", "r10d", "r11d", "r12d", "r13d", "r14d", "r15d"};
static const char* name16[16] = {"ax",  "cx",  "dx",   "bx",   "sp",   "bp",   "si",   "di",
                                 "r8w", "r9w", "r10w", "r11w", "r12w", "r13w", "r14w", "r15w"};
static const char* name8[16] = {"al",  "cl",  "dl",   "bl",   "spl",  "bpl",  "sil",  "dil",
                                "r8b", "r9b", "r10b", "r11b", "r12b", "r13b", "r14b", "r15b"};
static const char* name_xmm[16] = {"xmm0", "xmm1", "xmm2",  "xmm3",  "xmm4",  "xmm5",  "xmm6",  "xmm7",
                                   "xmm8", "xmm9", "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15"};

static const char* name_ymm[16] = {"ymm0", "ymm1", "ymm2",  "ymm3",  "ymm4",  "ymm5",  "ymm6",  "ymm7",
                                   "ymm8", "ymm9", "ymm10", "ymm11", "ymm12", "ymm13", "ymm14", "ymm15"};
static const char* name_zmm[16] = {"zmm0", "zmm1", "zmm2",  "zmm3",  "zmm4",  "zmm5",  "zmm6",  "zmm7",
                                   "zmm8", "zmm9", "zmm10", "zmm11", "zmm12", "zmm13", "zmm14", "zmm15"};

/* R10, R11, XMM4 and XMM5 stay out of the allocator so spilled operands always
   have somewhere to land. */
static const int int_allocatable[] = {R_RAX, R_RCX, R_RDX, R_R8, R_R9, R_RBX, R_RSI, R_RDI, R_R12, R_R13, R_R14, R_R15};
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

static int is_xmm(int reg)
{
	return reg >= R_XMM0;
}

/* MASM treats its directives, operators and instruction mnemonics as reserved,
   so a C identifier such as `name`, `size` or `add` cannot be written directly.
   Colliding names are rewritten deterministically, which keeps definitions and
   references consistent across translation units compiled by ddc. */
static const char* masm_reserved_words[] =
	{"abs", "addr", "align", "alias", "assume", "at", "byte", "carry", "casemap", "catstr", "code", "comm", "comment",
     "const", "cref", "data", "db", "dd", "df", "dosseg", "dq", "dt", "dup", "dw", "dword", "echo", "else", "elseif",
     "end", "endif", "endm", "endp", "ends", "eq", "equ", "err", "even", "exit", "extern", "externdef", "far",
     "fardata", "for", "forc", "fword", "ge", "goto", "group", "gt", "high", "highword", "if", "ifdef", "ifdif", "ife",
     "ifidn", "ifnb", "ifndef", "imagerel", "include", "includelib", "instr", "invoke", "irp", "irpc", "label", "le",
     "length", "lengthof", "local", "low", "lowword", "lroffset", "lt", "macro", "mask", "model", "name", "ne", "near",
     "nothing", "offset", "opattr", "option", "org", "oword", "page", "para", "proc", "proto", "ptr", "public", "purge",
     "pushcontext", "qword", "real4", "real8", "real10", "record", "repeat", "rept", "sbyte", "sdword", "seg",
     "segment", "short", "size", "sizeof", "sizestr", "sqword", "stack", "struct", "sword", "subtitle", "substr",
     "tbyte", "textequ", "this", "title", "type", "typedef", "union", "unknown", "uses", "while", "width", "word",
     "xmmword", "ymmword",
     /* Not reserved by MASM, but the segments ddc's own output opens, so a C object of that name
         would be a second definition of the segment. */
     "_data", "_text",
     /* Instruction mnemonics that are plausible C identifiers. */
     "aaa", "aad", "aam", "aas", "adc", "add", "and", "bound", "bt", "btc", "btr", "bts", "call", "cbw", "cdq", "clc",
     "cld", "cli", "cmc", "cmp", "cwd", "daa", "das", "dec", "div", "enter", "hlt", "idiv", "imul", "in", "inc", "ins",
     "int", "into", "iret", "jmp", "lahf", "lds", "lea", "leave", "les", "lock", "lods", "loop", "mov", "movs", "mul",
     "neg", "nop", "not", "or", "out", "outs", "pop", "popa", "popf", "push", "pusha", "pushf", "rcl", "rcr", "rep",
     "ret", "rol", "ror", "sahf", "sal", "sar", "sbb", "scas", "shl", "shr", "stc", "std", "sti", "stos", "sub", "test",
     "wait", "xchg", "xlat", "xor",
     /* Every other ml64 reserved word among the general-purpose, x87, MMX/SSE, AES/SHA and
         system mnemonics, the register names and the remaining directives and operators: each
         was assembled as a definition, data label, extern, call target and relocation. A false
         positive only costs an alias, while a miss stops the assembler. VEX/EVEX-only spellings
         are not plausible C identifiers and are left out. */
     "adcx", "addpd", "addps", "addsd", "addss", "addsubpd", "addsubps", "adox", "aesdec", "aesdeclast", "aesenc",
     "aesenclast", "aesimc", "aeskeygenassist", "ah", "al", "andn", "andnpd", "andnps", "andpd", "andps", "ax", "bcst",
     "bextr", "bh", "bl", "blendpd", "blendps", "blendvpd", "blendvps", "blsi", "blsmsk", "blsr", "bp", "bpl", "bsf",
     "bsr", "bswap", "bx", "bzhi", "cdqe", "ch", "cl", "clac", "clflush", "clflushopt", "clts", "clwb", "clzero",
     "cmova", "cmovae", "cmovb", "cmovbe", "cmovc", "cmove", "cmovg", "cmovge", "cmovl", "cmovle", "cmovna", "cmovnae",
     "cmovnb", "cmovnbe", "cmovnc", "cmovne", "cmovng", "cmovnge", "cmovnl", "cmovnle", "cmovno", "cmovnp", "cmovns",
     "cmovnz", "cmovo", "cmovp", "cmovpe", "cmovpo", "cmovs", "cmovz", "cmpeqpd", "cmpeqps", "cmpeqsd", "cmpeqss",
     "cmpleps", "cmpless", "cmpltps", "cmpltss", "cmpneqps", "cmpnleps", "cmpnltps", "cmpordps", "cmppd", "cmpps",
     "cmps", "cmpsb", "cmpsd", "cmpsq", "cmpss", "cmpsw", "cmpunordps", "cmpxchg", "cmpxchg16b", "cmpxchg8b", "comisd",
     "comiss", "cpuid", "cqo", "cr0", "cr10", "cr11", "cr12", "cr13", "cr14", "cr15", "cr2", "cr3", "cr4", "cr8", "cr9",
     "crc32", "cs", "cvtdq2pd", "cvtdq2ps", "cvtpd2dq", "cvtpd2pi", "cvtpd2ps", "cvtpi2pd", "cvtpi2ps", "cvtps2dq",
     "cvtps2pd", "cvtps2pi", "cvtsd2si", "cvtsd2ss", "cvtsi2sd", "cvtsi2ss", "cvtss2sd", "cvtss2si", "cvttpd2dq",
     "cvttpd2pi", "cvttps2dq", "cvttps2pi", "cvttsd2si", "cvttss2si", "cwde", "cx", "dh", "di", "dil", "divpd", "divps",
     "divsd", "divss", "dl", "dppd", "dpps", "dr0", "dr1", "dr2", "dr3", "dr6", "dr7", "ds", "dx", "eax", "ebp", "ebx",
     "ecx", "edi", "edx", "emms", "encls", "enclu", "endbr32", "endbr64", "es", "esi", "esp", "extractps", "f2xm1",
     "fabs", "fadd", "faddp", "fbld", "fbstp", "fchs", "fclex", "fcmovb", "fcmovbe", "fcmove", "fcmovnb", "fcmovnbe",
     "fcmovne", "fcmovnu", "fcmovu", "fcom", "fcomi", "fcomip", "fcomp", "fcompp", "fcos", "fdecstp", "fdisi", "fdiv",
     "fdivp", "fdivr", "fdivrp", "femms", "feni", "ffree", "ffreep", "fiadd", "ficom", "ficomp", "fidiv", "fidivr",
     "fild", "fimul", "fincstp", "finit", "fist", "fistp", "fisttp", "fisub", "fisubr", "fld", "fld1", "fldcw",
     "fldenv", "fldl2e", "fldl2t", "fldlg2", "fldln2", "fldpi", "fldz", "fmul", "fmulp", "fnclex", "fndisi", "fneni",
     "fninit", "fnop", "fnsave", "fnstcw", "fnstenv", "fnstsw", "fpatan", "fprem", "fprem1", "fptan", "frame",
     "frndint", "frstor", "fs", "fsave", "fscale", "fsetpm", "fsin", "fsincos", "fsqrt", "fst", "fstcw", "fstenv",
     "fstp", "fstsw", "fsub", "fsubp", "fsubr", "fsubrp", "ftst", "fucom", "fucomi", "fucomip", "fucomp", "fucompp",
     "fwait", "fxam", "fxch", "fxrstor", "fxrstor64", "fxsave", "fxsave64", "fxtract", "fyl2x", "fyl2xp1", "getsec",
     "gs", "haddpd", "haddps", "high32", "hreset", "hsubpd", "hsubps", "insb", "insd", "insertps", "insw", "invd",
     "invept", "invlpg", "invpcid", "invvpid", "iretd", "iretq", "ja", "jae", "jb", "jbe", "jc", "je", "jecxz", "jg",
     "jge", "jl", "jle", "jna", "jnae", "jnb", "jnbe", "jnc", "jne", "jng", "jnge", "jnl", "jnle", "jno", "jnp", "jns",
     "jnz", "jo", "jp", "jpe", "jpo", "jrcxz", "js", "jz", "k0", "k1", "k2", "k3", "k4", "k5", "k6", "k7", "lar",
     "lddqu", "ldmxcsr", "lfence", "lfs", "lgdt", "lgs", "lidt", "lldt", "lmsw", "lodsb", "lodsd", "lodsq", "lodsw",
     "loope", "loopne", "loopnz", "loopz", "low32", "lsl", "lss", "ltr", "lzcnt", "maskmovdqu", "maskmovq", "maxpd",
     "maxps", "maxsd", "maxss", "mfence", "minpd", "minps", "minsd", "minss", "mm0", "mm1", "mm2", "mm3", "mm4", "mm5",
     "mm6", "mm7", "mmword", "mod", "monitor", "movapd", "movaps", "movbe", "movd", "movddup", "movdir64b", "movdiri",
     "movdq2q", "movdqa", "movdqu", "movhlps", "movhpd", "movhps", "movlhps", "movlpd", "movlps", "movmskpd",
     "movmskps", "movntdq", "movntdqa", "movnti", "movntpd", "movntps", "movntq", "movq", "movq2dq", "movsb", "movsd",
     "movshdup", "movsldup", "movsq", "movss", "movsw", "movsx", "movsxd", "movupd", "movups", "movzx", "mpsadbw",
     "mulpd", "mulps", "mulsd", "mulss", "mulx", "mwait", "orpd", "orps", "outsb", "outsd", "outsw", "pabsb", "pabsd",
     "pabsw", "packssdw", "packsswb", "packusdw", "packuswb", "paddb", "paddd", "paddq", "paddsb", "paddsw", "paddusb",
     "paddusw", "paddw", "palignr", "pand", "pandn", "pause", "pavgb", "pavgw", "pblendvb", "pblendw", "pclmulqdq",
     "pcmpeqb", "pcmpeqd", "pcmpeqq", "pcmpeqw", "pcmpestri", "pcmpestrm", "pcmpgtb", "pcmpgtd", "pcmpgtq", "pcmpgtw",
     "pcmpistri", "pcmpistrm", "pdep", "pext", "pextrb", "pextrd", "pextrq", "pextrw", "pfadd", "pfsub", "phaddd",
     "phaddsw", "phaddw", "phminposuw", "phsubd", "phsubsw", "phsubw", "pinsrb", "pinsrd", "pinsrq", "pinsrw",
     "pmaddubsw", "pmaddwd", "pmaxsb", "pmaxsd", "pmaxsw", "pmaxub", "pmaxud", "pmaxuw", "pminsb", "pminsd", "pminsw",
     "pminub", "pminud", "pminuw", "pmovmskb", "pmovsxbd", "pmovsxbq", "pmovsxbw", "pmovsxdq", "pmovsxwd", "pmovsxwq",
     "pmovzxbd", "pmovzxbq", "pmovzxbw", "pmovzxdq", "pmovzxwd", "pmovzxwq", "pmuldq", "pmulhrsw", "pmulhrw", "pmulhuw",
     "pmulhw", "pmulld", "pmullw", "pmuludq", "popcnt", "popcontext", "popfq", "por", "prefetch", "prefetchnta",
     "prefetcht0", "prefetcht1", "prefetcht2", "prefetchw", "prefetchwt1", "psadbw", "pshufb", "pshufd", "pshufhw",
     "pshuflw", "pshufw", "psignb", "psignd", "psignw", "pslld", "pslldq", "psllq", "psllw", "psrad", "psraw", "psrld",
     "psrldq", "psrlq", "psrlw", "psubb", "psubd", "psubq", "psubsb", "psubsw", "psubusb", "psubusw", "psubw", "ptest",
     "punpckhbw", "punpckhdq", "punpckhqdq", "punpckhwd", "punpcklbw", "punpckldq", "punpcklqdq", "punpcklwd", "pushfq",
     "pxor", "r10", "r10b", "r10d", "r10w", "r11", "r11b", "r11d", "r11w", "r12", "r12b", "r12d", "r12w", "r13", "r13b",
     "r13d", "r13w", "r14", "r14b", "r14d", "r14w", "r15", "r15b", "r15d", "r15w", "r8", "r8b", "r8d", "r8w", "r9",
     "r9b", "r9d", "r9w", "rax", "rbp", "rbx", "rcpps", "rcpss", "rcx", "rdfsbase", "rdgsbase", "rdi", "rdmsr", "rdpid",
     "rdpkru", "rdpmc", "rdrand", "rdseed", "rdtsc", "rdtscp", "rdx", "repe", "repne", "repnz", "repz", "retf", "rorx",
     "roundpd", "roundps", "roundsd", "roundss", "rsi", "rsm", "rsp", "rsqrtps", "rsqrtss", "sarx", "scasb", "scasd",
     "scasq", "scasw", "sectionrel", "senduipi", "serialize", "seta", "setae", "setb", "setbe", "setc", "sete", "setg",
     "setge", "setl", "setle", "setna", "setnae", "setnb", "setnbe", "setnc", "setne", "setng", "setnge", "setnl",
     "setnle", "setno", "setnp", "setns", "setnz", "seto", "setp", "setpe", "setpo", "sets", "setz", "sfence", "sgdt",
     "sha1msg1", "sha1msg2", "sha1nexte", "sha1rnds4", "sha256msg1", "sha256msg2", "sha256rnds2", "shld", "shlx",
     "shrd", "shrx", "shufpd", "shufps", "si", "sidt", "sil", "sldt", "smsw", "sp", "spl", "sqrtpd", "sqrtps", "sqrtsd",
     "sqrtss", "ss", "st", "stac", "stmxcsr", "stosb", "stosd", "stosq", "stosw", "str", "struc", "subpd", "subps",
     "subsd", "subss", "subttl", "swapgs", "syscall", "sysret", "tpause", "tzcnt", "ucomisd", "ucomiss", "ud2",
     "umonitor", "umwait", "unpckhpd", "unpckhps", "unpcklpd", "unpcklps", "vararg", "verr", "verw", "vmcall",
     "vmclear", "vmlaunch", "vmptrld", "vmptrst", "vmread", "vmresume", "vmwrite", "vmxoff", "vmxon", "wbinvd",
     "wrfsbase", "wrgsbase", "wrmsr", "wrpkru", "xabort", "xadd", "xbegin", "xend", "xgetbv", "xlatb", "xmm0", "xmm1",
     "xmm10", "xmm11", "xmm12", "xmm13", "xmm14", "xmm15", "xmm16", "xmm17", "xmm18", "xmm19", "xmm2", "xmm20", "xmm21",
     "xmm22", "xmm23", "xmm24", "xmm25", "xmm26", "xmm27", "xmm28", "xmm29", "xmm3", "xmm30", "xmm31", "xmm4", "xmm5",
     "xmm6", "xmm7", "xmm8", "xmm9", "xorpd", "xorps", "xrstor", "xsave", "xsaveopt", "xsetbv", "xtest", "ymm0", "ymm1",
     "ymm10", "ymm11", "ymm12", "ymm13", "ymm14", "ymm15", "ymm16", "ymm17", "ymm18", "ymm19", "ymm2", "ymm20", "ymm21",
     "ymm22", "ymm23", "ymm24", "ymm25", "ymm26", "ymm27", "ymm28", "ymm29", "ymm3", "ymm30", "ymm31", "ymm4", "ymm5",
     "ymm6", "ymm7", "ymm8", "ymm9", "zmm0", "zmm1", "zmm10", "zmm11", "zmm12", "zmm13", "zmm14", "zmm15", "zmm16",
     "zmm17", "zmm18", "zmm19", "zmm2", "zmm20", "zmm21", "zmm22", "zmm23", "zmm24", "zmm25", "zmm26", "zmm27", "zmm28",
     "zmm29", "zmm3", "zmm30", "zmm31", "zmm4", "zmm5", "zmm6", "zmm7", "zmm8", "zmm9", "zmmword", NULL};

static int is_masm_reserved(const char* name)
{
	int index;
	for (index = 0; masm_reserved_words[index] != NULL; index += 1)
	{
		const char* candidate = masm_reserved_words[index];
		int cursor = 0;
		for (;;)
		{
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

/* ml64 rejects an identifier longer than 247 characters. A longer C name is
   written as a short alias made from a hash of the whole name, which the
   linker maps back to the C name exactly as it does for a reserved word. The
   limit here leaves room for the labels ddc derives from a function's name. */
#define MASM_LONGEST_NAME 200

static int masm_name_too_long(const char* name)
{
	return name != NULL && strlen(name) > MASM_LONGEST_NAME;
}

static int needs_masm_alias(const char* name)
{
	return is_masm_reserved(name) || masm_name_too_long(name);
}

/* Returns an assembly-safe spelling of a C symbol. The rotating buffer lets
   several symbols appear in one formatted line. */
static const char* masm_symbol(const char* name)
{
	static char buffers[8][sizeof("__ddc_k_") + MASM_LONGEST_NAME];
	static int cursor = 0;
	char* slot;
	if (name == NULL) return "?";
	if (!needs_masm_alias(name)) return name;
	slot = buffers[cursor];
	cursor = (cursor + 1) % 8;
	if (masm_name_too_long(name))
	{
		/* FNV-1a over the whole name: with 64 bits, two long names of one
		   program sharing an alias is vanishingly unlikely. */
		unsigned long long hash = 14695981039346656037ull;
		const unsigned char* byte;
		for (byte = (const unsigned char*)name; *byte != '\0'; byte += 1)
		{
			hash ^= *byte;
			hash *= 1099511628211ull;
		}
		snprintf(slot, sizeof(buffers[0]), "__ddc_h%016llx", hash);
	}
	else
	{
		snprintf(slot, sizeof(buffers[0]), "__ddc_k_%s", name);
	}
	return slot;
}

/* Keep the C linkage name even when MASM needs a non-keyword identifier. */
static void emit_masm_alias(StrBuf* out, const char* name, int definition)
{
	const char* symbol;
	StrBuf directive;
	size_t start;
	if (!needs_masm_alias(name)) return;
	symbol = masm_symbol(name);
	sb_init(&directive);
	sb_addf(&directive, " /alternatename:%s=%s", definition ? name : symbol, definition ? symbol : name);
	/* A long name would exceed what ml64 takes as one string, so the directive
	   is written in pieces; the section is just their bytes in order. */
	for (start = 0; start < directive.count; start += 100)
	{
		size_t length = directive.count - start < 100 ? directive.count - start : 100;
		sb_add(out, "    DB \"");
		sb_addn(out, directive.data + start, length);
		sb_add(out, "\"\n");
	}
	sb_free(&directive);
}

static int is_callee_saved(int reg)
{
	switch (reg)
	{
	case R_RBX:
	case R_RBP:
	case R_RSI:
	case R_RDI:
	case R_R12:
	case R_R13:
	case R_R14:
	case R_R15: return 1;
	default: return reg >= R_XMM6 && reg <= R_XMM15;
	}
}

static const char* reg_name(int reg, int size)
{
	if (reg < 0) return "<none>";
	if (is_xmm(reg))
		return size == 64 ? name_zmm[reg - R_XMM0] : size == 32 ? name_ymm[reg - R_XMM0] : name_xmm[reg - R_XMM0];
	switch (size)
	{
	case 1: return name8[reg];
	case 2: return name16[reg];
	case 4: return name32[reg];
	default: return name64[reg];
	}
}

static const char* size_word(int size)
{
	switch (size)
	{
	case 1: return "BYTE PTR";
	case 2: return "WORD PTR";
	case 4: return "DWORD PTR";
	case 16: return "XMMWORD PTR";
	case 32: return "YMMWORD PTR";
	case 64: return "ZMMWORD PTR";
	default: return "QWORD PTR";
	}
}

static const char* sse_mem_mnemonic(int size)
{
	if (size == 4) return "movss";
	if (size == 8) return "movsd";
	if (size == 32) return "vmovdqu";
	if (size == 64) return "vmovdqu64";
	return "movdqu";
}

/* ------------------------------------------------------------- code layout */

typedef struct
{
	long long bits;
	int size;
	int label;
} FloatConst;

typedef struct
{
	int base;
	int index;
	int scale;
	long long displacement;
	unsigned char selected;
} Address;

typedef struct
{
	IrFunc* func;
	TranslationUnit* unit;
	StrBuf* out;
	Diagnostics* diagnostics;

	IntVec order; /* instruction ids in layout order */
	int* pos_of;  /* instruction id -> position, -1 when not laid out */
	int* block_start;
	int* block_end;
	IntVec layout; /* block ids in layout order */

	int* reg_of;   /* value -> physical register, or -1 */
	int* spill_of; /* value -> frame offset (negative), or 0 */
	unsigned char* folded;
	unsigned char* omitted;
	unsigned char* remat; /* spilled addresses, recomputed at each use rather than reloaded */
	Address* addresses;
	int* fused_compare;       /* branch/select -> the integer comparison it evaluates itself, or IR_NONE */
	int* rotation;            /* OR -> the left shift of the value it rotates, or IR_NONE */
	int* folded_load;         /* instruction -> the single-use IR_LOAD folded as its memory operand, or IR_NONE */
	unsigned char* loop_head; /* block -> reached by a jump from further down the layout */
	int* trampoline;          /* block -> fixed-point target after bypassing empty trampolines */

	IntVec* clobbers; /* per physical register: sorted clobber positions */

	int* slot_offset; /* IR stack slot -> offset from rbp */
	int frame_size;
	int outgoing_size;
	int locals_size;
	int spill_cursor;
	int omit_frame; /* true leaf function with no stack frame, spills or callee-saved regs */
	unsigned char used_reg[R_COUNT];

	FloatConst* float_pool;
	int float_count;
	int float_capacity;
	int label_counter;
	int saves_base;           /* frame offset where callee-saved slots begin */
	const char* label_prefix; /* keeps block labels unique across functions */
	char label_alias[32];     /* label_prefix for a function whose name is too long */
	CoffObject* object;
	X64Encoder encoder;
	int needs_stack_probe;
	int wide;             /* the function has values wider than 16 bytes */
	IntVec wide_clobbers; /* where a call destroys the upper part of every vector register */
} Backend;

/* ------------------------------------------------------ IR pre-conditioning */

/* Splits every critical edge, and every edge from a branch into a block with
   phis, so phi copies always have a private landing pad and a branch's own
   edges never carry copies. */
static void split_critical_edges(IrFunc* function)
{
	int block;
	int limit = function->block_count;
	for (block = 0; block < limit; block += 1)
	{
		IrBlock* info = &function->blocks[block];
		int terminator;
		int edge;
		int same_targets;
		if (info->instructions.count == 0) continue;
		terminator = info->instructions.data[info->instructions.count - 1];
		if (function->insts[terminator].op != IR_BRANCH) continue;
		same_targets = function->insts[terminator].target0 == function->insts[terminator].target1;
		for (edge = 0; edge < 2; edge += 1)
		{
			int successor = edge == 0 ? function->insts[terminator].target0 : function->insts[terminator].target1;
			int fresh;
			int cursor;
			int has_phis;
			if (successor == IR_NONE) continue;
			if (edge == 1 && same_targets)
			{
				/* Both edges reach one block, whose phis have one input for them. */
				function->insts[terminator].target1 = function->insts[terminator].target0;
				continue;
			}
			has_phis = function->blocks[successor].instructions.count > 0 &&
			           function->insts[function->blocks[successor].instructions.data[0]].op == IR_PHI;
			if (function->blocks[successor].preds.count <= 1 && !has_phis) continue;
			fresh = ir_block_new(function, "edge");
			ir_emit_jump(function, fresh, successor);
			if (edge == 0)
			{
				function->insts[terminator].target0 = fresh;
			}
			else
			{
				function->insts[terminator].target1 = fresh;
			}
			for (cursor = 0; cursor < function->blocks[successor].instructions.count; cursor += 1)
			{
				int id = function->blocks[successor].instructions.data[cursor];
				int input;
				if (function->insts[id].op != IR_PHI) break;
				for (input = 0; input < ir_arg_count(function, id); input += 1)
				{
					if (ir_phi_pred(function, id, input) == block)
					{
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
static void hoist_arguments(IrFunc* function)
{
	IrBlock* entry = &function->blocks[function->entry];
	IntVec ordered;
	int index;
	intvec_init(&ordered);
	for (index = 0; index < entry->instructions.count; index += 1)
	{
		int id = entry->instructions.data[index];
		if (function->insts[id].op == IR_ARG) intvec_push(&ordered, id);
	}
	for (index = 0; index < entry->instructions.count; index += 1)
	{
		int id = entry->instructions.data[index];
		if (function->insts[id].op != IR_ARG) intvec_push(&ordered, id);
	}
	intvec_clear(&entry->instructions);
	for (index = 0; index < ordered.count; index += 1) intvec_push(&entry->instructions, ordered.data[index]);
	intvec_free(&ordered);
}

/* ----------------------------------------------------- constant folding aid */

/* Whether a block is copied or cleared a few bytes at a time through the
   scratch registers. The string instructions take longer than that to start,
   and claim three registers. */
static int block_in_pieces(IrFunc* function, const IrInst* inst)
{
	if (inst->imm < 1 || inst->imm > IR_SMALL_BLOCK || inst->imm == 3) return 0;
	return inst->op == IR_MEMCPY ||
	       (function->insts[inst->arg1].op == IR_CONST && (function->insts[inst->arg1].imm & 0xff) == 0);
}

static int fits_int32(long long value)
{
	return value >= -2147483648LL && value <= 2147483647LL;
}

static int address_register(Address* address, int value, int scale)
{
	if (scale == 1 && address->base == IR_NONE)
	{
		address->base = value;
		return 1;
	}
	if (address->index == IR_NONE)
	{
		address->index = value;
		address->scale = scale;
		return 1;
	}
	return 0;
}

/* Only 64-bit arithmetic can be absorbed into a 64-bit address. In particular,
   widening a wrapped 32-bit multiply is not the same as scaling its operand. */
static int match_address(IrFunc* function, int value, Address* address, int depth)
{
	IrInst* inst = &function->insts[value];
	Address saved = *address;
	if (depth > 0 && inst->type == IRT_I64)
	{
		if (inst->op == IR_CONST && fits_int32(inst->imm) && fits_int32(address->displacement + inst->imm))
		{
			address->displacement += inst->imm;
			return 1;
		}
		if (inst->op == IR_ADD && match_address(function, inst->arg0, address, depth - 1) &&
		    match_address(function, inst->arg1, address, depth - 1))
			return 1;
		*address = saved;
		if (inst->op == IR_SUB && function->insts[inst->arg1].op == IR_CONST &&
		    fits_int32(function->insts[inst->arg1].imm) && match_address(function, inst->arg0, address, depth - 1) &&
		    fits_int32(address->displacement - function->insts[inst->arg1].imm))
		{
			address->displacement -= function->insts[inst->arg1].imm;
			return 1;
		}
		*address = saved;
		if (inst->op == IR_SHL || inst->op == IR_MUL)
		{
			int input = inst->arg0;
			IrInst* constant = &function->insts[inst->arg1];
			long long scale = 0;
			if (inst->op == IR_MUL && constant->op != IR_CONST)
			{
				constant = &function->insts[inst->arg0];
				input = inst->arg1;
			}
			if (constant->op == IR_CONST)
			{
				if (inst->op == IR_SHL && constant->imm >= 0 && constant->imm <= 3)
				{
					scale = 1LL << constant->imm;
				}
				else if (inst->op == IR_MUL)
				{
					scale = constant->imm;
				}
			}
			if ((scale == 1 || scale == 2 || scale == 4 || scale == 8) && function->insts[input].type == IRT_I64 &&
			    address_register(address, input, (int)scale))
				return 1;
		}
		*address = saved;
	}
	return address_register(address, value, 1);
}

static int load_other_operand(Backend* backend, int id)
{
	IrInst* inst = &backend->func->insts[id];
	int load = backend->folded_load[id];
	if (inst->op == IR_SEXT || inst->op == IR_ZEXT) return IR_NONE;
	return inst->arg0 == load ? inst->arg1 : inst->arg0;
}

static int load_addr_arg_count(Backend* backend, int load_id)
{
	return backend->addresses[load_id].selected ? 2 : 1;
}

static int load_addr_arg(Backend* backend, int load_id, int index)
{
	if (!backend->addresses[load_id].selected) return backend->func->insts[load_id].arg0;
	return index == 0 ? backend->addresses[load_id].base : backend->addresses[load_id].index;
}

/* These are the operands of the selected machine instruction, not necessarily
   those of its IR node. Allocation must keep them live until the actual use. */
static int selected_arg_count(Backend* backend, int id)
{
	Address* address = &backend->addresses[id];
	IrInst* inst = &backend->func->insts[id];
	if (backend->fused_compare[id] != IR_NONE)
	{
		return inst->op == IR_SELECT ? 4 : 2;
	}
	if (backend->rotation[id] != IR_NONE)
	{
		int shift = backend->rotation[id];
		return backend->func->insts[backend->func->insts[shift].arg1].op == IR_CONST ? 1 : 2;
	}
	if (backend->folded_load[id] != IR_NONE)
	{
		int other = load_other_operand(backend, id);
		return (other != IR_NONE ? 1 : 0) + load_addr_arg_count(backend, backend->folded_load[id]);
	}
	if (!address->selected) return ir_arg_count(backend->func, id);
	return 2 + (inst->op == IR_STORE ? 1 : 0);
}

static int selected_arg(Backend* backend, int id, int index)
{
	Address* address = &backend->addresses[id];
	IrInst* inst = &backend->func->insts[id];
	if (backend->fused_compare[id] != IR_NONE)
	{
		IrInst* compare = &backend->func->insts[backend->fused_compare[id]];
		if (index == 0) return compare->arg0;
		if (index == 1) return compare->arg1;
		return index == 2 ? inst->arg1 : inst->arg2;
	}
	if (backend->rotation[id] != IR_NONE)
	{
		IrInst* shift = &backend->func->insts[backend->rotation[id]];
		return index == 0 ? shift->arg0 : shift->arg1;
	}
	if (backend->folded_load[id] != IR_NONE)
	{
		int other = load_other_operand(backend, id);
		int load = backend->folded_load[id];
		if (other != IR_NONE)
		{
			if (index == 0) return other;
			index -= 1;
		}
		return load_addr_arg(backend, load, index);
	}
	if (!address->selected) return ir_arg(backend->func, id, index);
	if (index == 0) return address->base;
	if (index == 1) return address->index;
	return inst->arg1;
}

static int is_integer_compare(IrOp op)
{
	return op == IR_EQ || op == IR_NE || op == IR_SLT || op == IR_SLE || op == IR_ULT || op == IR_ULE;
}

/* `left | right` is a rotation when it is (x << c) | (x >> (width - c)) for a
   constant c, or (x << n) | (x >> (width - n)) for a variable shift count n.
   Returns the left shift. */
static int rotation_shift(IrFunc* function, int left, int right, int width)
{
	IrInst* up = &function->insts[left];
	IrInst* down = &function->insts[right];
	if (up->op != IR_SHL || down->op != IR_SHR || up->arg0 != down->arg0) return IR_NONE;
	if (function->insts[up->arg1].op == IR_CONST && function->insts[down->arg1].op == IR_CONST)
	{
		long long count = function->insts[up->arg1].imm;
		if (count <= 0 || count >= width || count + function->insts[down->arg1].imm != width) return IR_NONE;
		return left;
	}
	if (function->insts[down->arg1].op == IR_SUB && function->insts[function->insts[down->arg1].arg0].op == IR_CONST &&
	    function->insts[function->insts[down->arg1].arg0].imm == width && function->insts[down->arg1].arg1 == up->arg1)
	{
		return left;
	}
	return IR_NONE;
}

static int is_memory_barrier(IrInst* inst)
{
	return inst->op == IR_STORE || inst->op == IR_CALL || inst->op == IR_MEMCPY || inst->op == IR_MEMSET ||
	       inst->op == IR_INTRIN || (inst->flags & IR_FLAG_VOLATILE) != 0;
}

static int can_fold_load_into(Backend* backend, int user_id, int load_id)
{
	IrFunc* function = backend->func;
	IrInst* user = &function->insts[user_id];
	IrInst* load = &function->insts[load_id];
	int load_size = ir_type_size((IrType)load->type);
	int user_size = ir_type_size((IrType)user->type);
	if (load->op != IR_LOAD || (load->flags & IR_FLAG_VOLATILE) != 0) return 0;
	if (load->block != user->block || load->block == IR_NONE) return 0;
	if (backend->addresses[user_id].selected || backend->rotation[user_id] != IR_NONE ||
	    backend->fused_compare[user_id] != IR_NONE || backend->folded_load[user_id] != IR_NONE)
		return 0;
	if (user->arg0 == load_id && user->arg1 == load_id) return 0;
	switch (user->op)
	{
	case IR_ADD:
	case IR_AND:
	case IR_OR:
	case IR_XOR: return (load_size == 4 || load_size == 8) && load_size == user_size;
	case IR_SUB: return user->arg1 == load_id && (load_size == 4 || load_size == 8) && load_size == user_size;
	case IR_MUL:
	{
		int other = user->arg0 == load_id ? user->arg1 : user->arg0;
		if (other == IR_NONE || (function->insts[other].op == IR_CONST && fits_int32(function->insts[other].imm)))
			return 0;
		return (load_size == 4 || load_size == 8) && load_size == user_size;
	}
	case IR_SEXT:
	case IR_ZEXT: return user->arg0 == load_id && (load_size == 1 || load_size == 2 || load_size == 4);
	case IR_FADD:
	case IR_FMUL: return (load_size == 4 || load_size == 8) && load_size == user_size;
	case IR_FSUB:
	case IR_FDIV: return user->arg1 == load_id && (load_size == 4 || load_size == 8) && load_size == user_size;
	default: return 0;
	}
}

static void select_addresses(Backend* backend)
{
	IrFunc* function = backend->func;
	IntVec work;
	int* raw_uses;
	int* pos_in_block;
	int cursor;
	intvec_init(&work);
	memset(backend->omitted, 1, (size_t)function->inst_count);
	raw_uses = (int*)xcalloc((size_t)(function->inst_count > 0 ? function->inst_count : 1), sizeof(int));
	pos_in_block = (int*)xmalloc(sizeof(int) * (size_t)(function->inst_count > 0 ? function->inst_count : 1));
	for (cursor = 0; cursor < function->inst_count; cursor += 1) pos_in_block[cursor] = -1;
	for (cursor = 0; cursor < backend->order.count; cursor += 1)
	{
		int id = backend->order.data[cursor];
		int arg;
		pos_in_block[id] = cursor;
		for (arg = 0; arg < ir_arg_count(function, id); arg += 1)
		{
			int op = ir_arg(function, id, arg);
			if (op != IR_NONE) raw_uses[op] += 1;
		}
	}
	for (cursor = 0; cursor < backend->order.count; cursor += 1)
	{
		int id = backend->order.data[cursor];
		IrInst* inst = &function->insts[id];
		Address address;
		int memory = inst->op == IR_LOAD || inst->op == IR_STORE;
		/* A branch or integer select on an integer comparison compares the
		   operands itself, so the comparison is never materialised as 0 or 1. */
		if ((inst->op == IR_BRANCH || (inst->op == IR_SELECT && !ir_type_uses_xmm((IrType)inst->type))) &&
		    inst->arg0 != IR_NONE && is_integer_compare((IrOp)function->insts[inst->arg0].op))
		{
			backend->fused_compare[id] = inst->arg0;
		}
		/* A rotation is one rol instruction, not two shifts and an or. */
		if (inst->op == IR_OR && (inst->type == IRT_I32 || inst->type == IRT_I64))
		{
			int width = ir_type_size((IrType)inst->type) * 8;
			int shift = rotation_shift(function, inst->arg0, inst->arg1, width);
			backend->rotation[id] = shift != IR_NONE ? shift : rotation_shift(function, inst->arg1, inst->arg0, width);
		}
		address.base = IR_NONE;
		address.index = IR_NONE;
		address.scale = 1;
		address.displacement = memory ? inst->imm : 0;
		address.selected = 1;
		if ((memory || (inst->op == IR_ADD && inst->type == IRT_I64)) && fits_int32(address.displacement) &&
		    match_address(function, memory ? inst->arg0 : id, &address, 8) && address.base != id && address.index != id)
		{
			backend->addresses[id] = address;
		}
	}
	/* Fold single-use same-block loads directly into arithmetic, multiply,
	   extension and SSE instructions when no store or call intervenes. */
	for (cursor = 0; cursor < backend->order.count; cursor += 1)
	{
		int id = backend->order.data[cursor];
		IrInst* inst = &function->insts[id];
		int cand_idx;
		int cands[2];
		cands[0] = inst->arg1;
		cands[1] = inst->arg0;
		for (cand_idx = 0; cand_idx < 2; cand_idx += 1)
		{
			int load_id = cands[cand_idx];
			int between;
			int blocked = 0;
			if (load_id == IR_NONE || raw_uses[load_id] != 1) continue;
			if (!can_fold_load_into(backend, id, load_id)) continue;
			if (pos_in_block[load_id] < 0 || pos_in_block[load_id] >= cursor) continue;
			for (between = pos_in_block[load_id] + 1; between < cursor; between += 1)
			{
				if (is_memory_barrier(&function->insts[backend->order.data[between]]))
				{
					blocked = 1;
					break;
				}
			}
			if (blocked) continue;
			backend->folded_load[id] = load_id;
			break;
		}
	}
	for (cursor = 0; cursor < backend->order.count; cursor += 1)
	{
		int id = backend->order.data[cursor];
		IrInst* inst = &function->insts[id];
		if (inst->op == IR_LOAD && raw_uses[id] == 1 && (inst->flags & IR_FLAG_VOLATILE) == 0)
		{
			/* A folded load is emitted as part of its consumer, not on its own. */
			int check;
			int folded_away = 0;
			for (check = cursor + 1; check < backend->order.count; check += 1)
			{
				int uid = backend->order.data[check];
				if (function->insts[uid].block != inst->block) break;
				if (backend->folded_load[uid] == id)
				{
					folded_away = 1;
					break;
				}
			}
			if (folded_away) continue;
		}
		if (!ir_inst_is_pure(function, id))
		{
			backend->omitted[id] = 0;
			intvec_push(&work, id);
		}
	}
	for (cursor = 0; cursor < work.count; cursor += 1)
	{
		int id = work.data[cursor];
		int argument;
		for (argument = 0; argument < selected_arg_count(backend, id); argument += 1)
		{
			int value = selected_arg(backend, id, argument);
			if (value == IR_NONE || !backend->omitted[value]) continue;
			backend->omitted[value] = 0;
			intvec_push(&work, value);
		}
	}
	xfree(pos_in_block);
	xfree(raw_uses);
	intvec_free(&work);
}

/* Integer constants never occupy a register of their own. A use that can
   encode one takes it as an immediate, and any other use materialises it in a
   scratch register just before the instruction (operand()). Holding them in
   registers instead would keep a constant hoisted out of every loop alive for
   the whole function, and spill something hotter. */
static void mark_folded_constants(Backend* backend)
{
	IrFunc* function = backend->func;
	int index;
	for (index = 0; index < function->inst_count; index += 1)
	{
		if (function->insts[index].op == IR_CONST) backend->folded[index] = 1;
	}
}

/* An immediate operand: a folded constant that a 32-bit immediate field holds,
   sign extended to the operation's width where it is wider. */
static int is_immediate(Backend* backend, int value)
{
	return backend->folded[value] && fits_int32(backend->func->insts[value].imm);
}

/* ------------------------------------------------------------ liveness sets */

typedef struct
{
	unsigned int* live_in;
	unsigned int* live_out;
	int words;
} Liveness;

static void compute_liveness(Backend* backend, Liveness* liveness)
{
	IrFunc* function = backend->func;
	int words = (function->inst_count + 31) / 32;
	int changed = 1;
	if (words == 0) words = 1;
	liveness->words = words;
	liveness->live_in = (unsigned int*)xcalloc((size_t)function->block_count * (size_t)words, sizeof(unsigned int));
	liveness->live_out = (unsigned int*)xcalloc((size_t)function->block_count * (size_t)words, sizeof(unsigned int));

	while (changed)
	{
		int order;
		changed = 0;
		for (order = function->rpo.count - 1; order >= 0; order -= 1)
		{
			int block = function->rpo.data[order];
			IrBlock* info = &function->blocks[block];
			unsigned int* out = liveness->live_out + (size_t)block * (size_t)words;
			unsigned int* in = liveness->live_in + (size_t)block * (size_t)words;
			int edge;
			int cursor;
			unsigned int* scratch = (unsigned int*)xcalloc((size_t)words, sizeof(unsigned int));

			for (edge = 0; edge < info->succs.count; edge += 1)
			{
				int successor = info->succs.data[edge];
				unsigned int* successor_in = liveness->live_in + (size_t)successor * (size_t)words;
				int word;
				int phi_cursor;
				for (word = 0; word < words; word += 1) scratch[word] |= successor_in[word];
				for (phi_cursor = 0; phi_cursor < function->blocks[successor].instructions.count; phi_cursor += 1)
				{
					int id = function->blocks[successor].instructions.data[phi_cursor];
					int input;
					if (function->insts[id].op != IR_PHI) break;
					/* The phi result is defined in the successor, not live out here. */
					scratch[id >> 5] &= ~(1u << (id & 31));
					for (input = 0; input < ir_arg_count(function, id); input += 1)
					{
						if (ir_phi_pred(function, id, input) != block) continue;
						{
							int value = ir_arg(function, id, input);
							if (value != IR_NONE && !backend->folded[value])
							{
								scratch[value >> 5] |= 1u << (value & 31);
							}
						}
					}
				}
			}
			{
				int word;
				for (word = 0; word < words; word += 1)
				{
					if (scratch[word] != out[word])
					{
						out[word] = scratch[word];
						changed = 1;
					}
				}
			}
			memcpy(scratch, out, (size_t)words * sizeof(unsigned int));
			for (cursor = info->instructions.count - 1; cursor >= 0; cursor -= 1)
			{
				int id = info->instructions.data[cursor];
				int count;
				int argument;
				scratch[id >> 5] &= ~(1u << (id & 31));
				if (backend->omitted[id]) continue;
				if (function->insts[id].op == IR_PHI) continue;
				count = selected_arg_count(backend, id);
				for (argument = 0; argument < count; argument += 1)
				{
					int operand = selected_arg(backend, id, argument);
					if (operand == IR_NONE || backend->folded[operand]) continue;
					scratch[operand >> 5] |= 1u << (operand & 31);
				}
			}
			{
				int word;
				for (word = 0; word < words; word += 1)
				{
					if (scratch[word] != in[word])
					{
						in[word] = scratch[word];
						changed = 1;
					}
				}
			}
			xfree(scratch);
		}
	}
}

/* -------------------------------------------------- intervals and allocation */

/* A value's lifetime is a list of position ranges, one for each run of blocks
   in layout order where it is live, with holes between them. A loop's
   accumulator that is also read after the loop is dead in the loop's tail, so
   its update can take its register there and the phi copy disappears. */
typedef struct
{
	int start;
	int end;
} LiveRange;

typedef struct
{
	int value;
	int start;
	int end;
} LiveSpan;

typedef struct
{
	int value;
	int start; /* the first range's start */
	int end;   /* the last range's end */
	int first; /* its ranges are ranges[first .. first + count) */
	int count;
	int reg;
	int hint;               /* a register that saves a copy where the value is made or used, or -1 */
	unsigned int forbidden; /* registers its instructions would have to move it out of */
	long long weight;       /* uses and definitions, each weighted by the depth of its loop */
	unsigned char is_float;
	unsigned char is_wide; /* a vector of more than 16 bytes */
} Interval;

static const Intrinsic* called_intrinsic(const IrInst* inst)
{
	return &intrinsic_table[inst->imm & 0xffff];
}

static int intrinsic_immediate(const IrInst* inst)
{
	return (int)(inst->imm >> 16);
}

static void record_clobber(Backend* backend, int reg, int position)
{
	/* Instruction `position` clobbers where it writes, at 2 * position + 1. */
	intvec_push(&backend->clobbers[reg], 2 * position + 1);
}

static void collect_clobbers(Backend* backend)
{
	IrFunc* function = backend->func;
	int index;
	for (index = 0; index < backend->order.count; index += 1)
	{
		int id = backend->order.data[index];
		IrInst* inst = &function->insts[id];
		if (backend->omitted[id]) continue;
		switch (inst->op)
		{
		case IR_SDIV:
		case IR_UDIV:
		case IR_SREM:
		case IR_UREM:
			record_clobber(backend, R_RAX, index);
			record_clobber(backend, R_RDX, index);
			break;
		case IR_OR:
			if (backend->rotation[id] != IR_NONE && !backend->folded[function->insts[backend->rotation[id]].arg1])
			{
				record_clobber(backend, R_RCX, index);
			}
			break;
		case IR_SHL:
		case IR_SHR:
		case IR_SAR:
			if (!backend->folded[inst->arg1]) record_clobber(backend, R_RCX, index);
			break;
		case IR_MEMCPY:
			if (block_in_pieces(function, inst)) break;
			record_clobber(backend, R_RCX, index);
			record_clobber(backend, R_RSI, index);
			record_clobber(backend, R_RDI, index);
			backend->used_reg[R_RSI] = 1;
			backend->used_reg[R_RDI] = 1;
			break;
		case IR_MEMSET:
			if (block_in_pieces(function, inst)) break;
			record_clobber(backend, R_RAX, index);
			record_clobber(backend, R_RCX, index);
			record_clobber(backend, R_RDI, index);
			backend->used_reg[R_RDI] = 1;
			break;
		case IR_CALL:
		{
			int reg;
			for (reg = 0; reg < R_COUNT; reg += 1)
			{
				if (!is_callee_saved(reg) && reg != R_RSP) record_clobber(backend, reg, index);
			}
			intvec_push(&backend->wide_clobbers, 2 * index + 1);
			break;
		}
		case IR_INTRIN:
			switch (called_intrinsic(inst)->form)
			{
			case INTRINSIC_CPUID:
			case INTRINSIC_XGETBV:
				record_clobber(backend, R_RAX, index);
				record_clobber(backend, R_RCX, index);
				record_clobber(backend, R_RDX, index);
				break;
			case INTRINSIC_COMPARE_EXCHANGE: record_clobber(backend, R_RAX, index); break;
			default: break;
			}
			break;
		default: break;
		}
	}
}

/* Whether a clobber falls strictly inside one of the ranges: the value would
   have to survive it. A value may still be read, or be made, at the clobber. */
static int interval_is_blocked(Backend* backend, const LiveRange* ranges, const Interval* interval, int reg)
{
	/* A callee preserves only the low 16 bytes of the registers it saves. */
	IntVec* positions = interval->is_wide ? &backend->wide_clobbers : &backend->clobbers[reg];
	int index;
	for (index = 0; index < positions->count; index += 1)
	{
		int position = positions->data[index];
		int range;
		if (position <= interval->start || position >= interval->end) continue;
		for (range = interval->first; range < interval->first + interval->count; range += 1)
		{
			if (position > ranges[range].start && position < ranges[range].end) return 1;
		}
	}
	return 0;
}

/* Whether two lifetimes overlap anywhere except at `shared`, the position where
   a two-address instruction reads its operand and then writes its result.
   Ranges are inclusive, so any other common position is a conflict. */
static int intervals_overlap(const LiveRange* ranges, const Interval* a, const Interval* b, int shared)
{
	int left = a->first;
	int right = b->first;
	if (a->end < b->start || b->end < a->start) return 0;
	while (left < a->first + a->count && right < b->first + b->count)
	{
		const LiveRange* x = &ranges[left];
		const LiveRange* y = &ranges[right];
		int low = x->start > y->start ? x->start : y->start;
		int high = x->end < y->end ? x->end : y->end;
		if (low < high || (low == high && low != shared)) return 1;
		if (x->end < y->end) left += 1;
		else right += 1;
	}
	return 0;
}

static int compare_spans(const void* left, const void* right)
{
	const LiveSpan* a = (const LiveSpan*)left;
	const LiveSpan* b = (const LiveSpan*)right;
	if (a->value != b->value) return a->value < b->value ? -1 : 1;
	if (a->start != b->start) return a->start < b->start ? -1 : 1;
	return 0;
}

static int new_spill_slot(Backend* backend, int size)
{
	int aligned = size <= 8 ? 8 : ((size + 15) / 16) * 16;
	if (aligned > 8) backend->spill_cursor = ((backend->spill_cursor + 15) / 16) * 16;
	backend->spill_cursor += aligned;
	return -backend->spill_cursor;
}

/* An address costs no more to recompute than to reload, so a spilled one gets
   no slot: each use rematerialises it (operand()). */
static int is_rematerialisable(IrFunc* function, int value)
{
	IrOp op = (IrOp)function->insts[value].op;
	return op == IR_FRAME_ADDR || op == IR_ARGS_ADDR ||
	       (op == IR_GLOBAL_ADDR && fits_int32(function->insts[value].imm));
}

static void spill_value(Backend* backend, int value)
{
	IrFunc* function = backend->func;
	if (is_rematerialisable(function, value))
	{
		backend->remat[value] = 1;
		return;
	}
	backend->spill_of[value] = new_spill_slot(backend, ir_type_size((IrType)function->insts[value].type));
}

static int coalescing_operand(Backend* backend, int id, int argument)
{
	IrInst* inst = &backend->func->insts[id];
	if (backend->addresses[id].selected)
	{
		/* lea, and a load, read the whole address before writing the result. */
		if (argument == 0) return backend->addresses[id].base;
		return argument == 1 ? backend->addresses[id].index : IR_NONE;
	}
	if (backend->rotation[id] != IR_NONE) return argument == 0 ? selected_arg(backend, id, 0) : IR_NONE;
	if (backend->folded_load[id] != IR_NONE)
	{
		int other = load_other_operand(backend, id);
		return argument == 0 ? other : IR_NONE;
	}
	if (inst->op == IR_SELECT && !ir_type_uses_xmm((IrType)inst->type))
	{
		return argument == 0 ? inst->arg2 : inst->arg1;
	}
	switch (inst->op)
	{
	case IR_ADD:
	case IR_MUL:
	case IR_AND:
	case IR_OR:
	case IR_XOR:
	case IR_VSMAX:
	case IR_VSMIN: return argument == 0 ? inst->arg0 : inst->arg1;
	case IR_FADD:
	case IR_FMUL:
		return ir_type_is_vector((IrType)inst->type) ? (argument == 0 ? inst->arg0 : inst->arg1)
		                                             : (argument == 0 ? inst->arg0 : IR_NONE);
	case IR_SUB:
	case IR_SHL:
	case IR_SHR:
	case IR_SAR:
	case IR_NEG:
	case IR_NOT:
	case IR_FSUB:
	case IR_FDIV:
	case IR_FNEG:
	case IR_VSHL_IMM:
	case IR_VSHR_IMM:
	case IR_VSAR_IMM:
	case IR_VEC: return argument == 0 ? inst->arg0 : IR_NONE;
	default: return IR_NONE;
	}
}

static void span_touch(int* span_start, int* span_end, IntVec* touched, int value, int position)
{
	if (span_start[value] < 0)
	{
		span_start[value] = position;
		span_end[value] = position;
		intvec_push(touched, value);
		return;
	}
	if (position < span_start[value]) span_start[value] = position;
	if (position > span_end[value]) span_end[value] = position;
}

static void touch_live_set(int* span_start, int* span_end, IntVec* touched, const unsigned int* set, int words,
                           int position)
{
	int word;
	for (word = 0; word < words; word += 1)
	{
		int bit;
		if (set[word] == 0) continue;
		for (bit = 0; bit < 32; bit += 1)
		{
			if ((set[word] >> bit) & 1u) span_touch(span_start, span_end, touched, word * 32 + bit, position);
		}
	}
}

/* Builds every value's live ranges block by block in layout order. In each
   block a value's stretch starts at the block, when it is live in, or at its
   definition, and ends at the block's end, when it is live out or feeds a
   successor's phi, or else at its last use. Stretches in consecutive blocks
   join. Each use and definition adds to the value's spill weight, eight times
   more for every loop around it. Returns the number of intervals. */
static int build_intervals(Backend* backend, Liveness* liveness, Interval* intervals, int* interval_of,
                           LiveRange** ranges_out)
{
	IrFunc* function = backend->func;
	int values = function->inst_count > 0 ? function->inst_count : 1;
	int* span_start = (int*)xmalloc(sizeof(int) * (size_t)values);
	int* span_end = (int*)xmalloc(sizeof(int) * (size_t)values);
	long long* weight = (long long*)xcalloc((size_t)values, sizeof(long long));
	LiveSpan* spans = NULL;
	int span_count = 0;
	int span_capacity = 0;
	LiveRange* ranges;
	int range_count = 0;
	int count = 0;
	IntVec touched;
	int index;
	intvec_init(&touched);
	for (index = 0; index < values; index += 1)
	{
		span_start[index] = -1;
		interval_of[index] = -1;
	}

	for (index = 0; index < backend->layout.count; index += 1)
	{
		int block = backend->layout.data[index];
		IrBlock* info = &function->blocks[block];
		int first = backend->block_start[block];
		int last = first + info->instructions.count - 1;
		long long depth_weight = 1;
		int position;
		int edge;
		int cursor;
		for (cursor = 0; cursor < info->loop_depth && cursor < 6; cursor += 1) depth_weight *= 8;
		if (info->instructions.count == 0) continue;

		/* Instruction `i` reads its operands and writes its result at 2i + 1,
		   so an operand stays live until the result is written. A value live
		   into the block starts at the even 2 * first, before the first
		   instruction, which may clobber its register. */
		touch_live_set(span_start, span_end, &touched, liveness->live_in + (size_t)block * (size_t)liveness->words,
		               liveness->words, 2 * first);
		for (position = first; position <= last; position += 1)
		{
			int id = backend->order.data[position];
			IrInst* inst = &function->insts[id];
			int argument;
			if (backend->omitted[id]) continue;
			if (inst->op != IR_PHI)
			{
				for (argument = 0; argument < selected_arg_count(backend, id); argument += 1)
				{
					int operand = selected_arg(backend, id, argument);
					if (operand == IR_NONE || backend->folded[operand]) continue;
					span_touch(span_start, span_end, &touched, operand, 2 * position + 1);
					weight[operand] += depth_weight;
				}
			}
			if (inst->type != IRT_VOID && inst->op != IR_STORE && !backend->folded[id])
			{
				/* Phis, and the incoming arguments, take their values together on
				   entry, so none may share a register with another. */
				int defined = inst->op == IR_PHI || inst->op == IR_ARG ? 2 * first : 2 * position + 1;
				span_touch(span_start, span_end, &touched, id, defined);
				span_touch(span_start, span_end, &touched, id, 2 * position + 1);
				weight[id] += depth_weight;
			}
		}
		/* Phi copies into a successor read their inputs at this block's end. */
		for (edge = 0; edge < info->succs.count; edge += 1)
		{
			IrBlock* successor = &function->blocks[info->succs.data[edge]];
			for (cursor = 0; cursor < successor->instructions.count; cursor += 1)
			{
				int phi = successor->instructions.data[cursor];
				int input;
				if (function->insts[phi].op != IR_PHI) break;
				for (input = 0; input < ir_arg_count(function, phi); input += 1)
				{
					int operand = ir_arg(function, phi, input);
					if (ir_phi_pred(function, phi, input) != block) continue;
					if (operand == IR_NONE || backend->folded[operand]) continue;
					span_touch(span_start, span_end, &touched, operand, 2 * last + 1);
					weight[operand] += depth_weight;
				}
			}
		}
		touch_live_set(span_start, span_end, &touched, liveness->live_out + (size_t)block * (size_t)liveness->words,
		               liveness->words, 2 * last + 1);

		for (cursor = 0; cursor < touched.count; cursor += 1)
		{
			int value = touched.data[cursor];
			if (span_count == span_capacity)
			{
				span_capacity = span_capacity != 0 ? span_capacity * 2 : 256;
				spans = (LiveSpan*)xrealloc(spans, (size_t)span_capacity * sizeof(LiveSpan));
			}
			spans[span_count].value = value;
			spans[span_count].start = span_start[value];
			spans[span_count].end = span_end[value];
			span_count += 1;
			span_start[value] = -1;
		}
		intvec_clear(&touched);
	}

	if (span_count > 0) qsort(spans, (size_t)span_count, sizeof(LiveSpan), compare_spans);
	ranges = (LiveRange*)xmalloc(sizeof(LiveRange) * (size_t)(span_count > 0 ? span_count : 1));
	for (index = 0; index < span_count; index += 1)
	{
		int value = spans[index].value;
		Interval* interval;
		if (interval_of[value] < 0)
		{
			interval = &intervals[count];
			interval_of[value] = count;
			count += 1;
			interval->value = value;
			interval->start = spans[index].start;
			interval->first = range_count;
			interval->count = 0;
			interval->reg = -1;
			interval->hint = -1;
			interval->forbidden = 0;
			interval->weight = weight[value];
			interval->is_float = (unsigned char)ir_type_uses_xmm((IrType)function->insts[value].type);
			interval->is_wide = (unsigned char)(ir_type_size((IrType)function->insts[value].type) > 16);
			/* An address recomputes as cheaply as it reloads. */
			if (is_rematerialisable(function, value)) interval->weight /= 2;
		}
		interval = &intervals[interval_of[value]];
		if (interval->count > 0 && spans[index].start <= ranges[range_count - 1].end + 1)
		{
			if (spans[index].end > ranges[range_count - 1].end) ranges[range_count - 1].end = spans[index].end;
		}
		else
		{
			ranges[range_count].start = spans[index].start;
			ranges[range_count].end = spans[index].end;
			range_count += 1;
			interval->count += 1;
		}
		interval->end = ranges[range_count - 1].end;
	}

	intvec_free(&touched);
	xfree(spans);
	xfree(weight);
	xfree(span_end);
	xfree(span_start);
	*ranges_out = ranges;
	return count;
}

static int ends_at(const LiveRange* ranges, const Interval* interval, int position)
{
	int range;
	for (range = interval->first; range < interval->first + interval->count; range += 1)
	{
		if (ranges[range].end == position) return 1;
		if (ranges[range].start > position) break;
	}
	return 0;
}

/* Whether `reg` can hold `current` throughout: no clobber inside its ranges and
   no overlap with an interval already in the register, except at the shared
   position with `partner`, the operand whose register a two-address result
   takes over. Drops intervals that end before `current` starts, or that were
   evicted, from the register's list on the way. */
static int register_is_free(Backend* backend, const LiveRange* ranges, Interval* intervals, IntVec* assigned,
                            Interval* current, int reg, int partner)
{
	int cursor;
	int write = 0;
	int free_register = 1;
	if (is_xmm(reg) != current->is_float || ((current->forbidden >> reg) & 1u) != 0) return 0;
	if (interval_is_blocked(backend, ranges, current, reg)) return 0;
	for (cursor = 0; cursor < assigned->count; cursor += 1)
	{
		int other = assigned->data[cursor];
		if (intervals[other].reg != reg || intervals[other].end < current->start) continue;
		assigned->data[write] = other;
		write += 1;
		if (free_register &&
		    intervals_overlap(ranges, &intervals[other], current, other == partner ? current->start : -1))
		{
			free_register = 0;
		}
	}
	assigned->count = write;
	return free_register;
}

typedef struct
{
	int start;
	int rank; /* 0 when the interval has a register it would rather have */
	int value;
	int index;
} IntervalKey;

static int compare_interval_keys(const void* left, const void* right)
{
	const IntervalKey* a = (const IntervalKey*)left;
	const IntervalKey* b = (const IntervalKey*)right;
	if (a->start != b->start) return a->start < b->start ? -1 : 1;
	if (a->rank != b->rank) return a->rank < b->rank ? -1 : 1;
	return a->value < b->value ? -1 : (a->value > b->value ? 1 : 0);
}

/* Linear scan over lifetimes with holes. Each interval takes, in order of
   preference, the register of a two-address operand that dies where it is
   made, the register of the phi it feeds, the register of one of its own
   inputs when it is a phi, a register its value arrives in or leaves in, and
   then the first free register. With none free it takes a register from
   intervals that weigh less in total, which are spilled, or is spilled
   itself. */
static void allocate_registers(Backend* backend)
{
	IrFunc* function = backend->func;
	int values = function->inst_count > 0 ? function->inst_count : 1;
	Liveness liveness;
	Interval* intervals = (Interval*)xcalloc((size_t)values, sizeof(Interval));
	int* interval_of = (int*)xmalloc(sizeof(int) * (size_t)values);
	int* phi_user = (int*)xmalloc(sizeof(int) * (size_t)values);
	int* sorted;
	LiveRange* ranges;
	IntVec assigned[R_COUNT];
	int count;
	int index;

	compute_liveness(backend, &liveness);
	count = build_intervals(backend, &liveness, intervals, interval_of, &ranges);

	for (index = 0; index < values; index += 1) phi_user[index] = IR_NONE;
	for (index = 0; index < backend->order.count; index += 1)
	{
		int id = backend->order.data[index];
		IrInst* inst = &function->insts[id];
		int target = interval_of[id];
		if (backend->omitted[id]) continue;
		if (inst->op == IR_PHI)
		{
			int input;
			for (input = 0; input < ir_arg_count(function, id); input += 1)
			{
				int operand = ir_arg(function, id, input);
				if (operand != IR_NONE && phi_user[operand] == IR_NONE) phi_user[operand] = id;
			}
		}
		else if (inst->op == IR_ARG && inst->imm >= 0 && inst->imm < 4 && target >= 0)
		{
			int slot = (int)inst->imm;
			intervals[target].hint = intervals[target].is_float ? xmm_arg_regs[slot] : int_arg_regs[slot];
		}
		else if (inst->op == IR_CALL && target >= 0)
		{
			intervals[target].hint = intervals[target].is_float ? R_XMM0 : R_RAX;
		}
		else if (inst->op == IR_RETURN && inst->arg0 != IR_NONE && interval_of[inst->arg0] >= 0)
		{
			Interval* result = &intervals[interval_of[inst->arg0]];
			if (result->hint < 0) result->hint = result->is_float ? R_XMM0 : R_RAX;
		}
		else if ((inst->op == IR_SHL || inst->op == IR_SHR || inst->op == IR_SAR) && !backend->folded[inst->arg1])
		{
			/* The count goes to cl; the shifted value had better be elsewhere. */
			if (target >= 0) intervals[target].forbidden |= 1u << R_RCX;
			if (interval_of[inst->arg0] >= 0) intervals[interval_of[inst->arg0]].forbidden |= 1u << R_RCX;
			if (interval_of[inst->arg1] >= 0 && intervals[interval_of[inst->arg1]].hint < 0)
			{
				intervals[interval_of[inst->arg1]].hint = R_RCX;
			}
		}
		else if (backend->rotation[id] != IR_NONE && !backend->folded[function->insts[backend->rotation[id]].arg1])
		{
			IrInst* shift = &function->insts[backend->rotation[id]];
			if (target >= 0) intervals[target].forbidden |= 1u << R_RCX;
			if (interval_of[shift->arg0] >= 0) intervals[interval_of[shift->arg0]].forbidden |= 1u << R_RCX;
			if (interval_of[shift->arg1] >= 0 && intervals[interval_of[shift->arg1]].hint < 0)
			{
				intervals[interval_of[shift->arg1]].hint = R_RCX;
			}
		}
		else if (inst->op == IR_SDIV || inst->op == IR_UDIV || inst->op == IR_SREM || inst->op == IR_UREM)
		{
			/* The dividend goes to rax and the quotient and remainder come out
			   of rax and rdx, which the divisor must stay out of. */
			if (interval_of[inst->arg1] >= 0)
				intervals[interval_of[inst->arg1]].forbidden |= (1u << R_RAX) | (1u << R_RDX);
			if (interval_of[inst->arg0] >= 0 && intervals[interval_of[inst->arg0]].hint < 0)
			{
				intervals[interval_of[inst->arg0]].hint = R_RAX;
			}
			if (target >= 0 && intervals[target].hint < 0)
			{
				intervals[target].hint = inst->op == IR_SREM || inst->op == IR_UREM ? R_RDX : R_RAX;
			}
		}
	}

	sorted = (int*)xmalloc(sizeof(int) * (size_t)(count > 0 ? count : 1));
	{
		IntervalKey* keys = (IntervalKey*)xmalloc(sizeof(IntervalKey) * (size_t)(count > 0 ? count : 1));
		for (index = 0; index < count; index += 1)
		{
			Interval* interval = &intervals[index];
			keys[index].start = interval->start;
			keys[index].rank = interval->hint >= 0 && ((interval->forbidden >> interval->hint) & 1u) == 0 ? 0 : 1;
			keys[index].value = interval->value;
			keys[index].index = index;
		}
		if (count > 0) qsort(keys, (size_t)count, sizeof(IntervalKey), compare_interval_keys);
		for (index = 0; index < count; index += 1) sorted[index] = keys[index].index;
		xfree(keys);
	}
	for (index = 0; index < R_COUNT; index += 1) intvec_init(&assigned[index]);

	for (index = 0; index < count; index += 1)
	{
		Interval* current = &intervals[sorted[index]];
		IrInst* inst = &function->insts[current->value];
		const int* pool = current->is_float ? xmm_allocatable : int_allocatable;
		int pool_size = current->is_float ? xmm_allocatable_count : int_allocatable_count;
		int candidates[12];
		int partners[12];
		int candidate_count = 0;
		int operands[2];
		int feeds = phi_user[current->value] != IR_NONE ? interval_of[phi_user[current->value]] : -1;
		int feed_reg = feeds >= 0 ? intervals[feeds].reg : -1;
		int chosen = -1;
		int cursor;

		operands[0] = -1;
		operands[1] = -1;
		if ((current->start & 1) != 0 && backend->order.data[current->start / 2] == current->value)
		{
			for (cursor = 0; cursor < 2; cursor += 1)
			{
				int value = coalescing_operand(backend, current->value, cursor);
				int source = value != IR_NONE ? interval_of[value] : -1;
				if (source < 0 || intervals[source].reg < 0) continue;
				if (!ends_at(ranges, &intervals[source], current->start)) continue;
				operands[cursor] = source;
			}
		}
		for (cursor = 0; cursor < 2; cursor += 1)
		{
			if (operands[cursor] >= 0 && intervals[operands[cursor]].reg == feed_reg)
			{
				candidates[candidate_count] = feed_reg;
				partners[candidate_count] = operands[cursor];
				candidate_count += 1;
			}
		}
		for (cursor = 0; cursor < 2; cursor += 1)
		{
			if (operands[cursor] < 0) continue;
			candidates[candidate_count] = intervals[operands[cursor]].reg;
			partners[candidate_count] = operands[cursor];
			candidate_count += 1;
		}
		if (feed_reg >= 0)
		{
			candidates[candidate_count] = feed_reg;
			partners[candidate_count] = -1;
			candidate_count += 1;
		}
		if (inst->op == IR_PHI)
		{
			int input;
			for (input = 0; input < ir_arg_count(function, current->value) && candidate_count < 11; input += 1)
			{
				int operand = ir_arg(function, current->value, input);
				int source = operand != IR_NONE ? interval_of[operand] : -1;
				if (source < 0 || intervals[source].reg < 0) continue;
				candidates[candidate_count] = intervals[source].reg;
				partners[candidate_count] = -1;
				candidate_count += 1;
			}
		}
		if (current->hint >= 0)
		{
			candidates[candidate_count] = current->hint;
			partners[candidate_count] = -1;
			candidate_count += 1;
		}

		for (cursor = 0; chosen < 0 && cursor < candidate_count; cursor += 1)
		{
			if (register_is_free(backend, ranges, intervals, &assigned[candidates[cursor]], current, candidates[cursor],
			                     partners[cursor]))
			{
				chosen = candidates[cursor];
			}
		}
		for (cursor = 0; chosen < 0 && cursor < pool_size; cursor += 1)
		{
			if (register_is_free(backend, ranges, intervals, &assigned[pool[cursor]], current, pool[cursor], -1))
			{
				chosen = pool[cursor];
			}
		}
		if (chosen < 0)
		{
			/* Evict whichever register's overlapping intervals weigh least,
			   if they weigh less than this one. */
			long long best_cost = current->weight;
			for (cursor = 0; cursor < pool_size; cursor += 1)
			{
				int reg = pool[cursor];
				long long cost = 0;
				int other;
				if (((current->forbidden >> reg) & 1u) != 0) continue;
				if (interval_is_blocked(backend, ranges, current, reg)) continue;
				for (other = 0; other < assigned[reg].count && cost < best_cost; other += 1)
				{
					Interval* occupant = &intervals[assigned[reg].data[other]];
					if (occupant->reg != reg || occupant->end < current->start) continue;
					if (intervals_overlap(ranges, occupant, current, -1)) cost += occupant->weight;
				}
				if (cost < best_cost)
				{
					best_cost = cost;
					chosen = reg;
				}
			}
			if (chosen >= 0)
			{
				for (cursor = 0; cursor < assigned[chosen].count; cursor += 1)
				{
					Interval* occupant = &intervals[assigned[chosen].data[cursor]];
					if (occupant->reg != chosen || occupant->end < current->start) continue;
					if (!intervals_overlap(ranges, occupant, current, -1)) continue;
					occupant->reg = -1;
					spill_value(backend, occupant->value);
				}
			}
		}
		if (chosen >= 0)
		{
			current->reg = chosen;
			backend->used_reg[chosen] = 1;
			intvec_push(&assigned[chosen], sorted[index]);
		}
		else
		{
			spill_value(backend, current->value);
		}
	}

	for (index = 0; index < count; index += 1) backend->reg_of[intervals[index].value] = intervals[index].reg;

	for (index = 0; index < R_COUNT; index += 1) intvec_free(&assigned[index]);
	xfree(sorted);
	xfree(ranges);
	xfree(phi_user);
	xfree(interval_of);
	xfree(intervals);
	xfree(liveness.live_in);
	xfree(liveness.live_out);
}

/* ------------------------------------------------------------- emit helpers */

static void line(Backend* backend, const char* format, ...)
{
	va_list arguments;
	char buffer[512];
	if (backend->object != NULL)
	{
		diag_error(backend->diagnostics, "ddc.coff.unsupported-assembly", -1,
		           "direct COFF: unsupported assembly emission");
		return;
	}
	va_start(arguments, format);
	vsnprintf(buffer, sizeof(buffer), format, arguments);
	va_end(arguments);
	sb_add(backend->out, "    ");
	sb_add(backend->out, buffer);
	sb_add(backend->out, "\n");
}

static int value_size(IrFunc* function, int value)
{
	int size = ir_type_size((IrType)function->insts[value].type);
	return size > 0 ? size : 8;
}

static X64Memory encoded_memory(int base, int index, int scale, int displacement)
{
	X64Memory memory;
	memory.base = base;
	memory.index = index;
	memory.scale = scale;
	memory.displacement = displacement;
	return memory;
}

static void encoded_load(Backend* backend, int size, int reg, X64Memory memory)
{
	if (is_xmm(reg))
	{
		if (size > 16) xe_vector_load(&backend->encoder, size, reg - R_XMM0, memory);
		else if (size == 16) xe_sse_movdqu_load(&backend->encoder, reg - R_XMM0, memory);
		else xe_sse_load(&backend->encoder, size, reg - R_XMM0, memory);
	}
	else xe_load(&backend->encoder, size, reg, memory);
}

static void encoded_store(Backend* backend, int size, X64Memory memory, int reg)
{
	if (is_xmm(reg))
	{
		if (size > 16) xe_vector_store(&backend->encoder, size, memory, reg - R_XMM0);
		else if (size == 16) xe_sse_movdqu_store(&backend->encoder, memory, reg - R_XMM0);
		else xe_sse_store(&backend->encoder, size, memory, reg - R_XMM0);
	}
	else xe_store(&backend->encoder, size, memory, reg);
}

static int float_constant_label(Backend* backend, long long bits, int size)
{
	int index;
	for (index = 0; index < backend->float_count; index += 1)
	{
		if (backend->float_pool[index].bits == bits && backend->float_pool[index].size == size)
		{
			return backend->float_pool[index].label;
		}
	}
	if (backend->float_count + 1 > backend->float_capacity)
	{
		backend->float_capacity = backend->float_capacity != 0 ? backend->float_capacity * 2 : 8;
		backend->float_pool = (FloatConst*)xrealloc(backend->float_pool,
		                                            (size_t)backend->float_capacity * sizeof(FloatConst));
	}
	backend->float_pool[backend->float_count].bits = bits;
	backend->float_pool[backend->float_count].size = size;
	backend->float_pool[backend->float_count].label = backend->float_count;
	backend->float_count += 1;
	return backend->float_count - 1;
}

/* Loads an integer constant into a register with mov, never xor, so that it
   may sit between a comparison and its branch. */
static void emit_constant(Backend* backend, int reg, int size, long long value)
{
	if (size < 4) size = 4;
	if (backend->object != NULL)
	{
		xe_immediate(&backend->encoder, size, reg, (unsigned long long)value);
		return;
	}
	line(backend, "mov %s, %lld", reg_name(reg, size), value);
}

static void object_relocation(Backend* backend, int section, unsigned int offset, int symbol, int type);

/* Where the caller has room for an argument, from rbp. The first four arrive in
   registers and are there only once a variadic function has stored them. */
static int argument_offset(int index)
{
	return 16 + index * 8;
}

/* Computes the address of a global, a stack slot or the arguments after a
   parameter into a register. */
static void emit_address_of(Backend* backend, int value, int reg)
{
	IrInst* inst = &backend->func->insts[value];
	if (inst->op == IR_FRAME_ADDR || inst->op == IR_ARGS_ADDR)
	{
		int offset = inst->op == IR_ARGS_ADDR ? argument_offset((int)inst->imm + 1)
		                                      : backend->slot_offset[(int)inst->imm];
		if (backend->object != NULL) xe_lea(&backend->encoder, reg, encoded_memory(R_RBP, -1, 1, offset));
		else line(backend, "lea %s, [rbp%+d]", reg_name(reg, 8), offset);
		return;
	}
	if (backend->object != NULL)
	{
		xe_lea(&backend->encoder, reg, encoded_memory(-2, -1, 1, (int)inst->imm));
		object_relocation(backend, COFF_TEXT, (unsigned int)backend->encoder.bytes->count - 4,
		                  coff_symbol(backend->object, inst->symbol), COFF_REL32);
	}
	else if (inst->imm != 0)
	{
		line(backend, "lea %s, %s+%lld", reg_name(reg, 8), masm_symbol(inst->symbol), inst->imm);
	}
	else
	{
		line(backend, "lea %s, %s", reg_name(reg, 8), masm_symbol(inst->symbol));
	}
}

/* Loads a value into a register, using a scratch when it lives on the stack
   or is a constant or address that is rematerialised at each use. */
static int operand(Backend* backend, int value, int scratch)
{
	IrFunc* function = backend->func;
	int reg = backend->reg_of[value];
	int size = value_size(function, value);
	int is_float = ir_type_uses_xmm((IrType)function->insts[value].type);
	if (reg >= 0) return reg;
	if (backend->folded[value])
	{
		emit_constant(backend, scratch, size, function->insts[value].imm);
		return scratch;
	}
	if (backend->remat[value])
	{
		emit_address_of(backend, value, scratch);
		return scratch;
	}
	if (backend->spill_of[value] == 0)
	{
		/* A value with no location is only reachable from dead code. */
		return is_float ? scratch : scratch;
	}
	if (backend->object != NULL)
	{
		encoded_load(backend, size, scratch, encoded_memory(R_RBP, -1, 1, backend->spill_of[value]));
		return scratch;
	}
	if (is_float)
	{
		line(backend, "%s %s, %s [rbp%+d]", sse_mem_mnemonic(size), reg_name(scratch, size), size_word(size),
		     backend->spill_of[value]);
	}
	else
	{
		line(backend, "mov %s, %s [rbp%+d]", reg_name(scratch, size), size_word(size), backend->spill_of[value]);
	}
	return scratch;
}

static int define_target(Backend* backend, int value, int scratch)
{
	int reg = backend->reg_of[value];
	return reg >= 0 ? reg : scratch;
}

static X64Memory direct_address(Backend* backend, int id);

static void emit_address(Backend* backend, int id, char* buffer, size_t capacity)
{
	IrInst* inst = &backend->func->insts[id];
	Address* address = &backend->addresses[id];
	int base;
	int index;
	if (!address->selected)
	{
		base = operand(backend, inst->arg0, SCRATCH_INT0);
		snprintf(buffer, capacity, "[%s%+lld]", reg_name(base, 8), inst->imm);
		return;
	}
	base = address->base == IR_NONE ? -1 : operand(backend, address->base, SCRATCH_INT0);
	index = address->index == IR_NONE ? -1 : operand(backend, address->index, SCRATCH_INT1);
	if (base >= 0 && index >= 0)
	{
		snprintf(buffer, capacity, "[%s+%s*%d%+lld]", reg_name(base, 8), reg_name(index, 8), address->scale,
		         address->displacement);
	}
	else if (index >= 0)
	{
		snprintf(buffer, capacity, "[%s*%d%+lld]", reg_name(index, 8), address->scale, address->displacement);
	}
	else if (base >= 0)
	{
		snprintf(buffer, capacity, "[%s%+lld]", reg_name(base, 8), address->displacement);
	}
	else
	{
		snprintf(buffer, capacity, "[%lld]", address->displacement);
	}
	/* A store can need three spilled operands, but only two integer scratch
	   registers exist. Finish the address before reloading the stored value. */
	if (inst->op == IR_STORE && index == SCRATCH_INT1 && !ir_type_uses_xmm((IrType)inst->type) &&
	    backend->reg_of[inst->arg1] < 0 && !is_immediate(backend, inst->arg1) &&
	    (backend->spill_of[inst->arg1] != 0 || backend->folded[inst->arg1] || backend->remat[inst->arg1]))
	{
		line(backend, "lea %s, %s", reg_name(SCRATCH_INT0, 8), buffer);
		snprintf(buffer, capacity, "[%s]", reg_name(SCRATCH_INT0, 8));
	}
}

static void finish_define(Backend* backend, int value, int reg)
{
	IrFunc* function = backend->func;
	int size = value_size(function, value);
	int is_float = ir_type_uses_xmm((IrType)function->insts[value].type);
	if (backend->reg_of[value] >= 0) return;
	if (backend->spill_of[value] == 0) return;
	if (backend->object != NULL)
	{
		encoded_store(backend, size, encoded_memory(R_RBP, -1, 1, backend->spill_of[value]), reg);
		return;
	}
	if (is_float)
	{
		line(backend, "%s %s [rbp%+d], %s", sse_mem_mnemonic(size), size_word(size), backend->spill_of[value],
		     reg_name(reg, size));
	}
	else
	{
		line(backend, "mov %s [rbp%+d], %s", size_word(size), backend->spill_of[value], reg_name(reg, size));
	}
}

/* --------------------------------------------------------- parallel copies */

typedef struct
{
	int kind; /* 0 register, 1 stack, 2 immediate, 3 none, 4 the address `value` computes */
	int reg;
	int offset;
	long long imm;
	int value;
} Loc;

typedef struct
{
	Loc destination;
	Loc source;
	int size;
	unsigned char is_float;
	unsigned char done;
} Copy;

static Loc loc_none(void)
{
	Loc location;
	location.kind = 3;
	location.reg = -1;
	location.offset = 0;
	location.imm = 0;
	location.value = IR_NONE;
	return location;
}

static Loc loc_reg(int reg)
{
	Loc location = loc_none();
	location.kind = 0;
	location.reg = reg;
	return location;
}

static Loc loc_stack(int offset)
{
	Loc location = loc_none();
	location.kind = 1;
	location.offset = offset;
	return location;
}

static Loc loc_imm(long long value)
{
	Loc location = loc_none();
	location.kind = 2;
	location.imm = value;
	return location;
}

static int loc_equal(Loc a, Loc b)
{
	if (a.kind != b.kind) return 0;
	if (a.kind == 0) return a.reg == b.reg;
	if (a.kind == 1) return a.offset == b.offset;
	if (a.kind == 2) return a.imm == b.imm;
	if (a.kind == 4) return a.value == b.value;
	return 1;
}

static void emit_vector_copy(Backend* backend, int size, int destination, int source)
{
	if (destination == source) return;
	if (backend->object != NULL)
	{
		if (size > 16) xe_vector_move(&backend->encoder, size, destination - R_XMM0, source - R_XMM0);
		else xe_sse_move(&backend->encoder, destination - R_XMM0, source - R_XMM0);
		return;
	}
	line(backend, "%s %s, %s",
	     size == 64   ? "vmovdqa64"
	     : size == 32 ? "vmovdqa"
	                  : "movaps",
	     reg_name(destination, size), reg_name(source, size));
}

/* Clears the upper parts of the vector registers, which would slow down the
   legacy SSE code of a callee or of the caller. */
static void emit_vzeroupper(Backend* backend)
{
	if (backend->object != NULL) xe_vzeroupper(&backend->encoder);
	else line(backend, "vzeroupper");
}

static void emit_move(Backend* backend, Loc destination, Loc source, int size, int is_float)
{
	if (loc_equal(destination, source)) return;
	if (source.kind == 4)
	{
		int reg = destination.kind == 0 ? destination.reg : SCRATCH_INT0;
		emit_address_of(backend, source.value, reg);
		if (destination.kind != 0) emit_move(backend, destination, loc_reg(reg), 8, 0);
		return;
	}
	if (backend->object != NULL)
	{
		int reg = source.kind == 0        ? source.reg
		          : destination.kind == 0 ? destination.reg
		          : is_float              ? SCRATCH_XMM0
		                                  : SCRATCH_INT0;
		if (destination.kind > 1 || source.kind > 2 || (is_float && source.kind == 2))
		{
			diag_error(backend->diagnostics, "ddc.coff.unsupported-copy", -1, "direct COFF: unsupported copy");
			return;
		}
		if (source.kind == 1)
		{
			encoded_load(backend, size, reg, encoded_memory(R_RBP, -1, 1, source.offset));
		}
		else if (source.kind == 2)
		{
			if (source.imm == 0) xe_alu(&backend->encoder, XE_XOR, 4, reg, reg);
			else xe_immediate(&backend->encoder, size < 4 ? 4 : size, reg, (unsigned long long)source.imm);
		}
		if (destination.kind == 0)
		{
			if (destination.reg != reg)
			{
				if (is_float) emit_vector_copy(backend, size, destination.reg, reg);
				else xe_mov(&backend->encoder, size, destination.reg, reg);
			}
		}
		else
		{
			encoded_store(backend, size, encoded_memory(R_RBP, -1, 1, destination.offset), reg);
		}
		return;
	}
	if (destination.kind == 0 && source.kind == 0)
	{
		if (is_float)
		{
			emit_vector_copy(backend, size, destination.reg, source.reg);
		}
		else
		{
			line(backend, "mov %s, %s", reg_name(destination.reg, size), reg_name(source.reg, size));
		}
		return;
	}
	if (destination.kind == 0 && source.kind == 1)
	{
		if (is_float)
		{
			line(backend, "%s %s, %s [rbp%+d]", sse_mem_mnemonic(size), reg_name(destination.reg, size),
			     size_word(size), source.offset);
		}
		else
		{
			line(backend, "mov %s, %s [rbp%+d]", reg_name(destination.reg, size), size_word(size), source.offset);
		}
		return;
	}
	if (destination.kind == 0 && source.kind == 2)
	{
		if (source.imm == 0) line(backend, "xor %s, %s", reg_name(destination.reg, 4), reg_name(destination.reg, 4));
		else line(backend, "mov %s, %lld", reg_name(destination.reg, size < 4 ? 4 : size), source.imm);
		return;
	}
	if (destination.kind == 1 && source.kind == 0)
	{
		if (is_float)
		{
			line(backend, "%s %s [rbp%+d], %s", sse_mem_mnemonic(size), size_word(size), destination.offset,
			     reg_name(source.reg, size));
		}
		else
		{
			line(backend, "mov %s [rbp%+d], %s", size_word(size), destination.offset, reg_name(source.reg, size));
		}
		return;
	}
	if (destination.kind == 1 && source.kind == 2)
	{
		if (size == 8 && !fits_int32(source.imm))
		{
			emit_move(backend, loc_reg(SCRATCH_INT0), source, size, 0);
			emit_move(backend, destination, loc_reg(SCRATCH_INT0), size, 0);
			return;
		}
		line(backend, "mov %s [rbp%+d], %lld", size_word(size), destination.offset, source.imm);
		return;
	}
	if (destination.kind == 1 && source.kind == 1)
	{
		int scratch = is_float ? SCRATCH_XMM0 : SCRATCH_INT0;
		emit_move(backend, loc_reg(scratch), source, size, is_float);
		emit_move(backend, destination, loc_reg(scratch), size, is_float);
		return;
	}
}

/* Emits `destination <- source` for all copies at once, breaking cycles with a
   scratch register. */
static void emit_parallel_copy(Backend* backend, Copy* copies, int count)
{
	int remaining = count;
	while (remaining > 0)
	{
		int progressed = 0;
		int index;
		for (index = 0; index < count; index += 1)
		{
			int blocked = 0;
			int other;
			if (copies[index].done) continue;
			if (loc_equal(copies[index].destination, copies[index].source))
			{
				copies[index].done = 1;
				remaining -= 1;
				progressed = 1;
				continue;
			}
			for (other = 0; other < count; other += 1)
			{
				if (copies[other].done || other == index) continue;
				if (loc_equal(copies[other].source, copies[index].destination))
				{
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
		for (index = 0; index < count; index += 1)
		{
			if (copies[index].done) continue;
			{
				int scratch = copies[index].is_float ? SCRATCH_XMM1 : SCRATCH_INT1;
				int other;
				emit_move(backend, loc_reg(scratch), copies[index].source, copies[index].size, copies[index].is_float);
				for (other = 0; other < count; other += 1)
				{
					if (copies[other].done) continue;
					if (loc_equal(copies[other].source, copies[index].source))
					{
						copies[other].source = loc_reg(scratch);
					}
				}
			}
			break;
		}
	}
}

static Loc value_location(Backend* backend, int value)
{
	IrFunc* function = backend->func;
	if (backend->folded[value]) return loc_imm(function->insts[value].imm);
	if (backend->reg_of[value] >= 0) return loc_reg(backend->reg_of[value]);
	if (backend->spill_of[value] != 0) return loc_stack(backend->spill_of[value]);
	if (backend->remat[value])
	{
		Loc location = loc_none();
		location.kind = 4;
		location.value = value;
		return location;
	}
	return loc_imm(0);
}

/* Copies phi inputs into the phi's own location at the end of a predecessor. */
static void emit_phi_copies(Backend* backend, int from_block, int to_block)
{
	IrFunc* function = backend->func;
	IrBlock* target = &function->blocks[to_block];
	Copy* copies = (Copy*)xcalloc((size_t)target->instructions.count, sizeof(Copy));
	int count = 0;
	int cursor;
	for (cursor = 0; cursor < target->instructions.count; cursor += 1)
	{
		int id = target->instructions.data[cursor];
		int input;
		if (function->insts[id].op != IR_PHI) break;
		if (backend->omitted[id]) continue;
		for (input = 0; input < ir_arg_count(function, id); input += 1)
		{
			if (ir_phi_pred(function, id, input) != from_block) continue;
			{
				int source = ir_arg(function, id, input);
				if (source == IR_NONE) continue;
				copies[count].destination = value_location(backend, id);
				copies[count].source = value_location(backend, source);
				copies[count].size = value_size(function, id);
				copies[count].is_float = (unsigned char)ir_type_uses_xmm((IrType)function->insts[id].type);
				copies[count].done = 0;
				count += 1;
			}
		}
	}
	if (count > 0) emit_parallel_copy(backend, copies, count);
	xfree(copies);
}

static int phi_edge_is_noop(Backend* backend, int from_block, int to_block)
{
	IrFunc* function = backend->func;
	IrBlock* target = &function->blocks[to_block];
	int cursor;
	for (cursor = 0; cursor < target->instructions.count; cursor += 1)
	{
		int id = target->instructions.data[cursor];
		int input;
		if (function->insts[id].op != IR_PHI) break;
		if (backend->omitted[id]) continue;
		for (input = 0; input < ir_arg_count(function, id); input += 1)
		{
			if (ir_phi_pred(function, id, input) != from_block) continue;
			{
				int source = ir_arg(function, id, input);
				if (source == IR_NONE) continue;
				if (!loc_equal(value_location(backend, id), value_location(backend, source))) return 0;
			}
		}
	}
	return 1;
}

/* A block that emits no code of its own (no PHIs, only omitted/folded items
   and a single unconditional jump whose phi edge is a no-op) is a trampoline
   left over from critical-edge splitting and can be bypassed directly. */
static int is_empty_trampoline(Backend* backend, int block, int* out_target)
{
	IrFunc* function = backend->func;
	IrBlock* info;
	int jump_id = IR_NONE;
	int cursor;
	if (block == IR_NONE || block == function->entry) return 0;
	info = &function->blocks[block];
	for (cursor = 0; cursor < info->instructions.count; cursor += 1)
	{
		int id = info->instructions.data[cursor];
		IrOp op = (IrOp)function->insts[id].op;
		if (op == IR_PHI) return 0;
		if (backend->omitted[id] || backend->folded[id] || backend->remat[id] || op == IR_NOP) continue;
		if (op == IR_JUMP && jump_id == IR_NONE) jump_id = id;
		else return 0;
	}
	if (jump_id == IR_NONE) return 0;
	{
		int target = function->insts[jump_id].target0;
		if (target == IR_NONE || target == block || !phi_edge_is_noop(backend, block, target)) return 0;
		*out_target = target;
		return 1;
	}
}

static int resolve_trampoline(Backend* backend, int block)
{
	if (block < 0 || backend->trampoline == NULL || block >= backend->func->block_count) return block;
	return backend->trampoline[block];
}

static void prune_empty_trampolines(Backend* backend)
{
	IrFunc* function = backend->func;
	int blocks = function->block_count > 0 ? function->block_count : 1;
	int* next_of = (int*)xmalloc(sizeof(int) * (size_t)blocks);
	int* stamp = (int*)xcalloc((size_t)blocks, sizeof(int));
	int cur_stamp = 0;
	int b;
	int read;
	int write = 0;

	backend->trampoline = (int*)xmalloc(sizeof(int) * (size_t)blocks);
	for (b = 0; b < function->block_count; b += 1)
	{
		int target = IR_NONE;
		next_of[b] = is_empty_trampoline(backend, b, &target) ? target : b;
		backend->trampoline[b] = b;
	}
	for (b = 0; b < function->block_count; b += 1)
	{
		int cur = b;
		cur_stamp += 1;
		while (next_of[cur] != cur)
		{
			if (stamp[cur] == cur_stamp)
			{
				/* Empty infinite loop cycle: keep every block in the cycle. */
				cur = b;
				break;
			}
			stamp[cur] = cur_stamp;
			cur = next_of[cur];
		}
		backend->trampoline[b] = cur;
	}
	for (read = 0; read < backend->layout.count; read += 1)
	{
		int block = backend->layout.data[read];
		if (backend->trampoline[block] != block) continue;
		backend->layout.data[write] = block;
		write += 1;
	}
	backend->layout.count = write;
	xfree(stamp);
	xfree(next_of);
}

/* ------------------------------------------------------------- instructions */

/* Conditions are x86 condition codes, as the encoder numbers them, so a
   condition and its complement differ only in the lowest bit. */
static int compare_condition(IrOp op)
{
	switch (op)
	{
	case IR_EQ: return XE_EQUAL;
	case IR_NE: return XE_NOT_EQUAL;
	case IR_SLT: return XE_LESS;
	case IR_SLE: return XE_LESS_EQUAL;
	case IR_ULT: return XE_BELOW;
	case IR_ULE: return XE_BELOW_EQUAL;
	default: return -1;
	}
}

/* The condition that holds once a comparison's operands are exchanged. */
static int mirrored_condition(int condition)
{
	switch (condition)
	{
	case XE_LESS: return XE_LESS_EQUAL ^ 1;
	case XE_LESS_EQUAL: return XE_LESS ^ 1;
	case XE_LESS ^ 1: return XE_LESS_EQUAL;
	case XE_LESS_EQUAL ^ 1: return XE_LESS;
	case XE_BELOW: return XE_BELOW_EQUAL ^ 1;
	case XE_BELOW_EQUAL: return XE_BELOW ^ 1;
	case XE_BELOW ^ 1: return XE_BELOW_EQUAL;
	case XE_BELOW_EQUAL ^ 1: return XE_BELOW;
	default: return condition;
	}
}

static const char* condition_name(int condition)
{
	switch (condition)
	{
	case XE_BELOW: return "b";
	case XE_BELOW ^ 1: return "ae";
	case XE_EQUAL: return "e";
	case XE_NOT_EQUAL: return "ne";
	case XE_BELOW_EQUAL: return "be";
	case XE_BELOW_EQUAL ^ 1: return "a";
	case XE_LESS: return "l";
	case XE_LESS ^ 1: return "ge";
	case XE_LESS_EQUAL: return "le";
	default: return "g";
	}
}

static const char* binary_mnemonic(IrOp op)
{
	switch (op)
	{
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

static void emit_operand_text(Backend* backend, char* buffer, size_t capacity, int value, int scratch, int size)
{
	IrFunc* function = backend->func;
	if (is_immediate(backend, value))
	{
		snprintf(buffer, capacity, "%lld", function->insts[value].imm);
		return;
	}
	if (backend->reg_of[value] < 0 && backend->spill_of[value] != 0 &&
	    !ir_type_uses_xmm((IrType)function->insts[value].type))
	{
		snprintf(buffer, capacity, "%s [rbp%+d]", size_word(size), backend->spill_of[value]);
		return;
	}
	snprintf(buffer, capacity, "%s", reg_name(operand(backend, value, scratch), size));
}

static int load_uses_reg(Backend* backend, int load_id, int reg)
{
	int count = load_addr_arg_count(backend, load_id);
	int index;
	for (index = 0; index < count; index += 1)
	{
		int val = load_addr_arg(backend, load_id, index);
		if (val != IR_NONE && backend->reg_of[val] == reg) return 1;
	}
	return 0;
}

/* A selected rotation: rol by a constant or by cl for a variable count. */
static void emit_rotate(Backend* backend, int id)
{
	IrFunc* function = backend->func;
	IrInst* shift = &function->insts[backend->rotation[id]];
	int size = value_size(function, id);
	int destination = define_target(backend, id, SCRATCH_INT0);
	if (backend->folded[shift->arg1])
	{
		int count = (int)function->insts[shift->arg1].imm;
		int source = operand(backend, shift->arg0, SCRATCH_INT0);
		emit_move(backend, loc_reg(destination), loc_reg(source), size, 0);
		if (backend->object != NULL) xe_shift(&backend->encoder, XE_ROL, size, destination, count);
		else line(backend, "rol %s, %d", reg_name(destination, size), count);
	}
	else
	{
		int amount = operand(backend, shift->arg1, SCRATCH_INT1);
		int source = operand(backend, shift->arg0, SCRATCH_INT0);
		int work = destination != R_RCX ? destination : SCRATCH_INT0;
		if (work == amount && amount != R_RCX)
		{
			emit_move(backend, loc_reg(SCRATCH_INT1), loc_reg(amount), 4, 0);
			amount = SCRATCH_INT1;
		}
		emit_move(backend, loc_reg(work), loc_reg(source), size, 0);
		emit_move(backend, loc_reg(R_RCX), loc_reg(amount), 1, 0);
		if (backend->object != NULL) xe_shift_cl(&backend->encoder, XE_ROL, size, work);
		else line(backend, "rol %s, cl", reg_name(work, size));
		emit_move(backend, loc_reg(destination), loc_reg(work), size, 0);
	}
	finish_define(backend, id, destination);
}

static void emit_shift(Backend* backend, int id)
{
	IrFunc* function = backend->func;
	IrInst* inst = &function->insts[id];
	int size = value_size(function, id);
	int destination = define_target(backend, id, SCRATCH_INT0);
	int operation = inst->op == IR_SHL ? XE_SHL : inst->op == IR_SHR ? XE_SHR : XE_SAR;
	if (size < 4) size = 4;

	if (backend->folded[inst->arg1])
	{
		int left = operand(backend, inst->arg0, SCRATCH_INT0);
		int count = (int)(function->insts[inst->arg1].imm & (size == 8 ? 63 : 31));
		emit_move(backend, loc_reg(destination), loc_reg(left), size, 0);
		if (backend->object != NULL)
		{
			xe_shift(&backend->encoder, operation, size, destination, count);
		}
		else
		{
			line(backend, "%s %s, %lld", binary_mnemonic((IrOp)inst->op), reg_name(destination, size),
			     (long long)count);
		}
	}
	else
	{
		/* A variable shift count has to reach cl, which may itself hold the
		   left operand or be the destination, so both are staged first. */
		int amount = operand(backend, inst->arg1, SCRATCH_INT1);
		int left = operand(backend, inst->arg0, SCRATCH_INT0);
		int work = destination != R_RCX ? destination : SCRATCH_INT0;
		if (work == amount && amount != R_RCX)
		{
			emit_move(backend, loc_reg(SCRATCH_INT1), loc_reg(amount), 4, 0);
			amount = SCRATCH_INT1;
		}
		emit_move(backend, loc_reg(work), loc_reg(left), size, 0);
		emit_move(backend, loc_reg(R_RCX), loc_reg(amount), 1, 0);
		if (backend->object != NULL)
		{
			xe_shift_cl(&backend->encoder, operation, size, work);
		}
		else
		{
			line(backend, "%s %s, cl", binary_mnemonic((IrOp)inst->op), reg_name(work, size));
		}
		emit_move(backend, loc_reg(destination), loc_reg(work), size, 0);
	}
	finish_define(backend, id, destination);
}

static void emit_binary(Backend* backend, int id)
{
	IrFunc* function = backend->func;
	IrInst* inst = &function->insts[id];
	int size = value_size(function, id);
	int destination = define_target(backend, id, SCRATCH_INT0);
	char right[64];

	if (size < 4) size = 4;
	if (backend->rotation[id] != IR_NONE)
	{
		emit_rotate(backend, id);
		return;
	}
	if (inst->op == IR_SHL || inst->op == IR_SHR || inst->op == IR_SAR)
	{
		emit_shift(backend, id);
		return;
	}

	if (backend->folded_load[id] != IR_NONE)
	{
		int load_id = backend->folded_load[id];
		int other = load_other_operand(backend, id);
		char address[128];
		if (backend->reg_of[id] >= 0 && !load_uses_reg(backend, load_id, destination))
		{
			int left = operand(backend, other, destination);
			if (left != destination) line(backend, "mov %s, %s", reg_name(destination, size), reg_name(left, size));
			emit_address(backend, load_id, address, sizeof(address));
			line(backend, "%s %s, %s %s", binary_mnemonic((IrOp)inst->op), reg_name(destination, size), size_word(size),
			     address);
		}
		else
		{
			int left;
			emit_address(backend, load_id, address, sizeof(address));
			line(backend, "mov %s, %s %s", reg_name(SCRATCH_INT1, size), size_word(size), address);
			left = operand(backend, other, SCRATCH_INT0);
			if (left != destination) line(backend, "mov %s, %s", reg_name(destination, size), reg_name(left, size));
			line(backend, "%s %s, %s", binary_mnemonic((IrOp)inst->op), reg_name(destination, size),
			     reg_name(SCRATCH_INT1, size));
		}
		finish_define(backend, id, destination);
		return;
	}

	{
		int right_reg = backend->folded[inst->arg1] ? -1 : backend->reg_of[inst->arg1];
		int commutative = ir_is_commutative((IrOp)inst->op);
		int left;

		/* Writing the destination first would destroy a right operand that
		   happens to share the same register. */
		if (right_reg >= 0 && right_reg == destination && inst->arg0 != inst->arg1)
		{
			if (commutative)
			{
				/* The left operand may be a constant, which then stays an immediate. */
				char other[64];
				emit_operand_text(backend, other, sizeof(other), inst->arg0, SCRATCH_INT0, size);
				line(backend, "%s %s, %s", binary_mnemonic((IrOp)inst->op), reg_name(destination, size), other);
				finish_define(backend, id, destination);
				return;
			}
			line(backend, "mov %s, %s", reg_name(SCRATCH_INT1, size), reg_name(right_reg, size));
			left = operand(backend, inst->arg0, SCRATCH_INT0);
			if (left != destination)
			{
				line(backend, "mov %s, %s", reg_name(destination, size), reg_name(left, size));
			}
			line(backend, "%s %s, %s", binary_mnemonic((IrOp)inst->op), reg_name(destination, size),
			     reg_name(SCRATCH_INT1, size));
			finish_define(backend, id, destination);
			return;
		}

		/* Three-address 32-bit addition through lea avoids a move when neither
		   operand shares the destination register. */
		if (inst->op == IR_ADD && size == 4)
		{
			int left_reg = backend->folded[inst->arg0] ? -1 : backend->reg_of[inst->arg0];
			if (left_reg >= 0 && left_reg != destination && is_immediate(backend, inst->arg1))
			{
				line(backend, "lea %s, [%s%+lld]", reg_name(destination, 4), reg_name(left_reg, 8),
				     function->insts[inst->arg1].imm);
				finish_define(backend, id, destination);
				return;
			}
			if (right_reg >= 0 && right_reg != destination && is_immediate(backend, inst->arg0))
			{
				line(backend, "lea %s, [%s%+lld]", reg_name(destination, 4), reg_name(right_reg, 8),
				     function->insts[inst->arg0].imm);
				finish_define(backend, id, destination);
				return;
			}
			if (left_reg >= 0 && right_reg >= 0 && left_reg != destination && right_reg != destination)
			{
				line(backend, "lea %s, [%s+%s]", reg_name(destination, 4), reg_name(left_reg, 8),
				     reg_name(right_reg, 8));
				finish_define(backend, id, destination);
				return;
			}
		}

		/* A constant left operand goes straight into the destination, which no
		   other operand occupies on this path. */
		left = operand(backend, inst->arg0, backend->folded[inst->arg0] ? destination : SCRATCH_INT0);
		emit_operand_text(backend, right, sizeof(right), inst->arg1, SCRATCH_INT1, size);
		if (left != destination)
		{
			line(backend, "mov %s, %s", reg_name(destination, size), reg_name(left, size));
		}
		line(backend, "%s %s, %s", binary_mnemonic((IrOp)inst->op), reg_name(destination, size), right);
	}
	finish_define(backend, id, destination);
}

static void emit_multiply(Backend* backend, int id)
{
	IrFunc* function = backend->func;
	IrInst* inst = &function->insts[id];
	int size = value_size(function, id);
	int destination = define_target(backend, id, SCRATCH_INT0);
	if (size < 4) size = 4;
	if (backend->folded_load[id] != IR_NONE)
	{
		int load_id = backend->folded_load[id];
		int other = load_other_operand(backend, id);
		char address[128];
		if (backend->reg_of[id] >= 0 && !load_uses_reg(backend, load_id, destination))
		{
			int left = operand(backend, other, destination);
			if (left != destination) line(backend, "mov %s, %s", reg_name(destination, size), reg_name(left, size));
			emit_address(backend, load_id, address, sizeof(address));
			line(backend, "imul %s, %s %s", reg_name(destination, size), size_word(size), address);
		}
		else
		{
			int left;
			emit_address(backend, load_id, address, sizeof(address));
			line(backend, "mov %s, %s %s", reg_name(SCRATCH_INT1, size), size_word(size), address);
			left = operand(backend, other, SCRATCH_INT0);
			if (left != destination) line(backend, "mov %s, %s", reg_name(destination, size), reg_name(left, size));
			line(backend, "imul %s, %s", reg_name(destination, size), reg_name(SCRATCH_INT1, size));
		}
		finish_define(backend, id, destination);
		return;
	}
	if (is_immediate(backend, inst->arg1) || is_immediate(backend, inst->arg0))
	{
		/* imul's three-operand form takes the constant from either side. */
		int constant = is_immediate(backend, inst->arg1) ? inst->arg1 : inst->arg0;
		int left = operand(backend, constant == inst->arg1 ? inst->arg0 : inst->arg1, SCRATCH_INT0);
		line(backend, "imul %s, %s, %lld", reg_name(destination, size), reg_name(left, size),
		     function->insts[constant].imm);
	}
	else
	{
		int right_reg = backend->reg_of[inst->arg1];
		int left;
		if (right_reg >= 0 && right_reg == destination && inst->arg0 != inst->arg1)
		{
			left = operand(backend, inst->arg0, SCRATCH_INT0);
			line(backend, "imul %s, %s", reg_name(destination, size), reg_name(left, size));
			finish_define(backend, id, destination);
			return;
		}
		left = operand(backend, inst->arg0, backend->folded[inst->arg0] ? destination : SCRATCH_INT0);
		{
			int right = operand(backend, inst->arg1, SCRATCH_INT1);
			if (left != destination)
			{
				line(backend, "mov %s, %s", reg_name(destination, size), reg_name(left, size));
			}
			line(backend, "imul %s, %s", reg_name(destination, size), reg_name(right, size));
		}
	}
	finish_define(backend, id, destination);
}

static void emit_divide(Backend* backend, int id)
{
	IrFunc* function = backend->func;
	IrInst* inst = &function->insts[id];
	int size = value_size(function, id);
	int narrow = size < 4 ? size : 0;
	int is_signed = inst->op == IR_SDIV || inst->op == IR_SREM;
	int wants_remainder = inst->op == IR_SREM || inst->op == IR_UREM;
	int divisor;
	int dividend;
	int destination = define_target(backend, id, SCRATCH_INT0);
	if (size < 4) size = 4;

	/* Read the divisor before rax and rdx are overwritten. An 8- or 16-bit
	   operand's upper bits are not defined, so it is widened to 32 bits by its
	   signedness, which the 32-bit divide then gives the narrow result of. */
	divisor = operand(backend, inst->arg1, SCRATCH_INT1);
	if (narrow != 0)
	{
		if (backend->object != NULL) xe_extend(&backend->encoder, is_signed, narrow, 4, SCRATCH_INT1, divisor);
		else line(backend, "%s r11d, %s", is_signed ? "movsx" : "movzx", reg_name(divisor, narrow));
		divisor = SCRATCH_INT1;
	}
	else if (divisor == R_RAX || divisor == R_RDX)
	{
		emit_move(backend, loc_reg(SCRATCH_INT1), loc_reg(divisor), size, 0);
		divisor = SCRATCH_INT1;
	}
	dividend = operand(backend, inst->arg0, SCRATCH_INT0);
	if (narrow != 0)
	{
		if (backend->object != NULL) xe_extend(&backend->encoder, is_signed, narrow, 4, R_RAX, dividend);
		else line(backend, "%s eax, %s", is_signed ? "movsx" : "movzx", reg_name(dividend, narrow));
	}
	else
	{
		emit_move(backend, loc_reg(R_RAX), loc_reg(dividend), size, 0);
	}
	if (backend->object != NULL)
	{
		if (is_signed) xe_sign_extend_dividend(&backend->encoder, size);
		else xe_alu(&backend->encoder, XE_XOR, 4, R_RDX, R_RDX);
		xe_divide(&backend->encoder, is_signed, size, divisor);
	}
	else if (is_signed)
	{
		line(backend, "%s", size == 8 ? "cqo" : "cdq");
		line(backend, "idiv %s", reg_name(divisor, size));
	}
	else
	{
		line(backend, "xor %s, %s", reg_name(R_RDX, 4), reg_name(R_RDX, 4));
		line(backend, "div %s", reg_name(divisor, size));
	}
	emit_move(backend, loc_reg(destination), loc_reg(wants_remainder ? R_RDX : R_RAX), size, 0);
	finish_define(backend, id, destination);
}

static void emit_compare(Backend* backend, int id)
{
	IrFunc* function = backend->func;
	IrInst* inst = &function->insts[id];
	int operand_size = value_size(function, inst->arg0);
	int destination = define_target(backend, id, SCRATCH_INT0);
	char right[64];
	int left;
	if (operand_size < 1) operand_size = 4;
	left = operand(backend, inst->arg0, SCRATCH_INT0);
	emit_operand_text(backend, right, sizeof(right), inst->arg1, SCRATCH_INT1, operand_size);
	line(backend, "cmp %s, %s", reg_name(left, operand_size), right);
	line(backend, "set%s %s", condition_name(compare_condition((IrOp)inst->op)), reg_name(destination, 1));
	line(backend, "movzx %s, %s", reg_name(destination, 4), reg_name(destination, 1));
	finish_define(backend, id, destination);
}

/* Sets the flags for a branch and returns the condition under which it goes
   to its first target. A fused comparison is evaluated here, with a constant
   moved to the right, where x86 can encode it. */
static int emit_branch_test(Backend* backend, int id)
{
	IrFunc* function = backend->func;
	IrInst* inst = &function->insts[id];
	int compare = backend->fused_compare[id];
	int size;
	int left;
	if (compare != IR_NONE)
	{
		int left_value = function->insts[compare].arg0;
		int right_value = function->insts[compare].arg1;
		int condition = compare_condition((IrOp)function->insts[compare].op);
		if (backend->folded[left_value] && !backend->folded[right_value])
		{
			int swap = left_value;
			left_value = right_value;
			right_value = swap;
			condition = mirrored_condition(condition);
		}
		size = value_size(function, left_value);
		left = operand(backend, left_value, SCRATCH_INT0);
		if (backend->object != NULL)
		{
			if (is_immediate(backend, right_value))
			{
				xe_alu_immediate(&backend->encoder, XE_CMP, size, left, (int)function->insts[right_value].imm);
			}
			else
			{
				int right = operand(backend, right_value, SCRATCH_INT1);
				xe_alu(&backend->encoder, XE_CMP, size, left, right);
			}
		}
		else
		{
			char right[64];
			emit_operand_text(backend, right, sizeof(right), right_value, SCRATCH_INT1, size);
			line(backend, "cmp %s, %s", reg_name(left, size), right);
		}
		return condition;
	}
	size = value_size(function, inst->arg0);
	left = operand(backend, inst->arg0, SCRATCH_INT0);
	if (backend->object != NULL) xe_alu_immediate(&backend->encoder, XE_CMP, size, left, 0);
	else line(backend, "test %s, %s", reg_name(left, size), reg_name(left, size));
	return XE_NOT_EQUAL;
}

/* A loop's back edge into a header that does nothing but test its phis
   repeats that test itself, once its phi copies are made, and branches
   straight to the header's targets: the loop then takes one branch per
   iteration rather than two. The test reads only the header's phis, now in
   their locations, and values live into the header, which are live here. */
static int repeats_test(Backend* backend, int from, int target)
{
	IrFunc* function = backend->func;
	IrBlock* header = &function->blocks[target];
	int cursor;
	if (header->instructions.count == 0 || !ir_dominates(function, target, from)) return 0;
	if (function->insts[header->instructions.data[header->instructions.count - 1]].op != IR_BRANCH) return 0;
	for (cursor = 0; cursor + 1 < header->instructions.count; cursor += 1)
	{
		int id = header->instructions.data[cursor];
		if (function->insts[id].op != IR_PHI && !backend->omitted[id] && !backend->folded[id]) return 0;
	}
	return 1;
}

static void emit_block_jump(Backend* backend, int condition, int target)
{
	if (condition < 0) line(backend, "jmp __ddc_L%s_%d", backend->label_prefix, target);
	else line(backend, "j%s __ddc_L%s_%d", condition_name(condition), backend->label_prefix, target);
}

/* Marks the blocks a jump reaches from further down the layout: the heads of
   loops, including the bodies that repeated loop tests branch back to. Their
   code starts on a 16-byte boundary, so a small loop is fetched in as few
   blocks as it can be rather than straddling an extra one each iteration. */
static void mark_loop_heads(Backend* backend)
{
	IrFunc* function = backend->func;
	int blocks = function->block_count > 0 ? function->block_count : 1;
	int* position = (int*)xmalloc(sizeof(int) * (size_t)blocks);
	int index;
	backend->loop_head = (unsigned char*)xcalloc((size_t)blocks, 1);
	for (index = 0; index < function->block_count; index += 1) position[index] = -1;
	for (index = 0; index < backend->layout.count; index += 1) position[backend->layout.data[index]] = index;
	for (index = 0; index < backend->layout.count; index += 1)
	{
		int block = backend->layout.data[index];
		IrBlock* info = &function->blocks[block];
		IrInst* last;
		int targets[2];
		int target;
		if (info->instructions.count == 0) continue;
		last = &function->insts[info->instructions.data[info->instructions.count - 1]];
		targets[0] = IR_NONE;
		targets[1] = IR_NONE;
		if (last->op == IR_JUMP && repeats_test(backend, block, last->target0))
		{
			IrBlock* header = &function->blocks[last->target0];
			IrInst* branch = &function->insts[header->instructions.data[header->instructions.count - 1]];
			targets[0] = branch->target0;
			targets[1] = branch->target1;
		}
		else if (last->op == IR_JUMP)
		{
			targets[0] = last->target0;
		}
		else if (last->op == IR_BRANCH)
		{
			targets[0] = last->target0;
			targets[1] = last->target1;
		}
		for (target = 0; target < 2; target += 1)
		{
			int destination = resolve_trampoline(backend, targets[target]);
			if (destination != IR_NONE && position[destination] >= 0 && position[destination] <= index)
			{
				backend->loop_head[destination] = 1;
			}
		}
	}
	xfree(position);
}

/* Goes to `taken` when `condition` holds and to `not_taken` otherwise, falling
   through to whichever is laid out next. */
static void emit_branch_jumps(Backend* backend, int condition, int taken, int not_taken, int next)
{
	taken = resolve_trampoline(backend, taken);
	not_taken = resolve_trampoline(backend, not_taken);
	if (taken == not_taken)
	{
		if (taken != next) emit_block_jump(backend, -1, taken);
	}
	else if (taken == next)
	{
		emit_block_jump(backend, condition ^ 1, not_taken);
	}
	else
	{
		emit_block_jump(backend, condition, taken);
		if (not_taken != next) emit_block_jump(backend, -1, not_taken);
	}
}

static void emit_float_compare(Backend* backend, int id)
{
	IrFunc* function = backend->func;
	IrInst* inst = &function->insts[id];
	int size = value_size(function, inst->arg0);
	int destination = define_target(backend, id, SCRATCH_INT0);
	int left = operand(backend, inst->arg0, SCRATCH_XMM0);
	int right = operand(backend, inst->arg1, SCRATCH_XMM1);
	const char* compare = size == 4 ? "ucomiss" : "ucomisd";

	if (backend->object != NULL)
	{
		int condition;
		if (inst->op == IR_FEQ || inst->op == IR_FNE)
		{
			xe_sse_compare(&backend->encoder, size, left - R_XMM0, right - R_XMM0);
			xe_set_condition(&backend->encoder, inst->op == IR_FEQ ? XE_EQUAL : XE_NOT_EQUAL, destination);
			xe_set_condition(&backend->encoder, inst->op == IR_FEQ ? XE_NOT_PARITY : XE_PARITY, SCRATCH_INT1);
			xe_alu(&backend->encoder, inst->op == IR_FEQ ? XE_AND : XE_OR, 1, destination, SCRATCH_INT1);
		}
		else
		{
			xe_sse_compare(&backend->encoder, size, right - R_XMM0, left - R_XMM0);
			condition = inst->op == IR_FLT ? (XE_BELOW_EQUAL ^ 1) : (XE_BELOW ^ 1);
			xe_set_condition(&backend->encoder, condition, destination);
		}
		xe_extend(&backend->encoder, 0, 1, 4, destination, destination);
		finish_define(backend, id, destination);
		return;
	}

	switch (inst->op)
	{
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

static void object_relocation(Backend* backend, int section, unsigned int offset, int symbol, int type);

static void emit_call(Backend* backend, int id)
{
	IrFunc* function = backend->func;
	IrInst* inst = &function->insts[id];
	int argument_count = inst->extra_count;
	Copy copies[32];
	int copy_count = 0;
	int index;
	int callee_reg = -1;

	/* Stack arguments beyond the fourth go into the outgoing area. */
	for (index = argument_count - 1; index >= 4; index -= 1)
	{
		int value = function->extra.data[inst->extra_start + index];
		int size = value_size(function, value);
		int is_float = ir_type_is_float((IrType)function->insts[value].type);
		int scratch = is_float ? SCRATCH_XMM0 : SCRATCH_INT0;
		if (backend->object != NULL)
		{
			emit_move(backend, loc_stack(index * 8 - backend->frame_size), value_location(backend, value), size,
			          is_float);
			continue;
		}
		if (is_immediate(backend, value))
		{
			line(backend, "mov QWORD PTR [rsp+%d], %lld", index * 8, function->insts[value].imm);
			continue;
		}
		{
			int reg = operand(backend, value, scratch);
			if (is_float)
			{
				line(backend, "%s %s [rsp+%d], %s", size == 4 ? "movss" : "movsd", size_word(size), index * 8,
				     reg_name(reg, size));
			}
			else
			{
				line(backend, "mov QWORD PTR [rsp+%d], %s", index * 8, reg_name(reg, 8));
			}
		}
	}

	/* Read an indirect callee before the argument registers are written. */
	if (inst->symbol == NULL && inst->arg0 != IR_NONE)
	{
		int reg = operand(backend, inst->arg0, SCRATCH_INT0);
		if (reg != SCRATCH_INT0)
		{
			if (backend->object != NULL) xe_mov(&backend->encoder, 8, SCRATCH_INT0, reg);
			else line(backend, "mov %s, %s", reg_name(SCRATCH_INT0, 8), reg_name(reg, 8));
		}
		callee_reg = SCRATCH_INT0;
	}

	for (index = 0; index < argument_count && index < 4; index += 1)
	{
		int value = function->extra.data[inst->extra_start + index];
		int is_float = ir_type_is_float((IrType)function->insts[value].type);
		int size = value_size(function, value);
		copies[copy_count].destination = loc_reg(is_float ? xmm_arg_regs[index] : int_arg_regs[index]);
		copies[copy_count].source = value_location(backend, value);
		copies[copy_count].size = is_float || backend->object != NULL ? size : 8;
		copies[copy_count].is_float = (unsigned char)is_float;
		copies[copy_count].done = 0;
		copy_count += 1;
	}
	if (copy_count > 0) emit_parallel_copy(backend, copies, copy_count);

	/* Variadic callees also expect floating arguments in the integer register. */
	if ((inst->flags & IR_FLAG_VARIADIC_CALL) != 0)
	{
		for (index = 0; index < argument_count && index < 4; index += 1)
		{
			int value = function->extra.data[inst->extra_start + index];
			if (!ir_type_is_float((IrType)function->insts[value].type)) continue;
			if (backend->object != NULL)
			{
				xe_xmm_to_gpr(&backend->encoder, 8, int_arg_regs[index], xmm_arg_regs[index] - R_XMM0);
			}
			else
			{
				line(backend, "movq %s, %s", reg_name(int_arg_regs[index], 8), reg_name(xmm_arg_regs[index], 8));
			}
		}
	}

	if (backend->wide) emit_vzeroupper(backend);
	if (backend->object != NULL)
	{
		if (inst->symbol != NULL)
		{
			xe_call_relative(&backend->encoder, 0);
			object_relocation(backend, COFF_TEXT, (unsigned int)backend->encoder.bytes->count - 4,
			                  coff_symbol(backend->object, inst->symbol), COFF_REL32);
		}
		else
		{
			xe_call_register(&backend->encoder, callee_reg);
		}
	}
	else if (inst->symbol != NULL)
	{
		line(backend, "call %s", masm_symbol(inst->symbol));
	}
	else
	{
		line(backend, "call %s", reg_name(callee_reg >= 0 ? callee_reg : SCRATCH_INT0, 8));
	}

	if (inst->type != IRT_VOID)
	{
		int is_float = ir_type_uses_xmm((IrType)inst->type);
		int size = value_size(function, id);
		int destination = define_target(backend, id, is_float ? SCRATCH_XMM0 : SCRATCH_INT0);
		int source = is_float ? R_XMM0 : R_RAX;
		if (destination != source)
		{
			if (backend->object != NULL)
			{
				emit_move(backend, loc_reg(destination), loc_reg(source), size, is_float);
			}
			else if (is_float)
			{
				emit_vector_copy(backend, size, destination, source);
			}
			else
			{
				line(backend, "mov %s, %s", reg_name(destination, size < 4 ? 4 : size),
				     reg_name(source, size < 4 ? 4 : size));
			}
		}
		finish_define(backend, id, destination);
	}
}

static void emit_vec_pint(Backend* backend, int operation, int dst, int src);

/* The address of a block: a register, or a stack slot's own offset. */
static X64Memory block_address(Backend* backend, int value, int scratch)
{
	IrInst* inst = &backend->func->insts[value];
	if (inst->op == IR_FRAME_ADDR) return encoded_memory(R_RBP, -1, 1, backend->slot_offset[(int)inst->imm]);
	return encoded_memory(operand(backend, value, scratch), -1, 1, 0);
}

static void move_piece(Backend* backend, int loading, int size, int reg, X64Memory memory, int offset)
{
	memory.displacement += offset;
	if (backend->object != NULL)
	{
		if (loading) encoded_load(backend, size, reg, memory);
		else encoded_store(backend, size, memory, reg);
	}
	else
	{
		const char* mnemonic = is_xmm(reg) ? sse_mem_mnemonic(size) : "mov";
		const char* base = reg_name(memory.base, 8);
		if (loading)
			line(backend, "%s %s, %s [%s%+d]", mnemonic, reg_name(reg, size), size_word(size), base,
			     memory.displacement);
		else
			line(backend, "%s %s [%s%+d], %s", mnemonic, size_word(size), base, memory.displacement,
			     reg_name(reg, size));
	}
}

/* Moves the largest pieces that fit, the last one ending where the block does
   even if that overlaps the one before. */
static void emit_block_in_pieces(Backend* backend, IrInst* inst)
{
	int copying = inst->op == IR_MEMCPY;
	int size = (int)inst->imm;
	int reg = size < 4 ? SCRATCH_INT1 : SCRATCH_XMM0;
	int offset = 0;
	X64Memory to = block_address(backend, inst->arg0, SCRATCH_INT0);
	X64Memory from = to;
	if (copying) from = block_address(backend, inst->arg1, SCRATCH_INT1);
	else if (size < 4) emit_constant(backend, reg, 4, 0);
	else emit_vec_pint(backend, XE_PXOR, reg, reg);
	while (offset < size)
	{
		int left = size - offset;
		int piece = 16;
		while (piece > size || (piece > 4 && piece / 2 >= left)) piece /= 2;
		if (piece > left) offset = size - piece;
		if (copying) move_piece(backend, 1, piece, reg, from, offset);
		move_piece(backend, 0, piece, reg, to, offset);
		offset += piece;
	}
}

static void emit_memory_operation(Backend* backend, int id)
{
	IrFunc* function = backend->func;
	IrInst* inst = &function->insts[id];
	int copying = inst->op == IR_MEMCPY;
	Copy copies[2];
	if (inst->imm < 0)
	{
		diag_error(backend->diagnostics, "ddc.internal.negative-memory-size", inst->source_offset,
		           "negative memory operation size");
		return;
	}
	if (block_in_pieces(function, inst))
	{
		emit_block_in_pieces(backend, inst);
		return;
	}
	copies[0].destination = loc_reg(R_RDI);
	copies[0].source = value_location(backend, inst->arg0);
	copies[0].size = 8;
	copies[0].is_float = 0;
	copies[0].done = 0;
	copies[1].destination = loc_reg(copying ? R_RSI : R_RAX);
	copies[1].source = value_location(backend, inst->arg1);
	copies[1].size = copying ? 8 : 1;
	copies[1].is_float = 0;
	copies[1].done = 0;
	emit_parallel_copy(backend, copies, 2);
	if (backend->object != NULL)
	{
		xe_immediate(&backend->encoder, 8, R_RCX, (unsigned long long)inst->imm);
		if (copying) xe_copy_bytes(&backend->encoder);
		else xe_fill_bytes(&backend->encoder);
	}
	else
	{
		line(backend, "mov rcx, %lld", inst->imm);
		line(backend, copying ? "rep movsb" : "rep stosb");
	}
}

static void emit_float_bits(Backend* backend, int destination, long long bits, int size)
{
	if (backend->object != NULL)
	{
		xe_immediate(&backend->encoder, size, SCRATCH_INT0, (unsigned long long)bits);
		xe_gpr_to_xmm(&backend->encoder, size, destination - R_XMM0, SCRATCH_INT0);
	}
	else
	{
		int label = float_constant_label(backend, bits, size);
		line(backend, "%s %s, %s __ddc_fc%d", size == 4 ? "movss" : "movsd", reg_name(destination, size),
		     size_word(size), label);
	}
}

static void emit_sse_binary(Backend* backend, int operation, int size, int destination, int source)
{
	if (backend->object != NULL)
	{
		xe_sse_binary(&backend->encoder, operation, size, destination - R_XMM0, source - R_XMM0);
	}
	else
	{
		const char* mnemonic = operation == XE_FADD   ? "add"
		                       : operation == XE_FSUB ? "sub"
		                       : operation == XE_FMUL ? "mul"
		                       : operation == XE_FDIV ? "div"
		                                              : "xor";
		const char* suffix = operation == XE_FXOR ? (size == 4 ? "ps" : "pd") : (size == 4 ? "ss" : "sd");
		line(backend, "%s%s %s, %s", mnemonic, suffix, reg_name(destination, size), reg_name(source, size));
	}
}

static void emit_int_float(Backend* backend, int to_float, int float_size, int int_size, int destination, int source)
{
	if (backend->object != NULL)
	{
		if (to_float) xe_int_to_float(&backend->encoder, float_size, int_size, destination - R_XMM0, source);
		else xe_float_to_int(&backend->encoder, int_size, float_size, destination, source - R_XMM0);
	}
	else
	{
		const char* mnemonic = to_float ? (float_size == 4 ? "cvtsi2ss" : "cvtsi2sd")
		                                : (float_size == 4 ? "cvttss2si" : "cvttsd2si");
		line(backend, "%s %s, %s", mnemonic, reg_name(destination, to_float ? float_size : int_size),
		     reg_name(source, to_float ? int_size : float_size));
	}
}

static size_t emit_local_jump(Backend* backend, int condition, int label)
{
	const char* mnemonic;
	switch (condition)
	{
	case -1: mnemonic = "jmp"; break;
	case XE_EQUAL: mnemonic = "je"; break;
	case XE_BELOW: mnemonic = "jb"; break;
	case XE_LESS ^ 1: mnemonic = "jge"; break;
	default:
		diag_error(backend->diagnostics, "ddc.internal.unsupported-branch-condition", -1,
		           "unsupported local branch condition");
		return 0;
	}
	if (backend->object != NULL)
	{
		if (condition < 0) xe_jump(&backend->encoder, 0);
		else xe_jump_condition(&backend->encoder, condition, 0);
		return backend->encoder.bytes->count - 4;
	}
	line(backend, "%s __ddc_local%d", mnemonic, label);
	return 0;
}

static void emit_local_label(Backend* backend, int label, size_t fixup)
{
	if (backend->object != NULL) xe_patch_rel32(&backend->encoder, fixup, backend->encoder.bytes->count);
	else sb_addf(backend->out, "__ddc_local%d:\n", label);
}

static void emit_unsigned_to_float(Backend* backend, int size, int destination, int source)
{
	int low_label = backend->label_counter++;
	int end_label = backend->label_counter++;
	size_t low;
	size_t end;
	if (backend->object != NULL) xe_alu_immediate(&backend->encoder, XE_CMP, 8, source, 0);
	else line(backend, "cmp %s, 0", reg_name(source, 8));
	low = emit_local_jump(backend, XE_LESS ^ 1, low_label);
	/* Round the halved value with a sticky low bit, then double it exactly. */
	emit_move(backend, loc_reg(SCRATCH_INT0), loc_reg(source), 8, 0);
	emit_move(backend, loc_reg(SCRATCH_INT1), loc_reg(source), 8, 0);
	if (backend->object != NULL)
	{
		xe_shift(&backend->encoder, XE_SHR, 8, SCRATCH_INT0, 1);
		xe_alu_immediate(&backend->encoder, XE_AND, 8, SCRATCH_INT1, 1);
		xe_alu(&backend->encoder, XE_OR, 8, SCRATCH_INT0, SCRATCH_INT1);
	}
	else
	{
		line(backend, "shr r10, 1");
		line(backend, "and r11, 1");
		line(backend, "or r10, r11");
	}
	emit_int_float(backend, 1, size, 8, destination, SCRATCH_INT0);
	emit_sse_binary(backend, XE_FADD, size, destination, destination);
	end = emit_local_jump(backend, -1, end_label);
	emit_local_label(backend, low_label, low);
	emit_int_float(backend, 1, size, 8, destination, source);
	emit_local_label(backend, end_label, end);
}

static void emit_float_to_unsigned(Backend* backend, int size, int destination, int source)
{
	int low_label = backend->label_counter++;
	int end_label = backend->label_counter++;
	size_t low;
	size_t end;
	emit_float_bits(backend, SCRATCH_XMM1, size == 4 ? 0x5f000000LL : 0x43e0000000000000LL, size);
	if (backend->object != NULL)
	{
		xe_sse_compare(&backend->encoder, size, source - R_XMM0, SCRATCH_XMM1 - R_XMM0);
	}
	else
	{
		line(backend, "%s %s, xmm5", size == 4 ? "ucomiss" : "ucomisd", reg_name(source, size));
	}
	low = emit_local_jump(backend, XE_BELOW, low_label);
	emit_move(backend, loc_reg(SCRATCH_XMM0), loc_reg(source), size, 1);
	emit_sse_binary(backend, XE_FSUB, size, SCRATCH_XMM0, SCRATCH_XMM1);
	emit_int_float(backend, 0, size, 8, destination, SCRATCH_XMM0);
	if (backend->object != NULL)
	{
		xe_immediate(&backend->encoder, 8, SCRATCH_INT1, 0x8000000000000000ULL);
		xe_alu(&backend->encoder, XE_XOR, 8, destination, SCRATCH_INT1);
	}
	else
	{
		line(backend, "mov r11, 08000000000000000H");
		line(backend, "xor %s, r11", reg_name(destination, 8));
	}
	end = emit_local_jump(backend, -1, end_label);
	emit_local_label(backend, low_label, low);
	emit_int_float(backend, 0, size, 8, destination, source);
	emit_local_label(backend, end_label, end);
}

static void emit_convert(Backend* backend, int id)
{
	IrFunc* function = backend->func;
	IrInst* inst = &function->insts[id];
	int source_size = value_size(function, inst->arg0);
	int result_size = value_size(function, id);
	int destination;

	switch (inst->op)
	{
	case IR_SEXT:
	{
		destination = define_target(backend, id, SCRATCH_INT0);
		if (backend->folded_load[id] != IR_NONE)
		{
			char address[128];
			emit_address(backend, backend->folded_load[id], address, sizeof(address));
			if (source_size == 4 && result_size == 8)
			{
				line(backend, "movsxd %s, DWORD PTR %s", reg_name(destination, 8), address);
			}
			else
			{
				line(backend, "movsx %s, %s %s", reg_name(destination, result_size < 4 ? 4 : result_size),
				     size_word(source_size), address);
			}
			break;
		}
		{
			int source = operand(backend, inst->arg0, SCRATCH_INT0);
			if (source_size == 4 && result_size == 8)
			{
				line(backend, "movsxd %s, %s", reg_name(destination, 8), reg_name(source, 4));
			}
			else
			{
				line(backend, "movsx %s, %s", reg_name(destination, result_size < 4 ? 4 : result_size),
				     reg_name(source, source_size));
			}
		}
		break;
	}
	case IR_ZEXT:
	{
		destination = define_target(backend, id, SCRATCH_INT0);
		if (backend->folded_load[id] != IR_NONE)
		{
			char address[128];
			emit_address(backend, backend->folded_load[id], address, sizeof(address));
			if (source_size >= 4)
			{
				line(backend, "mov %s, DWORD PTR %s", reg_name(destination, 4), address);
			}
			else
			{
				line(backend, "movzx %s, %s %s", reg_name(destination, result_size < 4 ? 4 : result_size),
				     size_word(source_size), address);
			}
			break;
		}
		{
			int source = operand(backend, inst->arg0, SCRATCH_INT0);
			if (source_size >= 4)
			{
				line(backend, "mov %s, %s", reg_name(destination, 4), reg_name(source, 4));
			}
			else
			{
				line(backend, "movzx %s, %s", reg_name(destination, result_size < 4 ? 4 : result_size),
				     reg_name(source, source_size));
			}
		}
		break;
	}
	case IR_TRUNC:
	{
		int source = operand(backend, inst->arg0, SCRATCH_INT0);
		destination = define_target(backend, id, SCRATCH_INT0);
		line(backend, "mov %s, %s", reg_name(destination, result_size < 4 ? result_size : 4),
		     reg_name(source, result_size < 4 ? result_size : 4));
		break;
	}
	case IR_FPEXT:
	{
		int source = operand(backend, inst->arg0, SCRATCH_XMM0);
		destination = define_target(backend, id, SCRATCH_XMM0);
		if (backend->object != NULL) xe_sse_convert(&backend->encoder, 8, 4, destination - R_XMM0, source - R_XMM0);
		else line(backend, "cvtss2sd %s, %s", reg_name(destination, 8), reg_name(source, 4));
		break;
	}
	case IR_FPTRUNC:
	{
		int source = operand(backend, inst->arg0, SCRATCH_XMM0);
		destination = define_target(backend, id, SCRATCH_XMM0);
		if (backend->object != NULL) xe_sse_convert(&backend->encoder, 4, 8, destination - R_XMM0, source - R_XMM0);
		else line(backend, "cvtsd2ss %s, %s", reg_name(destination, 4), reg_name(source, 8));
		break;
	}
	case IR_FPTOSI:
	case IR_FPTOUI:
	{
		int source = operand(backend, inst->arg0, SCRATCH_XMM0);
		destination = define_target(backend, id, SCRATCH_INT0);
		if (inst->op == IR_FPTOUI && result_size == 8)
		{
			emit_float_to_unsigned(backend, source_size, destination, source);
		}
		else
		{
			int width = inst->op == IR_FPTOUI && result_size == 4 ? 8 : result_size < 4 ? 4 : result_size;
			emit_int_float(backend, 0, source_size, width, destination, source);
		}
		break;
	}
	case IR_SITOFP:
	case IR_UITOFP:
	{
		int source = operand(backend, inst->arg0, SCRATCH_INT0);
		destination = define_target(backend, id, SCRATCH_XMM0);
		int width = source_size < 4 ? 4 : source_size;
		if (inst->op == IR_UITOFP && source_size == 8)
		{
			emit_unsigned_to_float(backend, result_size, destination, source);
			break;
		}
		if (source_size < 4)
		{
			if (backend->object != NULL)
			{
				xe_extend(&backend->encoder, inst->op == IR_SITOFP, source_size, 4, SCRATCH_INT0, source);
			}
			else
			{
				line(backend, "%s r10d, %s", inst->op == IR_SITOFP ? "movsx" : "movzx", reg_name(source, source_size));
			}
			source = SCRATCH_INT0;
		}
		if (inst->op == IR_UITOFP)
		{
			/* A 32-bit write zero-extends even when the source is already r10. */
			if (backend->object != NULL) xe_mov(&backend->encoder, 4, SCRATCH_INT0, source);
			else line(backend, "mov r10d, %s", reg_name(source, 4));
			source = SCRATCH_INT0;
			width = 8;
		}
		emit_int_float(backend, 1, result_size, width, destination, source);
		break;
	}
	default:
	{
		int source_float = ir_type_is_float((IrType)function->insts[inst->arg0].type);
		int result_float = ir_type_is_float((IrType)inst->type);
		int source = operand(backend, inst->arg0, source_float ? SCRATCH_XMM0 : SCRATCH_INT0);
		destination = define_target(backend, id, result_float ? SCRATCH_XMM0 : SCRATCH_INT0);
		if (source_float == result_float)
		{
			emit_move(backend, loc_reg(destination), loc_reg(source), result_size, result_float);
		}
		else if (backend->object != NULL)
		{
			if (result_float) xe_gpr_to_xmm(&backend->encoder, result_size, destination - R_XMM0, source);
			else xe_xmm_to_gpr(&backend->encoder, result_size, destination, source - R_XMM0);
		}
		else
		{
			line(backend, "%s %s, %s", result_size == 4 ? "movd" : "movq", reg_name(destination, result_size),
			     reg_name(source, result_size));
		}
		break;
	}
	}
	finish_define(backend, id, destination);
}

static int select_types_valid(IrFunc* function, IrInst* inst)
{
	if (inst->arg0 < 0 || inst->arg0 >= function->inst_count || inst->arg1 < 0 || inst->arg1 >= function->inst_count ||
	    inst->arg2 < 0 || inst->arg2 >= function->inst_count)
		return 0;
	return inst->type >= IRT_I8 && inst->type < IRT_TYPE_COUNT && function->insts[inst->arg0].type >= IRT_I8 &&
	       function->insts[inst->arg0].type <= IRT_I64 && function->insts[inst->arg1].type == inst->type &&
	       function->insts[inst->arg2].type == inst->type;
}

static void emit_select(Backend* backend, int id)
{
	IrFunc* function = backend->func;
	IrInst* inst = &function->insts[id];
	int size = value_size(function, id);
	int is_float = ir_type_is_float((IrType)inst->type);
	int scratch = is_float ? SCRATCH_XMM0 : SCRATCH_INT0;
	int destination;
	if (!select_types_valid(function, inst))
	{
		diag_error(backend->diagnostics, "ddc.internal.invalid-select", inst->source_offset,
		           "invalid select operand types");
		return;
	}
	destination = define_target(backend, id, scratch);
	if (!is_float)
	{
		/* Branchless cmovcc for integer selects. Only mov/lea run after
		   emit_branch_test so the comparison flags stay intact until cmov. */
		int wsize = size < 4 ? 4 : size;
		int cond_code = emit_branch_test(backend, id);
		int true_val = inst->arg1;
		int false_val = inst->arg2;
		int treg;
		int freg;
		if (!backend->folded[true_val] && backend->reg_of[true_val] == destination &&
		    (backend->folded[false_val] || backend->reg_of[false_val] != destination))
		{
			int swap = true_val;
			true_val = false_val;
			false_val = swap;
			cond_code ^= 1;
		}
		treg = operand(backend, true_val, SCRATCH_INT1);
		freg = operand(backend, false_val, SCRATCH_INT0);
		if (freg != destination)
		{
			if (backend->object != NULL) xe_mov(&backend->encoder, wsize, destination, freg);
			else line(backend, "mov %s, %s", reg_name(destination, wsize), reg_name(freg, wsize));
		}
		if (treg != destination)
		{
			if (backend->object != NULL) xe_cmov(&backend->encoder, cond_code, wsize, destination, treg);
			else
				line(backend, "cmov%s %s, %s", condition_name(cond_code), reg_name(destination, wsize),
				     reg_name(treg, wsize));
		}
		finish_define(backend, id, destination);
		return;
	}
	{
		int condition;
		int condition_size;
		int source;
		int false_label = backend->label_counter++;
		int end_label = backend->label_counter++;
		size_t not_taken;
		size_t end;
		condition_size = value_size(function, inst->arg0);
		condition = operand(backend, inst->arg0, SCRATCH_INT0);
		if (backend->object != NULL)
		{
			xe_alu_immediate(&backend->encoder, XE_CMP, condition_size, condition, 0);
		}
		else
		{
			line(backend, "test %s, %s", reg_name(condition, condition_size), reg_name(condition, condition_size));
		}
		not_taken = emit_local_jump(backend, XE_EQUAL, false_label);
		/* Load only the chosen value so spilled operands cannot overwrite each
		   other in scratch registers. Moves also preserve floating-point bits. */
		source = operand(backend, inst->arg1, scratch);
		emit_move(backend, loc_reg(destination), loc_reg(source), size, is_float);
		end = emit_local_jump(backend, -1, end_label);
		emit_local_label(backend, false_label, not_taken);
		source = operand(backend, inst->arg2, scratch);
		emit_move(backend, loc_reg(destination), loc_reg(source), size, is_float);
		emit_local_label(backend, end_label, end);
		finish_define(backend, id, destination);
	}
}

static const char* packed_int_name(int operation)
{
	switch (operation)
	{
	case XE_PADDD: return "paddd";
	case XE_PSUBD: return "psubd";
	case XE_PADDQ: return "paddq";
	case XE_PSUBQ: return "psubq";
	case XE_PAND: return "pand";
	case XE_PANDN: return "pandn";
	case XE_POR: return "por";
	case XE_PXOR: return "pxor";
	case XE_PMULUDQ: return "pmuludq";
	case XE_PCMPGTD: return "pcmpgtd";
	case XE_PUNPCKLDQ: return "punpckldq";
	case XE_PUNPCKLQDQ: return "punpcklqdq";
	default: return "?";
	}
}

static const char* packed_shift_name(int shift)
{
	switch (shift)
	{
	case XE_PSLLD: return "pslld";
	case XE_PSRLD: return "psrld";
	case XE_PSRAD: return "psrad";
	case XE_PSLLQ: return "psllq";
	case XE_PSRLQ: return "psrlq";
	case XE_PSRLDQ: return "psrldq";
	default: return "?";
	}
}

static void emit_vec_mov(Backend* backend, int dst, int src)
{
	if (dst == src) return;
	if (backend->object != NULL) xe_sse_movdqa(&backend->encoder, dst - R_XMM0, src - R_XMM0);
	else line(backend, "movdqa %s, %s", reg_name(dst, 16), reg_name(src, 16));
}

static void emit_vec_pint(Backend* backend, int operation, int dst, int src)
{
	if (backend->object != NULL) xe_sse_packed_int(&backend->encoder, operation, dst - R_XMM0, src - R_XMM0);
	else line(backend, "%s %s, %s", packed_int_name(operation), reg_name(dst, 16), reg_name(src, 16));
}

static void emit_vec_pshufd(Backend* backend, int dst, int src, int mask)
{
	if (backend->object != NULL) xe_sse_pshufd(&backend->encoder, dst - R_XMM0, src - R_XMM0, mask);
	else line(backend, "pshufd %s, %s, %d", reg_name(dst, 16), reg_name(src, 16), mask);
}

static void emit_vec_pshift(Backend* backend, int shift, int reg, int count)
{
	if (backend->object != NULL) xe_sse_pshift_imm(&backend->encoder, shift, reg - R_XMM0, count);
	else line(backend, "%s %s, %d", packed_shift_name(shift), reg_name(reg, 16), count);
}

static void emit_vec_pfp(Backend* backend, int operation, int is_double, int dst, int src)
{
	if (backend->object != NULL)
	{
		xe_sse_packed_fp(&backend->encoder, operation, is_double, dst - R_XMM0, src - R_XMM0);
	}
	else
	{
		const char* op = operation == XE_FADD   ? "add"
		                 : operation == XE_FSUB ? "sub"
		                 : operation == XE_FMUL ? "mul"
		                                        : "div";
		line(backend, "%s%s %s, %s", op, is_double ? "pd" : "ps", reg_name(dst, 16), reg_name(src, 16));
	}
}

static void emit_vec_shufps(Backend* backend, int dst, int src, int mask)
{
	if (backend->object != NULL) xe_sse_shufps(&backend->encoder, dst - R_XMM0, src - R_XMM0, mask);
	else line(backend, "shufps %s, %s, %d", reg_name(dst, 16), reg_name(src, 16), mask);
}

static void emit_vec_gpr_to_xmm(Backend* backend, int size, int dst_xmm, int src_gpr)
{
	if (backend->object != NULL) xe_gpr_to_xmm(&backend->encoder, size, dst_xmm - R_XMM0, src_gpr);
	else line(backend, "%s %s, %s", size == 4 ? "movd" : "movq", reg_name(dst_xmm, size), reg_name(src_gpr, size));
}

static void emit_vec_xmm_to_gpr(Backend* backend, int size, int dst_gpr, int src_xmm)
{
	if (backend->object != NULL) xe_xmm_to_gpr(&backend->encoder, size, dst_gpr, src_xmm - R_XMM0);
	else line(backend, "%s %s, %s", size == 4 ? "movd" : "movq", reg_name(dst_gpr, size), reg_name(src_xmm, size));
}

static void emit_vec_spill_load(Backend* backend, int dst_xmm, int offset)
{
	if (backend->object != NULL)
	{
		xe_sse_movdqu_load(&backend->encoder, dst_xmm - R_XMM0, encoded_memory(R_RBP, -1, 1, offset));
	}
	else
	{
		line(backend, "movdqu %s, XMMWORD PTR [rbp%+d]", reg_name(dst_xmm, 16), offset);
	}
}

/* ------------------------------------------------------------- intrinsics */

static int vector_number(int reg)
{
	return is_xmm(reg) ? reg - R_XMM0 : reg;
}

static X64VectorOp vector_op(const Intrinsic* intrinsic)
{
	X64VectorOp op;
	op.prefix = intrinsic->prefix;
	op.map = intrinsic->map;
	op.wide = intrinsic->wide;
	op.opcode = intrinsic->opcode;
	return op;
}

/* One instruction on `size`-byte vectors: `reg` and `rm` as the encoding names
   them, `first` the source only the VEX and EVEX forms have (-1 for none), and
   an immediate byte (-1 for none). A 16-byte operation in a function without
   wider vectors takes the legacy form, where `reg` is already the first source. */
static void emit_packed(Backend* backend, const Intrinsic* intrinsic, int size, int reg, int first, int rm,
                        int immediate)
{
	int reversed = intrinsic->form == INTRINSIC_EXTRACT;
	int reg_size = is_xmm(reg) ? size : 4;
	int rm_size = reversed ? size / 2 : intrinsic->form == INTRINSIC_SPLAT && size > 16 ? 16 : size;
	int prefixed = size > 16 || backend->wide;
	if (backend->object != NULL)
	{
		X64Encoder* encoder = &backend->encoder;
		if (prefixed)
			xe_vector(encoder, vector_op(intrinsic), size, vector_number(reg), first < 0 ? -1 : vector_number(first),
			          vector_number(rm));
		else xe_sse_vector(encoder, vector_op(intrinsic), vector_number(reg), vector_number(rm));
		if (immediate >= 0) xe_byte_immediate(encoder, immediate);
		return;
	}
	sb_addf(backend->out, "    %s%s %s", prefixed ? "v" : "", intrinsic->mnemonic,
	        reversed ? reg_name(rm, rm_size) : reg_name(reg, reg_size));
	if (first >= 0 && prefixed) sb_addf(backend->out, ", %s", reg_name(first, size));
	sb_addf(backend->out, ", %s", reversed ? reg_name(reg, reg_size) : reg_name(rm, rm_size));
	if (immediate >= 0) sb_addf(backend->out, ", %d", immediate);
	sb_addf(backend->out, "\n");
}

/* Chooses the first of three byte vectors or the second by the third's signs. */
static void emit_blend(Backend* backend, int id)
{
	IrInst* inst = &backend->func->insts[id];
	const Intrinsic* intrinsic = called_intrinsic(inst);
	int size = value_size(backend->func, id);
	int destination = define_target(backend, id, SCRATCH_XMM0);
	int first = operand(backend, inst->arg0, SCRATCH_XMM0);
	int mask = operand(backend, inst->arg2, SCRATCH_XMM1);
	Loc second = value_location(backend, inst->arg1);
	if (backend->object != NULL)
	{
		X64Encoder* encoder = &backend->encoder;
		if (second.kind == 1)
			xe_vector_memory(encoder, vector_op(intrinsic), size, vector_number(destination), vector_number(first),
			                 encoded_memory(R_RBP, -1, 1, second.offset));
		else
			xe_vector(encoder, vector_op(intrinsic), size, vector_number(destination), vector_number(first),
			          vector_number(second.reg));
		xe_byte_immediate(encoder, vector_number(mask) << 4);
	}
	else if (second.kind == 1)
	{
		line(backend, "v%s %s, %s, %s [rbp%+d], %s", intrinsic->mnemonic, reg_name(destination, size),
		     reg_name(first, size), size_word(size), second.offset, reg_name(mask, size));
	}
	else
	{
		line(backend, "v%s %s, %s, %s, %s", intrinsic->mnemonic, reg_name(destination, size), reg_name(first, size),
		     reg_name(second.reg, size), reg_name(mask, size));
	}
	finish_define(backend, id, destination);
}

static void emit_crc32(Backend* backend, int id)
{
	IrInst* inst = &backend->func->insts[id];
	int size = value_size(backend->func, id);
	int data_size = value_size(backend->func, inst->arg1);
	int destination = define_target(backend, id, SCRATCH_INT0);
	int data = operand(backend, inst->arg1, SCRATCH_INT1);
	if (data == destination)
	{
		emit_move(backend, loc_reg(SCRATCH_INT1), loc_reg(data), 8, 0);
		data = SCRATCH_INT1;
	}
	emit_move(backend, loc_reg(destination), loc_reg(operand(backend, inst->arg0, destination)), size, 0);
	if (backend->object != NULL) xe_crc32(&backend->encoder, data_size, destination, data);
	else line(backend, "crc32 %s, %s", reg_name(destination, size), reg_name(data, data_size));
	finish_define(backend, id, destination);
}

static void emit_vector_intrinsic(Backend* backend, int id)
{
	IrFunc* function = backend->func;
	IrInst* inst = &function->insts[id];
	const Intrinsic* intrinsic = called_intrinsic(inst);
	int size = value_size(function, id);
	int destination;
	int left;
	int right;

	switch (intrinsic->form)
	{
	case INTRINSIC_BINARY:
	case INTRINSIC_PERMUTE:
		destination = define_target(backend, id, SCRATCH_XMM0);
		left = operand(backend, intrinsic->form == INTRINSIC_BINARY ? inst->arg0 : inst->arg1, SCRATCH_XMM0);
		right = operand(backend, intrinsic->form == INTRINSIC_BINARY ? inst->arg1 : inst->arg0, SCRATCH_XMM1);
		if (size == 16 && !backend->wide)
		{
			if (right == destination && left != destination)
			{
				emit_vec_mov(backend, SCRATCH_XMM1, right);
				right = SCRATCH_XMM1;
			}
			emit_vec_mov(backend, destination, left);
		}
		emit_packed(backend, intrinsic, size, destination, left, right, -1);
		break;
	case INTRINSIC_SHUFFLE:
		destination = define_target(backend, id, SCRATCH_XMM0);
		left = operand(backend, inst->arg0, SCRATCH_XMM0);
		emit_packed(backend, intrinsic, size, destination, -1, left, intrinsic_immediate(inst));
		break;
	case INTRINSIC_EXTRACT:
		destination = define_target(backend, id, SCRATCH_XMM0);
		left = operand(backend, inst->arg0, SCRATCH_XMM0);
		emit_packed(backend, intrinsic, size * 2, left, -1, destination, intrinsic_immediate(inst));
		break;
	case INTRINSIC_BLEND: emit_blend(backend, id); return;
	case INTRINSIC_CAST:
		destination = define_target(backend, id, SCRATCH_XMM0);
		emit_vector_copy(backend, size, destination, operand(backend, inst->arg0, SCRATCH_XMM0));
		break;
	case INTRINSIC_SPLAT:
		destination = define_target(backend, id, SCRATCH_XMM0);
		emit_vec_gpr_to_xmm(backend, value_size(function, inst->arg0), destination,
		                    operand(backend, inst->arg0, SCRATCH_INT0));
		if (size > 16) emit_packed(backend, intrinsic, size, destination, -1, destination, -1);
		else if (value_size(function, inst->arg0) == 4) emit_vec_pshufd(backend, destination, destination, 0);
		else emit_vec_pint(backend, XE_PUNPCKLQDQ, destination, destination);
		break;
	case INTRINSIC_FROM_INTEGER:
		destination = define_target(backend, id, SCRATCH_XMM0);
		emit_vec_gpr_to_xmm(backend, value_size(function, inst->arg0), destination,
		                    operand(backend, inst->arg0, SCRATCH_INT0));
		break;
	case INTRINSIC_TO_INTEGER:
		destination = define_target(backend, id, SCRATCH_INT0);
		emit_vec_xmm_to_gpr(backend, size, destination, operand(backend, inst->arg0, SCRATCH_XMM0));
		break;
	case INTRINSIC_MOVE_MASK:
		destination = define_target(backend, id, SCRATCH_INT0);
		left = operand(backend, inst->arg0, SCRATCH_XMM0);
		emit_packed(backend, intrinsic, value_size(function, inst->arg0), destination, -1, left, -1);
		break;
	case INTRINSIC_CRC32: emit_crc32(backend, id); return;
	default:
		diag_error(backend->diagnostics, "ddc.internal.cannot-emit", inst->source_offset,
		           "internal error: no vector instruction for '%s'", intrinsic->name);
		return;
	}
	finish_define(backend, id, destination);
}

static Copy copy_to_register(Backend* backend, int reg, int value, int size)
{
	Copy copy;
	copy.destination = loc_reg(reg);
	copy.source = value == IR_NONE ? loc_imm(0) : value_location(backend, value);
	copy.size = size;
	copy.is_float = 0;
	copy.done = 0;
	return copy;
}

/* The four results go through the pointer. RBX is the caller's, so R11 keeps it. */
static void emit_cpuid(Backend* backend, IrInst* inst)
{
	static const int results[4] = {R_RAX, R_RBX, R_RCX, R_RDX};
	Copy copies[3];
	int index;
	copies[0] = copy_to_register(backend, SCRATCH_INT0, inst->arg0, 8);
	copies[1] = copy_to_register(backend, R_RAX, inst->arg1, 4);
	copies[2] = copy_to_register(backend, R_RCX, inst->arg2, 4);
	emit_parallel_copy(backend, copies, 3);
	emit_move(backend, loc_reg(SCRATCH_INT1), loc_reg(R_RBX), 8, 0);
	if (backend->object != NULL) xe_cpuid(&backend->encoder);
	else line(backend, "cpuid");
	for (index = 0; index < 4; index += 1)
	{
		if (backend->object != NULL)
			encoded_store(backend, 4, encoded_memory(SCRATCH_INT0, -1, 1, 4 * index), results[index]);
		else line(backend, "mov DWORD PTR [r10+%d], %s", 4 * index, reg_name(results[index], 4));
	}
	emit_move(backend, loc_reg(R_RBX), loc_reg(SCRATCH_INT1), 8, 0);
}

/* The intrinsics that are not just functions of their operands. */
static void emit_intrinsic(Backend* backend, int id)
{
	IrInst* inst = &backend->func->insts[id];
	IntrinsicForm form = called_intrinsic(inst)->form;
	int direct = backend->object != NULL;
	int size = value_size(backend->func, id);
	int destination;
	int result = SCRATCH_INT1;
	int address;
	Copy copies[2];

	switch (form)
	{
	case INTRINSIC_BARRIER: return;
	case INTRINSIC_CPUID: emit_cpuid(backend, inst); return;
	case INTRINSIC_XGETBV:
		copies[0] = copy_to_register(backend, R_RCX, inst->arg0, 4);
		emit_parallel_copy(backend, copies, 1);
		if (direct)
		{
			xe_xgetbv(&backend->encoder);
			xe_shift(&backend->encoder, XE_SHL, 8, R_RDX, 32);
			xe_alu(&backend->encoder, XE_OR, 8, R_RAX, R_RDX);
		}
		else
		{
			line(backend, "xgetbv");
			line(backend, "shl rdx, 32");
			line(backend, "or rax, rdx");
		}
		result = R_RAX;
		break;
	case INTRINSIC_COMPARE_EXCHANGE:
		/* No value lives in R11, so the new value can move there first. */
		copies[0] = copy_to_register(backend, SCRATCH_INT1, inst->arg1, size);
		emit_parallel_copy(backend, copies, 1);
		copies[0] = copy_to_register(backend, SCRATCH_INT0, inst->arg0, 8);
		copies[1] = copy_to_register(backend, R_RAX, inst->arg2, size);
		emit_parallel_copy(backend, copies, 2);
		if (direct) xe_locked_compare_exchange(&backend->encoder, size, SCRATCH_INT0, SCRATCH_INT1);
		else line(backend, "lock cmpxchg %s [r10], %s", size_word(size), reg_name(SCRATCH_INT1, size));
		result = R_RAX;
		break;
	case INTRINSIC_EXCHANGE:
	case INTRINSIC_EXCHANGE_ADD:
		copies[0] = copy_to_register(backend, SCRATCH_INT1, inst->arg1, size);
		emit_parallel_copy(backend, copies, 1);
		address = operand(backend, inst->arg0, SCRATCH_INT0);
		if (direct && form == INTRINSIC_EXCHANGE) xe_exchange(&backend->encoder, size, address, SCRATCH_INT1);
		else if (direct) xe_locked_exchange_add(&backend->encoder, size, address, SCRATCH_INT1);
		else
			line(backend, "%s %s [%s], %s", form == INTRINSIC_EXCHANGE ? "xchg" : "lock xadd", size_word(size),
			     reg_name(address, 8), reg_name(SCRATCH_INT1, size));
		break;
	default:
		diag_error(backend->diagnostics, "ddc.internal.cannot-emit", inst->source_offset,
		           "internal error: no instruction for '%s'", called_intrinsic(inst)->name);
		return;
	}
	destination = define_target(backend, id, result);
	emit_move(backend, loc_reg(destination), loc_reg(result), size, 0);
	finish_define(backend, id, destination);
}

/* Shared pure-SSE2 emitter for both MASM and direct COFF. Uses only baseline
   SSE2 instructions (no SSE3/SSSE3/SSE4.1) and never assumes 16-byte alignment
   for user memory operands. */
static void emit_vector(Backend* backend, int id)
{
	IrFunc* function = backend->func;
	IrInst* inst = &function->insts[id];
	IrType type = (IrType)inst->type;

	switch (inst->op)
	{
	case IR_VEC: emit_vector_intrinsic(backend, id); return;
	case IR_VZERO:
	{
		int dst = define_target(backend, id, SCRATCH_XMM0);
		if (ir_type_size(type) > 16)
		{
			/* The VEX form clears the whole register. */
			X64VectorOp op = {0x66, 1, 0, 0xef};
			int number = vector_number(dst);
			if (backend->object != NULL) xe_vector(&backend->encoder, op, 16, number, number, number);
			else line(backend, "vpxor %s, %s, %s", reg_name(dst, 16), reg_name(dst, 16), reg_name(dst, 16));
		}
		else emit_vec_pint(backend, XE_PXOR, dst, dst);
		finish_define(backend, id, dst);
		return;
	}
	case IR_VSPLAT:
	{
		int dst = define_target(backend, id, SCRATCH_XMM0);
		if (type == IRT_V4I32)
		{
			int src = operand(backend, inst->arg0, SCRATCH_INT0);
			emit_vec_gpr_to_xmm(backend, 4, dst, src);
			emit_vec_pshufd(backend, dst, dst, 0);
		}
		else if (type == IRT_V2I64)
		{
			int src = operand(backend, inst->arg0, SCRATCH_INT0);
			emit_vec_gpr_to_xmm(backend, 8, dst, src);
			emit_vec_pint(backend, XE_PUNPCKLQDQ, dst, dst);
		}
		else if (type == IRT_V4F32)
		{
			int src = operand(backend, inst->arg0, SCRATCH_XMM0);
			emit_vec_mov(backend, dst, src);
			emit_vec_shufps(backend, dst, dst, 0);
		}
		else
		{
			int src = operand(backend, inst->arg0, SCRATCH_XMM0);
			emit_vec_mov(backend, dst, src);
			emit_vec_pint(backend, XE_PUNPCKLQDQ, dst, dst);
		}
		finish_define(backend, id, dst);
		return;
	}
	case IR_VSHL_IMM:
	case IR_VSHR_IMM:
	case IR_VSAR_IMM:
	{
		int dst = define_target(backend, id, SCRATCH_XMM0);
		int src = operand(backend, inst->arg0, SCRATCH_XMM0);
		int shift = type == IRT_V2I64 ? (inst->op == IR_VSHL_IMM ? XE_PSLLQ : XE_PSRLQ)
		                              : (inst->op == IR_VSHL_IMM   ? XE_PSLLD
		                                 : inst->op == IR_VSHR_IMM ? XE_PSRLD
		                                                           : XE_PSRAD);
		emit_vec_mov(backend, dst, src);
		emit_vec_pshift(backend, shift, dst, (int)inst->imm);
		finish_define(backend, id, dst);
		return;
	}
	case IR_ADD:
	case IR_SUB:
	case IR_AND:
	case IR_OR:
	case IR_XOR:
	case IR_FADD:
	case IR_FSUB:
	case IR_FMUL:
	case IR_FDIV:
	{
		int dst = define_target(backend, id, SCRATCH_XMM0);
		int left = operand(backend, inst->arg0, SCRATCH_XMM0);
		int right = operand(backend, inst->arg1, SCRATCH_XMM1);
		int comm = ir_is_commutative((IrOp)inst->op);
		if (right == dst && left != right)
		{
			if (comm)
			{
				right = left;
				left = dst;
			}
			else
			{
				emit_vec_mov(backend, SCRATCH_XMM1, right);
				right = SCRATCH_XMM1;
			}
		}
		emit_vec_mov(backend, dst, left);
		if (type == IRT_V4F32 || type == IRT_V2F64)
		{
			int fop = inst->op == IR_FADD   ? XE_FADD
			          : inst->op == IR_FSUB ? XE_FSUB
			          : inst->op == IR_FMUL ? XE_FMUL
			                                : XE_FDIV;
			emit_vec_pfp(backend, fop, type == IRT_V2F64, dst, right);
		}
		else
		{
			int iop = inst->op == IR_ADD   ? (type == IRT_V2I64 ? XE_PADDQ : XE_PADDD)
			          : inst->op == IR_SUB ? (type == IRT_V2I64 ? XE_PSUBQ : XE_PSUBD)
			          : inst->op == IR_AND ? XE_PAND
			          : inst->op == IR_OR  ? XE_POR
			                               : XE_PXOR;
			emit_vec_pint(backend, iop, dst, right);
		}
		finish_define(backend, id, dst);
		return;
	}
	case IR_MUL:
	{
		/* Pure SSE2 4xi32 multiply mod 2^32 using pmuludq on even and odd lanes.
		   When one operand is a broadcast (IR_VSPLAT), its odd and even lanes
		   are identical so we skip shifting that operand. */
		int left_id = inst->arg0;
		int right_id = inst->arg1;
		int right_splat = function->insts[right_id].op == IR_VSPLAT;
		int left_splat = !right_splat && function->insts[left_id].op == IR_VSPLAT;
		if (left_splat)
		{
			int tmp = left_id;
			left_id = right_id;
			right_id = tmp;
			right_splat = 1;
		}
		if (backend->reg_of[id] >= 0)
		{
			int dst = backend->reg_of[id];
			int left = operand(backend, left_id, SCRATCH_XMM0);
			int right = operand(backend, right_id, SCRATCH_XMM1);
			if (right == dst && left != right && !right_splat)
			{
				int tmp = left;
				left = right;
				right = tmp;
			}
			if (right == dst || right == SCRATCH_XMM0)
			{
				emit_vec_mov(backend, SCRATCH_XMM1, right);
				right = SCRATCH_XMM1;
			}
			emit_vec_mov(backend, SCRATCH_XMM0, left);
			emit_vec_mov(backend, dst, SCRATCH_XMM0);
			emit_vec_pint(backend, XE_PMULUDQ, dst, right);
			emit_vec_pshift(backend, XE_PSRLQ, SCRATCH_XMM0, 32);
			if (!right_splat)
			{
				emit_vec_mov(backend, SCRATCH_XMM1, right);
				emit_vec_pshift(backend, XE_PSRLQ, SCRATCH_XMM1, 32);
				emit_vec_pint(backend, XE_PMULUDQ, SCRATCH_XMM0, SCRATCH_XMM1);
			}
			else
			{
				emit_vec_pint(backend, XE_PMULUDQ, SCRATCH_XMM0, right);
			}
			emit_vec_pshufd(backend, dst, dst, 0x08);
			emit_vec_pshufd(backend, SCRATCH_XMM0, SCRATCH_XMM0, 0x08);
			emit_vec_pint(backend, XE_PUNPCKLDQ, dst, SCRATCH_XMM0);
		}
		else
		{
			int left = operand(backend, left_id, SCRATCH_XMM0);
			int right;
			emit_vec_mov(backend, SCRATCH_XMM0, left);
			right = operand(backend, right_id, SCRATCH_XMM1);
			emit_vec_mov(backend, SCRATCH_XMM1, right);
			emit_vec_pint(backend, XE_PMULUDQ, SCRATCH_XMM0, SCRATCH_XMM1);
			emit_vec_pshufd(backend, SCRATCH_XMM0, SCRATCH_XMM0, 0x08);
			finish_define(backend, id, SCRATCH_XMM0);
			left = operand(backend, left_id, SCRATCH_XMM0);
			emit_vec_mov(backend, SCRATCH_XMM0, left);
			emit_vec_pshift(backend, XE_PSRLQ, SCRATCH_XMM0, 32);
			if (!right_splat) emit_vec_pshift(backend, XE_PSRLQ, SCRATCH_XMM1, 32);
			emit_vec_pint(backend, XE_PMULUDQ, SCRATCH_XMM0, SCRATCH_XMM1);
			emit_vec_pshufd(backend, SCRATCH_XMM0, SCRATCH_XMM0, 0x08);
			emit_vec_spill_load(backend, SCRATCH_XMM1, backend->spill_of[id]);
			emit_vec_pint(backend, XE_PUNPCKLDQ, SCRATCH_XMM1, SCRATCH_XMM0);
			finish_define(backend, id, SCRATCH_XMM1);
		}
		return;
	}
	case IR_VSMAX:
	case IR_VSMIN:
	{
		/* Pure SSE2 signed 4xi32 max/min via pcmpgtd + bitwise select. */
		if (backend->reg_of[id] >= 0)
		{
			int dst = backend->reg_of[id];
			int left = operand(backend, inst->arg0, SCRATCH_XMM0);
			int right = operand(backend, inst->arg1, SCRATCH_XMM1);
			if (right == dst && left != right)
			{
				int tmp = left;
				left = right;
				right = tmp;
			}
			if (left == right)
			{
				emit_vec_mov(backend, dst, left);
			}
			else if (inst->op == IR_VSMAX)
			{
				if (right == SCRATCH_XMM0)
				{
					emit_vec_mov(backend, SCRATCH_XMM1, right);
					right = SCRATCH_XMM1;
				}
				emit_vec_mov(backend, SCRATCH_XMM0, left);
				if (dst != left) emit_vec_mov(backend, dst, left);
				emit_vec_pint(backend, XE_PCMPGTD, dst, right);
				emit_vec_pint(backend, XE_PAND, SCRATCH_XMM0, dst);
				emit_vec_pint(backend, XE_PANDN, dst, right);
				emit_vec_pint(backend, XE_POR, dst, SCRATCH_XMM0);
			}
			else
			{
				if (left == SCRATCH_XMM0)
				{
					emit_vec_mov(backend, dst, left);
					left = dst;
				}
				if (right == SCRATCH_XMM0)
				{
					emit_vec_mov(backend, SCRATCH_XMM1, right);
					right = SCRATCH_XMM1;
				}
				emit_vec_mov(backend, SCRATCH_XMM0, right);
				emit_vec_pint(backend, XE_PCMPGTD, SCRATCH_XMM0, left);
				if (dst != left) emit_vec_mov(backend, dst, left);
				emit_vec_pint(backend, XE_PAND, dst, SCRATCH_XMM0);
				emit_vec_pint(backend, XE_PANDN, SCRATCH_XMM0, right);
				emit_vec_pint(backend, XE_POR, dst, SCRATCH_XMM0);
			}
		}
		else
		{
			int left = operand(backend, inst->arg0, SCRATCH_XMM0);
			int right;
			emit_vec_mov(backend, SCRATCH_XMM0, left);
			right = operand(backend, inst->arg1, SCRATCH_XMM1);
			emit_vec_mov(backend, SCRATCH_XMM1, right);
			if (inst->op == IR_VSMAX)
			{
				emit_vec_pint(backend, XE_PCMPGTD, SCRATCH_XMM0, SCRATCH_XMM1);
			}
			else
			{
				emit_vec_pint(backend, XE_PCMPGTD, SCRATCH_XMM1, SCRATCH_XMM0);
				emit_vec_mov(backend, SCRATCH_XMM0, SCRATCH_XMM1);
			}
			finish_define(backend, id, SCRATCH_XMM0);
			left = operand(backend, inst->arg0, SCRATCH_XMM0);
			emit_vec_mov(backend, SCRATCH_XMM0, left);
			right = operand(backend, inst->arg1, SCRATCH_XMM1);
			emit_vec_pint(backend, XE_PXOR, SCRATCH_XMM0, right);
			emit_vec_spill_load(backend, SCRATCH_XMM1, backend->spill_of[id]);
			emit_vec_pint(backend, XE_PAND, SCRATCH_XMM0, SCRATCH_XMM1);
			right = operand(backend, inst->arg1, SCRATCH_XMM1);
			emit_vec_pint(backend, XE_PXOR, SCRATCH_XMM0, right);
			finish_define(backend, id, SCRATCH_XMM0);
		}
		return;
	}
	case IR_VHADD:
	case IR_VHAND:
	case IR_VHOR:
	case IR_VHXOR:
	{
		IrType src_type = (IrType)function->insts[inst->arg0].type;
		int src = operand(backend, inst->arg0, SCRATCH_XMM0);
		int dst = define_target(backend, id, SCRATCH_INT0);
		int op = inst->op == IR_VHADD   ? (src_type == IRT_V2I64 ? XE_PADDQ : XE_PADDD)
		         : inst->op == IR_VHAND ? XE_PAND
		         : inst->op == IR_VHOR  ? XE_POR
		                                : XE_PXOR;
		emit_vec_mov(backend, SCRATCH_XMM0, src);
		emit_vec_mov(backend, SCRATCH_XMM1, SCRATCH_XMM0);
		emit_vec_pshift(backend, XE_PSRLDQ, SCRATCH_XMM1, 8);
		emit_vec_pint(backend, op, SCRATCH_XMM0, SCRATCH_XMM1);
		if (src_type == IRT_V4I32)
		{
			emit_vec_mov(backend, SCRATCH_XMM1, SCRATCH_XMM0);
			emit_vec_pshift(backend, XE_PSRLDQ, SCRATCH_XMM1, 4);
			emit_vec_pint(backend, op, SCRATCH_XMM0, SCRATCH_XMM1);
			emit_vec_xmm_to_gpr(backend, 4, dst, SCRATCH_XMM0);
		}
		else
		{
			emit_vec_xmm_to_gpr(backend, 8, dst, SCRATCH_XMM0);
		}
		finish_define(backend, id, dst);
		return;
	}
	case IR_VHMAX:
	case IR_VHMIN:
	{
		int src = operand(backend, inst->arg0, SCRATCH_XMM0);
		int dst = define_target(backend, id, SCRATCH_INT0);
		int cond = inst->op == IR_VHMAX ? (XE_LESS_EQUAL ^ 1) : XE_LESS;
		int lane;
		emit_vec_mov(backend, SCRATCH_XMM0, src);
		emit_vec_xmm_to_gpr(backend, 4, dst, SCRATCH_XMM0);
		for (lane = 1; lane < 4; lane += 1)
		{
			emit_vec_pshufd(backend, SCRATCH_XMM1, SCRATCH_XMM0, lane);
			emit_vec_xmm_to_gpr(backend, 4, SCRATCH_INT1, SCRATCH_XMM1);
			if (backend->object != NULL)
			{
				xe_alu(&backend->encoder, XE_CMP, 4, SCRATCH_INT1, dst);
				xe_cmov(&backend->encoder, cond, 4, dst, SCRATCH_INT1);
			}
			else
			{
				line(backend, "cmp %s, %s", reg_name(SCRATCH_INT1, 4), reg_name(dst, 4));
				line(backend, "cmov%s %s, %s", condition_name(cond), reg_name(dst, 4), reg_name(SCRATCH_INT1, 4));
			}
		}
		finish_define(backend, id, dst);
		return;
	}
	default:
		diag_error(backend->diagnostics, "ddc.internal.cannot-emit", inst->source_offset, "internal: cannot emit '%s'",
		           ir_op_name((IrOp)inst->op));
		return;
	}
}

static void emit_instruction(Backend* backend, int id, int block_index)
{
	IrFunc* function = backend->func;
	IrInst* inst = &function->insts[id];

	if (backend->omitted[id]) return;
	if (inst->op == IR_ADD && backend->addresses[id].selected)
	{
		char address[128];
		int destination = define_target(backend, id, SCRATCH_INT0);
		emit_address(backend, id, address, sizeof(address));
		line(backend, "lea %s, %s", reg_name(destination, 8), address);
		finish_define(backend, id, destination);
		return;
	}

	switch (inst->op)
	{
	case IR_NOP:
	case IR_PHI:
	case IR_ARG: return;
	case IR_CONST:
	{
		int size = value_size(function, id);
		int destination;
		if (backend->folded[id]) return;
		destination = define_target(backend, id, SCRATCH_INT0);
		if (inst->imm == 0)
		{
			line(backend, "xor %s, %s", reg_name(destination, 4), reg_name(destination, 4));
		}
		else if (fits_int32(inst->imm) || size <= 4)
		{
			line(backend, "mov %s, %lld", reg_name(destination, size < 4 ? 4 : size), inst->imm);
		}
		else
		{
			line(backend, "mov %s, %lld", reg_name(destination, 8), inst->imm);
		}
		finish_define(backend, id, destination);
		return;
	}
	case IR_FCONST:
	{
		int size = value_size(function, id);
		int destination = define_target(backend, id, SCRATCH_XMM0);
		emit_float_bits(backend, destination, inst->imm, size);
		finish_define(backend, id, destination);
		return;
	}
	case IR_GLOBAL_ADDR:
	case IR_FRAME_ADDR:
	case IR_ARGS_ADDR:
	{
		int destination;
		if (backend->remat[id]) return;
		destination = define_target(backend, id, SCRATCH_INT0);
		emit_address_of(backend, id, destination);
		finish_define(backend, id, destination);
		return;
	}
	case IR_ADD:
	case IR_SUB:
	case IR_AND:
	case IR_OR:
	case IR_XOR:
		if (ir_type_is_vector((IrType)inst->type))
		{
			emit_vector(backend, id);
			return;
		}
		emit_binary(backend, id);
		return;
	case IR_SHL:
	case IR_SHR:
	case IR_SAR: emit_binary(backend, id); return;
	case IR_MUL:
		if (ir_type_is_vector((IrType)inst->type))
		{
			emit_vector(backend, id);
			return;
		}
		emit_multiply(backend, id);
		return;
	case IR_SDIV:
	case IR_UDIV:
	case IR_SREM:
	case IR_UREM: emit_divide(backend, id); return;
	case IR_NEG:
	{
		int size = value_size(function, id);
		int source = operand(backend, inst->arg0, SCRATCH_INT0);
		int destination = define_target(backend, id, SCRATCH_INT0);
		if (source != destination) line(backend, "mov %s, %s", reg_name(destination, size), reg_name(source, size));
		line(backend, "neg %s", reg_name(destination, size));
		finish_define(backend, id, destination);
		return;
	}
	case IR_NOT:
	{
		int size = value_size(function, id);
		int source = operand(backend, inst->arg0, SCRATCH_INT0);
		int destination = define_target(backend, id, SCRATCH_INT0);
		if (source != destination) line(backend, "mov %s, %s", reg_name(destination, size), reg_name(source, size));
		line(backend, "not %s", reg_name(destination, size));
		finish_define(backend, id, destination);
		return;
	}
	case IR_EQ:
	case IR_NE:
	case IR_SLT:
	case IR_SLE:
	case IR_ULT:
	case IR_ULE: emit_compare(backend, id); return;
	case IR_FEQ:
	case IR_FNE:
	case IR_FLT:
	case IR_FLE: emit_float_compare(backend, id); return;
	case IR_FADD:
	case IR_FSUB:
	case IR_FMUL:
	case IR_FDIV:
	{
		int size;
		int destination;
		int operation;
		if (ir_type_is_vector((IrType)inst->type))
		{
			emit_vector(backend, id);
			return;
		}
		size = value_size(function, id);
		destination = define_target(backend, id, SCRATCH_XMM0);
		operation = inst->op == IR_FADD   ? XE_FADD
		            : inst->op == IR_FSUB ? XE_FSUB
		            : inst->op == IR_FMUL ? XE_FMUL
		                                  : XE_FDIV;
		if (backend->folded_load[id] != IR_NONE)
		{
			int load_id = backend->folded_load[id];
			int left = operand(backend, load_other_operand(backend, id), SCRATCH_XMM0);
			emit_move(backend, loc_reg(destination), loc_reg(left), size, 1);
			if (backend->object != NULL)
			{
				xe_sse_binary_memory(&backend->encoder, operation, size, destination - R_XMM0,
				                     direct_address(backend, load_id));
			}
			else
			{
				char address[128];
				const char* mnemonic = operation == XE_FADD   ? "add"
				                       : operation == XE_FSUB ? "sub"
				                       : operation == XE_FMUL ? "mul"
				                                              : "div";
				emit_address(backend, load_id, address, sizeof(address));
				line(backend, "%s%s %s, %s %s", mnemonic, size == 4 ? "ss" : "sd", reg_name(destination, size),
				     size_word(size), address);
			}
			finish_define(backend, id, destination);
			return;
		}
		{
			int left = operand(backend, inst->arg0, SCRATCH_XMM0);
			int right = operand(backend, inst->arg1, SCRATCH_XMM1);
			emit_move(backend, loc_reg(destination), loc_reg(left), size, 1);
			emit_sse_binary(backend, operation, size, destination, right);
			finish_define(backend, id, destination);
			return;
		}
	}
	case IR_FNEG:
	{
		int size = value_size(function, id);
		int source = operand(backend, inst->arg0, SCRATCH_XMM0);
		int destination = define_target(backend, id, SCRATCH_XMM0);
		emit_move(backend, loc_reg(destination), loc_reg(source), size, 1);
		if (backend->object != NULL)
		{
			xe_immediate(&backend->encoder, size, SCRATCH_INT0, size == 4 ? 0x80000000ULL : 0x8000000000000000ULL);
			xe_gpr_to_xmm(&backend->encoder, size, SCRATCH_XMM1 - R_XMM0, SCRATCH_INT0);
			emit_sse_binary(backend, XE_FXOR, size, destination, SCRATCH_XMM1);
		}
		else if (size == 4)
		{
			line(backend, "mov %s, 080000000H", reg_name(SCRATCH_INT0, 4));
			line(backend, "movd %s, %s", reg_name(SCRATCH_XMM1, 4), reg_name(SCRATCH_INT0, 4));
			line(backend, "xorps %s, %s", reg_name(destination, size), reg_name(SCRATCH_XMM1, size));
		}
		else
		{
			line(backend, "mov %s, 08000000000000000H", reg_name(SCRATCH_INT0, 8));
			line(backend, "movq %s, %s", reg_name(SCRATCH_XMM1, 8), reg_name(SCRATCH_INT0, 8));
			line(backend, "xorpd %s, %s", reg_name(destination, size), reg_name(SCRATCH_XMM1, size));
		}
		finish_define(backend, id, destination);
		return;
	}
	case IR_SEXT:
	case IR_ZEXT:
	case IR_TRUNC:
	case IR_FPEXT:
	case IR_FPTRUNC:
	case IR_FPTOSI:
	case IR_FPTOUI:
	case IR_SITOFP:
	case IR_UITOFP:
	case IR_BITCAST: emit_convert(backend, id); return;
	case IR_SELECT: emit_select(backend, id); return;
	case IR_VZERO:
	case IR_VSPLAT:
	case IR_VSHL_IMM:
	case IR_VSHR_IMM:
	case IR_VSAR_IMM:
	case IR_VSMAX:
	case IR_VSMIN:
	case IR_VHADD:
	case IR_VHAND:
	case IR_VHOR:
	case IR_VHXOR:
	case IR_VHMAX:
	case IR_VHMIN:
	case IR_VEC: emit_vector(backend, id); return;
	case IR_INTRIN: emit_intrinsic(backend, id); return;
	case IR_LOAD:
	{
		int size = value_size(function, id);
		int is_float = ir_type_uses_xmm((IrType)inst->type);
		char address[128];
		int destination = define_target(backend, id, is_float ? SCRATCH_XMM0 : SCRATCH_INT0);
		emit_address(backend, id, address, sizeof(address));
		if (is_float)
		{
			line(backend, "%s %s, %s %s", sse_mem_mnemonic(size), reg_name(destination, size), size_word(size),
			     address);
		}
		else
		{
			line(backend, "mov %s, %s %s", reg_name(destination, size), size_word(size), address);
		}
		finish_define(backend, id, destination);
		return;
	}
	case IR_STORE:
	{
		int size = ir_type_size((IrType)inst->type);
		int is_float = ir_type_uses_xmm((IrType)inst->type);
		char address[128];
		emit_address(backend, id, address, sizeof(address));
		if (size <= 0) size = 8;
		if (is_immediate(backend, inst->arg1))
		{
			line(backend, "mov %s %s, %lld", size_word(size), address, function->insts[inst->arg1].imm);
			return;
		}
		{
			int value = operand(backend, inst->arg1, is_float ? SCRATCH_XMM1 : SCRATCH_INT1);
			if (is_float)
			{
				line(backend, "%s %s %s, %s", sse_mem_mnemonic(size), size_word(size), address, reg_name(value, size));
			}
			else
			{
				line(backend, "mov %s %s, %s", size_word(size), address, reg_name(value, size));
			}
		}
		return;
	}
	case IR_CALL: emit_call(backend, id); return;
	case IR_MEMCPY:
	case IR_MEMSET: emit_memory_operation(backend, id); return;
	case IR_JUMP:
	{
		int target = inst->target0;
		int next = block_index + 1 < backend->layout.count ? backend->layout.data[block_index + 1] : IR_NONE;
		emit_phi_copies(backend, function->insts[id].block, target);
		target = resolve_trampoline(backend, target);
		if (target == next) return;
		if (target == inst->target0 && repeats_test(backend, function->insts[id].block, target))
		{
			IrBlock* header = &function->blocks[target];
			int branch = header->instructions.data[header->instructions.count - 1];
			int condition = emit_branch_test(backend, branch);
			emit_branch_jumps(backend, condition, function->insts[branch].target0, function->insts[branch].target1,
			                  next);
			return;
		}
		line(backend, "jmp __ddc_L%s_%d", backend->label_prefix, target);
		return;
	}
	case IR_BRANCH:
	{
		/* Edges out of a branch never carry phi copies: they were split. */
		int next = block_index + 1 < backend->layout.count ? backend->layout.data[block_index + 1] : IR_NONE;
		int condition = emit_branch_test(backend, id);
		emit_branch_jumps(backend, condition, inst->target0, inst->target1, next);
		return;
	}
	case IR_RETURN:
	{
		if (inst->arg0 != IR_NONE)
		{
			int size = value_size(function, inst->arg0);
			int is_float = ir_type_uses_xmm((IrType)function->insts[inst->arg0].type);
			if (backend->folded[inst->arg0])
			{
				if (function->insts[inst->arg0].imm == 0) line(backend, "xor eax, eax");
				else
					line(backend, "mov %s, %lld", reg_name(R_RAX, size < 4 ? 4 : size),
					     function->insts[inst->arg0].imm);
			}
			else
			{
				int source = operand(backend, inst->arg0, is_float ? SCRATCH_XMM0 : SCRATCH_INT0);
				if (is_float)
				{
					emit_vector_copy(backend, size, R_XMM0, source);
				}
				else if (source != R_RAX)
				{
					line(backend, "mov %s, %s", reg_name(R_RAX, size < 4 ? 4 : size),
					     reg_name(source, size < 4 ? 4 : size));
				}
			}
		}
		/* The epilogue comes straight after the last block. */
		if (block_index + 1 < backend->layout.count) line(backend, "jmp __ddc_epi_%s", backend->label_prefix);
		return;
	}
	case IR_UNREACHABLE: line(backend, "int 3"); return;
	default:
		diag_error(backend->diagnostics, "ddc.internal.cannot-emit", inst->source_offset, "internal: cannot emit '%s'",
		           ir_op_name((IrOp)inst->op));
		return;
	}
}

/* ------------------------------------------------------------- frame layout */

static int next_save_offset(int cursor, int reg)
{
	return is_xmm(reg) ? ((cursor + 15) / 16) * 16 + 16 : cursor + 8;
}

static int assign_frame(Backend* backend)
{
	IrFunc* function = backend->func;
	int index;
	long long cursor = backend->spill_cursor;
	long long outgoing = function->calls_others ? 32 : 0;

	backend->slot_offset = (int*)xcalloc((size_t)(function->slot_count > 0 ? function->slot_count : 1), sizeof(int));
	if (cursor < 0 || cursor > INT_MAX - 512) goto too_large;
	for (index = 0; index < function->slot_count; index += 1)
	{
		int align = function->slots[index].align > 0 ? function->slots[index].align : 1;
		if (function->slots[index].size < 0) goto too_large;
		cursor += function->slots[index].size;
		cursor = (cursor + align - 1) / align * align;
		if (cursor > INT_MAX - 512) goto too_large;
		backend->slot_offset[index] = -(int)cursor;
	}

	/* Space for the callee-saved registers we actually used. */
	cursor = (cursor + 15) / 16 * 16;
	backend->saves_base = (int)cursor;
	for (index = 0; index < R_COUNT; index += 1)
	{
		if (!backend->used_reg[index] || !is_callee_saved(index) || index == R_RBP) continue;
		cursor = next_save_offset((int)cursor, index);
	}

	if (function->calls_others && function->max_call_args > 4) outgoing = (long long)function->max_call_args * 8;
	if (cursor + outgoing > INT_MAX - 15) goto too_large;

	backend->outgoing_size = (int)outgoing;
	backend->locals_size = (int)cursor;
	backend->frame_size = (int)(((cursor + outgoing + 15) / 16) * 16);
	{
		int has_callee_saves = 0;
		int has_stack_args = function->param_count > 4;
		for (index = 0; index < R_COUNT; index += 1)
		{
			if (backend->used_reg[index] && is_callee_saved(index) && index != R_RBP) has_callee_saves = 1;
		}
		backend->omit_frame = !function->calls_others && backend->frame_size == 0 && !has_callee_saves &&
		                      !has_stack_args && !function->is_variadic && function->slot_count == 0 &&
		                      backend->spill_cursor == 0;
	}
	return 1;

too_large:
	diag_error(backend->diagnostics, "ddc.backend.stack-frame-too-large", function->source_offset,
	           "stack frame in '%s' exceeds supported signed 32-bit offsets", function->name);
	return 0;
}

static void emit_prologue(Backend* backend)
{
	IrFunc* function = backend->func;
	Copy copies[8];
	int copy_count = 0;
	int index;
	int save_cursor = backend->saves_base;

	if (!backend->omit_frame)
	{
		line(backend, "push rbp");
		line(backend, "mov rbp, rsp");
		if (backend->frame_size >= 4096)
		{
			backend->needs_stack_probe = 1;
			line(backend, "mov eax, %d", backend->frame_size);
			line(backend, "call __chkstk");
		}
		if (backend->frame_size > 0) line(backend, "sub rsp, %d", backend->frame_size);
	}

	for (index = 0; index < R_COUNT; index += 1)
	{
		if (!backend->used_reg[index] || !is_callee_saved(index) || index == R_RBP) continue;
		save_cursor = next_save_offset(save_cursor, index);
		if (is_xmm(index))
		{
			line(backend, "movups XMMWORD PTR [rbp-%d], %s", save_cursor, reg_name(index, 8));
		}
		else
		{
			line(backend, "mov QWORD PTR [rbp-%d], %s", save_cursor, reg_name(index, 8));
		}
	}

	if (function->is_variadic)
	{
		for (index = 0; index < 4; index += 1)
		{
			line(backend, "mov QWORD PTR [rbp+%d], %s", argument_offset(index), reg_name(int_arg_regs[index], 8));
		}
	}

	/* Move incoming parameters to wherever the allocator put them. The register
	   arguments move first, as a single parallel copy, so that loading the
	   stack arguments cannot clobber an incoming register. */
	for (index = 0; index < function->blocks[function->entry].instructions.count; index += 1)
	{
		int id = function->blocks[function->entry].instructions.data[index];
		IrInst* inst = &function->insts[id];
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

	for (index = 0; index < function->blocks[function->entry].instructions.count; index += 1)
	{
		int id = function->blocks[function->entry].instructions.data[index];
		IrInst* inst = &function->insts[id];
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
		if (is_float)
		{
			line(backend, "%s %s, %s [rbp+%d]", size == 4 ? "movss" : "movsd", reg_name(scratch, size), size_word(size),
			     argument_offset(slot));
		}
		else
		{
			line(backend, "mov %s, %s [rbp+%d]", reg_name(scratch, size), size_word(size), argument_offset(slot));
		}
		emit_move(backend, value_location(backend, id), loc_reg(scratch), size, is_float);
	}
}

/* A function that returns a wide vector has to leave it whole. */
static int clears_upper_vectors(Backend* backend)
{
	return backend->wide && ir_type_size(backend->func->return_type) <= 16;
}

static void emit_epilogue(Backend* backend)
{
	int index;
	int save_cursor = backend->saves_base;

	sb_addf(backend->out, "__ddc_epi_%s:\n", backend->label_prefix);
	if (clears_upper_vectors(backend)) emit_vzeroupper(backend);
	for (index = 0; index < R_COUNT; index += 1)
	{
		if (!backend->used_reg[index] || !is_callee_saved(index) || index == R_RBP) continue;
		save_cursor = next_save_offset(save_cursor, index);
		if (is_xmm(index))
		{
			line(backend, "movups %s, XMMWORD PTR [rbp-%d]", reg_name(index, 8), save_cursor);
		}
		else
		{
			line(backend, "mov %s, QWORD PTR [rbp-%d]", reg_name(index, 8), save_cursor);
		}
	}
	if (!backend->omit_frame)
	{
		line(backend, "mov rsp, rbp");
		line(backend, "pop rbp");
	}
	line(backend, "ret");
}

/* -------------------------------------------------------------- entry point */

static void build_layout(Backend* backend)
{
	IrFunc* function = backend->func;
	int index;
	intvec_init(&backend->layout);
	intvec_init(&backend->order);
	backend->block_start = (int*)xcalloc((size_t)(function->block_count > 0 ? function->block_count : 1), sizeof(int));
	backend->block_end = (int*)xcalloc((size_t)(function->block_count > 0 ? function->block_count : 1), sizeof(int));
	ir_layout(function, &backend->layout);

	for (index = 0; index < backend->layout.count; index += 1)
	{
		int block = backend->layout.data[index];
		int cursor;
		backend->block_start[block] = backend->order.count;
		for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1)
		{
			intvec_push(&backend->order, function->blocks[block].instructions.data[cursor]);
		}
		backend->block_end[block] = backend->order.count - 1;
		if (backend->block_end[block] < backend->block_start[block])
		{
			backend->block_end[block] = backend->block_start[block];
		}
	}
}

/* ----------------------------------------------------- direct object output */

static void object_integer(StrBuf* bytes, unsigned long long value, int size)
{
	int index;
	for (index = 0; index < size; index += 1)
	{
		sb_addch(bytes, (char)(unsigned char)(value & 255));
		value >>= 8;
	}
}

static int object_alignment(Obj* object)
{
	return object->align > 0 ? object->align : object->type->align;
}

static void object_align(StrBuf* bytes, int alignment)
{
	while (bytes->count % (size_t)alignment != 0) sb_addch(bytes, 0);
}

static int object_symbol(Backend* backend, const char* name, int section, unsigned int offset, int external,
                         int function)
{
	int id = coff_symbol(backend->object, name);
	if (!coff_define_symbol(backend->object, id, section, offset, external, function))
	{
		diag_error(backend->diagnostics, "ddc.coff.duplicate-symbol", -1, "direct COFF: cannot define symbol '%s'",
		           name);
	}
	return id;
}

static void object_relocation(Backend* backend, int section, unsigned int offset, int symbol, int type)
{
	if (!coff_add_relocation(backend->object, section, offset, symbol, type))
	{
		diag_error(backend->diagnostics, "ddc.coff.invalid-relocation", -1, "direct COFF: invalid relocation");
	}
}

static int direct_supported(Backend* backend)
{
	IrFunc* function = backend->func;
	int cursor;
	if (backend->layout.count == 0)
	{
		diag_error(backend->diagnostics, "ddc.coff.unsupported-signature", function->source_offset,
		           "direct COFF: '%s' has no entry block", function->name);
		return 0;
	}
	for (cursor = 0; cursor < backend->order.count; cursor += 1)
	{
		int id = backend->order.data[cursor];
		IrInst* inst = &function->insts[id];
		int supported = 1;
		if (backend->omitted[id]) continue;
		switch (inst->op)
		{
			// clang-format off
		case IR_NOP: case IR_ARG: case IR_CONST: case IR_FCONST: case IR_FRAME_ADDR: case IR_ARGS_ADDR:
		case IR_ADD: case IR_SUB: case IR_MUL: case IR_AND: case IR_OR: case IR_XOR:
		case IR_SDIV: case IR_UDIV: case IR_SREM: case IR_UREM:
		case IR_SHL: case IR_SHR: case IR_SAR:
		case IR_NEG: case IR_NOT: case IR_SEXT: case IR_ZEXT: case IR_TRUNC:
		case IR_EQ: case IR_NE: case IR_SLT: case IR_SLE: case IR_ULT: case IR_ULE:
		case IR_PHI: case IR_JUMP: case IR_BRANCH: case IR_RETURN: case IR_UNREACHABLE:
		case IR_FADD: case IR_FSUB: case IR_FMUL: case IR_FDIV: case IR_FNEG:
		case IR_FEQ: case IR_FNE: case IR_FLT: case IR_FLE: case IR_FPEXT: case IR_FPTRUNC:
		case IR_SITOFP: case IR_UITOFP: case IR_FPTOSI: case IR_FPTOUI: case IR_CALL:
		case IR_VZERO: case IR_VSPLAT: case IR_VSHL_IMM: case IR_VSHR_IMM: case IR_VSAR_IMM:
		case IR_VSMAX: case IR_VSMIN: case IR_VHADD: case IR_VHAND: case IR_VHOR: case IR_VHXOR:
		case IR_VHMAX: case IR_VHMIN: case IR_VEC: case IR_INTRIN:
			break;
		// clang-format on
		case IR_BITCAST:
			if (value_size(function, id) != value_size(function, inst->arg0)) supported = 0;
			break;
		case IR_SELECT: supported = select_types_valid(function, inst); break;
		case IR_MEMCPY:
		case IR_MEMSET:
			if (inst->imm < 0) supported = 0;
			break;
		case IR_GLOBAL_ADDR:
			if (!fits_int32(inst->imm)) supported = 0;
			break;
		case IR_LOAD:
		case IR_STORE:
			if (!fits_int32(inst->imm)) supported = 0;
			break;
		default: supported = 0; break;
		}
		if (!supported)
		{
			diag_error(backend->diagnostics, "ddc.coff.unsupported-instruction", inst->source_offset,
			           "direct COFF: unsupported '%s' in '%s' (use the default MASM backend)",
			           ir_op_name((IrOp)inst->op), function->name);
			return 0;
		}
	}
	return 1;
}

static X64Memory direct_address(Backend* backend, int id)
{
	IrInst* inst = &backend->func->insts[id];
	Address* address = &backend->addresses[id];
	int base;
	int index;
	if (!address->selected)
	{
		return encoded_memory(operand(backend, inst->arg0, SCRATCH_INT0), -1, 1, (int)inst->imm);
	}
	base = address->base == IR_NONE ? -1 : operand(backend, address->base, SCRATCH_INT0);
	index = address->index == IR_NONE ? -1 : operand(backend, address->index, SCRATCH_INT1);
	return encoded_memory(base, index, address->scale, (int)address->displacement);
}

typedef struct
{
	size_t offset;
	int target;
} DirectFixup;

typedef struct
{
	size_t* offsets;
	DirectFixup* fixups;
	int count;
	int capacity;
	int epilogue;
} DirectLabels;

/* A jump, conditional unless `condition` is negative, to a block or to the
   epilogue, patched once every target's offset is known. */
static void direct_jump(Backend* backend, DirectLabels* labels, int condition, int target)
{
	if (target < 0 || target > labels->epilogue)
	{
		diag_error(backend->diagnostics, "ddc.coff.invalid-branch-target", -1, "direct COFF: invalid branch target");
		return;
	}
	if (labels->count == labels->capacity)
	{
		labels->capacity = labels->capacity == 0 ? 16 : labels->capacity * 2;
		labels->fixups = (DirectFixup*)xrealloc(labels->fixups, (size_t)labels->capacity * sizeof(DirectFixup));
	}
	if (condition < 0) xe_jump(&backend->encoder, 0);
	else xe_jump_condition(&backend->encoder, condition, 0);
	labels->fixups[labels->count].offset = backend->encoder.bytes->count - 4;
	labels->fixups[labels->count].target = target;
	labels->count += 1;
}

/* Goes to `taken` when `condition` holds and to `not_taken` otherwise, falling
   through to whichever is laid out next. */
static void direct_branch_jumps(Backend* backend, DirectLabels* labels, int condition, int taken, int not_taken,
                                int next)
{
	taken = resolve_trampoline(backend, taken);
	not_taken = resolve_trampoline(backend, not_taken);
	if (taken == not_taken)
	{
		if (taken != next) direct_jump(backend, labels, -1, taken);
	}
	else if (taken == next)
	{
		direct_jump(backend, labels, condition ^ 1, not_taken);
	}
	else
	{
		direct_jump(backend, labels, condition, taken);
		if (not_taken != next) direct_jump(backend, labels, -1, not_taken);
	}
}

/* `next` is the block laid out after this instruction's, or the epilogue. */
static void direct_instruction(Backend* backend, DirectLabels* labels, int id, int next)
{
	IrFunc* function = backend->func;
	IrInst* inst = &function->insts[id];
	X64Encoder* encoder = &backend->encoder;
	int size = value_size(function, id);
	int is_float = ir_type_uses_xmm((IrType)inst->type);
	int destination = define_target(backend, id, is_float ? SCRATCH_XMM0 : SCRATCH_INT0);
	int left;
	int right;
	if (backend->omitted[id] || backend->folded[id] || backend->remat[id]) return;
	if (ir_type_is_vector((IrType)inst->type) && inst->op != IR_LOAD && inst->op != IR_STORE && inst->op != IR_PHI &&
	    inst->op != IR_CALL && inst->op != IR_NOP)
	{
		emit_vector(backend, id);
		return;
	}
	if (inst->op == IR_OR && backend->rotation[id] != IR_NONE)
	{
		emit_rotate(backend, id);
		return;
	}
	if (inst->op == IR_ADD && backend->addresses[id].selected)
	{
		xe_lea(encoder, destination, direct_address(backend, id));
		finish_define(backend, id, destination);
		return;
	}
	switch (inst->op)
	{
	case IR_NOP:
	case IR_ARG:
	case IR_PHI: return;
	case IR_FCONST:
	case IR_FADD:
	case IR_FSUB:
	case IR_FMUL:
	case IR_FDIV:
	case IR_FNEG:
	case IR_FEQ:
	case IR_FNE:
	case IR_FLT:
	case IR_FLE:
	case IR_FPEXT:
	case IR_FPTRUNC:
	case IR_SITOFP:
	case IR_UITOFP:
	case IR_FPTOSI:
	case IR_FPTOUI:
	case IR_BITCAST: emit_instruction(backend, id, 0); return;
	case IR_SELECT: emit_select(backend, id); return;
	case IR_VZERO:
	case IR_VSPLAT:
	case IR_VSHL_IMM:
	case IR_VSHR_IMM:
	case IR_VSAR_IMM:
	case IR_VSMAX:
	case IR_VSMIN:
	case IR_VHADD:
	case IR_VHAND:
	case IR_VHOR:
	case IR_VHXOR:
	case IR_VHMAX:
	case IR_VHMIN:
	case IR_VEC: emit_vector(backend, id); return;
	case IR_INTRIN: emit_intrinsic(backend, id); return;
	case IR_CONST: xe_immediate(encoder, size < 4 ? 4 : size, destination, (unsigned long long)inst->imm); break;
	case IR_GLOBAL_ADDR:
	case IR_FRAME_ADDR:
	case IR_ARGS_ADDR: emit_address_of(backend, id, destination); break;
	case IR_ADD:
	case IR_SUB:
	case IR_AND:
	case IR_OR:
	case IR_XOR:
	case IR_MUL:
	{
		int operation = inst->op == IR_ADD   ? XE_ADD
		                : inst->op == IR_SUB ? XE_SUB
		                : inst->op == IR_AND ? XE_AND
		                : inst->op == IR_OR  ? XE_OR
		                                     : XE_XOR;
		if (size < 4) size = 4;
		if (backend->folded_load[id] != IR_NONE)
		{
			int load_id = backend->folded_load[id];
			int other = load_other_operand(backend, id);
			if (backend->reg_of[id] >= 0 && !load_uses_reg(backend, load_id, destination))
			{
				X64Memory mem;
				left = operand(backend, other, destination);
				if (left != destination) xe_mov(encoder, size, destination, left);
				mem = direct_address(backend, load_id);
				if (inst->op == IR_MUL) xe_multiply_memory(encoder, size, destination, mem);
				else xe_alu_memory(encoder, operation, size, destination, mem);
			}
			else
			{
				encoded_load(backend, size, SCRATCH_INT1, direct_address(backend, load_id));
				left = operand(backend, other, SCRATCH_INT0);
				if (left != destination) xe_mov(encoder, size, destination, left);
				if (inst->op == IR_MUL) xe_multiply(encoder, size, destination, SCRATCH_INT1);
				else xe_alu(encoder, operation, size, destination, SCRATCH_INT1);
			}
			break;
		}
		/* A commutative operation's constant moves right, to be an immediate. */
		{
			int swap = ir_is_commutative((IrOp)inst->op) && is_immediate(backend, inst->arg0) &&
			           !is_immediate(backend, inst->arg1);
			int first = swap ? inst->arg1 : inst->arg0;
			int second = swap ? inst->arg0 : inst->arg1;
			int immediate = is_immediate(backend, second);
			if (inst->op == IR_MUL && immediate)
			{
				left = operand(backend, first, SCRATCH_INT0);
				xe_imul_immediate(encoder, size, destination, left, (int)function->insts[second].imm);
				break;
			}
			if (inst->op == IR_ADD && size == 4)
			{
				int left_reg = backend->folded[first] ? -1 : backend->reg_of[first];
				int right_reg = backend->folded[second] ? -1 : backend->reg_of[second];
				if (left_reg >= 0 && left_reg != destination && immediate)
				{
					xe_lea32(encoder, destination, encoded_memory(left_reg, -1, 1, (int)function->insts[second].imm));
					break;
				}
				if (left_reg >= 0 && right_reg >= 0 && left_reg != destination && right_reg != destination)
				{
					xe_lea32(encoder, destination, encoded_memory(left_reg, right_reg, 1, 0));
					break;
				}
			}
			left = operand(backend, first, SCRATCH_INT0);
			right = immediate ? SCRATCH_INT1 : operand(backend, second, SCRATCH_INT1);
			if (!immediate && right == destination && left != right)
			{
				if (ir_is_commutative((IrOp)inst->op))
				{
					right = left;
					left = destination;
				}
				else
				{
					xe_mov(encoder, size, SCRATCH_INT1, right);
					right = SCRATCH_INT1;
				}
			}
			if (left != destination) xe_mov(encoder, size, destination, left);
			if (inst->op == IR_MUL)
			{
				xe_multiply(encoder, size, destination, right);
			}
			else if (immediate)
			{
				xe_alu_immediate(encoder, operation, size, destination, (int)function->insts[second].imm);
			}
			else
			{
				xe_alu(encoder, operation, size, destination, right);
			}
		}
		break;
	}
	case IR_NEG:
	case IR_NOT:
		left = operand(backend, inst->arg0, SCRATCH_INT0);
		if (left != destination) xe_mov(encoder, size, destination, left);
		xe_unary(encoder, inst->op == IR_NEG, size, destination);
		break;
	case IR_EQ:
	case IR_NE:
	case IR_SLT:
	case IR_SLE:
	case IR_ULT:
	case IR_ULE:
		size = value_size(function, inst->arg0);
		left = operand(backend, inst->arg0, SCRATCH_INT0);
		if (is_immediate(backend, inst->arg1))
		{
			xe_alu_immediate(encoder, XE_CMP, size, left, (int)function->insts[inst->arg1].imm);
		}
		else
		{
			right = operand(backend, inst->arg1, SCRATCH_INT1);
			xe_alu(encoder, XE_CMP, size, left, right);
		}
		xe_set_condition(encoder, compare_condition((IrOp)inst->op), destination);
		xe_extend(encoder, 0, 1, 4, destination, destination);
		break;
	case IR_SHL:
	case IR_SHR:
	case IR_SAR: emit_shift(backend, id); return;
	case IR_SDIV:
	case IR_UDIV:
	case IR_SREM:
	case IR_UREM: emit_divide(backend, id); return;
	case IR_SEXT:
	case IR_ZEXT:
		if (backend->folded_load[id] != IR_NONE)
		{
			xe_extend_memory(encoder, inst->op == IR_SEXT, value_size(function, inst->arg0), size < 4 ? 4 : size,
			                 destination, direct_address(backend, backend->folded_load[id]));
		}
		else
		{
			left = operand(backend, inst->arg0, SCRATCH_INT0);
			xe_extend(encoder, inst->op == IR_SEXT, value_size(function, inst->arg0), size < 4 ? 4 : size, destination,
			          left);
		}
		break;
	case IR_TRUNC:
		left = operand(backend, inst->arg0, SCRATCH_INT0);
		xe_mov(encoder, size < 4 ? size : 4, destination, left);
		break;
	case IR_LOAD: encoded_load(backend, size, destination, direct_address(backend, id)); break;
	case IR_STORE:
	{
		X64Memory memory = direct_address(backend, id);
		/* Complete the address before a spilled/immediate value reuses r11. */
		if (memory.index == SCRATCH_INT1 && !is_float)
		{
			xe_lea(encoder, SCRATCH_INT0, memory);
			memory = encoded_memory(SCRATCH_INT0, -1, 1, 0);
		}
		if (backend->folded[inst->arg1])
		{
			right = SCRATCH_INT1;
			xe_immediate(encoder, size, right, (unsigned long long)function->insts[inst->arg1].imm);
		}
		else
		{
			right = operand(backend, inst->arg1, is_float ? SCRATCH_XMM1 : SCRATCH_INT1);
		}
		encoded_store(backend, size, memory, right);
		return;
	}
	case IR_CALL: emit_call(backend, id); return;
	case IR_MEMCPY:
	case IR_MEMSET: emit_memory_operation(backend, id); return;
	case IR_JUMP:
	{
		int target = inst->target0;
		emit_phi_copies(backend, inst->block, target);
		target = resolve_trampoline(backend, target);
		if (target == next) return;
		if (target == inst->target0 && repeats_test(backend, inst->block, target))
		{
			IrBlock* header = &function->blocks[target];
			int branch = header->instructions.data[header->instructions.count - 1];
			int condition = emit_branch_test(backend, branch);
			direct_branch_jumps(backend, labels, condition, function->insts[branch].target0,
			                    function->insts[branch].target1, next);
			return;
		}
		direct_jump(backend, labels, -1, target);
		return;
	}
	case IR_BRANCH:
	{
		/* Edges out of a branch never carry phi copies: they were split. */
		int condition = emit_branch_test(backend, id);
		direct_branch_jumps(backend, labels, condition, inst->target0, inst->target1, next);
		return;
	}
	case IR_RETURN:
		if (inst->arg0 != IR_NONE)
		{
			int floating_result = ir_type_uses_xmm((IrType)function->insts[inst->arg0].type);
			size = value_size(function, inst->arg0);
			if (!floating_result && backend->folded[inst->arg0])
			{
				emit_move(backend, loc_reg(R_RAX), loc_imm(function->insts[inst->arg0].imm), size < 4 ? 4 : size, 0);
			}
			else
			{
				left = operand(backend, inst->arg0, floating_result ? SCRATCH_XMM0 : SCRATCH_INT0);
				emit_move(backend, loc_reg(floating_result ? R_XMM0 : R_RAX), loc_reg(left), size < 4 ? 4 : size,
				          floating_result);
			}
		}
		if (next != labels->epilogue) direct_jump(backend, labels, -1, labels->epilogue);
		return;
	case IR_UNREACHABLE: xe_trap(encoder); return;
	default:
		diag_error(backend->diagnostics, "ddc.coff.unsupported-instruction", inst->source_offset,
		           "direct COFF: unsupported instruction");
		return;
	}
	finish_define(backend, id, destination);
}

/* Pads the code to a 16-byte boundary with the multi-byte NOPs that decode as
   single instructions. */
static void direct_align_code(StrBuf* text)
{
	static const char* const nops[10] = {"",
	                                     "\x90",
	                                     "\x66\x90",
	                                     "\x0f\x1f\x00",
	                                     "\x0f\x1f\x40\x00",
	                                     "\x0f\x1f\x44\x00\x00",
	                                     "\x66\x0f\x1f\x44\x00\x00",
	                                     "\x0f\x1f\x80\x00\x00\x00\x00",
	                                     "\x0f\x1f\x84\x00\x00\x00\x00\x00",
	                                     "\x66\x0f\x1f\x84\x00\x00\x00\x00\x00"};
	size_t padding = (16 - text->count % 16) % 16;
	while (padding > 0)
	{
		size_t chunk = padding > 9 ? 9 : padding;
		sb_addn(text, nops[chunk], chunk);
		padding -= chunk;
	}
}

static void direct_function(Backend* backend)
{
	IrFunc* function = backend->func;
	X64Encoder* encoder = &backend->encoder;
	StrBuf* text = encoder->bytes;
	StrBuf* unwind = &backend->object->sections[COFF_XDATA - 1];
	StrBuf* pdata = &backend->object->sections[COFF_PDATA - 1];
	Copy copies[4];
	int copy_count = 0;
	int save_offsets[R_COUNT];
	int save_slots[R_COUNT];
	int save_cursor = backend->saves_base;
	int index;
	unsigned int begin;
	int begin_symbol;
	int end_symbol;
	int unwind_symbol;
	int allocation_end;
	int prologue_size;
	int unwind_count;
	DirectLabels labels;
	char name[64];
	if (!direct_supported(backend)) return;
	memset(&labels, 0, sizeof(labels));
	labels.epilogue = function->block_count;
	labels.offsets = (size_t*)xmalloc(((size_t)function->block_count + 1) * sizeof(size_t));
	for (index = 0; index <= function->block_count; index += 1) labels.offsets[index] = (size_t)-1;
	/* int3: a disassembler stays in step, and a run off the end of a function traps. */
	while (text->count % 16 != 0) sb_addch(text, '\xcc');
	begin = (unsigned int)text->count;
	begin_symbol = object_symbol(backend, function->name, COFF_TEXT, begin, !function->is_static, 1);
	memset(save_offsets, 0, sizeof(save_offsets));
	allocation_end = 0;
	unwind_count = 0;
	prologue_size = 0;
	if (!backend->omit_frame)
	{
		xe_push(encoder, R_RBP);
		xe_mov(encoder, 8, R_RBP, R_RSP);
		if (backend->frame_size >= 4096)
		{
			/* __chkstk preserves argument registers and RAX, clobbering only r10/r11 and flags. */
			xe_immediate(encoder, 4, R_RAX, (unsigned int)backend->frame_size);
			xe_call_relative(encoder, 0);
			object_relocation(backend, COFF_TEXT, (unsigned int)text->count - 4,
			                  coff_symbol(backend->object, "__chkstk"), COFF_REL32);
		}
		if (backend->frame_size != 0) xe_alu_immediate(encoder, XE_SUB, 8, R_RSP, backend->frame_size);
		allocation_end = (int)(text->count - begin);
		unwind_count = 1 + (backend->frame_size == 0           ? 0
		                    : backend->frame_size <= 128       ? 1
		                    : backend->frame_size <= 65535 * 8 ? 2
		                                                       : 3);
		for (index = 0; index < R_COUNT; index += 1)
		{
			if (!backend->used_reg[index] || !is_callee_saved(index) || index == R_RBP) continue;
			save_cursor = next_save_offset(save_cursor, index);
			encoded_store(backend, is_xmm(index) ? 16 : 8, encoded_memory(R_RBP, -1, 1, -save_cursor), index);
			save_offsets[index] = (int)(text->count - begin);
			save_slots[index] = save_cursor;
			unwind_count += (backend->frame_size - save_cursor) / (is_xmm(index) ? 16 : 8) <= 65535 ? 2 : 3;
		}
		prologue_size = (int)(text->count - begin);
	}
	if (function->is_variadic)
	{
		for (index = 0; index < 4; index += 1)
		{
			encoded_store(backend, 8, encoded_memory(R_RBP, -1, 1, argument_offset(index)), int_arg_regs[index]);
		}
	}
	for (index = 0; index < backend->order.count; index += 1)
	{
		int id = backend->order.data[index];
		IrInst* inst = &function->insts[id];
		if (inst->op != IR_ARG) break;
		if (inst->imm >= 4 || backend->omitted[id]) continue;
		copies[copy_count].destination = value_location(backend, id);
		copies[copy_count].source = loc_reg(ir_type_is_float((IrType)inst->type) ? xmm_arg_regs[(int)inst->imm]
		                                                                         : int_arg_regs[(int)inst->imm]);
		copies[copy_count].size = value_size(function, id);
		copies[copy_count].is_float = (unsigned char)ir_type_is_float((IrType)inst->type);
		copies[copy_count].done = 0;
		copy_count += 1;
	}
	emit_parallel_copy(backend, copies, copy_count);
	for (index = 0; index < backend->order.count; index += 1)
	{
		int id = backend->order.data[index];
		IrInst* inst = &function->insts[id];
		if (inst->op != IR_ARG) break;
		if (inst->imm < 4 || backend->omitted[id]) continue;
		emit_move(backend, value_location(backend, id), loc_stack(argument_offset((int)inst->imm)),
		          value_size(function, id), ir_type_is_float((IrType)inst->type));
	}
	for (index = 0; index < backend->layout.count; index += 1)
	{
		int block = backend->layout.data[index];
		int next = index + 1 < backend->layout.count ? backend->layout.data[index + 1] : labels.epilogue;
		int cursor;
		if (backend->loop_head[block]) direct_align_code(text);
		labels.offsets[block] = text->count;
		for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1)
		{
			direct_instruction(backend, &labels, function->blocks[block].instructions.data[cursor], next);
		}
	}
	labels.offsets[labels.epilogue] = text->count;
	if (clears_upper_vectors(backend)) emit_vzeroupper(backend);
	if (!backend->omit_frame)
	{
		for (index = 0; index < R_COUNT; index += 1)
		{
			if (save_offsets[index] == 0) continue;
			encoded_load(backend, is_xmm(index) ? 16 : 8, index, encoded_memory(R_RBP, -1, 1, -save_slots[index]));
		}
		if (backend->frame_size != 0) xe_alu_immediate(encoder, XE_ADD, 8, R_RSP, backend->frame_size);
		xe_pop(encoder, R_RBP);
	}
	xe_return(encoder);
	for (index = 0; index < labels.count; index += 1)
	{
		size_t target = labels.offsets[labels.fixups[index].target];
		if (target == (size_t)-1)
		{
			diag_error(backend->diagnostics, "ddc.coff.missing-branch-target", -1,
			           "direct COFF: branch target was not emitted");
		}
		else
		{
			xe_patch_rel32(encoder, labels.fixups[index].offset, target);
		}
	}
	xfree(labels.offsets);
	xfree(labels.fixups);
	if (backend->omit_frame) return;
	snprintf(name, sizeof(name), ".ddc.end.%u", begin);
	end_symbol = object_symbol(backend, name, COFF_TEXT, (unsigned int)text->count, 0, 0);
	object_align(unwind, 4);
	snprintf(name, sizeof(name), ".ddc.unwind.%u", begin);
	unwind_symbol = object_symbol(backend, name, COFF_XDATA, (unsigned int)unwind->count, 0, 0);
	object_integer(unwind, 1, 1);
	object_integer(unwind, (unsigned int)prologue_size, 1);
	object_integer(unwind, (unsigned int)unwind_count, 1);
	object_integer(unwind, 0, 1);
	/* UNWIND_CODE entries are stored in reverse prologue order. rbp is saved,
	   but RSP remains the unwind base; the epilogue adds back the allocation. */
	for (index = R_COUNT - 1; index >= 0; index -= 1)
	{
		int reg = is_xmm(index) ? index - R_XMM0 : index;
		int scale = is_xmm(index) ? 16 : 8;
		unsigned int offset;
		int far_offset;
		if (save_offsets[index] == 0) continue;
		offset = (unsigned int)(backend->frame_size - save_slots[index]);
		far_offset = offset / scale > 65535;
		object_integer(unwind, (unsigned int)save_offsets[index], 1);
		object_integer(unwind, (unsigned int)((reg << 4) | ((is_xmm(index) ? 8 : 4) + far_offset)), 1);
		object_integer(unwind, far_offset ? offset : offset / scale, far_offset ? 4 : 2);
	}
	if (backend->frame_size != 0)
	{
		object_integer(unwind, (unsigned int)allocation_end, 1);
		if (backend->frame_size <= 128)
		{
			object_integer(unwind, (unsigned int)(((backend->frame_size / 8 - 1) << 4) | 2), 1);
		}
		else if (backend->frame_size <= 65535 * 8)
		{
			object_integer(unwind, 1, 1);
			object_integer(unwind, (unsigned int)backend->frame_size / 8, 2);
		}
		else
		{
			object_integer(unwind, 0x11, 1);
			object_integer(unwind, (unsigned int)backend->frame_size, 4);
		}
	}
	object_integer(unwind, 1, 1);
	object_integer(unwind, 0x50, 1);
	object_align(unwind, 4);
	index = (int)pdata->count;
	object_integer(pdata, 0, 8);
	object_integer(pdata, 0, 4);
	object_relocation(backend, COFF_PDATA, (unsigned int)index, begin_symbol, COFF_ADDR32NB);
	object_relocation(backend, COFF_PDATA, (unsigned int)index + 4, end_symbol, COFF_ADDR32NB);
	object_relocation(backend, COFF_PDATA, (unsigned int)index + 8, unwind_symbol, COFF_ADDR32NB);
}

static void generate_function(Backend* backend, IrFunc* function)
{
	int index;

	backend->func = function;
	split_critical_edges(function);
	hoist_arguments(function);
	ir_remove_dead_code(function);
	ir_analyze(function);

	backend->reg_of = (int*)xcalloc((size_t)(function->inst_count > 0 ? function->inst_count : 1), sizeof(int));
	backend->spill_of = (int*)xcalloc((size_t)(function->inst_count > 0 ? function->inst_count : 1), sizeof(int));
	backend->folded = (unsigned char*)xcalloc((size_t)(function->inst_count > 0 ? function->inst_count : 1), 1);
	backend->omitted = (unsigned char*)xcalloc((size_t)(function->inst_count > 0 ? function->inst_count : 1), 1);
	backend->remat = (unsigned char*)xcalloc((size_t)(function->inst_count > 0 ? function->inst_count : 1), 1);
	backend->addresses = (Address*)xcalloc((size_t)(function->inst_count > 0 ? function->inst_count : 1),
	                                       sizeof(Address));
	backend->fused_compare = (int*)xmalloc(sizeof(int) * (size_t)(function->inst_count > 0 ? function->inst_count : 1));
	backend->rotation = (int*)xmalloc(sizeof(int) * (size_t)(function->inst_count > 0 ? function->inst_count : 1));
	backend->folded_load = (int*)xmalloc(sizeof(int) * (size_t)(function->inst_count > 0 ? function->inst_count : 1));
	for (index = 0; index < function->inst_count; index += 1)
	{
		backend->reg_of[index] = -1;
		backend->fused_compare[index] = IR_NONE;
		backend->rotation[index] = IR_NONE;
		backend->folded_load[index] = IR_NONE;
	}
	intvec_init(&backend->wide_clobbers);
	backend->wide = 0;
	for (index = 0; index < function->inst_count; index += 1)
	{
		if (ir_type_size((IrType)function->insts[index].type) > 16) backend->wide = 1;
	}
	backend->clobbers = (IntVec*)xcalloc(R_COUNT, sizeof(IntVec));
	for (index = 0; index < R_COUNT; index += 1) intvec_init(&backend->clobbers[index]);
	memset(backend->used_reg, 0, sizeof(backend->used_reg));
	backend->spill_cursor = 0;

	build_layout(backend);
	select_addresses(backend);
	mark_folded_constants(backend);
	collect_clobbers(backend);
	allocate_registers(backend);
	prune_empty_trampolines(backend);
	mark_loop_heads(backend);
	if (!assign_frame(backend)) goto cleanup;

	if (backend->object != NULL)
	{
		direct_function(backend);
		goto cleanup;
	}

	sb_addf(backend->out, "%s PROC\n", masm_symbol(function->name));
	/* Labels are built from the function's name, so a name near ml64's limit
	   would push them past it: such a function's labels use its short alias. */
	if (masm_name_too_long(function->name))
	{
		snprintf(backend->label_alias, sizeof(backend->label_alias), "%s", masm_symbol(function->name));
		backend->label_prefix = backend->label_alias;
	}
	else
	{
		backend->label_prefix = function->name;
	}
	emit_prologue(backend);
	for (index = 0; index < backend->layout.count; index += 1)
	{
		int block = backend->layout.data[index];
		int cursor;
		if (backend->loop_head[block]) sb_add(backend->out, "ALIGN 16\n");
		sb_addf(backend->out, "__ddc_L%s_%d:\n", backend->label_prefix, block);
		for (cursor = 0; cursor < function->blocks[block].instructions.count; cursor += 1)
		{
			emit_instruction(backend, function->blocks[block].instructions.data[cursor], index);
		}
	}
	emit_epilogue(backend);
	sb_addf(backend->out, "%s ENDP\n\n", masm_symbol(function->name));

cleanup:
	for (index = 0; index < R_COUNT; index += 1) intvec_free(&backend->clobbers[index]);
	xfree(backend->clobbers);
	intvec_free(&backend->wide_clobbers);
	xfree(backend->reg_of);
	xfree(backend->spill_of);
	xfree(backend->folded);
	xfree(backend->omitted);
	xfree(backend->remat);
	xfree(backend->addresses);
	xfree(backend->fused_compare);
	xfree(backend->rotation);
	xfree(backend->folded_load);
	xfree(backend->loop_head);
	backend->loop_head = NULL;
	xfree(backend->trampoline);
	backend->trampoline = NULL;
	xfree(backend->block_start);
	xfree(backend->block_end);
	xfree(backend->slot_offset);
	intvec_free(&backend->order);
	intvec_free(&backend->layout);
}

int x64_generate_object(IrModule* module, TranslationUnit* unit, Diagnostics* diagnostics, StrBuf* out)
{
	CoffObject object;
	Backend backend;
	IrFunc* function;
	Obj* global;
	LinkLibrary* library;
	StrBuf error;
	int ok;
	coff_init(&object);
	memset(&backend, 0, sizeof(backend));
	backend.object = &object;
	backend.unit = unit;
	backend.diagnostics = diagnostics;
	xe_init(&backend.encoder, &object.sections[COFF_TEXT - 1]);
	for (function = module->functions; function != NULL; function = function->next)
	{
		generate_function(&backend, function);
		if (diagnostics->error_count != 0) break;
	}
	for (global = unit->globals; global != NULL && diagnostics->error_count == 0; global = global->next)
	{
		StrBuf* data = &object.sections[COFF_DATA - 1];
		Relocation* relocation;
		unsigned int start;
		int alignment;
		if (global->kind != OBJ_GLOBAL || !global->is_definition) continue;
		alignment = object_alignment(global);
		if (alignment < 1 || alignment > 64)
		{
			diag_error(diagnostics, "ddc.coff.unsupported-alignment", global->offset,
			           "direct COFF: unsupported global alignment");
			break;
		}
		object_align(data, alignment);
		start = (unsigned int)data->count;
		object_symbol(&backend, global->name, COFF_DATA, start, !global->is_static, 0);
		if (global->init_size > 0) sb_addn(data, global->init_bytes, (size_t)global->init_size);
		else sb_addch(data, 0);
		for (relocation = global->relocations; relocation != NULL; relocation = relocation->next)
		{
			int byte_index;
			unsigned long long addend = (unsigned long long)relocation->addend;
			if (relocation->offset < 0 || relocation->offset > global->init_size - 8)
			{
				diag_error(diagnostics, "ddc.coff.invalid-initializer-relocation", global->offset,
				           "direct COFF: invalid initializer relocation");
				break;
			}
			for (byte_index = 0; byte_index < 8; byte_index += 1)
			{
				data->data[start + relocation->offset + byte_index] = (char)(unsigned char)(addend & 255);
				addend >>= 8;
			}
			object_relocation(&backend, COFF_DATA, start + (unsigned int)relocation->offset,
			                  coff_symbol(&object, relocation->symbol), COFF_ADDR64);
		}
	}
	for (library = unit->libraries; library != NULL; library = library->next)
	{
		sb_addf(&object.sections[COFF_DRECTVE - 1], "/DEFAULTLIB:%s ", library->name);
	}
	if (backend.encoder.failed)
		diag_error(diagnostics, "ddc.coff.encoding-failed", -1, "direct COFF: instruction encoding failed");
	sb_init(&error);
	ok = diagnostics->error_count == 0;
	if (ok && !coff_serialize(&object, out, &error))
	{
		diag_error(diagnostics, "ddc.coff.object-write-failed", -1, "direct COFF: %s", error.data);
		ok = 0;
	}
	sb_free(&error);
	coff_free(&object);
	return ok;
}

static int symbol_is_defined(TranslationUnit* unit, const char* name)
{
	Obj* object;
	for (object = unit->globals; object != NULL; object = object->next)
	{
		if (object->name != NULL && strcmp(object->name, name) == 0 && object->is_definition) return 1;
	}
	return 0;
}

static int compare_names(const void* left, const void* right)
{
	return strcmp(*(const char* const*)left, *(const char* const*)right);
}

typedef struct
{
	const char** names;
	int count;
	int capacity;
} NameList;

static void name_add(NameList* list, const char* name)
{
	if (name == NULL) return;
	if (list->count == list->capacity)
	{
		list->capacity = list->capacity != 0 ? list->capacity * 2 : 64;
		list->names = (const char**)xrealloc((void*)list->names, (size_t)list->capacity * sizeof(const char*));
	}
	list->names[list->count] = name;
	list->count += 1;
}

/* The names the generated code and data refer to, sorted and without
   duplicates. A header declares far more than a source uses, and an EXTERN for
   a symbol no library defines fails the link even when nothing refers to it. */
static void referenced_names(IrModule* module, TranslationUnit* unit, NameList* list)
{
	IrFunc* function;
	Obj* object;
	int index;
	int kept = 0;
	for (function = module->functions; function != NULL; function = function->next)
	{
		for (index = 0; index < function->inst_count; index += 1) name_add(list, function->insts[index].symbol);
	}
	for (object = unit->globals; object != NULL; object = object->next)
	{
		Relocation* relocation;
		if (!object->is_definition) continue;
		for (relocation = object->relocations; relocation != NULL; relocation = relocation->next)
		{
			name_add(list, relocation->symbol);
		}
	}
	if (list->count == 0) return;
	qsort((void*)list->names, (size_t)list->count, sizeof(const char*), compare_names);
	for (index = 0; index < list->count; index += 1)
	{
		if (kept > 0 && strcmp(list->names[kept - 1], list->names[index]) == 0) continue;
		list->names[kept] = list->names[index];
		kept += 1;
	}
	list->count = kept;
}

static Obj* declared_symbol(TranslationUnit* unit, const char* name)
{
	Obj* object;
	for (object = unit->globals; object != NULL; object = object->next)
	{
		if (object->name != NULL && strcmp(object->name, name) == 0) return object;
	}
	return NULL;
}

/* An object whose every byte is zero, which can live in _BSS: the image then
   reserves it instead of carrying it, and the assembler is not handed one
   DB per byte. */
static int is_zero_object(Obj* object)
{
	int offset;
	if (object->init_size <= 0 || object->relocations != NULL) return 0;
	for (offset = 0; offset < object->init_size; offset += 1)
	{
		if (object->init_bytes[offset] != 0) return 0;
	}
	return 1;
}

static void emit_object_label(Backend* backend, Obj* object)
{
	if (!object->is_static) sb_addf(backend->out, "PUBLIC %s\n", masm_symbol(object->name));
	sb_addf(backend->out, "ALIGN %d\n", object_alignment(object));
	sb_addf(backend->out, "%s LABEL BYTE\n", masm_symbol(object->name));
}

/* The objects `_DATA` and `_BSS` can align, or the wide vectors they cannot. */
static void emit_objects(Backend* backend, TranslationUnit* unit, int over_aligned)
{
	Obj* object;
	for (object = unit->globals; object != NULL; object = object->next)
	{
		Relocation* relocation;
		int offset = 0;
		if (object->kind != OBJ_GLOBAL || !object->is_definition) continue;
		if (over_aligned != (object_alignment(object) > 16) || (!over_aligned && is_zero_object(object))) continue;
		emit_object_label(backend, object);
		while (offset < object->init_size)
		{
			int is_relocation = 0;
			int data_end = object->init_size;
			for (relocation = object->relocations; relocation != NULL; relocation = relocation->next)
			{
				if (relocation->offset > offset && relocation->offset < data_end)
				{
					data_end = relocation->offset;
				}
				if (relocation->offset != offset) continue;
				if (relocation->addend != 0)
				{
					sb_addf(backend->out, "    DQ %s + %lld\n", masm_symbol(relocation->symbol), relocation->addend);
				}
				else
				{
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
				while (offset < data_end && run < 16)
				{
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

int x64_generate(IrModule* module, TranslationUnit* unit, Diagnostics* diagnostics, StrBuf* out)
{
	Backend backend;
	IrFunc* function;
	Obj* object;
	LinkLibrary* library;
	StrBuf body;
	StrBuf aliases;
	NameList referenced;
	int index;

	memset(&backend, 0, sizeof(backend));
	backend.unit = unit;
	backend.diagnostics = diagnostics;

	sb_init(&body);
	sb_init(&aliases);
	backend.out = &body;
	for (function = module->functions; function != NULL; function = function->next)
	{
		generate_function(&backend, function);
	}

	sb_add(out, "; generated by ddc\n");
	sb_add(out, "OPTION DOTNAME\n");
	sb_add(out, "OPTION CASEMAP:NONE\n");
	/* Only the explicit PUBLIC declarations below export C functions. */
	sb_add(out, "OPTION PROC:PRIVATE\n\n");
	if (backend.needs_stack_probe && !symbol_is_defined(unit, "__chkstk"))
	{
		sb_add(out, "EXTERN __chkstk:PROC\n");
	}

	for (function = module->functions; function != NULL; function = function->next)
	{
		if (!function->is_static) emit_masm_alias(&aliases, function->name, 1);
	}
	for (object = unit->globals; object != NULL; object = object->next)
	{
		if (object->kind == OBJ_GLOBAL && object->is_definition && !object->is_static)
		{
			emit_masm_alias(&aliases, object->name, 1);
		}
	}
	memset(&referenced, 0, sizeof(referenced));
	referenced_names(module, unit, &referenced);
	for (index = 0; index < referenced.count; index += 1)
	{
		const char* name = referenced.names[index];
		if (backend.needs_stack_probe && strcmp(name, "__chkstk") == 0) continue;
		object = declared_symbol(unit, name);
		if (object == NULL || symbol_is_defined(unit, name)) continue;
		sb_addf(out, "EXTERN %s:%s\n", masm_symbol(name), object->kind == OBJ_FUNCTION ? "PROC" : "BYTE");
		emit_masm_alias(&aliases, name, 0);
	}
	xfree((void*)referenced.names);
	for (library = unit->libraries; library != NULL; library = library->next)
	{
		sb_addf(&aliases, "    DB \" /DEFAULTLIB:%s\"\n", library->name);
	}
	sb_add(out, "\n");
	if (aliases.count != 0)
	{
		sb_add(out, ".drectve SEGMENT INFO\n");
		sb_addn(out, aliases.data, aliases.count);
		sb_add(out, ".drectve ENDS\n\n");
	}
	sb_free(&aliases);

	backend.out = out;
	for (object = unit->globals; object != NULL; object = object->next)
	{
		if (object->kind != OBJ_GLOBAL || !object->is_definition || object_alignment(object) <= 16) continue;
		sb_add(out, "_DATA64 SEGMENT ALIGN(64) ALIAS(\".data$z\") 'DATA'\n");
		emit_objects(&backend, unit, 1);
		sb_add(out, "_DATA64 ENDS\n\n");
		break;
	}
	sb_add(out, "_DATA SEGMENT\n");
	emit_objects(&backend, unit, 0);
	{
		for (index = 0; index < backend.float_count; index += 1)
		{
			sb_addf(out, "ALIGN 16\n__ddc_fc%d LABEL BYTE\n", backend.float_pool[index].label);
			if (backend.float_pool[index].size == 4)
			{
				sb_addf(out, "    DD 0%08XH\n", (unsigned int)backend.float_pool[index].bits);
			}
			else
			{
				sb_addf(out, "    DQ 0%016llXH\n", (unsigned long long)backend.float_pool[index].bits);
			}
		}
	}
	sb_add(out, "_DATA ENDS\n\n");
	{
		int any = 0;
		for (object = unit->globals; object != NULL; object = object->next)
		{
			if (object->kind != OBJ_GLOBAL || !object->is_definition || object_alignment(object) > 16 ||
			    !is_zero_object(object))
				continue;
			if (!any) sb_add(out, "_BSS SEGMENT\n");
			any = 1;
			emit_object_label(&backend, object);
			sb_addf(out, "    DB %d DUP(?)\n", object->init_size);
		}
		if (any) sb_add(out, "_BSS ENDS\n\n");
	}

	sb_add(out, "_TEXT SEGMENT\n");
	for (function = module->functions; function != NULL; function = function->next)
	{
		if (!function->is_static)
		{
			sb_addf(out, "PUBLIC %s\n", masm_symbol(function->name));
		}
	}
	sb_addn(out, body.data != NULL ? body.data : "", body.count);
	sb_add(out, "_TEXT ENDS\n\nEND\n");

	sb_free(&body);
	xfree(backend.float_pool);
	return diagnostics->error_count == 0;
}
