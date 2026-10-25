/* Character constants and string literals with encoding prefixes. u8 character
   constants are C23; the rest are C11. Universal character names are spelled
   with escapes so this file stays plain ASCII. */
int printf(const char *format, ...);

static const unsigned char utf8_string[] = u8"hi";
static const unsigned short utf16_string[] = u"hi";
static const unsigned int utf32_string[] = U"hi";
static const unsigned short wide_string[] = L"hi";

int main(void) {
    unsigned char utf8_char = u8'A';
    unsigned short utf16_char = u'A';
    unsigned int utf32_char = U'A';
    unsigned short wide_char = L'A';
    int ordinary_char = 'A';

    /* Every prefix agrees on a character from the basic set. */
    if (utf8_char != 65 || utf16_char != 65 || utf32_char != 65) return 1;
    if (wide_char != 65 || ordinary_char != 65) return 2;

    /* A code unit is as wide as its prefix says. */
    if (sizeof(u8"hi") != 3) return 3;
    if (sizeof(u"hi") != 6) return 4;
    if (sizeof(U"hi") != 12) return 5;
    if (sizeof(L"hi") != 6) return 6;
    if (sizeof(u8'A') != 1) return 7;
    if (sizeof(u'A') != 2) return 8;
    if (sizeof(U'A') != 4) return 9;
    if (sizeof('A') != 4) return 10;

    /* Contents, including the terminator. */
    if (utf8_string[0] != 104 || utf8_string[1] != 105 || utf8_string[2] != 0) return 11;
    if (utf16_string[0] != 104 || utf16_string[1] != 105 || utf16_string[2] != 0) return 12;
    if (utf32_string[0] != 104 || utf32_string[1] != 105 || utf32_string[2] != 0) return 13;
    if (wide_string[0] != 104 || wide_string[2] != 0) return 14;

    /* A universal character name names a character, so each encoding renders
       it its own way: two UTF-8 bytes, one UTF-16 unit, one UTF-32 unit. */
    if (u8"\u00e9"[0] != 195 || u8"\u00e9"[1] != 169) return 15;
    if (u"\u00e9"[0] != 233) return 16;
    if (U'\u00e9' != 233) return 17;
    if (U"\U0001f600"[0] != 128512) return 18;
    /* Outside the basic plane UTF-16 needs a surrogate pair. */
    if (u"\U0001f600"[0] != 55357 || u"\U0001f600"[1] != 56832) return 19;
    if (sizeof(u"\U0001f600") != 6) return 20;

    /* An escape other than a universal character name gives the unit value
       exactly as written, and only has to fit the unit (C23 6.4.4.4p9). */
    if (u"\x41"[0] != 65 || "\x41"[0] != 65) return 21;
    if (u8'\xff' != 255) return 27;
    if (u8'\200' != 128) return 28;
    if (u'\xffff' != 65535) return 29;

    /* Concatenation: an unprefixed piece joins the encoding of its neighbour,
       whichever side it is on. */
    if (sizeof(u"ab" "cd") != 10) return 22;
    if (u"ab" "cd"[2] != 99) return 23;
    if (sizeof("ab" u"cd") != 10) return 24;
    if ("ab" u"cd"[0] != 97) return 25;
    if (sizeof("ab" "cd") != 5) return 26;

    printf("literals %d %d %d %d\n", (int)sizeof(u8"hi"), (int)sizeof(u"hi"), (int)sizeof(U"hi"),
           (int)u8'A');
    return 0;
}
