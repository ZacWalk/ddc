/* The library interface in include/ddc.h: the whole DOS pipeline, from source
   text supplied by the caller to a linked .COM or .EXE image, with nothing
   touching the file system. ddc's working memory is its own, from util.c; the
   result is one block from the caller's allocator. */
#include <ddc.h>

#include "diag.h"
#include "dos_link.h"
#include "i86.h"
#include "ir.h"
#include "lex.h"
#include "lower.h"
#include "opt.h"
#include "parse.h"
#include "pp.h"
#include "target.h"
#include "util.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

/* ------------------------------------------------------------ errors */

/* Appends text to error's, cut to fit at a character's boundary. */
static void error_append(dd_error* error, size_t* at, const char* text, size_t length)
{
	size_t room = sizeof(error->text) - 1 - *at;
	size_t count = length < room ? length : room;
	while (count > 0 && count < length && ((unsigned char)text[count] & 0xc0u) == 0x80u) count -= 1;
	if (count != 0) memcpy(error->text + *at, text, count);
	*at += count;
	error->text[*at] = '\0';
}

static dd_status fail_text(dd_error* error, dd_status status, const char* text, size_t length)
{
	size_t at = 0;
	if (error == NULL) return status;
	error->status = status;
	error->text[0] = '\0';
	error_append(error, &at, text, length);
	return status;
}

static dd_status fail(dd_error* error, dd_status status, const char* text)
{
	return fail_text(error, status, text, strlen(text));
}

static int line_starts(const char* line, size_t length, const char* prefix)
{
	size_t size = strlen(prefix);
	return length >= size && memcmp(line, prefix, size) == 0;
}

/* The first error in ddc's text diagnostics, without its newline: a line
   naming the severity error, or one of the driver's own "ddc: " lines that is
   not a warning or a note; the first line when there is neither. */
static const char* first_error(const char* text, size_t length, size_t* line_length)
{
	size_t start = 0;
	size_t first_end = length;
	int first = 1;
	while (start < length)
	{
		const char* line = text + start;
		size_t end = start;
		size_t size;
		size_t index;
		while (end < length && text[end] != '\n') end += 1;
		size = end - start;
		if (first)
		{
			first_end = end;
			first = 0;
		}
		if (line_starts(line, size, "ddc: ") && !line_starts(line, size, "ddc: warning:") &&
		    !line_starts(line, size, "ddc: note:") && !line_starts(line, size, "ddc: help:"))
		{
			*line_length = size;
			return line;
		}
		for (index = 0; index + 8 <= size; index += 1)
		{
			if (memcmp(line + index, ": error:", 8) == 0)
			{
				*line_length = size;
				return line;
			}
		}
		start = end + 1;
	}
	*line_length = first_end;
	return text;
}

/* ------------------------------------------------------------ the sources */

/* The first loader failure other than a missing file becomes the compilation's. */
typedef struct
{
	const ddc_sources* sources;
	PtrVec seen;
	dd_status status;
	dd_error error;
} Loader;

static char* loader_read(void* context, const char* path, size_t* length)
{
	Loader* loader = (Loader*)context;
	dd_string name;
	dd_view_u8 bytes;
	dd_error error;
	dd_status status;
	size_t size;
	size_t start = 0;
	size_t end;
	size_t index;
	const unsigned char* data;
	char* copy;
	if (loader->status != DD_OK || loader->sources == NULL || loader->sources->load == NULL) return NULL;
	name.p = (const uint8_t*)path;
	name.len = strlen(path);
	bytes.p = NULL;
	bytes.len = 0;
	error.status = DD_OK;
	error.text[0] = '\0';
	status = loader->sources->load(loader->sources->ctx, &name, &bytes, &error);
	if (status != DD_OK)
	{
		if (status != DD_NOT_FOUND && loader->status == DD_OK)
		{
			size_t at = 0;
			loader->status = status;
			loader->error.status = status;
			loader->error.text[0] = '\0';
			if (error.text[0] != '\0')
			{
				size_t words = 0;
				while (words < sizeof(error.text) && error.text[words] != '\0') words += 1;
				error_append(&loader->error, &at, error.text, words);
			}
			else
			{
				static const char prefix[] = "cannot read '";
				error_append(&loader->error, &at, prefix, sizeof(prefix) - 1);
				error_append(&loader->error, &at, path, name.len);
				error_append(&loader->error, &at, "'", 1);
			}
		}
		return NULL;
	}
	data = (const unsigned char*)bytes.p;
	size = data != NULL ? bytes.len : 0;
	/* A UTF-8 byte order mark is not text, and a DOS editor's Ctrl+Z ends
	   the file. */
	if (size >= 3 && data[0] == 0xef && data[1] == 0xbb && data[2] == 0xbf) start = 3;
	end = size;
	for (index = start; index < size; index += 1)
	{
		if (data[index] == 0x1a)
		{
			end = index;
			break;
		}
	}
	copy = (char*)xmalloc(end - start + 1);
	if (end > start) memcpy(copy, data + start, end - start);
	copy[end - start] = '\0';
	*length = end - start;
	return copy;
}

static int loader_failed(void* context)
{
	return ((Loader*)context)->status != DD_OK;
}

static int loader_identity(void* context, const char* path, unsigned long long* device, unsigned long long* number)
{
	Loader* loader = (Loader*)context;
	size_t length = strlen(path);
	char* name = (char*)xmalloc(length + 1);
	size_t index;
	size_t root = 0;
	size_t used;
	int seen;
	for (index = 0; index <= length; index += 1)
	{
		char c = path[index];
		if (c == '\\') c = '/';
		if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
		name[index] = c;
	}
	if (length >= 2 && name[1] == ':') root = 2;
	if (name[root] == '/')
	{
		root += 1;
		if (root == 1 && name[root] == '/') root += 1;
	}
	used = root;
	index = root;
	while (index < length)
	{
		size_t start;
		size_t count;
		while (name[index] == '/') index += 1;
		start = index;
		while (name[index] != '\0' && name[index] != '/') index += 1;
		count = index - start;
		if (count == 0 || (count == 1 && name[start] == '.')) continue;
		if (used > root) name[used++] = '/';
		memmove(name + used, name + start, count);
		used += count;
	}
	name[used] = '\0';
	for (seen = 0; seen < loader->seen.count; seen += 1)
	{
		if (strcmp((const char*)loader->seen.data[seen], name) == 0) break;
	}
	if (seen == loader->seen.count) ptrvec_push(&loader->seen, name);
	else xfree(name);
	*device = 0;
	*number = (unsigned long long)seen + 1u;
	return 1;
}

/* ------------------------------------------------------------ options */

void ddc_dos_options_init(ddc_dos_options* options)
{
	if (options == NULL) return;
	memset(options, 0, sizeof(*options));
	options->optimisation = 2;
	options->cpu = DDC_CPU_8086;
	options->format = DDC_DOS_COM;
	options->standard = 23;
	options->stack_size = 2048;
}

static I86Cpu cpu_of(const ddc_dos_options* options)
{
	return options->cpu == DDC_CPU_386 ? I86_CPU_386 : I86_CPU_8086;
}

static int view_ok(const dd_view_string* view)
{
	size_t index;
	if ((view->len != 0 && view->p == NULL) || view->len > (size_t)INT_MAX) return 0;
	for (index = 0; index < view->len; index += 1)
	{
		const dd_string* text = &view->p[index];
		if (text->len > (size_t)INT_MAX ||
		    (text->len != 0 && (text->p == NULL || memchr(text->p, '\0', text->len) != NULL)))
			return 0;
	}
	return 1;
}

/* The caller's strings, NUL-terminated for the preprocessor and the driver's
   option parsers. */
typedef struct
{
	char** items;
	int count;
} CStrings;

static void c_strings_make(CStrings* strings, const dd_view_string* view)
{
	int index;
	strings->items = NULL;
	strings->count = 0;
	if (view->len == 0) return;
	strings->items = (char**)xcalloc(view->len, sizeof(char*));
	strings->count = (int)view->len;
	for (index = 0; index < strings->count; index += 1)
	{
		const dd_string* text = &view->p[index];
		char* copy = (char*)xmalloc(text->len + 1);
		if (text->len != 0) memcpy(copy, text->p, text->len);
		copy[text->len] = '\0';
		strings->items[index] = copy;
	}
}

/* ------------------------------------------------------------ compiling */

typedef struct
{
	Arena arena;
	SourceFile file;
	Diagnostics diagnostics;
	TokenStream tokens;
	TokenStream expanded;
	IrModule module;
} UnitState;

typedef struct
{
	int linked;
	Diagnostics diagnostics;
	DosImage image;
} LinkState;

typedef struct
{
	int errors;
	int warnings;
	int missing;  /* a translation unit the sources do not have */
	int no_units; /* nothing to compile */
	int invalid;  /* an argument ddc refuses, such as an ill-formed warning option */
} Counts;

typedef struct
{
	OomJump* previous_oom;
	Loader loader;
	CStrings units;
	CStrings include_dirs;
	CStrings defines;
	CStrings warnings;
	DosObject* objects;
	DosObject** pointers;
	StrBuf text;
	StrBuf json;
	StrBuf ir;
	Counts counts;
	UnitState unit;
	LinkState link;
} CompileState;

static void unit_state_free(UnitState* state)
{
	ir_module_free(&state->module);
	xfree(state->tokens.tokens);
	xfree(state->expanded.tokens);
	diag_free(&state->diagnostics);
	source_file_free(&state->file);
	arena_free(&state->arena);
}

static void append_diagnostics(CompileState* state, Diagnostics* diagnostics)
{
	diag_render(diagnostics, DIAG_FORMAT_TEXT, &state->text);
	diag_render(diagnostics, DIAG_FORMAT_JSON, &state->json);
	state->counts.errors += diagnostics->error_count;
	state->counts.warnings += diagnostics->warning_count;
}

static void input_error(CompileState* state, const char* code, const char* format, const char* detail)
{
	Diagnostics diagnostics;
	diag_init(&diagnostics, NULL);
	diag_error(&diagnostics, code, -1, format, detail);
	append_diagnostics(state, &diagnostics);
	diag_free(&diagnostics);
}

/* One translation unit, from its source to the atoms of a DosObject, with its
   diagnostics added to the text and JSON renderings; with emit_ir, to its
   optimised IR in compile->ir instead. */
static int compile_unit(CompileState* compile, const ddc_dos_options* options, const char* name, DosObject* object)
{
	UnitState* state = &compile->unit;
	TranslationUnit unit;
	LangOptions language;
	PPConfig config;
	PPFiles files;
	char* source;
	size_t length = 0;
	int index;
	int ok = 1;

	source = loader_read(&compile->loader, name, &length);
	if (source == NULL)
	{
		if (!loader_failed(&compile->loader))
		{
			input_error(compile, "ddc.input.not-found", "cannot open '%s'", name);
			compile->counts.missing = 1;
		}
		return 0;
	}
	memset(state, 0, sizeof(*state));
	arena_init(&state->arena);
	source_file_init(&state->file, name, source, length);
	diag_init(&state->diagnostics, &state->file);
	state->diagnostics.suppress_all_warnings = options->suppress_warnings ? 1 : 0;
	for (index = 0; index < compile->warnings.count; index += 1)
	{
		/* warning_options_valid has refused any option this could not apply. */
		(void)diag_apply_warning_option(&state->diagnostics, compile->warnings.items[index]);
	}
	lang_options_defaults(&language);
	language.standard = options->standard == 11 ? LANG_C11 : options->standard == 17 ? LANG_C17 : LANG_C23;
	language.enable_defer = options->defer ? 1 : 0;
	memset(&unit, 0, sizeof(unit));
	ir_module_init(&state->module, &state->arena);

	files.context = &compile->loader;
	files.read = loader_read;
	files.failed = loader_failed;
	files.identity = loader_identity;
	memset(&config, 0, sizeof(config));
	config.includes.paths = (const char**)compile->include_dirs.items;
	config.includes.count = compile->include_dirs.count;
	config.defines = (const char* const*)compile->defines.items;
	config.define_count = compile->defines.count;
	config.files = &files;

	if (ok)
	{
		lex_preprocessing_file(&state->file, &state->diagnostics, &state->arena, &language, &state->tokens);
		ok = pp_run_config(&state->tokens, &state->file, &state->diagnostics, &state->arena, &language, &config,
		                   &state->expanded) &&
		     parse_translation_unit(&state->expanded, &state->diagnostics, &state->arena, &language, &unit) &&
		     lower_translation_unit(&unit, &state->diagnostics, &state->arena, &state->module);
	}
	if (ok)
	{
		OptOptions optimisation;
		OptStats statistics;
		opt_defaults(&optimisation, options->optimisation < 0   ? 0
		                            : options->optimisation > 3 ? 3
		                                                        : (int)options->optimisation);
		memset(&statistics, 0, sizeof(statistics));
		opt_module(&state->module, &optimisation, &statistics);
		if (options->emit_ir) ir_print_module(&state->module, &compile->ir);
		else ok = i86_generate(&state->module, &unit, &state->diagnostics, cpu_of(options), object);
	}

	append_diagnostics(compile, &state->diagnostics);
	if (state->diagnostics.error_count != 0) ok = 0;

	unit_state_free(state);
	return ok;
}

/* Every warning option, checked once before any unit is read, as the command
   line checks them: one that cannot apply is an invalid argument. */
static int warning_options_valid(CompileState* state)
{
	Diagnostics scratch;
	int index;
	int valid = 1;
	diag_init(&scratch, NULL);
	for (index = 0; index < state->warnings.count; index += 1)
	{
		if (!diag_apply_warning_option(&scratch, state->warnings.items[index]))
		{
			input_error(state, "ddc.input.warning-option", "unknown warning option '-W%s'",
			            state->warnings.items[index]);
			valid = 0;
		}
	}
	diag_free(&scratch);
	return valid;
}

static int dos_compile_body(CompileState* state, const dd_view_string* units, const ddc_dos_options* options)
{
	int index;
	int ok = 1;

	c_strings_make(&state->units, units);
	c_strings_make(&state->include_dirs, &options->include_dirs);
	c_strings_make(&state->defines, &options->defines);
	c_strings_make(&state->warnings, &options->warnings);
	if (state->units.count == 0)
	{
		input_error(state, "ddc.input.no-units", "%s", "no input files");
		state->counts.no_units = 1;
		ok = 0;
	}
	else if (!warning_options_valid(state))
	{
		state->counts.invalid = 1;
		ok = 0;
	}
	else
	{
		state->objects = (DosObject*)xcalloc((size_t)state->units.count, sizeof(DosObject));
		state->pointers = (DosObject**)xcalloc((size_t)state->units.count, sizeof(DosObject*));
		for (index = 0; index < state->units.count; index += 1)
		{
			dos_object_init(&state->objects[index]);
			state->pointers[index] = &state->objects[index];
			if (!compile_unit(state, options, state->units.items[index], &state->objects[index])) ok = 0;
			if (loader_failed(&state->loader))
			{
				input_error(state, "ddc.input.read", "%s", state->loader.error.text);
				return 0;
			}
		}
	}

	if (ok && !options->emit_ir)
	{
		DosLinkOptions link_options;
		memset(&state->link, 0, sizeof(state->link));
		diag_init(&state->link.diagnostics, NULL);
		dos_image_init(&state->link.image);
		link_options.stack_size = options->stack_size == 0         ? 2048
		                          : options->stack_size > 0x10000u ? 0x10000
		                                                           : (int)options->stack_size;
		link_options.exe = options->format == DDC_DOS_EXE;
		if (dos_link(state->pointers, state->units.count, &link_options, cpu_of(options), &state->link.diagnostics,
		             &state->link.image))
		{
			state->link.linked = 1;
		}
		else
		{
			ok = 0;
		}
		append_diagnostics(state, &state->link.diagnostics);
	}
	return ok;
}

/* Kept separate from ddc_dos_compile so no automatic variable modified after
   setjmp lives in the frame that calls setjmp (C11 7.13.2.1). */
static int run_dos_compile(CompileState* state, const dd_view_string* units, const ddc_dos_options* options)
{
	OomJump oom;
	state->previous_oom = util_set_oom_handler(&oom);
	if (setjmp(oom.env) != 0) return -1;
	return dos_compile_body(state, units, options);
}

/* ------------------------------------------------------------ the result */

/* What goes into the result block; null and zero for what is not there. */
typedef struct
{
	const DosImage* image;
	const char* text;
	size_t text_size;
	const char* json;
	size_t json_size;
	const char* ir;
	size_t ir_size;
	int error_count;
	int warning_count;
} ResultParts;

static uint32_t u32_of(int value)
{
	return value > 0 ? (uint32_t)value : 0u;
}

static int add_string_size(size_t* total, size_t length)
{
	return dd_add_size(length, 1, &length) && dd_add_size(*total, length, total);
}

/* A string in the block, followed by a zero byte; it keeps its pointer when
   empty, so it may be printed as it is. */
static void put_string(uint8_t* block, size_t* at, const char* text, size_t length, dd_string* out)
{
	if (length != 0) memcpy(block + *at, text, length);
	block[*at + length] = 0;
	out->p = block + *at;
	out->len = length;
	*at += length + 1;
}

static ddc_dos_result* pack_result(const ResultParts* parts, const dd_allocator* alloc)
{
	const DosImage* image = parts->image;
	int function_count = image != NULL && image->function_count > 0 ? image->function_count : 0;
	size_t image_size = image != NULL ? image->image.count : 0;
	size_t functions_at = (sizeof(ddc_dos_result) + 7u) & ~(size_t)7u;
	size_t image_at;
	size_t at;
	size_t total;
	int index;
	uint8_t* block;
	ddc_dos_result* result;
	ddc_function* functions;

	if (!dd_mul_size((size_t)function_count, sizeof(ddc_function), &image_at) ||
	    !dd_add_size(functions_at, image_at, &image_at) || !dd_add_size(image_at, image_size, &total))
	{
		return NULL;
	}
	for (index = 0; index < function_count; index += 1)
	{
		if (!add_string_size(&total, strlen(image->functions[index].name))) return NULL;
	}
	if (!add_string_size(&total, parts->text_size) || !add_string_size(&total, parts->json_size) ||
	    !add_string_size(&total, parts->ir_size))
	{
		return NULL;
	}
	block = (uint8_t*)dd_alloc(alloc, total);
	if (block == NULL) return NULL;
	memset(block, 0, functions_at);
	result = (ddc_dos_result*)(void*)block;
	functions = (ddc_function*)(void*)(block + functions_at);
	result->block_size = total;
	at = image_at + image_size;
	if (image != NULL)
	{
		if (image_size != 0)
		{
			memcpy(block + image_at, image->image.data, image_size);
			result->image.p = block + image_at;
			result->image.len = image_size;
		}
		result->code_size = u32_of(image->code_size);
		result->data_size = u32_of(image->data_size);
		result->bss_size = u32_of(image->bss_size);
		result->stack_top = u32_of(image->stack_top);
		for (index = 0; index < function_count; index += 1)
		{
			const char* name = image->functions[index].name;
			put_string(block, &at, name, strlen(name), &functions[index].name);
			functions[index].address = u32_of(image->functions[index].address);
			functions[index].size = u32_of(image->functions[index].size);
		}
		if (function_count != 0)
		{
			result->functions.p = functions;
			result->functions.len = (size_t)function_count;
		}
	}
	put_string(block, &at, parts->text, parts->text_size, &result->diagnostics);
	put_string(block, &at, parts->json, parts->json_size, &result->diagnostics_json);
	put_string(block, &at, parts->ir, parts->ir_size, &result->ir);
	result->error_count = u32_of(parts->error_count);
	result->warning_count = u32_of(parts->warning_count);
	return result;
}

static dd_status finish(const CompileState* state, const ddc_dos_options* options, int ok, const dd_allocator* alloc,
                        ddc_dos_result** result, dd_error* error)
{
	ResultParts parts;
	dd_status status;
	memset(&parts, 0, sizeof(parts));
	parts.text = state->text.data;
	parts.text_size = state->text.count;
	parts.json = state->json.data;
	parts.json_size = state->json.count;
	if (ok && options->emit_ir)
	{
		parts.ir = state->ir.data;
		parts.ir_size = state->ir.count;
	}
	if (ok && state->link.linked) parts.image = &state->link.image;
	parts.error_count = state->counts.errors;
	parts.warning_count = state->counts.warnings;
	*result = pack_result(&parts, alloc);
	if (*result == NULL) return fail(error, DD_NO_MEMORY, "ddc: the allocator refused the result");

	if (state->loader.status != DD_OK)
	{
		if (error != NULL) memcpy(error, &state->loader.error, sizeof(*error));
		return state->loader.status;
	}
	status = state->counts.no_units || state->counts.invalid ? DD_INVALID_ARGUMENT
	         : state->counts.missing                         ? DD_NOT_FOUND
	         : ok                                            ? DD_OK
	                                                         : DD_MALFORMED;
	if (status != DD_OK)
	{
		size_t length = 0;
		const char* line = first_error((const char*)(*result)->diagnostics.p, (*result)->diagnostics.len, &length);
		fail_text(error, status, line, length);
	}
	return status;
}

static dd_status finish_out_of_memory(const dd_allocator* alloc, ddc_dos_result** result, dd_error* error)
{
	static const char message[] = "ddc: error: out of memory\n";
	static const char json[] = "{\"code\":\"ddc.input.out-of-memory\",\"severity\":\"error\",\"group\":null,"
							   "\"primary\":{\"message\":\"out of memory\"},\"labels\":[],\"notes\":[],\"fixes\":[]}\n";
	ResultParts parts;
	memset(&parts, 0, sizeof(parts));
	parts.text = message;
	parts.text_size = sizeof(message) - 1;
	parts.json = json;
	parts.json_size = sizeof(json) - 1;
	parts.error_count = 1;
	*result = pack_result(&parts, alloc);
	return fail(error, DD_NO_MEMORY, "ddc: error: out of memory");
}

static int compiling;

dd_status ddc_dos_compile(const dd_view_string* units, const ddc_sources* sources, const ddc_dos_options* options,
                          const dd_allocator* alloc, ddc_dos_result** result, dd_error* error)
{
	ddc_dos_options defaults;
	dd_view_string none;
	CompileState state;
	TargetKind previous;
	dd_status status;
	int outcome;

	if (result == NULL)
	{
		return fail(error, DD_INVALID_ARGUMENT, "ddc: a compilation needs an allocator and a place for its result");
	}
	*result = NULL;
	if (alloc == NULL || alloc->alloc == NULL || alloc->free == NULL)
		return fail(error, DD_INVALID_ARGUMENT, "ddc: a compilation needs a complete result allocator");
	if (compiling) return fail(error, DD_INVALID_ARGUMENT, "ddc: recursive compilation is not supported");
	if (options == NULL)
	{
		ddc_dos_options_init(&defaults);
		options = &defaults;
	}
	if (units == NULL)
	{
		none.p = NULL;
		none.len = 0;
		units = &none;
	}
	if (!view_ok(units) || !view_ok(&options->include_dirs) || !view_ok(&options->defines) ||
	    !view_ok(&options->warnings))
	{
		return fail(error, DD_INVALID_ARGUMENT, "ddc: invalid string or list in compilation arguments");
	}
	memset(&state, 0, sizeof(state));
	sb_init(&state.text);
	sb_init(&state.json);
	sb_init(&state.ir);
	state.loader.sources = sources;
	state.loader.status = DD_OK;
	ptrvec_init(&state.loader.seen);
	previous = target_kind();
	target_select(TARGET_DOS);

	compiling = 1;
	util_begin_allocations();
	outcome = run_dos_compile(&state, units, options);
	util_set_oom_handler(state.previous_oom);
	if (outcome < 0) status = finish_out_of_memory(alloc, result, error);
	else status = finish(&state, options, outcome, alloc, result, error);
	util_end_allocations();
	target_select(previous);
	compiling = 0;
	return status;
}

void ddc_dos_result_free(ddc_dos_result* result, const dd_allocator* alloc)
{
	if (result == NULL || alloc == NULL) return;
	dd_free(alloc, result, result->block_size);
}
