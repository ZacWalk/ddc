#include "coff.h"

#include <limits.h>
#include <stdio.h>
#include <string.h>

static int coff_checks_run;
static int coff_checks_failed;

static void coff_check(int condition, const char *expression, int line) {
    coff_checks_run += 1;
    if (!condition) {
        coff_checks_failed += 1;
        printf("FAIL COFF %s (%s:%d)\n", expression, __FILE__, line);
    }
}

#define COFF_CHECK(expression) coff_check((expression) ? 1 : 0, #expression, __LINE__)

static unsigned int read_u16(const StrBuf *bytes, size_t offset) {
    const unsigned char *data = (const unsigned char *)bytes->data;
    if (offset > bytes->count || bytes->count - offset < 2) {
        COFF_CHECK(0);
        return 0;
    }
    return (unsigned int)data[offset] | ((unsigned int)data[offset + 1] << 8);
}

static uint32_t read_u32(const StrBuf *bytes, size_t offset) {
    const unsigned char *data = (const unsigned char *)bytes->data;
    if (offset > bytes->count || bytes->count - offset < 4) {
        COFF_CHECK(0);
        return 0;
    }
    return (uint32_t)data[offset] | ((uint32_t)data[offset + 1] << 8) |
           ((uint32_t)data[offset + 2] << 16) | ((uint32_t)data[offset + 3] << 24);
}

static int bytes_equal(const StrBuf *bytes, size_t offset, const void *expected, size_t size) {
    return offset <= bytes->count && size <= bytes->count - offset &&
           memcmp(bytes->data + offset, expected, size) == 0;
}

static size_t section_header(int section) {
    return 20u + (size_t)(section - 1) * 40u;
}

static void test_empty_object(void) {
    static const char names[COFF_SECTION_COUNT][8] = {
        ".text", ".data", ".rdata", ".xdata", ".pdata"
    };
    static const uint32_t flags[COFF_SECTION_COUNT] = {
        0x60500020u, 0xc0500040u, 0x40500040u, 0x40300040u, 0x40300040u
    };
    CoffObject object;
    StrBuf out;
    StrBuf error;
    int section;
    coff_init(&object);
    sb_init(&out);
    sb_init(&error);
    sb_add(&out, "replace old output");
    sb_add(&error, "replace old error");
    COFF_CHECK(coff_serialize(&object, &out, &error));
    COFF_CHECK(error.count == 0);
    COFF_CHECK(out.count == 224);
    COFF_CHECK(read_u16(&out, 0) == 0x8664);
    COFF_CHECK(read_u16(&out, 2) == 5);
    COFF_CHECK(read_u32(&out, 4) == 0);
    COFF_CHECK(read_u32(&out, 8) == 220);
    COFF_CHECK(read_u32(&out, 12) == 0);
    COFF_CHECK(read_u16(&out, 16) == 0);
    COFF_CHECK(read_u16(&out, 18) == 0);
    COFF_CHECK(read_u32(&out, 220) == 4);
    for (section = COFF_TEXT; section <= COFF_PDATA; section += 1) {
        size_t header = section_header(section);
        COFF_CHECK(bytes_equal(&out, header, names[section - 1], 8));
        COFF_CHECK(read_u32(&out, header + 8) == 0);
        COFF_CHECK(read_u32(&out, header + 12) == 0);
        COFF_CHECK(read_u32(&out, header + 16) == 0);
        COFF_CHECK(read_u32(&out, header + 20) == 0);
        COFF_CHECK(read_u32(&out, header + 24) == 0);
        COFF_CHECK(read_u32(&out, header + 28) == 0);
        COFF_CHECK(read_u16(&out, header + 32) == 0);
        COFF_CHECK(read_u16(&out, header + 34) == 0);
        COFF_CHECK(read_u32(&out, header + 36) == flags[section - 1]);
    }
    coff_free(&object);
    COFF_CHECK(object.symbols.count == 0 && object.symbols.data == NULL);
    sb_free(&out);
    sb_free(&error);
}

static void check_symbol(const StrBuf *out, int id, unsigned int offset,
                         int section, int type, int storage) {
    size_t symbol = read_u32(out, 8) + (size_t)id * 18u;
    unsigned char attributes[2];
    attributes[0] = (unsigned char)storage;
    attributes[1] = 0;
    COFF_CHECK(read_u32(out, symbol + 8) == offset);
    COFF_CHECK(read_u16(out, symbol + 12) == (unsigned int)section);
    COFF_CHECK(read_u16(out, symbol + 14) == (unsigned int)type);
    COFF_CHECK(bytes_equal(out, symbol + 16, attributes, 2));
}

static void check_relocation(const StrBuf *out, int section, int index,
                             unsigned int offset, int symbol, int type) {
    size_t entry = read_u32(out, section_header(section) + 24) + (size_t)index * 10u;
    COFF_CHECK(read_u32(out, entry) == offset);
    COFF_CHECK(read_u32(out, entry + 4) == (uint32_t)symbol);
    COFF_CHECK(read_u16(out, entry + 8) == (unsigned int)type);
}

static void test_complete_object(void) {
    static const unsigned char text[] = { 0x90, 0xe8, 0, 0, 0, 0, 0xc3, 0xcc };
    static const unsigned char data[] = { 0x78, 0x56, 0x34, 0x12, 0, 0, 0, 0,
                                         0x88, 0x77, 0x66, 0x55, 0, 0, 0, 0 };
    static const unsigned char rdata[] = { 'a', 0, 'b', 0, 0xff, 0 };
    static const unsigned char unwind[] = { 1, 0, 0, 0 };
    static const unsigned char pdata[12] = { 0 };
    static const char function_name[] = "long_function_symbol";
    static const char undefined_name[] = "external.call.target";
    static const char static_name[] = "static_local_long_name";
    static const uint32_t raw_offsets[COFF_SECTION_COUNT] = { 224, 240, 256, 264, 268 };
    static const uint32_t relocation_offsets[COFF_SECTION_COUNT] = { 280, 292, 0, 0, 304 };
    CoffObject object;
    StrBuf out;
    StrBuf again;
    StrBuf error;
    int function;
    int global;
    int local;
    int undefined;
    int internal;
    int end;
    int section;
    size_t symbol_table;
    size_t string_table;
    size_t string_size = 4 + sizeof(function_name) + sizeof(undefined_name) + sizeof(static_name);
    char copied_name[9] = "eightchr";
    coff_init(&object);
    sb_init(&out);
    sb_init(&again);
    sb_init(&error);
    sb_addn(&object.sections[COFF_TEXT - 1], (const char *)text, sizeof(text));
    sb_addn(&object.sections[COFF_DATA - 1], (const char *)data, sizeof(data));
    sb_addn(&object.sections[COFF_RDATA - 1], (const char *)rdata, sizeof(rdata));
    sb_addn(&object.sections[COFF_XDATA - 1], (const char *)unwind, sizeof(unwind));
    sb_addn(&object.sections[COFF_PDATA - 1], (const char *)pdata, sizeof(pdata));
    function = coff_symbol(&object, function_name);
    global = coff_symbol(&object, copied_name);
    local = coff_symbol(&object, ".L?$x");
    undefined = coff_symbol(&object, undefined_name);
    internal = coff_symbol(&object, static_name);
    end = coff_symbol(&object, "end");
    copied_name[0] = 'X';
    COFF_CHECK(function == 0 && global == 1 && local == 2);
    COFF_CHECK(undefined == 3 && internal == 4 && end == 5);
    COFF_CHECK(coff_symbol(&object, "eightchr") == global);
    COFF_CHECK(coff_symbol(&object, function_name) == function);
    COFF_CHECK(object.symbols.count == 6);
    COFF_CHECK(coff_define_symbol(&object, function, COFF_TEXT, 0, 1, 1));
    COFF_CHECK(coff_define_symbol(&object, global, COFF_DATA, 0, 1, 0));
    COFF_CHECK(coff_define_symbol(&object, local, COFF_XDATA, 0, 0, 0));
    COFF_CHECK(coff_define_symbol(&object, internal, COFF_DATA, 8, 0, 0));
    COFF_CHECK(coff_define_symbol(&object, end, COFF_TEXT, 8, 0, 0));
    COFF_CHECK(coff_add_relocation(&object, COFF_TEXT, 2, undefined, COFF_REL32));
    COFF_CHECK(coff_add_relocation(&object, COFF_DATA, 0, function, COFF_ADDR64));
    COFF_CHECK(coff_add_relocation(&object, COFF_PDATA, 0, function, COFF_ADDR32NB));
    COFF_CHECK(coff_add_relocation(&object, COFF_PDATA, 4, end, COFF_ADDR32NB));
    COFF_CHECK(coff_add_relocation(&object, COFF_PDATA, 8, local, COFF_ADDR32NB));
    COFF_CHECK(coff_serialize(&object, &out, &error));
    COFF_CHECK(error.count == 0);
    COFF_CHECK(read_u16(&out, 0) == 0x8664);
    COFF_CHECK(read_u32(&out, 4) == 0);
    COFF_CHECK(read_u32(&out, 12) == 6);
    for (section = COFF_TEXT; section <= COFF_PDATA; section += 1) {
        size_t header = section_header(section);
        size_t raw = read_u32(&out, header + 20);
        StrBuf *bytes = &object.sections[section - 1];
        COFF_CHECK(read_u32(&out, header + 16) == bytes->count);
        COFF_CHECK(raw == raw_offsets[section - 1]);
        COFF_CHECK(raw % (section <= COFF_RDATA ? 16u : 4u) == 0);
        COFF_CHECK(bytes_equal(&out, raw, bytes->data, bytes->count));
        COFF_CHECK(read_u32(&out, header + 24) == relocation_offsets[section - 1]);
        COFF_CHECK(read_u16(&out, header + 32) ==
                   (unsigned int)object.relocations[section - 1].count);
    }
    COFF_CHECK(read_u32(&out, section_header(COFF_RDATA) + 24) == 0);
    COFF_CHECK(read_u32(&out, section_header(COFF_XDATA) + 24) == 0);
    check_relocation(&out, COFF_TEXT, 0, 2, undefined, COFF_REL32);
    check_relocation(&out, COFF_DATA, 0, 0, function, COFF_ADDR64);
    check_relocation(&out, COFF_PDATA, 0, 0, function, COFF_ADDR32NB);
    check_relocation(&out, COFF_PDATA, 1, 4, end, COFF_ADDR32NB);
    check_relocation(&out, COFF_PDATA, 2, 8, local, COFF_ADDR32NB);
    check_symbol(&out, function, 0, COFF_TEXT, 0x20, 2);
    check_symbol(&out, global, 0, COFF_DATA, 0, 2);
    check_symbol(&out, local, 0, COFF_XDATA, 0, 3);
    check_symbol(&out, undefined, 0, 0, 0, 2);
    check_symbol(&out, internal, 8, COFF_DATA, 0, 3);
    check_symbol(&out, end, 8, COFF_TEXT, 0, 3);
    symbol_table = read_u32(&out, 8);
    string_table = symbol_table + 6 * 18;
    COFF_CHECK(symbol_table == 336);
    COFF_CHECK(bytes_equal(&out, symbol_table + (size_t)global * 18, "eightchr", 8));
    COFF_CHECK(bytes_equal(&out, symbol_table + (size_t)local * 18, ".L?$x\0\0", 8));
    COFF_CHECK(read_u32(&out, symbol_table) == 0);
    COFF_CHECK(read_u32(&out, symbol_table + 4) == 4);
    COFF_CHECK(read_u32(&out, symbol_table + (size_t)undefined * 18) == 0);
    COFF_CHECK(read_u32(&out, symbol_table + (size_t)undefined * 18 + 4) ==
               4 + sizeof(function_name));
    COFF_CHECK(read_u32(&out, symbol_table + (size_t)internal * 18) == 0);
    COFF_CHECK(read_u32(&out, symbol_table + (size_t)internal * 18 + 4) ==
               4 + sizeof(function_name) + sizeof(undefined_name));
    COFF_CHECK(read_u32(&out, string_table) == string_size);
    COFF_CHECK(bytes_equal(&out, string_table + 4, function_name, sizeof(function_name)));
    COFF_CHECK(bytes_equal(&out, string_table + 4 + sizeof(function_name),
                           undefined_name, sizeof(undefined_name)));
    COFF_CHECK(bytes_equal(&out, string_table + 4 + sizeof(function_name) + sizeof(undefined_name),
                           static_name, sizeof(static_name)));
    COFF_CHECK(out.count == string_table + string_size);
    COFF_CHECK(coff_serialize(&object, &again, &error));
    COFF_CHECK(out.count == again.count && bytes_equal(&out, 0, again.data, again.count));
    COFF_CHECK(coff_serialize(&object, &again, NULL));
    COFF_CHECK(out.count == again.count && bytes_equal(&out, 0, again.data, again.count));
    coff_free(&object);
    sb_free(&out);
    sb_free(&again);
    sb_free(&error);
}

static void test_invalid_requests(void) {
    static const char data[16] = { 0 };
    CoffObject object;
    StrBuf out;
    StrBuf error;
    int symbol;
    int defined;
    size_t count;
    size_t capacity;
    coff_init(&object);
    sb_init(&out);
    sb_init(&error);
    sb_addn(&object.sections[COFF_TEXT - 1], data, sizeof(data));
    sb_add(&out, "unchanged");
    symbol = coff_symbol(&object, "undefined");
    defined = coff_symbol(&object, "defined");
    COFF_CHECK(coff_symbol(NULL, "x") == -1);
    COFF_CHECK(coff_symbol(&object, NULL) == -1);
    COFF_CHECK(coff_symbol(&object, "") == -1);
    COFF_CHECK(!coff_define_symbol(NULL, 0, COFF_TEXT, 0, 1, 0));
    COFF_CHECK(!coff_define_symbol(&object, -1, COFF_TEXT, 0, 1, 0));
    COFF_CHECK(!coff_define_symbol(&object, 2, COFF_TEXT, 0, 1, 0));
    COFF_CHECK(!coff_define_symbol(&object, defined, 0, 0, 1, 0));
    COFF_CHECK(!coff_define_symbol(&object, defined, 6, 0, 1, 0));
    COFF_CHECK(!coff_define_symbol(&object, defined, COFF_TEXT, 17, 1, 0));
    COFF_CHECK(!coff_define_symbol(&object, defined, COFF_TEXT, UINT_MAX, 1, 0));
    COFF_CHECK(!coff_define_symbol(&object, defined, COFF_TEXT, 0, 2, 0));
    COFF_CHECK(!coff_define_symbol(&object, defined, COFF_TEXT, 0, 1, 2));
    COFF_CHECK(coff_define_symbol(&object, defined, COFF_TEXT, 16, 0, 1));
    COFF_CHECK(!coff_define_symbol(&object, defined, COFF_TEXT, 0, 1, 0));
    COFF_CHECK(object.symbols.data[defined].offset == 16);
    COFF_CHECK(object.symbols.data[defined].external == 0);
    COFF_CHECK(object.symbols.data[defined].function == 1);
    COFF_CHECK(!coff_add_relocation(NULL, COFF_TEXT, 0, symbol, COFF_REL32));
    COFF_CHECK(!coff_add_relocation(&object, 0, 0, symbol, COFF_REL32));
    COFF_CHECK(!coff_add_relocation(&object, 6, 0, symbol, COFF_REL32));
    COFF_CHECK(!coff_add_relocation(&object, COFF_TEXT, 0, -1, COFF_REL32));
    COFF_CHECK(!coff_add_relocation(&object, COFF_TEXT, 0, 2, COFF_REL32));
    COFF_CHECK(!coff_add_relocation(&object, COFF_TEXT, 0, symbol, 2));
    COFF_CHECK(!coff_add_relocation(&object, COFF_TEXT, 0, symbol, 0x10004));
    COFF_CHECK(!coff_add_relocation(&object, COFF_DATA, 0, symbol, COFF_REL32));
    COFF_CHECK(!coff_add_relocation(&object, COFF_TEXT, 9, symbol, COFF_ADDR64));
    COFF_CHECK(!coff_add_relocation(&object, COFF_TEXT, 13, symbol, COFF_REL32));
    COFF_CHECK(!coff_add_relocation(&object, COFF_TEXT, 13, symbol, COFF_ADDR32NB));
    COFF_CHECK(!coff_add_relocation(&object, COFF_TEXT, UINT_MAX, symbol, COFF_ADDR64));
    COFF_CHECK(object.relocations[COFF_TEXT - 1].count == 0);
    COFF_CHECK(coff_add_relocation(&object, COFF_TEXT, 8, symbol, COFF_ADDR64));
    COFF_CHECK(coff_add_relocation(&object, COFF_TEXT, 12, symbol, COFF_REL32));
    COFF_CHECK(!coff_serialize(NULL, &out, &error));
    COFF_CHECK(strstr(error.data, "required") != NULL);
    COFF_CHECK(!coff_serialize(&object, NULL, &error));
    COFF_CHECK(strstr(error.data, "required") != NULL);
    COFF_CHECK(!coff_serialize(&object, &object.sections[COFF_TEXT - 1], &error));
    COFF_CHECK(strstr(error.data, "alias") != NULL);
    object.relocations[COFF_TEXT - 1].data[0].symbol = 2;
    COFF_CHECK(!coff_serialize(&object, &out, &error));
    COFF_CHECK(strstr(error.data, "symbol ID") != NULL);
    object.relocations[COFF_TEXT - 1].data[0].symbol = symbol;
    object.relocations[COFF_TEXT - 1].data[0].type = 2;
    COFF_CHECK(!coff_serialize(&object, &out, &error));
    COFF_CHECK(strstr(error.data, "relocation type") != NULL);
    object.relocations[COFF_TEXT - 1].data[0].type = COFF_ADDR64;
    object.relocations[COFF_TEXT - 1].data[0].offset = UINT_MAX;
    COFF_CHECK(!coff_serialize(&object, &out, &error));
    COFF_CHECK(strstr(error.data, "relocation field") != NULL);
    object.relocations[COFF_TEXT - 1].data[0].offset = 8;
    object.relocations[COFF_TEXT - 1].count = 65536;
    COFF_CHECK(!coff_serialize(&object, &out, &error));
    COFF_CHECK(strstr(error.data, "65535") != NULL);
    object.relocations[COFF_TEXT - 1].count = 2;
    object.symbols.data[defined].offset = 17;
    COFF_CHECK(!coff_serialize(&object, &out, &error));
    COFF_CHECK(strstr(error.data, "outside") != NULL);
    object.symbols.data[defined].offset = 16;
    object.symbols.data[defined].section = 6;
    COFF_CHECK(!coff_serialize(&object, &out, &error));
    COFF_CHECK(strstr(error.data, "outside") != NULL);
    object.symbols.data[defined].section = COFF_TEXT;
    object.symbols.data[symbol].offset = 1;
    COFF_CHECK(!coff_serialize(&object, &out, &error));
    COFF_CHECK(strstr(error.data, "undefined") != NULL);
    object.symbols.data[symbol].offset = 0;
    object.symbols.data[symbol].external = 0;
    COFF_CHECK(!coff_serialize(&object, &out, &error));
    COFF_CHECK(strstr(error.data, "undefined") != NULL);
    object.symbols.data[symbol].external = 1;
    object.symbols.data[defined].function = 2;
    COFF_CHECK(!coff_serialize(&object, &out, &error));
    COFF_CHECK(strstr(error.data, "function flag") != NULL);
    object.symbols.data[defined].function = 1;
    count = object.sections[COFF_TEXT - 1].count;
    capacity = object.sections[COFF_TEXT - 1].capacity;
    object.sections[COFF_TEXT - 1].count = UINT32_MAX;
    object.sections[COFF_TEXT - 1].capacity = UINT32_MAX;
    COFF_CHECK(!coff_serialize(&object, &out, &error));
    COFF_CHECK(strstr(error.data, "32-bit file limit") != NULL);
    if (SIZE_MAX > UINT32_MAX) {
        object.sections[COFF_TEXT - 1].count = (size_t)UINT32_MAX + 1;
        COFF_CHECK(!coff_serialize(&object, &out, &error));
        COFF_CHECK(strstr(error.data, "32-bit size limit") != NULL);
        COFF_CHECK(!coff_define_symbol(&object, symbol, COFF_TEXT, 0, 1, 0));
        COFF_CHECK(!coff_add_relocation(&object, COFF_TEXT, 0, symbol, COFF_REL32));
    }
    object.sections[COFF_TEXT - 1].count = count;
    object.sections[COFF_TEXT - 1].capacity = 0;
    COFF_CHECK(!coff_serialize(&object, &out, &error));
    COFF_CHECK(strstr(error.data, "section data buffer") != NULL);
    object.sections[COFF_TEXT - 1].capacity = capacity;
    COFF_CHECK(out.count == 9 && bytes_equal(&out, 0, "unchanged", 9));
    COFF_CHECK(coff_serialize(&object, &out, &error));
    COFF_CHECK(error.count == 0);
    check_symbol(&out, defined, 16, COFF_TEXT, 0x20, 3);
    coff_free(&object);
    sb_free(&out);
    sb_free(&error);
}

static void test_vector_growth_and_relocation_limit(void) {
    static const char field[8] = { 0 };
    CoffObject object;
    StrBuf out;
    StrBuf error;
    char name[32];
    int index;
    int inserted = 0;
    int ids_stable = 1;
    coff_init(&object);
    sb_init(&out);
    sb_init(&error);
    sb_addn(&object.sections[COFF_DATA - 1], field, sizeof(field));
    for (index = 0; index < 128; index += 1) {
        snprintf(name, sizeof(name), "external_symbol_%d", index);
        if (coff_symbol(&object, name) != index) ids_stable = 0;
    }
    for (index = 0; index < 128; index += 1) {
        snprintf(name, sizeof(name), "external_symbol_%d", index);
        if (coff_symbol(&object, name) != index) ids_stable = 0;
    }
    COFF_CHECK(ids_stable);
    COFF_CHECK(object.symbols.count == 128);
    for (index = 0; index < 65535; index += 1) {
        inserted += coff_add_relocation(&object, COFF_DATA, 0, index % 128, COFF_ADDR64);
    }
    COFF_CHECK(inserted == 65535);
    COFF_CHECK(!coff_add_relocation(&object, COFF_DATA, 0, 0, COFF_ADDR64));
    COFF_CHECK(object.relocations[COFF_DATA - 1].count == 65535);
    COFF_CHECK(coff_serialize(&object, &out, &error));
    COFF_CHECK(read_u16(&out, section_header(COFF_DATA) + 32) == 65535);
    COFF_CHECK((read_u32(&out, section_header(COFF_DATA) + 36) & 0x01000000u) == 0);
    COFF_CHECK(read_u32(&out, 12) == 128);
    check_relocation(&out, COFF_DATA, 0, 0, 0, COFF_ADDR64);
    check_relocation(&out, COFF_DATA, 65534, 0, 65534 % 128, COFF_ADDR64);
    coff_free(&object);
    COFF_CHECK(object.relocations[COFF_DATA - 1].data == NULL);
    COFF_CHECK(object.sections[COFF_DATA - 1].data == NULL);
    sb_free(&out);
    sb_free(&error);
}

int run_coff_tests(void) {
    coff_checks_run = 0;
    coff_checks_failed = 0;
    test_empty_object();
    test_complete_object();
    test_invalid_requests();
    test_vector_growth_and_relocation_limit();
    printf("COFF: %d checks, %d failed\n", coff_checks_run, coff_checks_failed);
    return coff_checks_failed;
}
