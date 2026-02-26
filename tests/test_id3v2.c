#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <cmocka.h>

#include "mp3tagconv/id3v2.h"

/**
 * Encode a 32-bit value as a syncsafe integer (4 bytes, 7 bits each).
 */
static void encode_syncsafe(uint32_t val, uint8_t *out)
{
	out[0] = (uint8_t)((val >> 21) & 0x7F);
	out[1] = (uint8_t)((val >> 14) & 0x7F);
	out[2] = (uint8_t)((val >> 7) & 0x7F);
	out[3] = (uint8_t)(val & 0x7F);
}

/**
 * Build a minimal ID3v2.3 tag buffer with a single text frame.
 * Returns a heap-allocated buffer. Caller must free.
 * total_size receives the total buffer size.
 */
static uint8_t *make_v23_single_frame(const char *frame_id,
				      uint8_t encoding,
				      const uint8_t *text_data,
				      size_t text_len,
				      size_t *total_size)
{
	/* Frame: 4 ID + 4 size (BE) + 2 flags + 1 encoding + text_data */
	uint32_t frame_data_size = 1 + (uint32_t)text_len; /* encoding byte + text */
	uint32_t frame_total = 10 + frame_data_size;

	/* Pad to make it fit nicely */
	uint32_t tag_body_size = frame_total + 10; /* some padding */

	/* Total: 10 (header) + tag_body_size */
	*total_size = 10 + tag_body_size;
	uint8_t *buf = calloc(*total_size, 1);
	if (!buf)
		return NULL;

	/* ID3v2.3 header */
	buf[0] = 'I';
	buf[1] = 'D';
	buf[2] = '3';
	buf[3] = 3; /* version major */
	buf[4] = 0; /* version minor */
	buf[5] = 0; /* flags */
	encode_syncsafe(tag_body_size, buf + 6);

	/* Frame header at offset 10 */
	uint8_t *frame = buf + 10;
	memcpy(frame, frame_id, 4);
	/* v2.3 uses big-endian 32-bit for frame size */
	frame[4] = (uint8_t)(frame_data_size >> 24);
	frame[5] = (uint8_t)(frame_data_size >> 16);
	frame[6] = (uint8_t)(frame_data_size >> 8);
	frame[7] = (uint8_t)(frame_data_size);
	frame[8] = 0; /* flags */
	frame[9] = 0;

	/* Frame data: encoding byte + text */
	frame[10] = encoding;
	if (text_len > 0)
		memcpy(frame + 11, text_data, text_len);

	return buf;
}

/**
 * Build a v2.4 tag with a single text frame (syncsafe frame sizes).
 */
static uint8_t *make_v24_single_frame(const char *frame_id,
				      uint8_t encoding,
				      const uint8_t *text_data,
				      size_t text_len,
				      size_t *total_size)
{
	uint32_t frame_data_size = 1 + (uint32_t)text_len;
	uint32_t frame_total = 10 + frame_data_size;
	uint32_t tag_body_size = frame_total + 10;

	*total_size = 10 + tag_body_size;
	uint8_t *buf = calloc(*total_size, 1);
	if (!buf)
		return NULL;

	buf[0] = 'I';
	buf[1] = 'D';
	buf[2] = '3';
	buf[3] = 4;
	buf[4] = 0;
	buf[5] = 0;
	encode_syncsafe(tag_body_size, buf + 6);

	uint8_t *frame = buf + 10;
	memcpy(frame, frame_id, 4);
	/* v2.4 uses syncsafe for frame sizes */
	encode_syncsafe(frame_data_size, frame + 4);
	frame[8] = 0;
	frame[9] = 0;

	frame[10] = encoding;
	if (text_len > 0)
		memcpy(frame + 11, text_data, text_len);

	return buf;
}

/* --- Tests --- */

static void test_v2_read_v23_latin1(void **state)
{
	(void)state;
	const uint8_t text[] = "Test Title";
	size_t total;
	uint8_t *buf =
		make_v23_single_frame("TIT2", ID3V2_ENC_LATIN1, text, sizeof(text) - 1, &total);
	assert_non_null(buf);

	m3tc_id3v2_tag tag;
	int ret = m3tc_id3v2_read_buf(buf, total, &tag);
	assert_int_equal(ret, 0);
	assert_int_equal(tag.version_major, 3);
	assert_int_equal(tag.frame_count, 1);

	assert_string_equal(tag.frames[0].id, "TIT2");
	assert_int_equal(tag.frames[0].encoding, ID3V2_ENC_LATIN1);
	assert_int_equal(tag.frames[0].data_len, sizeof(text) - 1);
	assert_memory_equal(tag.frames[0].data, text, sizeof(text) - 1);

	m3tc_id3v2_free(&tag);
	free(buf);
}

static void test_v2_read_v23_euckr_as_latin1(void **state)
{
	(void)state;
	/* EUC-KR "한글" declared as Latin-1 (common in old Korean tools) */
	const uint8_t euckr[] = {0xC7, 0xD1, 0xB1, 0xDB};
	size_t total;
	uint8_t *buf =
		make_v23_single_frame("TIT2", ID3V2_ENC_LATIN1, euckr, sizeof(euckr), &total);
	assert_non_null(buf);

	m3tc_id3v2_tag tag;
	int ret = m3tc_id3v2_read_buf(buf, total, &tag);
	assert_int_equal(ret, 0);

	/* Raw bytes should be preserved regardless of declared encoding */
	assert_int_equal(tag.frames[0].data_len, 4);
	assert_memory_equal(tag.frames[0].data, euckr, 4);
	assert_int_equal(tag.frames[0].encoding, ID3V2_ENC_LATIN1);

	m3tc_id3v2_free(&tag);
	free(buf);
}

static void test_v2_read_v24_utf8(void **state)
{
	(void)state;
	/* UTF-8 "한글" */
	const uint8_t utf8[] = {0xED, 0x95, 0x9C, 0xEA, 0xB8, 0x80};
	size_t total;
	uint8_t *buf = make_v24_single_frame("TIT2", ID3V2_ENC_UTF8, utf8, sizeof(utf8), &total);
	assert_non_null(buf);

	m3tc_id3v2_tag tag;
	int ret = m3tc_id3v2_read_buf(buf, total, &tag);
	assert_int_equal(ret, 0);
	assert_int_equal(tag.version_major, 4);
	assert_int_equal(tag.frames[0].encoding, ID3V2_ENC_UTF8);
	assert_memory_equal(tag.frames[0].data, utf8, sizeof(utf8));

	m3tc_id3v2_free(&tag);
	free(buf);
}

static void test_v2_no_tag(void **state)
{
	(void)state;
	/* Buffer without ID3 marker */
	uint8_t buf[64];
	memset(buf, 0xFF, sizeof(buf));

	m3tc_id3v2_tag tag;
	int ret = m3tc_id3v2_read_buf(buf, sizeof(buf), &tag);
	assert_int_equal(ret, -1);
}

static void test_v2_find_frame(void **state)
{
	(void)state;
	const uint8_t text[] = "Found";
	size_t total;
	uint8_t *buf =
		make_v23_single_frame("TPE1", ID3V2_ENC_LATIN1, text, sizeof(text) - 1, &total);
	assert_non_null(buf);

	m3tc_id3v2_tag tag;
	m3tc_id3v2_read_buf(buf, total, &tag);

	const m3tc_id3v2_frame *f = m3tc_id3v2_find_frame(&tag, "TPE1");
	assert_non_null(f);
	assert_string_equal(f->id, "TPE1");

	/* Non-existent frame */
	assert_null(m3tc_id3v2_find_frame(&tag, "TALB"));

	m3tc_id3v2_free(&tag);
	free(buf);
}

static void test_v2_encoding_names(void **state)
{
	(void)state;
	assert_string_equal(m3tc_id3v2_encoding_name(0x00), "ISO-8859-1");
	assert_string_equal(m3tc_id3v2_encoding_name(0x01), "UTF-16");
	assert_string_equal(m3tc_id3v2_encoding_name(0x02), "UTF-16BE");
	assert_string_equal(m3tc_id3v2_encoding_name(0x03), "UTF-8");
	/* Unknown should default to Latin-1 */
	assert_string_equal(m3tc_id3v2_encoding_name(0xFF), "ISO-8859-1");
}

static void test_v2_empty_frame(void **state)
{
	(void)state;
	/* Frame with only the encoding byte, no text data */
	size_t total;
	uint8_t *buf = make_v23_single_frame("TIT2", ID3V2_ENC_LATIN1, NULL, 0, &total);
	assert_non_null(buf);

	m3tc_id3v2_tag tag;
	int ret = m3tc_id3v2_read_buf(buf, total, &tag);
	assert_int_equal(ret, 0);
	assert_int_equal(tag.frame_count, 1);
	assert_int_equal(tag.frames[0].data_len, 0);

	m3tc_id3v2_free(&tag);
	free(buf);
}

static void test_v22_to_v24_mapping(void **state)
{
	(void)state;

	/* Known mappings */
	assert_string_equal(m3tc_id3v2_map_v22_to_v24("TT2"), "TIT2");
	assert_string_equal(m3tc_id3v2_map_v22_to_v24("TP1"), "TPE1");
	assert_string_equal(m3tc_id3v2_map_v22_to_v24("TAL"), "TALB");
	assert_string_equal(m3tc_id3v2_map_v22_to_v24("TRK"), "TRCK");
	assert_string_equal(m3tc_id3v2_map_v22_to_v24("TCO"), "TCON");
	assert_string_equal(m3tc_id3v2_map_v22_to_v24("TYE"), "TDRC");
	assert_string_equal(m3tc_id3v2_map_v22_to_v24("TXX"), "TXXX");

	/* Unknown IDs return NULL */
	assert_null(m3tc_id3v2_map_v22_to_v24("ZZZ"));
	assert_null(m3tc_id3v2_map_v22_to_v24(""));
	assert_null(m3tc_id3v2_map_v22_to_v24(NULL));
}

/* --- Test runner --- */

int main(void)
{
	const struct CMUnitTest tests[] = {
		cmocka_unit_test(test_v2_read_v23_latin1),
		cmocka_unit_test(test_v2_read_v23_euckr_as_latin1),
		cmocka_unit_test(test_v2_read_v24_utf8),
		cmocka_unit_test(test_v2_no_tag),
		cmocka_unit_test(test_v2_find_frame),
		cmocka_unit_test(test_v2_encoding_names),
		cmocka_unit_test(test_v2_empty_frame),
		cmocka_unit_test(test_v22_to_v24_mapping),
	};

	return cmocka_run_group_tests(tests, NULL, NULL);
}
