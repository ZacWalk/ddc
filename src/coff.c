#include "coff.h"

#include <limits.h>
#include <stdlib.h>
#include <string.h>

static const char *const section_names[COFF_SECTION_COUNT] = {
    ".text", ".data", ".rdata", ".xdata", ".pdata"
};

static const uint32_t section_flags[COFF_SECTION_COUNT] = {
    0x60500020u, 0xc0500040u, 0x40500040u, 0x40300040u, 0x40300040u
};

static const unsigned int section_alignments[COFF_SECTION_COUNT] = {
    16, 16, 16, 4, 4
};

typedef struct {
    uint32_t raw_offsets[COFF_SECTION_COUNT];
    uint32_t relocation_offsets[COFF_SECTION_COUNT];
    uint32_t symbol_offset;
    uint32_t string_size;
    uint32_t file_size;
} CoffLayout;

static int valid_section(int section) {
    return section >= COFF_TEXT && section <= COFF_PDATA;
}

static int relocation_width(int type) {
    if (type == COFF_ADDR64) return 8;
    if (type == COFF_ADDR32NB || type == COFF_REL32) return 4;
    return 0;
}

static int valid_symbols(const CoffSymbolVec *symbols) {
    return symbols->count >= 0 && symbols->capacity >= symbols->count &&
           (symbols->capacity == 0 || symbols->data != NULL);
}

static int fail(StrBuf *error, const char *message) {
    if (error != NULL) {
        sb_clear(error);
        sb_add(error, message);
    }
    return 0;
}

void coff_init(CoffObject *object) {
    memset(object, 0, sizeof(*object));
}

void coff_free(CoffObject *object) {
    int index;
    if (object == NULL) return;
    for (index = 0; index < object->symbols.count; index += 1) {
        free(object->symbols.data[index].name);
    }
    free(object->symbols.data);
    for (index = 0; index < COFF_SECTION_COUNT; index += 1) {
        sb_free(&object->sections[index]);
        free(object->relocations[index].data);
    }
    coff_init(object);
}

int coff_symbol(CoffObject *object, const char *name) {
    CoffSymbolVec *symbols;
    CoffSymbol *symbol;
    size_t length;
    int index;
    int capacity;
    if (object == NULL || name == NULL || name[0] == '\0') return -1;
    symbols = &object->symbols;
    if (!valid_symbols(symbols)) return -1;
    for (index = 0; index < symbols->count; index += 1) {
        if (symbols->data[index].name == NULL) return -1;
        if (strcmp(symbols->data[index].name, name) == 0) return index;
    }
    length = strlen(name);
    if (length > UINT32_MAX - 5u || symbols->count == INT_MAX) return -1;
    if (symbols->count == symbols->capacity) {
        if (symbols->capacity == 0) capacity = 16;
        else if (symbols->capacity <= INT_MAX / 2) capacity = symbols->capacity * 2;
        else capacity = INT_MAX;
        if ((size_t)capacity > SIZE_MAX / sizeof(CoffSymbol)) return -1;
        symbols->data = (CoffSymbol *)xrealloc(
            symbols->data, (size_t)capacity * sizeof(CoffSymbol));
        symbols->capacity = capacity;
    }
    symbol = &symbols->data[symbols->count];
    symbol->name = (char *)xmalloc(length + 1);
    memcpy(symbol->name, name, length + 1);
    symbol->offset = 0;
    symbol->section = 0;
    symbol->external = 1;
    symbol->function = 0;
    symbols->count += 1;
    return symbols->count - 1;
}

int coff_define_symbol(CoffObject *object, int id, int section,
                       unsigned int offset, int external, int function) {
    CoffSymbol *symbol;
    if (object == NULL || !valid_section(section) ||
        !valid_symbols(&object->symbols) ||
        id < 0 || id >= object->symbols.count ||
        (external != 0 && external != 1) ||
        (function != 0 && function != 1)) return 0;
    if (object->sections[section - 1].count > UINT32_MAX ||
        (uint64_t)offset > object->sections[section - 1].count) return 0;
    symbol = &object->symbols.data[id];
    if (symbol->section != 0) return 0;
    symbol->offset = offset;
    symbol->section = section;
    symbol->external = external;
    symbol->function = function;
    return 1;
}

int coff_add_relocation(CoffObject *object, int section, unsigned int offset,
                        int symbol, int type) {
    CoffRelocationVec *relocations;
    CoffRelocation *relocation;
    size_t size;
    int capacity;
    int width = relocation_width(type);
    if (object == NULL || !valid_section(section) || width == 0 ||
        !valid_symbols(&object->symbols) ||
        symbol < 0 || symbol >= object->symbols.count) return 0;
    size = object->sections[section - 1].count;
    if (size > UINT32_MAX || (uint64_t)offset > size ||
        (size_t)width > size - offset) return 0;
    relocations = &object->relocations[section - 1];
    if (relocations->count < 0 || relocations->count >= 65535 ||
        relocations->capacity < relocations->count ||
        (relocations->capacity != 0 && relocations->data == NULL)) return 0;
    if (relocations->count == relocations->capacity) {
        capacity = relocations->capacity == 0 ? 16 : relocations->capacity * 2;
        if (capacity > 65535) capacity = 65535;
        relocations->data = (CoffRelocation *)xrealloc(
            relocations->data, (size_t)capacity * sizeof(CoffRelocation));
        relocations->capacity = capacity;
    }
    relocation = &relocations->data[relocations->count];
    relocation->offset = offset;
    relocation->symbol = symbol;
    relocation->type = type;
    relocations->count += 1;
    return 1;
}

static int validate_layout(CoffObject *object, CoffLayout *layout, StrBuf *error) {
    uint64_t position = 20u + 40u * COFF_SECTION_COUNT;
    uint64_t string_size = 4;
    int section;
    int index;
    if (!valid_symbols(&object->symbols)) {
        return fail(error, "COFF: invalid symbol vector");
    }
    memset(layout, 0, sizeof(*layout));
    for (section = 0; section < COFF_SECTION_COUNT; section += 1) {
        StrBuf *bytes = &object->sections[section];
        CoffRelocationVec *relocations = &object->relocations[section];
        unsigned int alignment = section_alignments[section];
        if (bytes->count > UINT32_MAX) {
            return fail(error, "COFF: section data exceeds the 32-bit size limit");
        }
        if (bytes->count > bytes->capacity ||
            (bytes->count != 0 && bytes->data == NULL)) {
            return fail(error, "COFF: invalid section data buffer");
        }
        if (relocations->count > 65535) {
            return fail(error, "COFF: more than 65535 relocations in a section; extended relocation format is unsupported");
        }
        if (relocations->count < 0 ||
            relocations->capacity < relocations->count ||
            (relocations->capacity != 0 && relocations->data == NULL)) {
            return fail(error, "COFF: invalid relocation vector");
        }
        if (bytes->count != 0) {
            position = (position + alignment - 1) & ~((uint64_t)alignment - 1);
            if (position > UINT32_MAX) {
                return fail(error, "COFF: raw data offset exceeds 32 bits");
            }
            layout->raw_offsets[section] = (uint32_t)position;
            position += bytes->count;
        }
        if (position > UINT32_MAX) {
            return fail(error, "COFF: section data exceeds the 32-bit file limit");
        }
        for (index = 0; index < relocations->count; index += 1) {
            CoffRelocation *relocation = &relocations->data[index];
            int width = relocation_width(relocation->type);
            if (relocation->symbol < 0 || relocation->symbol >= object->symbols.count) {
                return fail(error, "COFF: relocation references an invalid symbol ID");
            }
            if (width == 0) return fail(error, "COFF: unsupported relocation type");
            if ((uint64_t)relocation->offset > bytes->count ||
                (size_t)width > bytes->count - relocation->offset) {
                return fail(error, "COFF: relocation field extends beyond its section data");
            }
        }
    }
    for (section = 0; section < COFF_SECTION_COUNT; section += 1) {
        int count = object->relocations[section].count;
        if (count != 0) {
            position = (position + 3u) & ~(uint64_t)3u;
            if (position > UINT32_MAX) {
                return fail(error, "COFF: relocation table offset exceeds 32 bits");
            }
            layout->relocation_offsets[section] = (uint32_t)position;
            position += (uint64_t)count * 10u;
        }
        if (position > UINT32_MAX) {
            return fail(error, "COFF: relocation table exceeds the 32-bit file limit");
        }
    }
    position = (position + 3u) & ~(uint64_t)3u;
    if (position > UINT32_MAX) {
        return fail(error, "COFF: symbol table offset exceeds 32 bits");
    }
    layout->symbol_offset = (uint32_t)position;
    position += (uint64_t)object->symbols.count * 18u;
    if (position > UINT32_MAX) {
        return fail(error, "COFF: symbol table exceeds the 32-bit file limit");
    }
    for (index = 0; index < object->symbols.count; index += 1) {
        CoffSymbol *symbol = &object->symbols.data[index];
        size_t length;
        if (symbol->name == NULL || symbol->name[0] == '\0') {
            return fail(error, "COFF: symbol has an empty name");
        }
        if ((symbol->external != 0 && symbol->external != 1) ||
            (symbol->function != 0 && symbol->function != 1)) {
            return fail(error, "COFF: invalid symbol storage class or function flag");
        }
        if (symbol->section == 0) {
            if (symbol->offset != 0 || !symbol->external) {
                return fail(error, "COFF: undefined symbols must be external with zero offset");
            }
        } else if (!valid_section(symbol->section) ||
                   (uint64_t)symbol->offset > object->sections[symbol->section - 1].count) {
            return fail(error, "COFF: symbol definition lies outside its section");
        }
        length = strlen(symbol->name);
        if (length > 8) {
            if (length > UINT32_MAX - 5u || string_size + length + 1 > UINT32_MAX) {
                return fail(error, "COFF: string table exceeds the 32-bit size limit");
            }
            string_size += length + 1;
        }
    }
    position += string_size;
    if (position > UINT32_MAX) {
        return fail(error, "COFF: string table exceeds the 32-bit file limit");
    }
    /* StrBuf grows by doubling, and also reserves a trailing NUL. */
    if (position >= SIZE_MAX / 2) {
        return fail(error, "COFF: object is too large for the host output buffer");
    }
    layout->string_size = (uint32_t)string_size;
    layout->file_size = (uint32_t)position;
    return 1;
}

static void put_u16(StrBuf *out, unsigned int value) {
    sb_addch(out, (char)(value & 255u));
    sb_addch(out, (char)((value >> 8) & 255u));
}

static void put_u32(StrBuf *out, uint32_t value) {
    put_u16(out, value & 65535u);
    put_u16(out, value >> 16);
}

static void put_name(StrBuf *out, const char *name) {
    size_t length = strlen(name);
    size_t index;
    sb_addn(out, name, length);
    for (index = length; index < 8; index += 1) sb_addch(out, 0);
}

static void pad_to(StrBuf *out, uint32_t offset) {
    while (out->count < offset) sb_addch(out, 0);
}

int coff_serialize(CoffObject *object, StrBuf *out, StrBuf *error) {
    CoffLayout layout;
    StrBuf result;
    uint32_t string_offset = 4;
    int section;
    int index;
    if (object == NULL || out == NULL) {
        return fail(error, "COFF: object and output buffer are required");
    }
    for (section = 0; section < COFF_SECTION_COUNT; section += 1) {
        if (error == &object->sections[section]) return 0;
    }
    if (out == error) return fail(error, "COFF: output and error buffers must be distinct");
    for (section = 0; section < COFF_SECTION_COUNT; section += 1) {
        if (out == &object->sections[section]) {
            return fail(error, "COFF: output buffer cannot alias section data");
        }
    }
    if (error != NULL) sb_clear(error);
    if (!validate_layout(object, &layout, error)) return 0;
    sb_init(&result);
    put_u16(&result, 0x8664u);
    put_u16(&result, COFF_SECTION_COUNT);
    put_u32(&result, 0);
    put_u32(&result, layout.symbol_offset);
    put_u32(&result, (uint32_t)object->symbols.count);
    put_u16(&result, 0);
    put_u16(&result, 0);
    for (section = 0; section < COFF_SECTION_COUNT; section += 1) {
        put_name(&result, section_names[section]);
        put_u32(&result, 0);
        put_u32(&result, 0);
        put_u32(&result, (uint32_t)object->sections[section].count);
        put_u32(&result, layout.raw_offsets[section]);
        put_u32(&result, layout.relocation_offsets[section]);
        put_u32(&result, 0);
        put_u16(&result, (unsigned int)object->relocations[section].count);
        put_u16(&result, 0);
        put_u32(&result, section_flags[section]);
    }
    for (section = 0; section < COFF_SECTION_COUNT; section += 1) {
        StrBuf *bytes = &object->sections[section];
        if (bytes->count != 0) {
            pad_to(&result, layout.raw_offsets[section]);
            sb_addn(&result, bytes->data, bytes->count);
        }
    }
    for (section = 0; section < COFF_SECTION_COUNT; section += 1) {
        CoffRelocationVec *relocations = &object->relocations[section];
        if (relocations->count != 0) pad_to(&result, layout.relocation_offsets[section]);
        for (index = 0; index < relocations->count; index += 1) {
            CoffRelocation *relocation = &relocations->data[index];
            put_u32(&result, relocation->offset);
            put_u32(&result, (uint32_t)relocation->symbol);
            put_u16(&result, (unsigned int)relocation->type);
        }
    }
    pad_to(&result, layout.symbol_offset);
    for (index = 0; index < object->symbols.count; index += 1) {
        CoffSymbol *symbol = &object->symbols.data[index];
        size_t length = strlen(symbol->name);
        if (length <= 8) put_name(&result, symbol->name);
        else {
            put_u32(&result, 0);
            put_u32(&result, string_offset);
            string_offset += (uint32_t)length + 1;
        }
        put_u32(&result, symbol->offset);
        put_u16(&result, (unsigned int)symbol->section);
        put_u16(&result, symbol->function ? 0x20u : 0);
        sb_addch(&result, symbol->external ? 2 : 3);
        sb_addch(&result, 0);
    }
    put_u32(&result, layout.string_size);
    for (index = 0; index < object->symbols.count; index += 1) {
        const char *name = object->symbols.data[index].name;
        size_t length = strlen(name);
        if (length > 8) sb_addn(&result, name, length + 1);
    }
    if (result.count != layout.file_size) {
        sb_free(&result);
        return fail(error, "COFF: serialized size does not match the computed layout");
    }
    sb_free(out);
    *out = result;
    return 1;
}
