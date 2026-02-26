#include "mp3tagconv/id3v2.h"

#include <stdlib.h>
#include <string.h>

/**
 * Decode a 4-byte syncsafe integer (ID3v2 size encoding).
 * Each byte uses only 7 bits (MSB is always 0).
 */
static uint32_t decode_syncsafe(const uint8_t *b)
{
	return ((uint32_t)b[0] << 21) | ((uint32_t)b[1] << 14) | ((uint32_t)b[2] << 7) |
	       (uint32_t)b[3];
}

/**
 * Decode a regular 4-byte big-endian integer (used for v2.3 frame sizes).
 */
static uint32_t decode_be32(const uint8_t *b)
{
	return ((uint32_t)b[0] << 24) | ((uint32_t)b[1] << 16) | ((uint32_t)b[2] << 8) |
	       (uint32_t)b[3];
}

/**
 * Decode a 3-byte big-endian integer (used for v2.2 frame sizes).
 */
static uint32_t decode_be24(const uint8_t *b)
{
	return ((uint32_t)b[0] << 16) | ((uint32_t)b[1] << 8) | (uint32_t)b[2];
}

/**
 * Check if a frame ID character is valid (uppercase A-Z or 0-9).
 */
static int is_valid_frame_char(uint8_t c)
{
	return (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9');
}

/**
 * Check if a frame ID looks like a text frame (starts with 'T', not "TXXX").
 * We also include "TXXX" since it contains text.
 */
static int is_text_frame(const char *id, int id_len)
{
	(void)id_len;
	return id[0] == 'T';
}

const char *m3tc_id3v2_encoding_name(uint8_t enc_byte)
{
	switch (enc_byte) {
	case ID3V2_ENC_LATIN1:
		return "ISO-8859-1";
	case ID3V2_ENC_UTF16_BOM:
		return "UTF-16";
	case ID3V2_ENC_UTF16BE:
		return "UTF-16BE";
	case ID3V2_ENC_UTF8:
		return "UTF-8";
	default:
		return "ISO-8859-1";
	}
}

/**
 * Parse frames from the tag body. Handles v2.2 (3-byte IDs, 3-byte sizes),
 * v2.3 (4-byte IDs, 4-byte BE sizes), and v2.4 (4-byte IDs, syncsafe sizes).
 */
static int
parse_frames(m3tc_id3v2_tag *tag, const uint8_t *body, uint32_t body_len, uint32_t body_offset)
{
	tag->frame_count = 0;

	int id_len, hdr_len;
	if (tag->version_major == 2) {
		id_len = 3;
		hdr_len = 6; /* 3 ID + 3 size */
	} else {
		id_len = 4;
		hdr_len = 10; /* 4 ID + 4 size + 2 flags */
	}

	uint32_t pos = 0;
	while (pos + (uint32_t)hdr_len <= body_len && tag->frame_count < ID3V2_MAX_FRAMES) {

		/* Check for padding (all zeros) */
		if (body[pos] == 0)
			break;

		/* Validate frame ID characters */
		int valid = 1;
		for (int i = 0; i < id_len; i++) {
			if (!is_valid_frame_char(body[pos + i])) {
				valid = 0;
				break;
			}
		}
		if (!valid)
			break;

		/* Read frame ID */
		char frame_id[5] = {0};
		memcpy(frame_id, body + pos, (size_t)id_len);

		/* Read frame data size */
		uint32_t frame_size;
		if (tag->version_major == 2) {
			frame_size = decode_be24(body + pos + 3);
		} else if (tag->version_major == 3) {
			frame_size = decode_be32(body + pos + 4);
		} else {
			/* v2.4 uses syncsafe for frame sizes */
			frame_size = decode_syncsafe(body + pos + 4);
		}

		/* Bounds check */
		if (pos + (uint32_t)hdr_len + frame_size > body_len)
			break;

		const uint8_t *frame_data = body + pos + hdr_len;

		/* Only store text frames */
		if (is_text_frame(frame_id, id_len) && frame_size > 0) {
			m3tc_id3v2_frame *f = &tag->frames[tag->frame_count];

			memset(f, 0, sizeof(*f));
			memcpy(f->id, frame_id, (size_t)id_len);
			f->encoding = frame_data[0];
			/* Store file offset of the text data (after encoding byte).
             * body starts at buf+10 (after ID3 header); frame_data = body + pos + hdr_len.
             * The encoding byte is at frame_data[0], text starts at frame_data[1].
             * So the file offset of the encoding byte is 10 + pos + hdr_len,
             * and the text data offset is 10 + pos + hdr_len + 1. */
			f->offset = body_offset + pos +
				    (uint32_t)hdr_len; /* offset of encoding byte in file */

			/* Store raw text bytes (skip the encoding byte) */
			if (frame_size > 1) {
				f->data_len = frame_size - 1;
				f->data = malloc(f->data_len);
				if (f->data)
					memcpy(f->data, frame_data + 1, f->data_len);
			} else {
				f->data = NULL;
				f->data_len = 0;
			}

			tag->frame_count++;
		}

		pos += (uint32_t)hdr_len + frame_size;
	}

	return 0;
}

static int parse_tag(const uint8_t *buf, size_t size, m3tc_id3v2_tag *tag)
{
	if (size < 10)
		return -1;

	/* Verify "ID3" marker */
	if (buf[0] != 'I' || buf[1] != 'D' || buf[2] != '3')
		return -1;

	memset(tag, 0, sizeof(*tag));

	tag->version_major = buf[3];
	tag->version_minor = buf[4];
	tag->flags = buf[5];

	/* Only support v2.2, v2.3, v2.4 */
	if (tag->version_major < 2 || tag->version_major > 4)
		return -2;

	tag->tag_size = decode_syncsafe(buf + 6);

	if (10 + tag->tag_size > size)
		return -2;

	/* Store the entire raw tag */
	tag->raw_tag_size = 10 + tag->tag_size;
	tag->raw_tag = malloc(tag->raw_tag_size);
	if (!tag->raw_tag)
		return -2;
	memcpy(tag->raw_tag, buf, tag->raw_tag_size);

	/* Skip extended header if present (v2.3/v2.4 flag bit 6) */
	const uint8_t *body = buf + 10;
	uint32_t body_len = tag->tag_size;

	if ((tag->flags & 0x40) && body_len >= 4) {
		uint32_t ext_size;
		if (tag->version_major == 4)
			ext_size = decode_syncsafe(body);
		else
			ext_size = decode_be32(body);

		if (ext_size <= body_len) {
			body += ext_size;
			body_len -= ext_size;
		}
	}

	return parse_frames(tag, body, body_len, (uint32_t)(body - buf));
}

int m3tc_id3v2_read(FILE *fp, m3tc_id3v2_tag *tag)
{
	if (!fp || !tag)
		return -2;

	if (fseek(fp, 0, SEEK_SET) != 0)
		return -2;

	/* Read header to determine tag size */
	uint8_t hdr[10];
	if (fread(hdr, 1, 10, fp) != 10)
		return -1;

	if (hdr[0] != 'I' || hdr[1] != 'D' || hdr[2] != '3')
		return -1;

	uint32_t tag_size = decode_syncsafe(hdr + 6);
	size_t total = 10 + tag_size;

	uint8_t *buf = malloc(total);
	if (!buf)
		return -2;

	memcpy(buf, hdr, 10);
	if (fread(buf + 10, 1, tag_size, fp) != tag_size) {
		free(buf);
		return -2;
	}

	int ret = parse_tag(buf, total, tag);
	free(buf);
	return ret;
}

int m3tc_id3v2_read_buf(const uint8_t *buf, size_t size, m3tc_id3v2_tag *tag)
{
	if (!buf || !tag)
		return -1;
	return parse_tag(buf, size, tag);
}

void m3tc_id3v2_free(m3tc_id3v2_tag *tag)
{
	if (!tag)
		return;

	for (int i = 0; i < tag->frame_count; i++)
		free(tag->frames[i].data);

	free(tag->raw_tag);
	memset(tag, 0, sizeof(*tag));
}

static const struct {
	const char v22[4]; /* 3 chars + NUL */
	const char v24[5]; /* 4 chars + NUL */
} v22_to_v24_map[] = {
	{"TT1", "TIT1"}, {"TT2", "TIT2"}, {"TT3", "TIT3"},
	{"TP1", "TPE1"}, {"TP2", "TPE2"}, {"TP3", "TPE3"}, {"TP4", "TPE4"},
	{"TCM", "TCOM"}, {"TXT", "TEXT"}, {"TLA", "TLAN"}, {"TCO", "TCON"},
	{"TAL", "TALB"}, {"TPA", "TPOS"}, {"TRK", "TRCK"}, {"TRC", "TSRC"},
	{"TYE", "TDRC"}, {"TEN", "TENC"}, {"TPB", "TPUB"}, {"TCR", "TCOP"},
	{"TSS", "TSSE"}, {"TOF", "TOFN"}, {"TLE", "TLEN"}, {"TMT", "TMED"},
	{"TBP", "TBPM"}, {"TKE", "TKEY"}, {"TOT", "TOAL"}, {"TOA", "TOPE"},
	{"TOL", "TOLY"}, {"TOR", "TDOR"}, {"TXX", "TXXX"},
};

const char *m3tc_id3v2_map_v22_to_v24(const char *v22_id)
{
	if (!v22_id)
		return NULL;
	for (size_t i = 0; i < sizeof(v22_to_v24_map) / sizeof(v22_to_v24_map[0]); i++) {
		if (strcmp(v22_id, v22_to_v24_map[i].v22) == 0)
			return v22_to_v24_map[i].v24;
	}
	return NULL;
}

const m3tc_id3v2_frame *m3tc_id3v2_find_frame(const m3tc_id3v2_tag *tag, const char *frame_id)
{
	if (!tag || !frame_id)
		return NULL;

	for (int i = 0; i < tag->frame_count; i++) {
		if (strcmp(tag->frames[i].id, frame_id) == 0)
			return &tag->frames[i];
	}
	return NULL;
}
