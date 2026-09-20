/* ddc command line entry point. */
#include "ddc_config.h"
#include "driver.h"
#include "util.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static void print_usage(void)
{
	printf("Usage: ddc [options] file.c [file.c ...] [file.obj ...]\n");
	printf("\n");
	printf("Options:\n");
	printf("  -o FILE          write the final output to FILE\n");
	printf("                   with -c, -S, --emit-ast or --emit-ir, requires one input\n");
	printf("  -S               stop after generating assembly\n");
	printf("  -c               stop after producing an object file\n");
	printf("  -O0              disable the optimiser\n");
	printf("  -O1 -O2          run equality saturation (default -O2)\n");
	printf("  -O3              as -O2 with a larger e-graph and saturation budget\n");
	printf("  -msse2           enable opt-in SSE2 auto-vectorisation on win64 (-mno-sse2 disables)\n");
	printf("  --emit-ast       list each input's parsed declarations and stop\n");
	printf("  --emit-ir        print each input's SSA representation in order and stop\n");
	printf("  --opt-stats      report e-graph size, saturation and modelled cost\n");
	printf("  -I DIR           add DIR to the #include search path\n");
	printf("  -D NAME[=VALUE]  define NAME as VALUE, or as 1\n");
	printf("  --std=STANDARD   language standard: c11, c17 or c23 (default c23)\n");
	printf("  -fdefer          enable the 'defer' statement (N3199, an extension)\n");
	printf("  --target=TARGET  win64 (default), or dos for a 16-bit DOS .COM or .EXE\n");
	printf("  --cpu=CPU        with --target=dos: 8086 (default) or 386\n");
	printf("  --format=FORMAT  with --target=dos: com (default) or exe (small model MZ)\n");
	printf("  --stack=BYTES    with --target=dos: the stack above the program (default 2048)\n");
	printf("  --map            with --target=dos: list each function kept, its address and its size\n");
	printf("  --diagnostics=FORMAT\n");
	printf("                   diagnostic output format: text (default) or json\n");
	printf("  -W<group>        enable a warning group; -Wno-<group> disables it\n");
	printf("  -Wall -Wextra    enable the groups those sets name\n");
	printf("  -Werror          treat warnings as errors; -Werror=<group> for one group\n");
	printf("  -w               suppress all warnings\n");
	printf("  --direct-coff    experimental direct COFF object emitter (no ml64)\n");
	printf("  --save-temps     keep intermediate .asm and .obj files\n");
	printf("  -v               echo the assembler and linker command lines\n");
	printf("  --version        print the version and exit\n");
	printf("  --help           print this message\n");
	printf("  --               treat remaining arguments as input paths\n");
}

static int ddc_main(int argc, char** argv)
{
	DriverOptions options;
	int index;
	int status;
	const char** warnings;
	const char** includes;
	const char** defines;
	const char** inputs;
	int end_options = 0;

	driver_defaults(&options);
	warnings = (const char**)xcalloc((size_t)(argc > 0 ? argc : 1), sizeof(const char*));
	includes = (const char**)xcalloc((size_t)(argc > 0 ? argc : 1), sizeof(const char*));
	defines = (const char**)xcalloc((size_t)(argc > 0 ? argc : 1), sizeof(const char*));
	inputs = (const char**)xcalloc((size_t)(argc > 0 ? argc : 1), sizeof(const char*));
	options.warning_options = warnings;
	options.include_paths = includes;
	options.defines = defines;
	options.inputs = inputs;
	status = 2;
	for (index = 1; index < argc; index += 1)
	{
		const char* argument = argv[index];
		if (end_options)
		{
			inputs[options.input_count++] = argument;
			continue;
		}
		if (strcmp(argument, "--") == 0)
		{
			end_options = 1;
			continue;
		}
		if (strcmp(argument, "--help") == 0)
		{
			print_usage();
			status = 0;
			goto cleanup;
		}
		if (strcmp(argument, "--version") == 0)
		{
			printf("ddc %s\n", DDC_VERSION);
			status = 0;
			goto cleanup;
		}
		if (argument[0] == '-' && argument[1] == 'I' && argument[2] != '\0')
		{
			includes[options.include_path_count] = argument + 2;
			options.include_path_count += 1;
			continue;
		}
		if (strcmp(argument, "-I") == 0)
		{
			if (index + 1 == argc)
			{
				fprintf(stderr, "ddc: missing argument to '-I'\n");
				goto cleanup;
			}
			index += 1;
			includes[options.include_path_count] = argv[index];
			options.include_path_count += 1;
			continue;
		}
		if (argument[0] == '-' && argument[1] == 'D')
		{
			const char* definition = argument + 2;
			if (definition[0] == '\0')
			{
				if (index + 1 == argc)
				{
					fprintf(stderr, "ddc: missing argument to '-D'\n");
					goto cleanup;
				}
				index += 1;
				definition = argv[index];
			}
			if (definition[0] == '=' || definition[0] == '\0')
			{
				fprintf(stderr, "ddc: '-D%s' names no macro\n", definition);
				goto cleanup;
			}
			defines[options.define_count] = definition;
			options.define_count += 1;
			continue;
		}
		if (strncmp(argument, "--target=", 9) == 0)
		{
			if (strcmp(argument + 9, "dos") == 0)
			{
				options.target_dos = 1;
			}
			else if (strcmp(argument + 9, "win64") == 0)
			{
				options.target_dos = 0;
			}
			else
			{
				fprintf(stderr, "ddc: unknown target '%s' (use win64 or dos)\n", argument + 9);
				goto cleanup;
			}
			continue;
		}
		if (strncmp(argument, "--cpu=", 6) == 0)
		{
			if (strcmp(argument + 6, "8086") == 0)
			{
				options.cpu_386 = 0;
			}
			else if (strcmp(argument + 6, "386") == 0)
			{
				options.cpu_386 = 1;
			}
			else
			{
				fprintf(stderr, "ddc: unknown processor '%s' (use 8086 or 386)\n", argument + 6);
				goto cleanup;
			}
			continue;
		}
		if (strncmp(argument, "--format=", 9) == 0)
		{
			if (strcmp(argument + 9, "com") == 0)
			{
				options.dos_format = 1;
			}
			else if (strcmp(argument + 9, "exe") == 0)
			{
				options.dos_format = 2;
			}
			else
			{
				fprintf(stderr, "ddc: unknown DOS format '%s' (use com or exe)\n", argument + 9);
				goto cleanup;
			}
			continue;
		}
		if (strncmp(argument, "--stack=", 8) == 0)
		{
			char* end = NULL;
			long bytes = strtol(argument + 8, &end, 10);
			if (end == argument + 8 || *end != '\0' || bytes < 256 || bytes > 61440)
			{
				fprintf(stderr, "ddc: '--stack=%s' needs a number of bytes from 256 to 61440\n", argument + 8);
				goto cleanup;
			}
			options.stack_size = (int)bytes;
			continue;
		}
		if (strcmp(argument, "--map") == 0)
		{
			options.show_map = 1;
			continue;
		}
		if (strcmp(argument, "-w") == 0)
		{
			options.suppress_warnings = 1;
			continue;
		}
		if (argument[0] == '-' && argument[1] == 'W' && argument[2] != '\0')
		{
			warnings[options.warning_option_count] = argument + 2;
			options.warning_option_count += 1;
			continue;
		}
		if (strcmp(argument, "--emit-ast") == 0)
		{
			options.emit_ast = 1;
			continue;
		}
		if (strcmp(argument, "--emit-ir") == 0)
		{
			options.emit_ir = 1;
			continue;
		}
		if (strcmp(argument, "--opt-stats") == 0)
		{
			options.show_optimiser_stats = 1;
			continue;
		}
		if (strncmp(argument, "--std=", 6) == 0)
		{
			if (!lex_standard_from_name(argument + 6, &options.language.standard))
			{
				fprintf(stderr, "ddc: unknown standard '%s' (use c11, c17 or c23)\n", argument + 6);
				goto cleanup;
			}
			continue;
		}
		if (strcmp(argument, "-fdefer") == 0)
		{
			options.language.enable_defer = 1;
			continue;
		}
		if (strcmp(argument, "-fno-defer") == 0)
		{
			options.language.enable_defer = 0;
			continue;
		}
		if (strcmp(argument, "-msse2") == 0)
		{
			options.enable_sse2 = 1;
			continue;
		}
		if (strcmp(argument, "-mno-sse2") == 0)
		{
			options.enable_sse2 = 0;
			continue;
		}
		if (strncmp(argument, "--diagnostics=", 14) == 0)
		{
			const char* format = argument + 14;
			if (strcmp(format, "json") == 0)
			{
				options.diagnostics_json = 1;
			}
			else if (strcmp(format, "text") == 0)
			{
				options.diagnostics_json = 0;
			}
			else
			{
				fprintf(stderr, "ddc: unknown diagnostic format '%s'\n", format);
				goto cleanup;
			}
			continue;
		}
		if (strcmp(argument, "--save-temps") == 0)
		{
			options.keep_temporaries = 1;
			continue;
		}
		if (strcmp(argument, "--direct-coff") == 0)
		{
			options.direct_coff = 1;
			continue;
		}
		if (strcmp(argument, "-v") == 0)
		{
			options.verbose = 1;
			continue;
		}
		if (strcmp(argument, "-S") == 0)
		{
			options.stage = STAGE_ASSEMBLY;
			continue;
		}
		if (strcmp(argument, "-c") == 0)
		{
			options.stage = STAGE_OBJECT;
			continue;
		}
		if (strcmp(argument, "-o") == 0)
		{
			if (index + 1 == argc)
			{
				fprintf(stderr, "ddc: missing argument to '-o'\n");
				goto cleanup;
			}
			index += 1;
			options.output = argv[index];
			continue;
		}
		if (argument[0] == '-' && argument[1] == 'O' && argument[2] != '\0')
		{
			if (argument[2] < '0' || argument[2] > '3' || argument[3] != '\0')
			{
				fprintf(stderr, "ddc: unknown optimisation option '%s'\n", argument);
				goto cleanup;
			}
			options.optimisation = argument[2] - '0';
			continue;
		}
		if (argument[0] == '-')
		{
			fprintf(stderr, "ddc: unknown option '%s'\n", argument);
			goto cleanup;
		}
		inputs[options.input_count++] = argument;
	}

	if (options.input_count == 0)
	{
		print_usage();
		goto cleanup;
	}
	if (!options.target_dos &&
	    (options.cpu_386 || options.dos_format != 0 || options.stack_size != 0 || options.show_map))
	{
		fprintf(stderr, "ddc: --cpu, --format, --stack and --map apply only to --target=dos\n");
		goto cleanup;
	}
	if (options.direct_coff && options.stage == STAGE_ASSEMBLY)
	{
		fprintf(stderr, "ddc: --direct-coff cannot be combined with -S\n");
		goto cleanup;
	}
	status = driver_run(&options);
cleanup:
	free(warnings);
	free(includes);
	free(defines);
	free(inputs);
	return status;
}

#ifdef _WIN32
int wmain(int argc, wchar_t** wide_argv)
{
	char** argv = (char**)xcalloc((size_t)argc + 1, sizeof(char*));
	int index;
	int status;
	for (index = 0; index < argc; index += 1)
	{
		argv[index] = utf8_from_wide(wide_argv[index]);
		if (argv[index] == NULL) break;
	}
	if (index == argc) status = ddc_main(argc, argv);
	else
	{
		fprintf(stderr, "ddc: invalid Unicode in argument %d\n", index);
		status = 2;
	}
	while (index > 0) xfree(argv[--index]);
	xfree(argv);
	return status;
}
#else
int main(int argc, char** argv)
{
	return ddc_main(argc, argv);
}
#endif
