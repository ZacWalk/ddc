#include "pp_once_line_header.h"
#include "./pp_once_line_header.h"

#define PP_LINE_NUMBER 500
#define PP_SOURCE_NAME "virtual-exec.c"
#line PP_LINE_NUMBER PP_SOURCE_NAME
int pp_logical_line = __LINE__;
char *pp_logical_file = __FILE__;

int main(void) {
    if (pp_logical_line != 500) return 1;
    if (pp_logical_file[0] != 'v' || pp_logical_file[12] != '.' ||
        pp_logical_file[14] != '\0') return 2;
    if (pp_header_line != 70) return 3;
    return 0;
}
