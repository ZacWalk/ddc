/* The library interface in include/ddc.h: the whole DOS pipeline, from source
   text supplied by the caller to a linked .COM image, with nothing touching
   the file system. */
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

#include <stdlib.h>
#include <string.h>

/* The caller's sources, as the preprocessor reads files. A file's identity
   for #pragma once is its name, compared without case and with either slash,
   as DOS compares names. */
typedef struct
{
	DdcSources* sources;
	PtrVec seen;
} Loader;

static char* loader_read(void* context, const char* path, size_t* length)
{
	Loader* loader = (Loader*)context;
	const void* bytes = NULL;
	size_t size = 0;
	size_t start = 0;
	size_t end;
	size_t index;
	const unsigned char* data;
	char* copy;
	if (loader->sources == NULL || loader->sources->load == NULL) return NULL;
	if (!loader->sources->load(loader->sources, path, &bytes, &size)) return NULL;
	data = (const unsigned char*)bytes;
	if (data == NULL) size = 0;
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

static int loader_identity(void* context, const char* path, unsigned long long* device, unsigned long long* number)
{
	Loader* loader = (Loader*)context;
	size_t length = strlen(path);
	char* name = (char*)xmalloc(length + 1);
	size_t index;
	int seen;
	for (index = 0; index <= length; index += 1)
	{
		char c = path[index];
		if (c == '\\') c = '/';
		if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
		name[index] = c;
	}
	for (seen = 0; seen < loader->seen.count; seen += 1)
	{
		if (strcmp((const char*)loader->seen.data[seen], name) == 0) break;
	}
	if (seen == loader->seen.count) ptrvec_push(&loader->seen, name);
	else free(name);
	*device = 0;
	*number = (unsigned long long)seen + 1u;
	return 1;
}

void ddc_dos_options_init(DdcDosOptions* options)
{
	if (options == NULL) return;
	memset(options, 0, sizeof(*options));
	options->optimisation = 2;
	options->cpu = DDC_CPU_8086;
	options->format = DDC_DOS_COM;
	options->standard = 23;
	options->stack_size = 2048;
}

static I86Cpu cpu_of(const DdcDosOptions* options)
{
	return options->cpu == DDC_CPU_386 ? I86_CPU_386 : I86_CPU_8086;
}

typedef struct
{
	int active;
	Arena arena;
	SourceFile file;
	Diagnostics diagnostics;
	TokenStream tokens;
	TokenStream expanded;
	IrModule module;
} UnitState;

typedef struct
{
	int active;
	Diagnostics diagnostics;
	DosImage image;
} LinkState;

typedef struct
{
	OomJump* previous_oom;
	Loader loader;
	DosObject* objects;
	DosObject** pointers;
	int object_count;
	StrBuf text;
	StrBuf json;
	StrBuf ir;
	UnitState unit;
	LinkState link;
} CompileState;

static void unit_state_free(UnitState* state)
{
	if (!state->active) return;
	ir_module_free(&state->module);
	free(state->tokens.tokens);
	free(state->expanded.tokens);
	diag_free(&state->diagnostics);
	source_file_free(&state->file);
	arena_free(&state->arena);
	memset(state, 0, sizeof(*state));
}

static void link_state_free(LinkState* state)
{
	if (!state->active) return;
	diag_free(&state->diagnostics);
	dos_image_free(&state->image);
	memset(state, 0, sizeof(*state));
}

static void compile_state_free(CompileState* state)
{
	int index;
	unit_state_free(&state->unit);
	link_state_free(&state->link);
	if (state->objects != NULL)
	{
		for (index = 0; index < state->object_count; index += 1) dos_object_free(&state->objects[index]);
	}
	free(state->objects);
	free(state->pointers);
	for (index = 0; index < state->loader.seen.count; index += 1) free(state->loader.seen.data[index]);
	ptrvec_free(&state->loader.seen);
	sb_free(&state->text);
	sb_free(&state->json);
	sb_free(&state->ir);
	state->objects = NULL;
	state->pointers = NULL;
	state->object_count = 0;
}

/* One translation unit, from its source to the atoms of a DosObject, with its
   diagnostics added to the text and JSON renderings; with emit_ir, to its
   optimised IR in `ir` instead. */
static int compile_unit(const DdcDosOptions* options, Loader* loader, const char* name, DosObject* object, StrBuf* text,
                        StrBuf* json, StrBuf* ir, UnitState* state, DdcDosResult* result)
{
	TranslationUnit unit;
	LangOptions language;
	PPConfig config;
	PPFiles files;
	char* source;
	size_t length = 0;
	int index;
	int ok = 1;

	source = loader_read(loader, name, &length);
	if (source == NULL)
	{
		sb_addf(text, "ddc: cannot open '%s'\n", name);
		sb_addf(json, "ddc: cannot open '%s'\n", name);
		result->error_count += 1;
		return 0;
	}
	memset(state, 0, sizeof(*state));
	state->active = 1;
	arena_init(&state->arena);
	source_file_init(&state->file, name, source, length);
	diag_init(&state->diagnostics, &state->file);
	state->diagnostics.suppress_all_warnings = options->suppress_warnings;
	for (index = 0; index < options->warning_count; index += 1)
	{
		if (!diag_apply_warning_option(&state->diagnostics, options->warnings[index]))
		{
			sb_addf(text, "ddc: unknown warning option '-W%s'\n", options->warnings[index]);
			sb_addf(json, "ddc: unknown warning option '-W%s'\n", options->warnings[index]);
			result->error_count += 1;
			ok = 0;
		}
	}
	lang_options_defaults(&language);
	language.standard = options->standard == 11 ? LANG_C11 : options->standard == 17 ? LANG_C17 : LANG_C23;
	language.enable_defer = options->defer != 0;
	memset(&unit, 0, sizeof(unit));
	ir_module_init(&state->module, &state->arena);

	files.context = loader;
	files.read = loader_read;
	files.identity = loader_identity;
	memset(&config, 0, sizeof(config));
	config.includes.paths = (const char**)options->include_dirs;
	config.includes.count = options->include_dir_count;
	config.defines = options->defines;
	config.define_count = options->define_count;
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
		                                                        : options->optimisation);
		memset(&statistics, 0, sizeof(statistics));
		opt_module(&state->module, &optimisation, &statistics);
		if (options->emit_ir) ir_print_module(&state->module, ir);
		else ok = i86_generate(&state->module, &unit, &state->diagnostics, cpu_of(options), object);
	}

	diag_render(&state->diagnostics, DIAG_FORMAT_TEXT, text);
	diag_render(&state->diagnostics, DIAG_FORMAT_JSON, json);
	result->error_count += state->diagnostics.error_count;
	result->warning_count += state->diagnostics.warning_count;
	if (state->diagnostics.error_count != 0) ok = 0;

	unit_state_free(state);
	return ok;
}

static char* copy_text(const StrBuf* buffer)
{
	char* copy = (char*)xmalloc(buffer->count + 1);
	if (buffer->count > 0) memcpy(copy, buffer->data, buffer->count);
	copy[buffer->count] = '\0';
	return copy;
}

static char* try_copy_literal(const char* text)
{
	size_t length = strlen(text);
	char* copy = (char*)malloc(length + 1);
	if (copy != NULL) memcpy(copy, text, length + 1);
	return copy;
}

/* The function list and its names go in one block, freed together. */
static void copy_functions(const DosImage* image, DdcDosResult* result)
{
	size_t names = 0;
	size_t offset;
	int index;
	char* block;
	DdcFunction* functions;
	for (index = 0; index < image->function_count; index += 1) names += strlen(image->functions[index].name) + 1;
	block = (char*)xmalloc(sizeof(DdcFunction) * (size_t)(image->function_count > 0 ? image->function_count : 1) +
	                       names + 1);
	functions = (DdcFunction*)(void*)block;
	offset = sizeof(DdcFunction) * (size_t)(image->function_count > 0 ? image->function_count : 1);
	for (index = 0; index < image->function_count; index += 1)
	{
		size_t length = strlen(image->functions[index].name) + 1;
		memcpy(block + offset, image->functions[index].name, length);
		functions[index].name = block + offset;
		functions[index].address = image->functions[index].address;
		functions[index].size = image->functions[index].size;
		offset += length;
	}
	result->functions = functions;
	result->function_count = image->function_count;
}

static int dos_compile_body(CompileState* state, const char* const* sources, int source_count,
                            const DdcDosOptions* options, DdcDosResult* result)
{
	int index;
	int ok = 1;

	if (source_count <= 0 || sources == NULL)
	{
		sb_add(&state->text, "ddc: no input files\n");
		sb_add(&state->json, "ddc: no input files\n");
		result->error_count += 1;
		ok = 0;
	}
	else
	{
		state->objects = (DosObject*)xcalloc((size_t)source_count, sizeof(DosObject));
		state->object_count = source_count;
		state->pointers = (DosObject**)xcalloc((size_t)source_count, sizeof(DosObject*));
		for (index = 0; index < source_count; index += 1)
		{
			dos_object_init(&state->objects[index]);
			state->pointers[index] = &state->objects[index];
			if (!compile_unit(options, &state->loader, sources[index], &state->objects[index], &state->text,
			                  &state->json, &state->ir, &state->unit, result))
			{
				ok = 0;
			}
		}
	}

	if (ok && options->emit_ir)
	{
		result->ir = copy_text(&state->ir);
	}
	else if (ok)
	{
		DosLinkOptions link_options;
		memset(&state->link, 0, sizeof(state->link));
		state->link.active = 1;
		diag_init(&state->link.diagnostics, NULL);
		dos_image_init(&state->link.image);
		link_options.stack_size = options->stack_size > 0 ? options->stack_size : 2048;
		link_options.exe = options->format == DDC_DOS_EXE;
		if (dos_link(state->pointers, source_count, &link_options, cpu_of(options), &state->link.diagnostics,
		             &state->link.image))
		{
			result->image = (unsigned char*)xmalloc(state->link.image.image.count > 0 ? state->link.image.image.count
			                                                                          : 1);
			if (state->link.image.image.count > 0)
			{
				memcpy(result->image, state->link.image.image.data, state->link.image.image.count);
			}
			result->image_size = state->link.image.image.count;
			result->code_size = state->link.image.code_size;
			result->data_size = state->link.image.data_size;
			result->bss_size = state->link.image.bss_size;
			result->stack_top = state->link.image.stack_top;
			copy_functions(&state->link.image, result);
		}
		else
		{
			ok = 0;
		}
		diag_render(&state->link.diagnostics, DIAG_FORMAT_TEXT, &state->text);
		diag_render(&state->link.diagnostics, DIAG_FORMAT_JSON, &state->json);
		result->error_count += state->link.diagnostics.error_count;
		link_state_free(&state->link);
	}

	result->diagnostics = copy_text(&state->text);
	result->diagnostics_json = copy_text(&state->json);
	return ok;
}

/* Kept separate from ddc_dos_compile so no automatic variable modified after
   setjmp lives in the frame that calls setjmp (C11 7.13.2.1). */
static int run_dos_compile(CompileState* state, const char* const* sources, int source_count,
                           const DdcDosOptions* options, DdcDosResult* result)
{
	OomJump oom;
	state->previous_oom = util_set_oom_handler(&oom);
	if (setjmp(oom.env) != 0) return -1;
	return dos_compile_body(state, sources, source_count, options, result);
}

int ddc_dos_compile(const char* const* sources, int source_count, DdcSources* files, const DdcDosOptions* options,
                    DdcDosResult* result)
{
	DdcDosOptions defaults;
	CompileState state;
	TargetKind previous;
	int outcome;

	if (result == NULL) return 0;
	memset(result, 0, sizeof(*result));
	if (options == NULL)
	{
		ddc_dos_options_init(&defaults);
		options = &defaults;
	}
	memset(&state, 0, sizeof(state));
	sb_init(&state.text);
	sb_init(&state.json);
	sb_init(&state.ir);
	state.loader.sources = files;
	ptrvec_init(&state.loader.seen);
	previous = target_kind();
	target_select(TARGET_DOS);

	outcome = run_dos_compile(&state, sources, source_count, options, result);
	util_set_oom_handler(state.previous_oom);
	compile_state_free(&state);
	target_select(previous);

	if (outcome < 0)
	{
		ddc_dos_result_free(result);
		result->diagnostics = try_copy_literal("ddc: out of memory\n");
		result->diagnostics_json = try_copy_literal("ddc: out of memory\n");
		result->error_count = 1;
		result->ok = 0;
		return 0;
	}
	result->ok = outcome;
	return outcome;
}

void ddc_dos_result_free(DdcDosResult* result)
{
	if (result == NULL) return;
	free(result->image);
	free((void*)result->functions);
	free(result->diagnostics);
	free(result->diagnostics_json);
	free(result->ir);
	memset(result, 0, sizeof(*result));
}
