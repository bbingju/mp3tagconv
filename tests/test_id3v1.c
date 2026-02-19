#include <setjmp.h>
#include <stdarg.h>
#include <stddef.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

#include <cmocka.h>

#include "mp3tagconv/id3v1.h"

/**
 * Build a minimal fake MP3 buffer with an ID3v1 tag at the end.
 * The buffer is 256 bytes: 128 bytes of "audio" + 128 bytes of ID3v1.
 */
static uint8_t *make_v1_buffer(const char *title,
			       const char *artist,
			       const char *album,
			       const char *year,
			       const char *comment,
			       uint8_t track,
			       uint8_t genre)
{
	uint8_t *buf = calloc(256, 1);
	if (!buf)
		return NULL;

	/* Fill the first 128 bytes with dummy audio data */
	memset(buf, 0xFF, 128);

	uint8_t *tag = buf + 128;
	tag[0] = 'T';
	tag[1] = 'A';
	tag[2] = 'G';

	if (title)
		memcpy(tag + 3, title, strlen(title) < 30 ? strlen(title) : 30);
	if (artist)
		memcpy(tag + 33, artist, strlen(artist) < 30 ? strlen(artist) : 30);
	if (album)
		memcpy(tag + 63, album, strlen(album) < 30 ? strlen(album) : 30);
	if (year)
		memcpy(tag + 93, year, strlen(year) < 4 ? strlen(year) : 4);

	if (track > 0) {
		/* ID3v1.1: comment[28]=0, comment[29]=track */
		if (comment) {
			size_t clen = strlen(comment) < 28 ? strlen(comment) : 28;
			memcpy(tag + 97, comment, clen);
		}
		tag[125] = 0;
		tag[126] = track;
	} else if (comment) {
		size_t clen = strlen(comment) < 30 ? strlen(comment) : 30;
		memcpy(tag + 97, comment, clen);
	}

	tag[127] = genre;
	return buf;
}

/* --- Tests --- */

static void test_v1_read_basic(void **state)
{
	(void)state;
	uint8_t *buf = make_v1_buffer(
		"Test Title", "Test Artist", "Test Album", "2024", "A comment", 5, 12);
	assert_non_null(buf);

	m3tc_id3v1_tag tag;
	int ret = m3tc_id3v1_read_buf(buf, 256, &tag);
	assert_int_equal(ret, 0);

	assert_int_equal(tag.title_len, 10);
	assert_memory_equal(tag.title, "Test Title", 10);

	assert_int_equal(tag.artist_len, 11);
	assert_memory_equal(tag.artist, "Test Artist", 11);

	assert_int_equal(tag.album_len, 10);
	assert_memory_equal(tag.album, "Test Album", 10);

	assert_int_equal(tag.year_len, 4);
	assert_memory_equal(tag.year, "2024", 4);

	assert_int_equal(tag.is_v11, 1);
	assert_int_equal(tag.track, 5);
	assert_int_equal(tag.genre, 12);

	free(buf);
}

static void test_v1_read_euckr_raw(void **state)
{
	(void)state;
	/* ID3v1 tag with EUC-KR encoded title "한글테스트" */
	uint8_t euckr_title[] = {0xC7, 0xD1, 0xB1, 0xDB, 0xC5, 0xD7, 0xBD, 0xBA, 0xC6, 0xAE};

	uint8_t *buf = make_v1_buffer(NULL, NULL, NULL, "2024", NULL, 1, 0);
	assert_non_null(buf);

	/* Write raw EUC-KR bytes into the title field */
	memcpy(buf + 128 + 3, euckr_title, sizeof(euckr_title));

	m3tc_id3v1_tag tag;
	int ret = m3tc_id3v1_read_buf(buf, 256, &tag);
	assert_int_equal(ret, 0);

	/* The raw bytes should be preserved exactly */
	assert_int_equal(tag.title_len, sizeof(euckr_title));
	assert_memory_equal(tag.title, euckr_title, sizeof(euckr_title));

	free(buf);
}

static void test_v1_no_tag(void **state)
{
	(void)state;
	/* Buffer with no TAG marker */
	uint8_t buf[256];
	memset(buf, 0, sizeof(buf));

	m3tc_id3v1_tag tag;
	int ret = m3tc_id3v1_read_buf(buf, sizeof(buf), &tag);
	assert_int_equal(ret, -1); /* no tag found */
}

static void test_v1_too_small(void **state)
{
	(void)state;
	uint8_t buf[64] = {0};
	m3tc_id3v1_tag tag;
	int ret = m3tc_id3v1_read_buf(buf, sizeof(buf), &tag);
	assert_int_equal(ret, -1);
}

static void test_v1_field_len_padding(void **state)
{
	(void)state;
	/* Field padded with spaces and NULs */
	uint8_t field[30];
	memset(field, ' ', sizeof(field));
	memcpy(field, "Hello", 5);
	field[28] = '\0';
	field[29] = '\0';

	assert_int_equal(m3tc_id3v1_field_len(field, 30), 5);
}

static void test_v1_field_len_full(void **state)
{
	(void)state;
	/* Field completely filled with non-space non-NUL bytes */
	uint8_t field[30];
	memset(field, 'X', sizeof(field));

	assert_int_equal(m3tc_id3v1_field_len(field, 30), 30);
}

static void test_v1_v10_no_track(void **state)
{
	(void)state;
	/* ID3v1.0: no track number — comment[28] != 0 */
	uint8_t *buf = make_v1_buffer(
		"Title", "Artist", "Album", "2024", "This is a long comment!!!!", 0, 0);
	assert_non_null(buf);

	m3tc_id3v1_tag tag;
	int ret = m3tc_id3v1_read_buf(buf, 256, &tag);
	assert_int_equal(ret, 0);
	assert_int_equal(tag.is_v11, 0);
	assert_int_equal(tag.track, 0);

	free(buf);
}

/* --- Test runner --- */

int main(void)
{
	const struct CMUnitTest tests[] = {
		cmocka_unit_test(test_v1_read_basic),
		cmocka_unit_test(test_v1_read_euckr_raw),
		cmocka_unit_test(test_v1_no_tag),
		cmocka_unit_test(test_v1_too_small),
		cmocka_unit_test(test_v1_field_len_padding),
		cmocka_unit_test(test_v1_field_len_full),
		cmocka_unit_test(test_v1_v10_no_track),
	};

	return cmocka_run_group_tests(tests, NULL, NULL);
}
