#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <cmocka.h>

#include "mp3tagconv/encoding.h"

/* --- m3tc_is_valid_utf8 tests --- */

static void test_valid_utf8_ascii(void **state)
{
	(void)state;
	const uint8_t data[] = "Hello, world!";
	assert_int_equal(m3tc_is_valid_utf8(data, sizeof(data) - 1), 1);
}

static void test_valid_utf8_korean(void **state)
{
	(void)state;
	/* UTF-8 encoding of "한글" */
	const uint8_t data[] = {0xED, 0x95, 0x9C, 0xEA, 0xB8, 0x80};
	assert_int_equal(m3tc_is_valid_utf8(data, sizeof(data)), 1);
}

static void test_valid_utf8_empty(void **state)
{
	(void)state;
	assert_int_equal(m3tc_is_valid_utf8(NULL, 0), 1);
	const uint8_t empty[] = "";
	assert_int_equal(m3tc_is_valid_utf8(empty, 0), 1);
}

static void test_invalid_utf8_truncated(void **state)
{
	(void)state;
	/* Truncated 3-byte sequence */
	const uint8_t data[] = {0xED, 0x95};
	assert_int_equal(m3tc_is_valid_utf8(data, sizeof(data)), 0);
}

static void test_invalid_utf8_bad_continuation(void **state)
{
	(void)state;
	/* 0xC0 is an overlong encoding */
	const uint8_t data[] = {0xC0, 0x80};
	assert_int_equal(m3tc_is_valid_utf8(data, sizeof(data)), 0);
}

static void test_invalid_utf8_euckr_bytes(void **state)
{
	(void)state;
	/* EUC-KR encoding of "한글" — not valid UTF-8 */
	const uint8_t data[] = {0xC7, 0xD1, 0xB1, 0xDB};
	assert_int_equal(m3tc_is_valid_utf8(data, sizeof(data)), 0);
}

/* --- m3tc_to_utf8 tests --- */

static void test_to_utf8_euckr(void **state)
{
	(void)state;
	/* EUC-KR encoding of "한글" */
	const uint8_t euckr[] = {0xC7, 0xD1, 0xB1, 0xDB};
	size_t out_len = 0;

	char *result = m3tc_to_utf8(euckr, sizeof(euckr), "EUC-KR", &out_len);
	assert_non_null(result);
	assert_int_equal(out_len, 6);

	/* Expected UTF-8: ED 95 9C EA B8 80 */
	assert_memory_equal(result, "\xED\x95\x9C\xEA\xB8\x80", 6);
	free(result);
}

static void test_to_utf8_latin1(void **state)
{
	(void)state;
	/* Latin-1 "café" */
	const uint8_t latin1[] = {0x63, 0x61, 0x66, 0xE9};
	char *result = m3tc_to_utf8(latin1, sizeof(latin1), "ISO-8859-1", NULL);
	assert_non_null(result);
	assert_string_equal(result, "caf\xC3\xA9");
	free(result);
}

static void test_to_utf8_null_input(void **state)
{
	(void)state;
	assert_null(m3tc_to_utf8(NULL, 0, "UTF-8", NULL));
	const uint8_t data[] = {0x41};
	assert_null(m3tc_to_utf8(data, 1, NULL, NULL));
}

static void test_to_utf8_invalid_encoding(void **state)
{
	(void)state;
	const uint8_t data[] = {0x41, 0x42};
	assert_null(m3tc_to_utf8(data, sizeof(data), "NONEXISTENT-ENCODING", NULL));
}

/* --- m3tc_detect_encoding tests --- */

static void test_detect_encoding_euckr(void **state)
{
	(void)state;
	/* Longer EUC-KR sample for better detection: "대한민국 만세" */
	const uint8_t euckr[] = {
		0xB4, 0xEB, 0xC7, 0xD1, 0xB9, 0xCE, 0xB1, 0xB9, 0x20, 0xB8, 0xB8, 0xBC, 0xBC};
	char *enc = m3tc_detect_encoding(euckr, sizeof(euckr));
	assert_non_null(enc);
	/* uchardet might return "EUC-KR", "UHC", "x-windows-949", etc. */
	assert_true(strstr(enc, "EUC") != NULL || strstr(enc, "949") != NULL ||
		    strstr(enc, "euc") != NULL || strstr(enc, "UHC") != NULL ||
		    strstr(enc, "uhc") != NULL);
	free(enc);
}

static void test_detect_encoding_utf8(void **state)
{
	(void)state;
	const uint8_t utf8[] = "This is a plain ASCII string which is valid UTF-8";
	char *enc = m3tc_detect_encoding(utf8, sizeof(utf8) - 1);
	assert_non_null(enc);
	/* Should detect as ASCII or UTF-8 */
	assert_true(strstr(enc, "ASCII") != NULL || strstr(enc, "UTF-8") != NULL ||
		    strstr(enc, "utf-8") != NULL || strstr(enc, "ascii") != NULL);
	free(enc);
}

static void test_detect_encoding_empty(void **state)
{
	(void)state;
	char *enc = m3tc_detect_encoding(NULL, 0);
	assert_non_null(enc);
	assert_string_equal(enc, "UNKNOWN");
	free(enc);
}

/* --- m3tc_recover_mojibake tests --- */

static void test_recover_mojibake_euckr(void **state)
{
	(void)state;
	/*
     * Simulate mojibake scenario:
     * 1. Original: EUC-KR "한글" = {0xC7, 0xD1, 0xB1, 0xDB}
     * 2. Misread as Latin-1, then converted to UTF-8:
     *    0xC7 -> U+00C7 -> C3 87
     *    0xD1 -> U+00D1 -> C3 91
     *    0xB1 -> U+00B1 -> C2 B1
     *    0xDB -> U+00DB -> C3 9B
     * 3. Broken UTF-8: "\xC3\x87\xC3\x91\xC2\xB1\xC3\x9B"
     */
	const char broken[] = "\xC3\x87\xC3\x91\xC2\xB1\xC3\x9B";

	char *recovered = m3tc_recover_mojibake(broken, "EUC-KR");
	assert_non_null(recovered);
	/* Should recover to UTF-8 "한글" = ED 95 9C EA B8 80 */
	assert_string_equal(recovered, "\xED\x95\x9C\xEA\xB8\x80");
	free(recovered);
}

static void test_recover_mojibake_null_input(void **state)
{
	(void)state;
	assert_null(m3tc_recover_mojibake(NULL, "EUC-KR"));
	assert_null(m3tc_recover_mojibake("hello", NULL));
}

/* --- Test runner --- */

int main(void)
{
	const struct CMUnitTest tests[] = {
		cmocka_unit_test(test_valid_utf8_ascii),
		cmocka_unit_test(test_valid_utf8_korean),
		cmocka_unit_test(test_valid_utf8_empty),
		cmocka_unit_test(test_invalid_utf8_truncated),
		cmocka_unit_test(test_invalid_utf8_bad_continuation),
		cmocka_unit_test(test_invalid_utf8_euckr_bytes),

		cmocka_unit_test(test_to_utf8_euckr),
		cmocka_unit_test(test_to_utf8_latin1),
		cmocka_unit_test(test_to_utf8_null_input),
		cmocka_unit_test(test_to_utf8_invalid_encoding),

		cmocka_unit_test(test_detect_encoding_euckr),
		cmocka_unit_test(test_detect_encoding_utf8),
		cmocka_unit_test(test_detect_encoding_empty),

		cmocka_unit_test(test_recover_mojibake_euckr),
		cmocka_unit_test(test_recover_mojibake_null_input),
	};

	return cmocka_run_group_tests(tests, NULL, NULL);
}
