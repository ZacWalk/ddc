#include "../dd_test.h"

extern const dd_test_suite ddc_unit_suite;

int main(int argc, char** argv)
{
	static const dd_test_suite* const suites[] = {&ddc_unit_suite};
	return dd_test_main(argc, argv, suites, sizeof(suites) / sizeof(suites[0]));
}

#define DD_TEST_MAIN 1
#include "../dd_test.h"
