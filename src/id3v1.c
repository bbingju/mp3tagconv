#include "mp3tagconv/id3v1.h"

#include <string.h>

/**
 * Compute effective length of a fixed-size field by stripping trailing
 * NUL bytes and spaces.
 */
size_t m3tc_id3v1_field_len(const uint8_t *field, size_t max_len)
{
	size_t len = max_len;
	while (len > 0 && (field[len - 1] == '\0' || field[len - 1] == ' '))
		len--;
	return len;
}

/**
 * Parse raw 128-byte ID3v1 block into the tag structure.
 */
static int parse_v1_block(const uint8_t *block, m3tc_id3v1_tag *tag)
{
	/* Verify "TAG" marker */
	if (block[0] != 'T' || block[1] != 'A' || block[2] != 'G')
		return -1;

	memset(tag, 0, sizeof(*tag));

	/* Copy raw fields */
	memcpy(tag->title, block + 3, ID3V1_TITLE_LEN);
	memcpy(tag->artist, block + 33, ID3V1_ARTIST_LEN);
	memcpy(tag->album, block + 63, ID3V1_ALBUM_LEN);
	memcpy(tag->year, block + 93, ID3V1_YEAR_LEN);
	memcpy(tag->comment, block + 97, ID3V1_COMMENT_LEN);
	tag->genre = block[127];

	/* Detect ID3v1.1: comment[28]==0 && comment[29]!=0 means track number */
	if (block[125] == 0 && block[126] != 0) {
		tag->is_v11 = 1;
		tag->track = block[126];
		tag->comment_len = m3tc_id3v1_field_len(tag->comment, 28);
	} else {
		tag->is_v11 = 0;
		tag->track = 0;
		tag->comment_len = m3tc_id3v1_field_len(tag->comment, ID3V1_COMMENT_LEN);
	}

	tag->title_len = m3tc_id3v1_field_len(tag->title, ID3V1_TITLE_LEN);
	tag->artist_len = m3tc_id3v1_field_len(tag->artist, ID3V1_ARTIST_LEN);
	tag->album_len = m3tc_id3v1_field_len(tag->album, ID3V1_ALBUM_LEN);
	tag->year_len = m3tc_id3v1_field_len(tag->year, ID3V1_YEAR_LEN);

	return 0;
}

int m3tc_id3v1_read(FILE *fp, m3tc_id3v1_tag *tag)
{
	if (!fp || !tag)
		return -2;

	/* Seek to 128 bytes before EOF */
	if (fseek(fp, -ID3V1_TAG_SIZE, SEEK_END) != 0)
		return -2;

	uint8_t block[ID3V1_TAG_SIZE];
	if (fread(block, 1, ID3V1_TAG_SIZE, fp) != ID3V1_TAG_SIZE)
		return -2;

	return parse_v1_block(block, tag);
}

int m3tc_id3v1_read_buf(const uint8_t *buf, size_t size, m3tc_id3v1_tag *tag)
{
	if (!buf || !tag || size < ID3V1_TAG_SIZE)
		return -1;

	const uint8_t *block = buf + size - ID3V1_TAG_SIZE;
	return parse_v1_block(block, tag);
}

int m3tc_id3v1_write(FILE *fp, const m3tc_id3v1_tag *tag)
{
	if (!fp || !tag)
		return -1;

	uint8_t block[ID3V1_TAG_SIZE];
	memset(block, 0, ID3V1_TAG_SIZE);

	block[0] = 'T';
	block[1] = 'A';
	block[2] = 'G';

	/* Copy fields, padding with NUL (already zeroed) */
	memcpy(block + 3,
	       tag->title,
	       tag->title_len < ID3V1_TITLE_LEN ? tag->title_len : ID3V1_TITLE_LEN);
	memcpy(block + 33,
	       tag->artist,
	       tag->artist_len < ID3V1_ARTIST_LEN ? tag->artist_len : ID3V1_ARTIST_LEN);
	memcpy(block + 63,
	       tag->album,
	       tag->album_len < ID3V1_ALBUM_LEN ? tag->album_len : ID3V1_ALBUM_LEN);
	memcpy(block + 93,
	       tag->year,
	       tag->year_len < ID3V1_YEAR_LEN ? tag->year_len : ID3V1_YEAR_LEN);

	if (tag->is_v11) {
		size_t clen = tag->comment_len < 28 ? tag->comment_len : 28;
		memcpy(block + 97, tag->comment, clen);
		block[125] = 0;
		block[126] = tag->track;
	} else {
		size_t clen =
			tag->comment_len < ID3V1_COMMENT_LEN ? tag->comment_len : ID3V1_COMMENT_LEN;
		memcpy(block + 97, tag->comment, clen);
	}

	block[127] = tag->genre;

	/* Check if file already has a TAG at the end */
	if (fseek(fp, -ID3V1_TAG_SIZE, SEEK_END) == 0) {
		uint8_t marker[3];
		if (fread(marker, 1, 3, fp) == 3 && marker[0] == 'T' && marker[1] == 'A' &&
		    marker[2] == 'G') {
			/* Overwrite existing tag */
			if (fseek(fp, -ID3V1_TAG_SIZE, SEEK_END) != 0)
				return -2;
		} else {
			/* No existing tag — append */
			if (fseek(fp, 0, SEEK_END) != 0)
				return -2;
		}
	} else {
		/* File too small; append at end */
		if (fseek(fp, 0, SEEK_END) != 0)
			return -2;
	}

	if (fwrite(block, 1, ID3V1_TAG_SIZE, fp) != ID3V1_TAG_SIZE)
		return -2;

	return 0;
}
