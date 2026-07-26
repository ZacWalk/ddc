#ifndef DDC_COFF_H
#define DDC_COFF_H

#include "util.h"

enum CoffSection {
    COFF_TEXT = 1,
    COFF_DATA = 2,
    COFF_RDATA = 3,
    COFF_XDATA = 4,
    COFF_PDATA = 5,
    COFF_SECTION_COUNT = 5
};

enum CoffRelocationType {
    COFF_ADDR64 = 1,
    COFF_ADDR32NB = 3,
    COFF_REL32 = 4
};

typedef struct {
    char *name;
    unsigned int offset;
    int section;
    int external;
    int function;
} CoffSymbol;

typedef struct {
    CoffSymbol *data;
    int count;
    int capacity;
} CoffSymbolVec;

typedef struct {
    unsigned int offset;
    int symbol;
    int type;
} CoffRelocation;

typedef struct {
    CoffRelocation *data;
    int count;
    int capacity;
} CoffRelocationVec;

typedef struct {
    StrBuf sections[COFF_SECTION_COUNT];
    CoffSymbolVec symbols;
    CoffRelocationVec relocations[COFF_SECTION_COUNT];
} CoffObject;

void coff_init(CoffObject *object);
void coff_free(CoffObject *object);

/* Names are copied verbatim. New IDs name undefined external symbols.
   Returns -1 for an invalid name or exhausted symbol capacity. */
int coff_symbol(CoffObject *object, const char *name);

/* Define at an existing section offset, including its current end. */
int coff_define_symbol(CoffObject *object, int id, int section,
                       unsigned int offset, int external, int function);

/* The complete relocation field must already exist in the section bytes. */
int coff_add_relocation(CoffObject *object, int section, unsigned int offset,
                        int symbol, int type);

/* Output and error must be initialized buffers distinct from the object's
   sections and each other; error may be NULL. Success replaces output, failure
   leaves it unchanged and replaces error with a diagnostic. */
int coff_serialize(CoffObject *object, StrBuf *out, StrBuf *error);

#endif
