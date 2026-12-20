/* Compilation driver: runs the front end, the optimiser and the backend, then
   hands generated assembly to ml64 and link, or emits an opt-in COFF object. */
#include "driver.h"

#include <ddc.h>
#include "ddc_config.h"
#include "diag.h"
#include "ir.h"
#include "lex.h"
#include "lower.h"
#include "opt.h"
#include "parse.h"
#include "pp.h"
#include "util.h"
#include "x64.h"

#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#else
#include <unistd.h>
#endif

void driver_defaults(DriverOptions* options)
{
	memset(options, 0, sizeof(*options));
	options->stage = STAGE_EXECUTABLE;
	options->optimisation = 2;
	lang_options_defaults(&options->language);
}

/* Replaces the extension of `path`, or appends one when there is none. */
static char* with_extension(const char* path, const char* extension)
{
	size_t length = strlen(path);
	size_t cut = length;
	size_t index;
	char* result;
	for (index = length; index > 0; index -= 1)
	{
		char c = path[index - 1];
		if (c == '/' || c == '\\') break;
		if (c == '.')
		{
			cut = index - 1;
			break;
		}
	}
	result = (char*)xmalloc(cut + strlen(extension) + 1);
	memcpy(result, path, cut);
	memcpy(result + cut, extension, strlen(extension) + 1);
	return result;
}

/* Duplicates a NUL terminated string with malloc. */
static char* duplicate(const char* text)
{
	size_t length = strlen(text);
	char* copy = (char*)xmalloc(length + 1);
	memcpy(copy, text, length + 1);
	return copy;
}

/* Do not pass paths through cmd.exe: quoted paths may still contain % or !. */
static int run_command(const char* command, int verbose, int quiet_stdout)
{
	int status;
	if (verbose) fprintf(stderr, "ddc: %s\n", command);
#ifdef _WIN32
	{
		STARTUPINFOW startup;
		PROCESS_INFORMATION process;
		SECURITY_ATTRIBUTES security;
		HANDLE sink = INVALID_HANDLE_VALUE;
		DWORD exit_code = 1;
		wchar_t* mutable_command = wide_from_utf8(command);
		if (mutable_command == NULL)
		{
			fprintf(stderr, "ddc: invalid UTF-8 in tool command\n");
			return 1;
		}
		memset(&startup, 0, sizeof(startup));
		memset(&process, 0, sizeof(process));
		memset(&security, 0, sizeof(security));
		startup.cb = sizeof(startup);
		if (quiet_stdout)
		{
			security.nLength = sizeof(security);
			security.bInheritHandle = TRUE;
			sink = CreateFileW(L"NUL", GENERIC_WRITE, FILE_SHARE_READ | FILE_SHARE_WRITE, &security, OPEN_EXISTING, 0,
			                   NULL);
			if (sink == INVALID_HANDLE_VALUE)
			{
				fprintf(stderr, "ddc: cannot redirect tool output (Windows error %lu)\n",
				        (unsigned long)GetLastError());
				free(mutable_command);
				return 1;
			}
			startup.dwFlags = STARTF_USESTDHANDLES;
			startup.hStdInput = GetStdHandle(STD_INPUT_HANDLE);
			startup.hStdOutput = sink;
			startup.hStdError = GetStdHandle(STD_ERROR_HANDLE);
		}
		if (!CreateProcessW(NULL, mutable_command, NULL, NULL, TRUE, 0, NULL, NULL, &startup, &process))
		{
			fprintf(stderr, "ddc: cannot start tool (Windows error %lu)\n", (unsigned long)GetLastError());
			status = 1;
		}
		else
		{
			if (WaitForSingleObject(process.hProcess, INFINITE) != WAIT_OBJECT_0 ||
			    !GetExitCodeProcess(process.hProcess, &exit_code))
			{
				fprintf(stderr, "ddc: cannot obtain tool exit status (Windows error %lu)\n",
				        (unsigned long)GetLastError());
				exit_code = 1;
			}
			status = (int)exit_code;
			CloseHandle(process.hThread);
			CloseHandle(process.hProcess);
		}
		if (sink != INVALID_HANDLE_VALUE) CloseHandle(sink);
		free(mutable_command);
	}
#else
	{
		StrBuf shell;
		sb_init(&shell);
		sb_add(&shell, command);
		if (quiet_stdout) sb_add(&shell, " >/dev/null");
		/* NOLINTNEXTLINE(bugprone-command-processor): the shell only redirects; append_quoted quotes each argument */
		status = system(shell.data);
		sb_free(&shell);
	}
#endif
	return status;
}

static void append_quoted(StrBuf* buffer, const char* text)
{
#ifdef _WIN32
	sb_add(buffer, "\"");
	while (*text != '\0')
	{
		size_t slashes = 0;
		while (*text == '\\')
		{
			slashes += 1;
			text += 1;
		}
		if (*text == '"' || *text == '\0') slashes *= 2;
		while (slashes > 0)
		{
			sb_addch(buffer, '\\');
			slashes -= 1;
		}
		if (*text == '\0') break;
		if (*text == '"') sb_addch(buffer, '\\');
		sb_addch(buffer, *text++);
	}
	sb_add(buffer, "\"");
#else
	sb_addch(buffer, '\'');
	while (*text != '\0')
	{
		if (*text == '\'') sb_add(buffer, "'\\''");
		else sb_addch(buffer, *text);
		text += 1;
	}
	sb_addch(buffer, '\'');
#endif
}

static int assemble(const char* assembly_path, const char* object_path, int verbose)
{
	StrBuf command;
	int status;
	sb_init(&command);
	append_quoted(&command, DDC_ML64_PATH[0] != '\0' ? DDC_ML64_PATH : "ml64.exe");
	sb_add(&command, " /nologo /c /Fo");
	append_quoted(&command, object_path);
	sb_add(&command, " ");
	append_quoted(&command, assembly_path);
	status = run_command(command.data, verbose, !verbose);
	sb_free(&command);
	return status;
}

static int link_executable(const char** objects, int count, const char* executable_path, int verbose)
{
	StrBuf command;
	int status;
	int index;
	const char* libs = DDC_LIB_PATHS;
	sb_init(&command);
	append_quoted(&command, DDC_LINK_PATH[0] != '\0' ? DDC_LINK_PATH : "link.exe");
	sb_add(&command, " /nologo /incremental:no /subsystem:console /defaultlib:libcmt /defaultlib:libucrt");
	sb_add(&command, " /defaultlib:libvcruntime /defaultlib:kernel32 /defaultlib:legacy_stdio_definitions");
	sb_add(&command, " /out:");
	append_quoted(&command, executable_path);
	for (index = 0; index < count; index += 1)
	{
		sb_add(&command, " ");
		append_quoted(&command, objects[index]);
	}

	/* Library search paths recorded by CMake, separated by ';'. */
	while (libs != NULL && *libs != '\0')
	{
		const char* separator = strchr(libs, ';');
		size_t length = separator != NULL ? (size_t)(separator - libs) : strlen(libs);
		if (length > 0)
		{
			char* entry = (char*)xmalloc(length + 1);
			memcpy(entry, libs, length);
			entry[length] = '\0';
			sb_add(&command, " /LIBPATH:");
			append_quoted(&command, entry);
			free(entry);
		}
		libs = separator != NULL ? separator + 1 : NULL;
	}
	status = run_command(command.data, verbose, 0);
	sb_free(&command);
	return status;
}

static int compile_source(const DriverOptions* options, const char* input, const char* assembly_path,
                          const char* object_path)
{
	Arena arena;
	SourceFile file;
	Diagnostics diagnostics;
	TokenStream tokens;
	TranslationUnit unit;
	IrModule module;
	StrBuf assembly;
	char* text;
	size_t length = 0;
	int status = 0;

	text = read_entire_file(input, &length);
	if (text == NULL)
	{
		fprintf(stderr, "ddc: cannot open '%s'\n", input);
		return 2;
	}

	arena_init(&arena);
	ir_module_init(&module, &arena);
	source_file_init(&file, input, text, length);
	diag_init(&diagnostics, &file);
	diag_set_format(&diagnostics, options->diagnostics_json ? DIAG_FORMAT_JSON : DIAG_FORMAT_TEXT);
	diagnostics.suppress_all_warnings = options->suppress_warnings;
	{
		int index;
		for (index = 0; index < options->warning_option_count; index += 1)
		{
			if (!diag_apply_warning_option(&diagnostics, options->warning_options[index]))
			{
				fprintf(stderr, "ddc: unknown warning option '-W%s'\n", options->warning_options[index]);
				diag_free(&diagnostics);
				source_file_free(&file);
				arena_free(&arena);
				return 2;
			}
		}
	}
	memset(&unit, 0, sizeof(unit));
	memset(&tokens, 0, sizeof(tokens));
	sb_init(&assembly);

	/* Lexing still produces a complete token stream on errors. Process #line
	   directives before reporting those errors so their locations are mapped. */
	lex_preprocessing_file(&file, &diagnostics, &arena, &options->language, &tokens);
	{
		PPConfig config;
		TokenStream expanded;
		memset(&config, 0, sizeof(config));
		config.includes.paths = options->include_paths;
		config.includes.count = options->include_path_count;
		config.defines = options->defines;
		config.define_count = options->define_count;
		memset(&expanded, 0, sizeof(expanded));
		if (!pp_run_config(&tokens, &file, &diagnostics, &arena, &options->language, &config, &expanded))
		{
			free(expanded.tokens);
			status = 1;
			goto cleanup;
		}
		free(tokens.tokens);
		tokens = expanded;
	}
	if (!parse_translation_unit(&tokens, &diagnostics, &arena, &options->language, &unit))
	{
		status = 1;
		goto cleanup;
	}
	if (options->emit_ast)
	{
		Obj* object;
		for (object = unit.globals; object != NULL; object = object->next)
		{
			if (object->is_string_literal) continue;
			printf("%s %s : %s%s\n", object->kind == OBJ_FUNCTION ? "function" : "object",
			       object->name != NULL ? object->name : "<anonymous>", type_to_string(&arena, object->type),
			       object->is_definition ? " (defined)" : "");
		}
		if (!options->emit_ir) goto cleanup;
	}

	if (!lower_translation_unit(&unit, &diagnostics, &arena, &module))
	{
		status = 1;
		goto cleanup;
	}

	{
		OptOptions optimisation;
		OptStats statistics;
		opt_defaults(&optimisation, options->optimisation);
		if (options->enable_sse2 && options->optimisation >= 2) optimisation.vectorize_sse2 = 1;
		memset(&statistics, 0, sizeof(statistics));
		opt_module(&module, &optimisation, &statistics);
		if (options->show_optimiser_stats && optimisation.level > 0)
		{
			printf("optimiser: %d function(s), %d e-graph nodes in %d class(es), %d saturation "
			       "round(s), %d fully saturated\n",
			       statistics.functions, statistics.egraph_nodes, statistics.egraph_classes, statistics.iterations,
			       statistics.saturated);
			printf("optimiser: instructions %d -> %d, modelled cost %lld -> %lld\n", statistics.instructions_before,
			       statistics.instructions_after, statistics.cost_before, statistics.cost_after);
		}
	}

	if (options->emit_ir)
	{
		StrBuf dump;
		sb_init(&dump);
		ir_print_module(&module, &dump);
		if (dump.data != NULL) fputs(dump.data, stdout);
		sb_free(&dump);
		goto cleanup;
	}

	if (options->direct_coff)
	{
		if (options->stage == STAGE_ASSEMBLY)
		{
			fprintf(stderr, "ddc: --direct-coff cannot be combined with -S\n");
			status = 2;
			goto cleanup;
		}
		if (!x64_generate_object(&module, &unit, &diagnostics, &assembly))
		{
			status = 1;
			goto cleanup;
		}
		if (!write_entire_file(object_path, assembly.data, assembly.count))
		{
			fprintf(stderr, "ddc: cannot write '%s'\n", object_path);
			status = 2;
			goto cleanup;
		}
		if (options->verbose) fprintf(stderr, "ddc: wrote direct COFF object '%s'\n", object_path);
		goto cleanup;
	}

	if (!x64_generate(&module, &unit, &diagnostics, &assembly))
	{
		status = 1;
		goto cleanup;
	}

	if (!write_entire_file(assembly_path, assembly.data != NULL ? assembly.data : "", assembly.count))
	{
		fprintf(stderr, "ddc: cannot write '%s'\n", assembly_path);
		status = 2;
		goto cleanup;
	}
	if (options->stage == STAGE_ASSEMBLY) goto cleanup;

	if (assemble(assembly_path, object_path, options->verbose) != 0)
	{
		/* ml64 writes its errors to standard output, which is discarded
		   without -v, and the .asm is deleted without --save-temps, so say
		   how to see what went wrong. */
		fprintf(stderr, "ddc: assembler failed on '%s'%s\n", assembly_path,
		        options->verbose ? ""
		                         : " (-v shows the assembler's messages, --save-temps keeps the "
		                           "file)");
		status = 3;
		goto cleanup;
	}
cleanup:
	ir_module_free(&module);
	sb_free(&assembly);
	free(tokens.tokens);
	diag_flush(&diagnostics, stderr);
	diag_free(&diagnostics);
	source_file_free(&file);
	arena_free(&arena);
	return status;
}

typedef struct
{
	char* path;
	int owned;
	int keep;
} TemporaryFile;

typedef struct
{
	const char* const* inputs;
	int input_count;
	char** outputs;
	int output_count;
	PtrVec temporaries;
	unsigned int serial;
} DriverFiles;

static char* absolute_path(const char* path)
{
#ifdef _WIN32
	wchar_t* wide = wide_from_utf8(path);
	wchar_t* full;
	DWORD capacity;
	DWORD length;
	char* result = NULL;
	if (wide == NULL) return NULL;
	capacity = GetFullPathNameW(wide, 0, NULL, NULL);
	if (capacity != 0)
	{
		full = (wchar_t*)xcalloc((size_t)capacity, sizeof(wchar_t));
		length = GetFullPathNameW(wide, capacity, full, NULL);
		if (length != 0 && length < capacity) result = utf8_from_wide(full);
		xfree(full);
	}
	xfree(wide);
	return result;
#else
	char* result;
	char* cursor;
	size_t used = 1;
	StrBuf joined;
	sb_init(&joined);
	if (path[0] != '/')
	{
		size_t capacity = 256;
		char* directory = (char*)xmalloc(capacity);
		while (getcwd(directory, capacity) == NULL)
		{
			/* NOLINTNEXTLINE(clang-analyzer-unix.Errno): xmalloc never returns null, so getcwd failed */
			if (errno != ERANGE)
			{
				free(directory);
				return NULL;
			}
			capacity *= 2;
			directory = (char*)xrealloc(directory, capacity);
		}
		sb_add(&joined, directory);
		sb_addch(&joined, '/');
		free(directory);
	}
	sb_add(&joined, path);
	result = (char*)xmalloc(joined.count + 2);
	result[0] = '/';
	cursor = joined.data;
	while (*cursor != '\0')
	{
		const char* start;
		size_t length;
		while (*cursor == '/') cursor += 1;
		start = cursor;
		while (*cursor != '/' && *cursor != '\0') cursor += 1;
		length = (size_t)(cursor - start);
		if (length == 0 || (length == 1 && start[0] == '.')) continue;
		if (length == 2 && start[0] == '.' && start[1] == '.')
		{
			while (used > 1 && result[used - 1] != '/') used -= 1;
			if (used > 1) used -= 1;
			continue;
		}
		if (used > 1) result[used++] = '/';
		memcpy(result + used, start, length);
		used += length;
	}
	result[used] = '\0';
	sb_free(&joined);
	return result;
#endif
}

/* Existing-file identity also catches hard links, symlinks and Windows aliases. */
static int same_path(const char* left, const char* right)
{
	char* absolute_left;
	char* absolute_right;
	unsigned long long left_device;
	unsigned long long left_number;
	unsigned long long right_device;
	unsigned long long right_number;
	int equal = 0;
	if (read_file_identity(left, &left_device, &left_number) && read_file_identity(right, &right_device, &right_number))
	{
		equal = left_device == right_device && left_number == right_number;
	}
	if (equal) return 1;
	absolute_left = absolute_path(left);
	absolute_right = absolute_path(right);
	if (absolute_left == NULL || absolute_right == NULL) equal = 1;
#ifdef _WIN32
	else
	{
		wchar_t* l = wide_from_utf8(absolute_left);
		wchar_t* r = wide_from_utf8(absolute_right);
		equal = l == NULL || r == NULL || CompareStringOrdinal(l, -1, r, -1, TRUE) == CSTR_EQUAL;
		xfree(l);
		xfree(r);
	}
#else
	else equal = strcmp(absolute_left, absolute_right) == 0;
#endif
	free(absolute_left);
	free(absolute_right);
	return equal;
}

static int output_is_safe(const DriverFiles* files, int index)
{
	int other;
	for (other = 0; other < files->input_count; other += 1)
	{
		if (same_path(files->outputs[index], files->inputs[other]))
		{
			fprintf(stderr, "ddc: output '%s' would overwrite input '%s'\n", files->outputs[index],
			        files->inputs[other]);
			return 0;
		}
	}
	for (other = 0; other < index; other += 1)
	{
		if (same_path(files->outputs[index], files->outputs[other]))
		{
			fprintf(stderr, "ddc: inputs would share output '%s'\n", files->outputs[index]);
			return 0;
		}
	}
	return 1;
}

static int reserved_path(const DriverFiles* files, const char* path)
{
	int index;
	for (index = 0; index < files->input_count; index += 1)
	{
		if (same_path(path, files->inputs[index])) return 1;
	}
	for (index = 0; index < files->output_count; index += 1)
	{
		if (same_path(path, files->outputs[index])) return 1;
	}
	return 0;
}

/* Reserve beside the requested path, never truncating a pre-existing file. */
static TemporaryFile* temporary_file(DriverFiles* files, const char* preferred, const char* extension, int keep)
{
	int attempt;
	for (attempt = 0; attempt < 10000; attempt += 1)
	{
		char* path;
		int created;
		if (attempt == 0)
		{
			path = duplicate(preferred);
		}
		else
		{
			StrBuf suffix;
			sb_init(&suffix);
			files->serial += 1;
			sb_addf(&suffix, ".ddc.%u%s", files->serial, extension);
			path = with_extension(preferred, suffix.data);
			sb_free(&suffix);
		}
		if (reserved_path(files, path))
		{
			free(path);
			continue;
		}
#ifdef _WIN32
		{
			wchar_t* wide = wide_from_utf8(path);
			HANDLE handle = wide == NULL
			                    ? INVALID_HANDLE_VALUE
			                    : CreateFileW(wide, GENERIC_WRITE, 0, NULL, CREATE_NEW, FILE_ATTRIBUTE_NORMAL, NULL);
			DWORD error = wide == NULL ? ERROR_INVALID_NAME : GetLastError();
			xfree(wide);
			created = handle != INVALID_HANDLE_VALUE;
			if (created) CloseHandle(handle);
			else if (error != ERROR_FILE_EXISTS && error != ERROR_ALREADY_EXISTS)
			{
				fprintf(stderr, "ddc: cannot create temporary '%s'\n", path);
				free(path);
				return NULL;
			}
		}
#else
		{
			FILE* file = fopen(path, "wbx");
			created = file != NULL;
			if (created) fclose(file);
			else if (errno != EEXIST)
			{
				fprintf(stderr, "ddc: cannot create temporary '%s'\n", path);
				free(path);
				return NULL;
			}
		}
#endif
		if (created)
		{
			TemporaryFile* file = (TemporaryFile*)xmalloc(sizeof(*file));
			file->path = path;
			file->owned = 1;
			file->keep = keep;
			ptrvec_push(&files->temporaries, file);
			return file;
		}
		free(path);
	}
	fprintf(stderr, "ddc: cannot reserve a temporary for '%s'\n", preferred);
	return NULL;
}

static TemporaryFile* temporary_with_extension(DriverFiles* files, const char* base, const char* extension, int keep)
{
	char* preferred = with_extension(base, extension);
	TemporaryFile* file = temporary_file(files, preferred, extension, keep);
	free(preferred);
	return file;
}

static int file_has_content(const char* path)
{
	FILE* check = open_path(path, "rb");
	int nonempty = check != NULL && fgetc(check) != EOF;
	if (check != NULL) fclose(check);
	return nonempty;
}

static int publish_output(TemporaryFile* file, const char* output)
{
	int ok;
	/* NOLINTNEXTLINE(clang-analyzer-core.NullDereference): driver_run refuses -S --direct-coff, which has none */
	if (!file_has_content(file->path))
	{
		fprintf(stderr, "ddc: tool did not produce output '%s'\n", output);
		return 0;
	}
#ifdef _WIN32
	{
		wchar_t* source = wide_from_utf8(file->path);
		wchar_t* destination = wide_from_utf8(output);
		ok = source != NULL && destination != NULL && MoveFileExW(source, destination, MOVEFILE_REPLACE_EXISTING);
		xfree(source);
		xfree(destination);
	}
#else
	ok = rename(file->path, output) == 0;
#endif
	if (!ok)
	{
		fprintf(stderr, "ddc: cannot write '%s'\n", output);
		return 0;
	}
	file->owned = 0;
	return 1;
}

static int is_object_path(const char* path)
{
	const char* extension = strrchr(path, '.');
	char lower[5];
	size_t index;
	size_t length;
	if (extension == NULL) return 0;
	length = strlen(extension);
	if (length != 2 && length != 4) return 0;
	for (index = 0; index <= length; index += 1)
	{
		char c = extension[index];
		lower[index] = c >= 'A' && c <= 'Z' ? (char)(c - 'A' + 'a') : c;
	}
	return strcmp(lower, ".obj") == 0 || strcmp(lower, ".o") == 0;
}

static int clean_temporaries(DriverFiles* files, const DriverOptions* options, int status)
{
	int index;
	for (index = 0; index < files->temporaries.count; index += 1)
	{
		TemporaryFile* file = (TemporaryFile*)files->temporaries.data[index];
		if (file->owned)
		{
			if (options->keep_temporaries && file->keep && file_has_content(file->path))
			{
				if (options->verbose) fprintf(stderr, "ddc: kept temporary '%s'\n", file->path);
			}
			else if (remove_path(file->path) != 0 && errno != ENOENT)
			{
				fprintf(stderr, "ddc: cannot remove temporary '%s': %s\n", file->path, strerror(errno));
				if (status == 0) status = 2;
			}
		}
		xfree(file->path);
		xfree(file);
	}
	ptrvec_free(&files->temporaries);
	return status;
}

/* The DOS target reads its sources through the library interface, from the
   host's files. Each file is read when asked for and kept until the next. */
typedef struct
{
	char* text;
} HostSources;

static dd_status load_host_file(void* context, const dd_string* path, dd_view_u8* bytes, dd_error* error)
{
	HostSources* sources = (HostSources*)context;
	size_t length = 0;
	char* text;
	text = read_entire_file((const char*)path->p, &length);
	if (text == NULL)
	{
		int cause = errno;
		if (cause == ENOENT || cause == ENOTDIR) return DD_NOT_FOUND;
		error->status = cause == ENOMEM ? DD_NO_MEMORY : cause == EACCES ? DD_ACCESS_DENIED : DD_IO;
		snprintf(error->text, sizeof(error->text), "cannot read '%s': %s", (const char*)path->p, strerror(cause));
		return error->status;
	}
	free(sources->text);
	sources->text = text;
	bytes->p = (const uint8_t*)text;
	bytes->len = length;
	return DD_OK;
}

/* The library's result comes from the driver's heap. */
static void* host_alloc(void* context, size_t size)
{
	(void)context;
	return malloc(size);
}

static void host_free(void* context, void* pointer, size_t size)
{
	(void)context;
	(void)size;
	free(pointer);
}

/* The driver's strings as the library takes them; the view points into the
   returned array, which the caller frees. */
static dd_string* host_strings(const char* const* items, int count, dd_view_string* view)
{
	dd_string* strings;
	int index;
	view->p = NULL;
	view->len = 0;
	if (items == NULL || count <= 0) return NULL;
	strings = (dd_string*)xcalloc((size_t)count, sizeof(dd_string));
	for (index = 0; index < count; index += 1)
	{
		strings[index].p = (const uint8_t*)items[index];
		strings[index].len = strlen(items[index]);
	}
	view->p = strings;
	view->len = (size_t)count;
	return strings;
}

static int has_exe_extension(const char* path)
{
	size_t length;
	if (path == NULL) return 0;
	length = strlen(path);
	if (length < 4 || path[length - 4] != '.') return 0;
	return (path[length - 3] == 'e' || path[length - 3] == 'E') &&
	       (path[length - 2] == 'x' || path[length - 2] == 'X') && (path[length - 1] == 'e' || path[length - 1] == 'E');
}

/* --target=dos: compiles and links every input into one .COM or MZ .EXE. */
static int driver_run_dos(const DriverOptions* options)
{
	DriverFiles files;
	HostSources host;
	ddc_sources sources;
	ddc_dos_options dos;
	ddc_dos_result* result = NULL;
	dd_allocator heap;
	dd_error error;
	dd_view_string units;
	dd_string* unit_strings = NULL;
	dd_string* include_strings = NULL;
	dd_string* define_strings = NULL;
	dd_string* warning_strings = NULL;
	dd_status compiled;
	int is_exe;
	int index;
	int status = 2;
	memset(&files, 0, sizeof(files));
	ptrvec_init(&files.temporaries);
	files.inputs = options->input_count > 0 ? options->inputs : &options->input;
	files.input_count = options->input_count > 0 ? options->input_count : options->input != NULL;
	if (files.input_count == 0 || files.inputs == NULL)
	{
		fprintf(stderr, "ddc: no input files\n");
		return 2;
	}
	if (options->stage != STAGE_EXECUTABLE || options->direct_coff || options->emit_ast || options->enable_sse2)
	{
		fprintf(stderr, "ddc: --target=dos produces a linked .COM or .EXE; -c, -S, --direct-coff, --emit-ast and "
		                "-msse2 are not available for it\n");
		return 2;
	}
	if (options->show_optimiser_stats)
	{
		fprintf(stderr, "ddc: --opt-stats is not supported for the DOS target\n");
		return 2;
	}
	if (options->emit_ir && options->output != NULL && files.input_count > 1)
	{
		fprintf(stderr, "ddc: -o with multiple inputs cannot be combined with --emit-ir\n");
		return 2;
	}
	for (index = 0; index < files.input_count; index += 1)
	{
		FILE* input;
		if (is_object_path(files.inputs[index]))
		{
			fprintf(stderr, "ddc: --target=dos links only the C it compiles, not '%s'\n", files.inputs[index]);
			return 2;
		}
		input = open_path(files.inputs[index], "rb");
		if (input == NULL)
		{
			fprintf(stderr, "ddc: cannot open '%s'\n", files.inputs[index]);
			return 2;
		}
		fclose(input);
	}
	is_exe = options->dos_format == 2 ? 1 : options->dos_format == 1 ? 0 : has_exe_extension(options->output);
	files.output_count = 1;
	files.outputs = (char**)xcalloc(1, sizeof(char*));
	files.outputs[0] = options->output != NULL ? duplicate(options->output)
	                                           : with_extension(files.inputs[0], is_exe ? ".exe" : ".com");
	if (!options->emit_ir && !output_is_safe(&files, 0)) goto cleanup;

	ddc_dos_options_init(&dos);
	unit_strings = host_strings(files.inputs, files.input_count, &units);
	include_strings = host_strings(options->include_paths, options->include_path_count, &dos.include_dirs);
	define_strings = host_strings(options->defines, options->define_count, &dos.defines);
	warning_strings = host_strings(options->warning_options, options->warning_option_count, &dos.warnings);
	dos.suppress_warnings = options->suppress_warnings != 0;
	dos.optimisation = options->optimisation;
	dos.cpu = options->cpu_386 ? DDC_CPU_386 : DDC_CPU_8086;
	dos.format = is_exe ? DDC_DOS_EXE : DDC_DOS_COM;
	dos.standard = options->language.standard == LANG_C11 ? 11 : options->language.standard == LANG_C17 ? 17 : 23;
	dos.defer = options->language.enable_defer != 0;
	if (options->stack_size > 0) dos.stack_size = (uint32_t)options->stack_size;
	dos.emit_ir = options->emit_ir != 0;
	host.text = NULL;
	sources.load = load_host_file;
	sources.ctx = &host;
	heap.alloc = host_alloc;
	heap.free = host_free;
	heap.ctx = NULL;
	error.status = DD_OK;
	error.text[0] = '\0';
	compiled = ddc_dos_compile(&units, &sources, &dos, &heap, &result, &error);
	free(host.text);
	if (result == NULL)
	{
		fprintf(stderr, "%s\n", error.text);
		status = 1;
		goto cleanup;
	}
	fputs(options->diagnostics_json ? (const char*)result->diagnostics_json.p : (const char*)result->diagnostics.p,
	      stderr);
	fflush(stderr);
	if (compiled != DD_OK)
	{
		status = 1;
	}
	else if (options->emit_ir)
	{
		fputs((const char*)result->ir.p, stdout);
		status = 0;
	}
	else
	{
		TemporaryFile* image = temporary_with_extension(&files, files.outputs[0], ".ddc.dos", 0);
		if (image != NULL && !write_entire_file(image->path, (const char*)result->image.p, result->image.len))
			fprintf(stderr, "ddc: cannot write '%s'\n", files.outputs[0]);
		else if (image != NULL && output_is_safe(&files, 0) && publish_output(image, files.outputs[0])) status = 0;
		if (status == 0 && options->show_map)
		{
			printf("%s: %d bytes: %d of code, %d of data; %d zeroed above, stack from %04Xh\n", files.outputs[0],
			       (int)result->image.len, (int)result->code_size, (int)result->data_size, (int)result->bss_size,
			       (unsigned int)result->stack_top);
			for (index = 0; index < (int)result->functions.len; index += 1)
			{
				const ddc_function* function = &result->functions.p[index];
				printf("  %04Xh %6d  %s\n", (unsigned int)function->address, (int)function->size,
				       (const char*)function->name.p);
			}
		}
	}
	ddc_dos_result_free(result, &heap);
cleanup:
	free(unit_strings);
	free(include_strings);
	free(define_strings);
	free(warning_strings);
	free(files.outputs[0]);
	free(files.outputs);
	return clean_temporaries(&files, options, status);
}

int driver_run(const DriverOptions* options)
{
	DriverFiles files;
	const char** objects;
	Diagnostics warning_check;
	/* --emit-ast and --emit-ir print to standard output and write no file. */
	int printing = options->emit_ast || options->emit_ir;
	int linking = options->stage == STAGE_EXECUTABLE && !printing;
	int status = 2;
	int index;
	diag_init(&warning_check, NULL);
	for (index = 0; index < options->warning_option_count; index += 1)
	{
		if (!diag_apply_warning_option(&warning_check, options->warning_options[index]))
		{
			fprintf(stderr, "ddc: unknown warning option '-W%s'\n", options->warning_options[index]);
			diag_free(&warning_check);
			return 2;
		}
	}
	diag_free(&warning_check);
	if (options->target_dos) return driver_run_dos(options);
	memset(&files, 0, sizeof(files));
	ptrvec_init(&files.temporaries);
	files.inputs = options->input_count > 0 ? options->inputs : &options->input;
	files.input_count = options->input_count > 0 ? options->input_count : options->input != NULL;
	if (files.input_count == 0 || files.inputs == NULL)
	{
		fprintf(stderr, "ddc: no input files\n");
		return 2;
	}
	if (options->direct_coff && options->stage == STAGE_ASSEMBLY)
	{
		fprintf(stderr, "ddc: --direct-coff cannot be combined with -S\n");
		return 2;
	}
	if (!linking && options->output != NULL && files.input_count > 1)
	{
		fprintf(stderr, "ddc: -o with multiple inputs cannot be combined with -c, -S, --emit-ast or --emit-ir\n");
		return 2;
	}
	files.output_count = printing ? 0 : linking ? 1 : files.input_count;
	files.outputs = (char**)xcalloc((size_t)files.output_count, sizeof(char*));
	objects = (const char**)xcalloc((size_t)files.input_count, sizeof(char*));
	for (index = 0; index < files.output_count; index += 1)
	{
		const char* extension = linking ? ".exe" : options->stage == STAGE_ASSEMBLY ? ".asm" : ".obj";
		files.outputs[index] = options->output != NULL ? duplicate(options->output)
		                                               : with_extension(files.inputs[index], extension);
	}
	for (index = 0; index < files.input_count; index += 1)
	{
		FILE* input;
		if (is_object_path(files.inputs[index]) && !linking)
		{
			fprintf(stderr, "ddc: object input '%s' requires linking (no -c, -S, --emit-ast or --emit-ir)\n",
			        files.inputs[index]);
			goto cleanup;
		}
		input = open_path(files.inputs[index], "rb");
		if (input == NULL)
		{
			fprintf(stderr, "ddc: cannot open '%s'\n", files.inputs[index]);
			goto cleanup;
		}
		fclose(input);
	}
	for (index = 0; index < files.output_count; index += 1)
	{
		if (!output_is_safe(&files, index)) goto cleanup;
	}
	for (index = 0; index < files.input_count; index += 1)
	{
		TemporaryFile* assembly = NULL;
		TemporaryFile* object = NULL;
		if (is_object_path(files.inputs[index]))
		{
			objects[index] = files.inputs[index];
			continue;
		}
		if (!printing)
		{
			if (!options->direct_coff)
			{
				const char* base = options->stage == STAGE_ASSEMBLY ? files.outputs[index] : files.inputs[index];
				assembly = temporary_with_extension(&files, base, ".ddc.asm", options->stage != STAGE_ASSEMBLY);
				if (assembly == NULL) goto cleanup;
			}
			if (options->stage != STAGE_ASSEMBLY)
			{
				const char* base = linking ? files.inputs[index] : files.outputs[index];
				object = temporary_with_extension(&files, base, ".obj", linking);
				if (object == NULL) goto cleanup;
				objects[index] = object->path;
			}
		}
		status = compile_source(options, files.inputs[index], assembly != NULL ? assembly->path : NULL,
		                        object != NULL ? object->path : NULL);
		if (status != 0) goto cleanup;
		status = 2;
		if (!linking && !printing)
		{
			TemporaryFile* output = options->stage == STAGE_ASSEMBLY ? assembly : object;
			if (!output_is_safe(&files, index) || !publish_output(output, files.outputs[index]))
			{
				goto cleanup;
			}
		}
	}
	if (linking)
	{
		TemporaryFile* executable = temporary_with_extension(&files, files.outputs[0], ".ddc.exe", 0);
		if (executable == NULL) goto cleanup;
		if (link_executable(objects, files.input_count, executable->path, options->verbose) != 0)
		{
			fprintf(stderr, "ddc: linker failed\n");
			status = 4;
			goto cleanup;
		}
		if (!output_is_safe(&files, 0) || !publish_output(executable, files.outputs[0])) goto cleanup;
	}
	status = 0;
cleanup:
	status = clean_temporaries(&files, options, status);
	for (index = 0; index < files.output_count; index += 1) free(files.outputs[index]);
	free(files.outputs);
	free(objects);
	return status;
}
