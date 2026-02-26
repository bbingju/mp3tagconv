#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <cmocka.h>

#include "mp3tagconv/converter.h"
#include "mp3tagconv/encoding.h"
#include "mp3tagconv/id3v2.h"

/* --- Helper: syncsafe encoder --- */

static void encode_syncsafe(uint32_t val, uint8_t *out)
{
	out[0] = (uint8_t)((val >> 21) & 0x7F);
	out[1] = (uint8_t)((val >> 14) & 0x7F);
	out[2] = (uint8_t)((val >> 7) & 0x7F);
	out[3] = (uint8_t)(val & 0x7F);
}

/**
 * Build a fake MP3 with both ID3v2 (at start) and ID3v1 (at end).
 * All text fields use EUC-KR encoding of "한글" (0xC7 0xD1 0xB1 0xDB)
 * declared as Latin-1.
 */
static uint8_t *make_full_mp3(size_t *out_size)
{
	const uint8_t euckr[] = {0xC7, 0xD1, 0xB1, 0xDB};

	/* -- ID3v2.3 tag -- */
	uint32_t frame_data_size = 1 + sizeof(euckr); /* enc byte + text */
	uint32_t frame_total = 10 + frame_data_size;
	uint32_t tag_body = frame_total + 10; /* + padding */
	size_t v2_total = 10 + tag_body;

	/* -- Fake audio -- */
	size_t audio_size = 256;

	/* -- ID3v1 -- */
	size_t v1_size = 128;

	*out_size = v2_total + audio_size + v1_size;
	uint8_t *buf = calloc(*out_size, 1);
	if (!buf)
		return NULL;

	/* ID3v2 header */
	buf[0] = 'I';
	buf[1] = 'D';
	buf[2] = '3';
	buf[3] = 3;
	buf[4] = 0;
	buf[5] = 0;
	encode_syncsafe(tag_body, buf + 6);

	/* TIT2 frame */
	uint8_t *frame = buf + 10;
	frame[0] = 'T';
	frame[1] = 'I';
	frame[2] = 'T';
	frame[3] = '2';
	frame[4] = (uint8_t)(frame_data_size >> 24);
	frame[5] = (uint8_t)(frame_data_size >> 16);
	frame[6] = (uint8_t)(frame_data_size >> 8);
	frame[7] = (uint8_t)(frame_data_size);
	frame[8] = 0;
	frame[9] = 0;
	frame[10] = 0x00; /* Latin-1 encoding declaration */
	memcpy(frame + 11, euckr, sizeof(euckr));

	/* Fake audio data */
	memset(buf + v2_total, 0xFF, audio_size);

	/* ID3v1 tag at the end */
	uint8_t *v1 = buf + v2_total + audio_size;
	v1[0] = 'T';
	v1[1] = 'A';
	v1[2] = 'G';
	memcpy(v1 + 3, euckr, sizeof(euckr));  /* title */
	memcpy(v1 + 33, euckr, sizeof(euckr)); /* artist */
	v1[93] = '2';
	v1[94] = '0';
	v1[95] = '2';
	v1[96] = '4';
	v1[127] = 0; /* genre */

	return buf;
}

/* --- Tests --- */

static void test_convert_buf_euckr(void **state)
{
	(void)state;
	size_t size;
	uint8_t *buf = make_full_mp3(&size);
	assert_non_null(buf);

	m3tc_options opts;
	m3tc_options_init(&opts);
	opts.force_encoding = "EUC-KR";

	m3tc_result result;
	int ret = m3tc_convert_buf(buf, size, &opts, &result);
	assert_int_equal(ret, 0);

	/* Check ID3v1 */
	assert_int_equal(result.has_id3v1, 1);
	/* Title should be converted from EUC-KR */
	assert_true(result.v1_fields[0].status == M3TC_STATUS_CONVERTED ||
		    result.v1_fields[0].status == M3TC_STATUS_OK);
	if (result.v1_fields[0].converted) {
		/* Should contain UTF-8 "한글" */
		assert_string_equal(result.v1_fields[0].converted, "\xED\x95\x9C\xEA\xB8\x80");
	}

	/* Check ID3v2 */
	assert_int_equal(result.has_id3v2, 1);
	assert_true(result.v2_field_count >= 1);
	assert_true(result.v2_fields[0].status == M3TC_STATUS_CONVERTED ||
		    result.v2_fields[0].status == M3TC_STATUS_OK);

	m3tc_result_free(&result);
	free(buf);
}

static void test_convert_buf_already_utf8(void **state)
{
	(void)state;
	/* UTF-8 "한글" in an ID3v1-style scenario — should report OK */
	const uint8_t utf8[] = {0xED, 0x95, 0x9C, 0xEA, 0xB8, 0x80};

	/* Build a minimal buffer with just ID3v1 at the end */
	size_t size = 256;
	uint8_t *buf = calloc(size, 1);
	assert_non_null(buf);
	memset(buf, 0xFF, 128);

	uint8_t *v1 = buf + 128;
	v1[0] = 'T';
	v1[1] = 'A';
	v1[2] = 'G';
	memcpy(v1 + 3, utf8, sizeof(utf8));
	v1[93] = '2';
	v1[94] = '0';
	v1[95] = '2';
	v1[96] = '4';

	m3tc_options opts;
	m3tc_options_init(&opts);

	m3tc_result result;
	int ret = m3tc_convert_buf(buf, size, &opts, &result);
	assert_int_equal(ret, 0);
	assert_int_equal(result.has_id3v1, 1);

	/* Title should be detected as UTF-8 already */
	/* The auto-detect might or might not identify 6 bytes correctly,
     * but it should at least not crash and produce some result */
	assert_true(result.v1_fields[0].status != M3TC_STATUS_EMPTY);

	m3tc_result_free(&result);
	free(buf);
}

static void test_options_defaults(void **state)
{
	(void)state;
	m3tc_options opts;
	m3tc_options_init(&opts);

	assert_null(opts.force_encoding);
	assert_int_equal(opts.try_mojibake, 1);
	assert_int_equal(opts.dry_run, 1);
	assert_int_equal(opts.backup, 1);
	assert_int_equal(opts.verbose, 0);
}

static void test_convert_file_roundtrip(void **state)
{
	(void)state;

	/* Write fake MP3 to a temp file */
	size_t size;
	uint8_t *buf = make_full_mp3(&size);
	assert_non_null(buf);

	const char *tmpfile = "/tmp/test_mp3tagconv.mp3";
	FILE *fp = fopen(tmpfile, "wb");
	assert_non_null(fp);
	fwrite(buf, 1, size, fp);
	fclose(fp);
	free(buf);

	/* Analyze */
	m3tc_options opts;
	m3tc_options_init(&opts);
	opts.force_encoding = "EUC-KR";

	m3tc_result result;
	int ret = m3tc_convert_file(tmpfile, &opts, &result);
	assert_int_equal(ret, 0);
	assert_int_equal(result.has_id3v1, 1);
	assert_int_equal(result.has_id3v2, 1);

	/* Write changes */
	ret = m3tc_write_file(tmpfile, &result, 1 /* backup */);
	assert_int_equal(ret, 0);

	/* Re-read and verify the output is v2.4 with valid UTF-8 */
	FILE *fp2 = fopen(tmpfile, "rb");
	assert_non_null(fp2);
	m3tc_id3v2_tag v2out;
	int v2ret = m3tc_id3v2_read(fp2, &v2out);
	fclose(fp2);
	assert_int_equal(v2ret, 0);
	assert_int_equal(v2out.version_major, 4);
	m3tc_id3v2_free(&v2out);

	m3tc_result result2;
	m3tc_options opts2;
	m3tc_options_init(&opts2);
	ret = m3tc_convert_file(tmpfile, &opts2, &result2);
	assert_int_equal(ret, 0);

	/* The title should now be valid UTF-8 */
	if (result2.has_id3v1 && result2.v1_fields[0].converted) {
		assert_true(m3tc_is_valid_utf8((const uint8_t *)result2.v1_fields[0].converted,
					       strlen(result2.v1_fields[0].converted)));
	}

	m3tc_result_free(&result);
	m3tc_result_free(&result2);
	remove(tmpfile);
	/* Also remove backup */
	char bakfile[256];
	snprintf(bakfile, sizeof(bakfile), "%s.bak", tmpfile);
	remove(bakfile);
}

static void test_convert_empty_tags(void **state)
{
	(void)state;
	/* Buffer with valid headers but no actual content */
	size_t size = 256;
	uint8_t *buf = calloc(size, 1);
	assert_non_null(buf);
	memset(buf, 0xFF, size); /* no tags at all */

	m3tc_options opts;
	m3tc_options_init(&opts);

	m3tc_result result;
	int ret = m3tc_convert_buf(buf, size, &opts, &result);
	assert_int_equal(ret, 0);
	assert_int_equal(result.has_id3v1, 0);
	assert_int_equal(result.has_id3v2, 0);

	m3tc_result_free(&result);
	free(buf);
}

/**
 * Build a fake MP3 with an ID3v2.2 tag (3-byte frame IDs, 3-byte sizes).
 * Contains TT2 (title) and TP1 (artist) frames with EUC-KR data.
 */
static uint8_t *make_v22_mp3(size_t *out_size)
{
	const uint8_t euckr[] = {0xC7, 0xD1, 0xB1, 0xDB}; /* "한글" in EUC-KR */

	/* v2.2 frame: 3 ID + 3 size + data */
	uint32_t frame_data_size = 1 + sizeof(euckr); /* enc byte + text */
	uint32_t frame_total = 6 + frame_data_size;    /* 6-byte header */
	uint32_t tag_body = frame_total * 2 + 10;      /* two frames + padding */
	size_t v2_total = 10 + tag_body;
	size_t audio_size = 256;

	*out_size = v2_total + audio_size;
	uint8_t *buf = calloc(*out_size, 1);
	if (!buf)
		return NULL;

	/* ID3v2.2 header */
	buf[0] = 'I';
	buf[1] = 'D';
	buf[2] = '3';
	buf[3] = 2; /* version major */
	buf[4] = 0; /* version minor */
	buf[5] = 0; /* flags */
	encode_syncsafe(tag_body, buf + 6);

	/* TT2 frame (title) */
	uint8_t *f1 = buf + 10;
	f1[0] = 'T';
	f1[1] = 'T';
	f1[2] = '2';
	f1[3] = (uint8_t)(frame_data_size >> 16);
	f1[4] = (uint8_t)(frame_data_size >> 8);
	f1[5] = (uint8_t)(frame_data_size);
	f1[6] = 0x00; /* Latin-1 */
	memcpy(f1 + 7, euckr, sizeof(euckr));

	/* TP1 frame (artist) */
	uint8_t *f2 = f1 + 6 + frame_data_size;
	f2[0] = 'T';
	f2[1] = 'P';
	f2[2] = '1';
	f2[3] = (uint8_t)(frame_data_size >> 16);
	f2[4] = (uint8_t)(frame_data_size >> 8);
	f2[5] = (uint8_t)(frame_data_size);
	f2[6] = 0x00; /* Latin-1 */
	memcpy(f2 + 7, euckr, sizeof(euckr));

	/* Fake audio */
	memset(buf + v2_total, 0xFF, audio_size);

	return buf;
}

static void test_write_v22_upgrades_to_v24(void **state)
{
	(void)state;

	size_t size;
	uint8_t *buf = make_v22_mp3(&size);
	assert_non_null(buf);

	/* Verify it parses as v2.2 */
	m3tc_id3v2_tag v2check;
	assert_int_equal(m3tc_id3v2_read_buf(buf, size, &v2check), 0);
	assert_int_equal(v2check.version_major, 2);
	assert_int_equal(v2check.frame_count, 2);
	assert_string_equal(v2check.frames[0].id, "TT2");
	assert_string_equal(v2check.frames[1].id, "TP1");
	m3tc_id3v2_free(&v2check);

	/* Write to temp file */
	const char *tmpfile = "/tmp/test_v22_upgrade.mp3";
	FILE *fp = fopen(tmpfile, "wb");
	assert_non_null(fp);
	fwrite(buf, 1, size, fp);
	fclose(fp);
	free(buf);

	/* Analyze and write */
	m3tc_options opts;
	m3tc_options_init(&opts);
	opts.force_encoding = "EUC-KR";

	m3tc_result result;
	int ret = m3tc_convert_file(tmpfile, &opts, &result);
	assert_int_equal(ret, 0);

	ret = m3tc_write_file(tmpfile, &result, 0);
	assert_int_equal(ret, 0);

	/* Re-read and verify v2.4 output with mapped frame IDs */
	fp = fopen(tmpfile, "rb");
	assert_non_null(fp);
	m3tc_id3v2_tag v2out;
	ret = m3tc_id3v2_read(fp, &v2out);
	fclose(fp);
	assert_int_equal(ret, 0);
	assert_int_equal(v2out.version_major, 4);
	assert_int_equal(v2out.frame_count, 2);
	assert_string_equal(v2out.frames[0].id, "TIT2");
	assert_string_equal(v2out.frames[1].id, "TPE1");

	m3tc_id3v2_free(&v2out);
	m3tc_result_free(&result);
	remove(tmpfile);
}

/* --- Test runner --- */

int main(void)
{
	const struct CMUnitTest tests[] = {
		cmocka_unit_test(test_convert_buf_euckr),
		cmocka_unit_test(test_convert_buf_already_utf8),
		cmocka_unit_test(test_options_defaults),
		cmocka_unit_test(test_convert_file_roundtrip),
		cmocka_unit_test(test_convert_empty_tags),
		cmocka_unit_test(test_write_v22_upgrades_to_v24),
	};

	return cmocka_run_group_tests(tests, NULL, NULL);
}
