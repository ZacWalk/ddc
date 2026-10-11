#include "crt.h"

#include "util.h"

#include <string.h>

static int lower_case(int c)
{
	return c >= 'A' && c <= 'Z' ? c - 'A' + 'a' : c;
}

static int same_name(const char* left, const char* right)
{
	while (*left != '\0' && lower_case((unsigned char)*left) == lower_case((unsigned char)*right))
	{
		left += 1;
		right += 1;
	}
	return *left == '\0' && *right == '\0';
}

char* crt_header(const char* name, size_t* length)
{
	const CrtHeader* header;
	for (header = crt_headers; header->name != NULL; header += 1)
	{
		StrBuf text;
		int index;
		if (!same_name(header->name, name)) continue;
		sb_init(&text);
		for (index = 0; header->lines[index] != NULL; index += 1) sb_add(&text, header->lines[index]);
		*length = text.count;
		return text.data;
	}
	return NULL;
}
