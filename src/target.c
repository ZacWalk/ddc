#include "target.h"

#include "type.h"

#include <stddef.h>

static TargetModel models[2];
static int models_ready = 0;
static TargetKind selected = TARGET_WIN64;

static void prepare_models(void)
{
	TargetModel* win64 = &models[TARGET_WIN64];
	TargetModel* dos = &models[TARGET_DOS];
	if (models_ready) return;

	win64->kind = TARGET_WIN64;
	win64->int_size = 4;
	win64->long_size = 4;
	win64->pointer_size = 8;
	win64->scalar_align = 8;
	win64->max_align = 16;
	win64->record_pack = 0;
	win64->has_floating = 1;

	/* The 8086 fetches a word at a time, so nothing gains from more than word
	   alignment, and structures are packed to the byte as DOS compilers pack
	   them with -zp1: system structures such as the FCB depend on it. */
	dos->kind = TARGET_DOS;
	dos->int_size = 2;
	dos->long_size = 4;
	dos->pointer_size = 2;
	dos->scalar_align = 2;
	dos->max_align = 2;
	dos->record_pack = 1;
	dos->has_floating = 0;

	models_ready = 1;
}

void target_select(TargetKind kind)
{
	prepare_models();
	selected = kind;
	types_init(NULL);
}

TargetKind target_kind(void)
{
	return selected;
}

const TargetModel* target_model(void)
{
	prepare_models();
	return &models[selected];
}
