#ifndef MP3TAGCONV_ID3V1_H
#define MP3TAGCONV_ID3V1_H

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* ID3v1 fixed field sizes (bytes) */
#define ID3V1_TAG_SIZE	  128
#define ID3V1_TITLE_LEN	  30
#define ID3V1_ARTIST_LEN  30
#define ID3V1_ALBUM_LEN	  30
#define ID3V1_YEAR_LEN	  4
#define ID3V1_COMMENT_LEN 30 /* 28 for v1.1 (comment + zero + track) */

/**
 * Raw ID3v1 tag data — byte arrays, no encoding assumed.
 */
typedef struct {
	uint8_t title[ID3V1_TITLE_LEN];
	size_t title_len; /* actual length excluding trailing NUL/padding */

	uint8_t artist[ID3V1_ARTIST_LEN];
	size_t artist_len;

	uint8_t album[ID3V1_ALBUM_LEN];
	size_t album_len;

	uint8_t year[ID3V1_YEAR_LEN];
	size_t year_len;

	uint8_t comment[ID3V1_COMMENT_LEN];
	size_t comment_len;

	uint8_t track; /* ID3v1.1 track number (0 if not present) */
	uint8_t genre; /* genre index */

	int is_v11; /* 1 if ID3v1.1 (has track number) */
} m3tc_id3v1_tag;

/**
 * Read an ID3v1 tag from a file.
 *
 * @param fp   Open file handle, seekable.
 * @param tag  Output structure filled with raw bytes.
 * @return     0 on success, -1 if no ID3v1 tag found, -2 on I/O error.
 */
int m3tc_id3v1_read(FILE *fp, m3tc_id3v1_tag *tag);

/**
 * Read an ID3v1 tag from an in-memory buffer.
 *
 * @param buf   Buffer containing the full MP3 file data.
 * @param size  Size of the buffer.
 * @param tag   Output structure.
 * @return      0 on success, -1 if no ID3v1 tag found.
 */
int m3tc_id3v1_read_buf(const uint8_t *buf, size_t size, m3tc_id3v1_tag *tag);

/**
 * Write an ID3v1 tag to a file, replacing the existing one (or appending).
 *
 * @param fp   Open file handle, seekable and writable.
 * @param tag  Tag data to write.
 * @return     0 on success, negative on error.
 */
int m3tc_id3v1_write(FILE *fp, const m3tc_id3v1_tag *tag);

/**
 * Get the effective byte length of a fixed-size ID3v1 field,
 * stripping trailing NUL bytes and spaces.
 */
size_t m3tc_id3v1_field_len(const uint8_t *field, size_t max_len);

#ifdef __cplusplus
}
#endif

#endif /* MP3TAGCONV_ID3V1_H */
