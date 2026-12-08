/*
 * number.c - numbers as the mwmrc and the environment give them: digits, and none of
 * what strtol and strtod take besides (blanks, '+', "0x", exponents). It calls
 * nothing. Its rules are in docs/RULES.md, tested in tests/unit.
 */
#define _POSIX_C_SOURCE 200809L
#include <stdlib.h>
#include <string.h>
#include "mwc.h"

#define DIGITS "0123456789"
/* NUMBER3: no scale or rate needs more. */
#define DECIMAL_MAX 31

static bool digit(char c)
{
	return c >= '0' && c <= '9';
}

/* NUMBER1, NUMBER4 */
const char *number_whole(const char *s, bool negative, long *out)
{
	const char *d = negative && *s == '-' ? s + 1 : s;
	if (!digit(*d))
		return NULL;
	char *end;
	/* Past long's range strtol answers LONG_MIN or LONG_MAX, outside every range. */
	*out = strtol(s, &end, 10);
	return end;
}

/* NUMBER3, NUMBER4 */
const char *number_decimal(const char *s, double *out)
{
	size_t n = strspn(s, DIGITS);
	if (!n)
		return NULL;
	if (s[n] == '.') {
		size_t f = strspn(s + n + 1, DIGITS);
		if (!f)
			return NULL;
		n += 1 + f;
	}
	if (n > DECIMAL_MAX)
		return NULL;
	/* strtod alone would read on into an exponent or "0x". mwc never calls setlocale:
	 * the decimal point is '.'. */
	char buf[DECIMAL_MAX + 1];
	memcpy(buf, s, n);
	buf[n] = '\0';
	*out = strtod(buf, NULL);
	return s + n;
}

/* NUMBER2 */
bool number_setting(const char *s, long min, long max, long *out)
{
	long v;
	const char *end = s ? number_whole(s, min < 0, &v) : NULL;
	if (!end || *end || v < min || v > max)
		return false;
	*out = v;
	return true;
}
