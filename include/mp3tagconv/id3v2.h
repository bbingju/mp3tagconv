#ifndef MP3TAGCONV_ID3V2_H
#define MP3TAGCONV_ID3V2_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ID3v2 text encoding identifiers */
#define ID3V2_ENC_LATIN1    0x00
#define ID3V2_ENC_UTF16_BOM 0x01
#define ID3V2_ENC_UTF16BE   0x02 /* v2.4 only */
#define ID3V2_ENC_UTF8	    0x03 /* v2.4 only */

/* Maximum number of frames we track */
#define ID3V2_MAX_FRAMES 64

/**
 * A single ID3v2 text frame with raw byte content.
 */
typedef struct {
	char id[5];	  /* frame ID, e.g. "TIT2", "TPE1" (NUL-terminated) */
	uint8_t encoding; /* declared text encoding (0-3) */
	uint8_t *data;	  /* raw text bytes (after encoding byte), heap-allocated */
	size_t data_len;  /* length of raw text bytes */
	uint32_t offset;  /* byte offset of this frame within the file */
} m3tc_id3v2_frame;

/**
 * Parsed ID3v2 header + collection of text frames.
 */
typedef struct {
	uint8_t version_major; /* 2, 3, or 4 */
	uint8_t version_minor;
	uint8_t flags;
	uint32_t tag_size; /* total tag size (excluding 10-byte header) */

	m3tc_id3v2_frame frames[ID3V2_MAX_FRAMES];
	int frame_count;

	uint8_t *raw_tag;    /* entire raw tag data (heap-allocated) */
	size_t raw_tag_size; /* = 10 + tag_size */
} m3tc_id3v2_tag;

/**
 * Read and parse ID3v2 tag from a file.
 *
 * @param fp   Open file handle, seekable.
 * @param tag  Output structure. Call m3tc_id3v2_free() when done.
 * @return     0 on success, -1 if no ID3v2 tag, -2 on I/O/parse error.
 */
int m3tc_id3v2_read(FILE *fp, m3tc_id3v2_tag *tag);

/**
 * Read and parse ID3v2 tag from an in-memory buffer.
 *
 * @param buf   Buffer containing the file data (at least the tag portion).
 * @param size  Buffer size.
 * @param tag   Output structure. Call m3tc_id3v2_free() when done.
 * @return      0 on success, -1 if no ID3v2 tag, -2 on parse error.
 */
int m3tc_id3v2_read_buf(const uint8_t *buf, size_t size, m3tc_id3v2_tag *tag);

/**
 * Free all heap memory associated with an ID3v2 tag structure.
 */
void m3tc_id3v2_free(m3tc_id3v2_tag *tag);

/**
 * Find a frame by ID (e.g. "TIT2") in a parsed tag.
 *
 * @return Pointer to the frame, or NULL if not found.
 */
const m3tc_id3v2_frame *m3tc_id3v2_find_frame(const m3tc_id3v2_tag *tag, const char *frame_id);

/**
 * Map an ID3v2.2 3-character frame ID to its ID3v2.4 4-character equivalent.
 *
 * @param v22_id  NUL-terminated v2.2 frame ID (e.g. "TT2").
 * @return        Corresponding v2.4 frame ID (e.g. "TIT2"), or NULL if unknown.
 */
const char *m3tc_id3v2_map_v22_to_v24(const char *v22_id);

/**
 * Get the iconv-compatible encoding name for an ID3v2 encoding byte.
 */
const char *m3tc_id3v2_encoding_name(uint8_t enc_byte);

#ifdef __cplusplus
}
#endif

#endif /* MP3TAGCONV_ID3V2_H */
