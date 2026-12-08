/*
 * number.c: whole numbers and decimals, alone and within a longer value, and what
 * strtol and strtod would take but mwc does not.
 */
#include <limits.h>
#include <string.h>
#include "../../src/mwc.h"
#include "unit.h"

/* number_whole() at s: where it ended, as an offset, or -1; its value in *v. */
static long whole(const char *s, bool negative, long *v)
{
	*v = 12345;
	const char *end = number_whole(s, negative, v);
	return end ? end - s : -1;
}

static long decimal(const char *s, double *v)
{
	*v = -1;
	const char *end = number_decimal(s, v);
	return end ? end - s : -1;
}

/* NUMBER1 */
TEST(whole_digits)
{
	long v;
	CHECK_INT(whole("0", false, &v), 1);
	CHECK_INT(v, 0);
	CHECK_INT(whole("1920", false, &v), 4);
	CHECK_INT(v, 1920);
	CHECK_INT(whole("007", false, &v), 3);
	CHECK_INT(v, 7);
	CHECK_INT(whole("-100", true, &v), 4);
	CHECK_INT(v, -100);
	CHECK_INT(whole("100", true, &v), 3);
	CHECK_INT(v, 100);
	/* Nothing but digits, a '-' only where asked for. */
	static const char *const bad[] = { "", " 5", "\t5", "+5", "-5", "x5", "-", "%" };
	for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); i++) {
		CHECK_INT(whole(bad[i], false, &v), -1);
		CHECK_INT(v, 12345); /* left alone */
	}
	static const char *const bad_neg[] = { "- 5", "+5", " -5", "--5", "-+5" };
	for (size_t i = 0; i < sizeof(bad_neg) / sizeof(*bad_neg); i++)
		CHECK_INT(whole(bad_neg[i], true, &v), -1);
}

/* NUMBER1, NUMBER4: past long's range, the end of the range. */
TEST(whole_too_long)
{
	long v;
	CHECK_INT(whole("99999999999999999999", false, &v), 20);
	CHECK(v == LONG_MAX);
	CHECK_INT(whole("-99999999999999999999", true, &v), 21);
	CHECK(v == LONG_MIN);
}

/* NUMBER4: within a longer value it ends at the first character not its own. */
TEST(within_a_value)
{
	long v;
	CHECK_INT(whole("1920x1080", false, &v), 4);
	CHECK_INT(whole("60%", false, &v), 2);
	CHECK_INT(whole("12 ", false, &v), 2);
	CHECK_INT(whole("0x10", false, &v), 1);
	CHECK_INT(v, 0);
	double d;
	CHECK_INT(decimal("59.94x", &d), 5);
	CHECK(d == 59.94);
	/* What strtod would read on into. */
	CHECK_INT(decimal("1e3", &d), 1);
	CHECK(d == 1);
	CHECK_INT(decimal("0x2", &d), 1);
	CHECK(d == 0);
	CHECK_INT(decimal("1.5e3", &d), 3);
	CHECK(d == 1.5);
}

/* NUMBER3 */
TEST(decimals)
{
	double d;
	CHECK_INT(decimal("2", &d), 1);
	CHECK(d == 2);
	CHECK_INT(decimal("1.25", &d), 4);
	CHECK(d == 1.25);
	CHECK_INT(decimal("0.1", &d), 3);
	CHECK(d == 0.1);
	static const char *const bad[] = {
		"", ".5", "1.", " 1", "+1", "-1", ".", "inf", "nan",
	};
	for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); i++) {
		CHECK_INT(decimal(bad[i], &d), -1);
		CHECK(d == -1);
	}
	/* Up to 31 characters. */
	char s[40];
	memset(s, '0', sizeof(s));
	s[0] = '1';
	s[1] = '.';
	s[31] = '\0';
	CHECK_INT(decimal(s, &d), 31);
	CHECK(d == 1);
	s[31] = '0';
	s[32] = '\0';
	CHECK_INT(decimal(s, &d), -1);
}

/* NUMBER2 */
TEST(settings)
{
	long v = 0;
	CHECK(number_setting("5", 1, 10, &v) && v == 5);
	CHECK(number_setting("1", 1, 10, &v) && v == 1);
	CHECK(number_setting("10", 1, 10, &v) && v == 10);
	CHECK(number_setting("-3", -5, 5, &v) && v == -3);
	v = 77;
	static const char *const bad[] = {
		"", "0", "11", "-1", "+5", " 5", "5 ", "5x", "0x5", "99999999999999999999",
	};
	for (size_t i = 0; i < sizeof(bad) / sizeof(*bad); i++) {
		bool took = number_setting(bad[i], 1, 10, &v);
		if (took)
			fprintf(stderr, "  took \"%s\"\n", bad[i]);
		CHECK(!took);
	}
	CHECK(!number_setting(NULL, 1, 10, &v));
	CHECK(!number_setting("+3", -5, 5, &v));
	/* A '-' only where the range goes below 0, -0 too. */
	CHECK(!number_setting("-0", 0, 10, &v));
	CHECK_INT(v, 77); /* left alone */
}

int main(void)
{
	RUN(whole_digits);
	RUN(whole_too_long);
	RUN(within_a_value);
	RUN(decimals);
	RUN(settings);
	return unit_done();
}
