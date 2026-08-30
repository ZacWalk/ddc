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
	memset(options, 0, sizeof(*options));
	options->optimisation = 2;
	options->cpu = DDC_CPU_8086;
	options->standard = 23;
	options->stack_size = 2048;
}

static I86Cpu cpu_of(const DdcDosOptions* options)
{
	return options->cpu == DDC_CPU_386 ? I86_CPU_386 : I86_CPU_8086;
}

/* One translation unit, from its source to the atoms of a DosObject, with its
   diagnostics added to the text and JSON renderings; with emit_ir, to its
   optimised IR in `ir` instead. */
static int compile_unit(const DdcDosOptions* options, Loader* loader, const char* name, DosObject* object, StrBuf* text,
                        StrBuf* json, StrBuf* ir, DdcDosResult* result)
{
	Arena arena;
	SourceFile file;
	Diagnostics diagnostics;
	TokenStream tokens;
	TokenStream expanded;
	TranslationUnit unit;
	IrModule module;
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
	arena_init(&arena);
	source_file_init(&file, name, source, length);
	diag_init(&diagnostics, &file);
	diagnostics.suppress_all_warnings = options->suppress_warnings;
	for (index = 0; index < options->warning_count; index += 1)
	{
		if (!diag_apply_warning_option(&diagnostics, options->warnings[index]))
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
	memset(&tokens, 0, sizeof(tokens));
	memset(&expanded, 0, sizeof(expanded));
	memset(&unit, 0, sizeof(unit));
	ir_module_init(&module, &arena);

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
		lex_preprocessing_file(&file, &diagnostics, &arena, &language, &tokens);
		ok = pp_run_config(&tokens, &file, &diagnostics, &arena, &language, &config, &expanded) &&
		     parse_translation_unit(&expanded, &diagnostics, &arena, &language, &unit) &&
		     lower_translation_unit(&unit, &diagnostics, &arena, &module);
	}
	if (ok)
	{
		OptOptions optimisation;
		OptStats statistics;
		opt_defaults(&optimisation, options->optimisation < 0   ? 0
		                            : options->optimisation > 3 ? 3
		                                                        : options->optimisation);
		memset(&statistics, 0, sizeof(statistics));
		opt_module(&module, &optimisation, &statistics);
		if (options->emit_ir) ir_print_module(&module, ir);
		else ok = i86_generate(&module, &unit, &diagnostics, cpu_of(options), object);
	}

	diag_render(&diagnostics, DIAG_FORMAT_TEXT, text);
	diag_render(&diagnostics, DIAG_FORMAT_JSON, json);
	result->error_count += diagnostics.error_count;
	result->warning_count += diagnostics.warning_count;
	if (diagnostics.error_count != 0) ok = 0;

	ir_module_free(&module);
	free(tokens.tokens);
	free(expanded.tokens);
	diag_free(&diagnostics);
	source_file_free(&file);
	arena_free(&arena);
	return ok;
}

static char* copy_text(const StrBuf* buffer)
{
	char* copy = (char*)xmalloc(buffer->count + 1);
	if (buffer->count > 0) memcpy(copy, buffer->data, buffer->count);
	copy[buffer->count] = '\0';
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

int ddc_dos_compile(const char* const* sources, int source_count, DdcSources* files, const DdcDosOptions* options,
                    DdcDosResult* result)
{
	DdcDosOptions defaults;
	Loader loader;
	DosObject* objects;
	DosObject** pointers;
	StrBuf text;
	StrBuf json;
	StrBuf ir;
	TargetKind previous = target_kind();
	int index;
	int ok = 1;

	memset(result, 0, sizeof(*result));
	if (options == NULL)
	{
		ddc_dos_options_init(&defaults);
		options = &defaults;
	}
	sb_init(&text);
	sb_init(&json);
	sb_init(&ir);
	loader.sources = files;
	ptrvec_init(&loader.seen);
	target_select(TARGET_DOS);

	objects = (DosObject*)xcalloc((size_t)(source_count > 0 ? source_count : 1), sizeof(DosObject));
	pointers = (DosObject**)xcalloc((size_t)(source_count > 0 ? source_count : 1), sizeof(DosObject*));
	if (source_count <= 0)
	{
		sb_add(&text, "ddc: no input files\n");
		sb_add(&json, "ddc: no input files\n");
		result->error_count += 1;
		ok = 0;
	}
	for (index = 0; index < source_count; index += 1)
	{
		dos_object_init(&objects[index]);
		pointers[index] = &objects[index];
		if (!compile_unit(options, &loader, sources[index], &objects[index], &text, &json, &ir, result)) ok = 0;
	}

	if (ok && options->emit_ir)
	{
		result->ir = copy_text(&ir);
	}
	else if (ok)
	{
		Diagnostics link;
		DosImage image;
		DosLinkOptions link_options;
		diag_init(&link, NULL);
		dos_image_init(&image);
		link_options.stack_size = options->stack_size > 0 ? options->stack_size : 2048;
		if (dos_link(pointers, source_count, &link_options, cpu_of(options), &link, &image))
		{
			result->image = (unsigned char*)xmalloc(image.image.count > 0 ? image.image.count : 1);
			if (image.image.count > 0) memcpy(result->image, image.image.data, image.image.count);
			result->image_size = image.image.count;
			result->code_size = image.code_size;
			result->data_size = image.data_size;
			result->bss_size = image.bss_size;
			result->stack_top = image.stack_top;
			copy_functions(&image, result);
		}
		else
		{
			ok = 0;
		}
		diag_render(&link, DIAG_FORMAT_TEXT, &text);
		diag_render(&link, DIAG_FORMAT_JSON, &json);
		result->error_count += link.error_count;
		diag_free(&link);
		dos_image_free(&image);
	}

	for (index = 0; index < source_count; index += 1) dos_object_free(&objects[index]);
	free(objects);
	free(pointers);
	for (index = 0; index < loader.seen.count; index += 1) free(loader.seen.data[index]);
	ptrvec_free(&loader.seen);
	result->diagnostics = copy_text(&text);
	result->diagnostics_json = copy_text(&json);
	sb_free(&text);
	sb_free(&json);
	sb_free(&ir);
	target_select(previous);
	result->ok = ok;
	return ok;
}

void ddc_dos_result_free(DdcDosResult* result)
{
	free(result->image);
	free((void*)result->functions);
	free(result->diagnostics);
	free(result->diagnostics_json);
	free(result->ir);
	memset(result, 0, sizeof(*result));
}
