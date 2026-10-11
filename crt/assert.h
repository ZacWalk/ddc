/* No guard: assert means what NDEBUG says each time this is included. */
#undef assert
#if __STDC_VERSION__ < 202311L
#undef static_assert
#define static_assert _Static_assert
#endif
void _wassert(const unsigned short* message, const unsigned short* file, unsigned int line);
#ifdef NDEBUG
#define assert(condition) ((void)0)
#else
#define _DDC_WIDE_(text) L##text
#define _DDC_WIDE(text) _DDC_WIDE_(text)
#define assert(condition) \
	((void)(!!(condition) || (_wassert(_DDC_WIDE(#condition), _DDC_WIDE(__FILE__), (unsigned int)__LINE__), 0)))
#endif
