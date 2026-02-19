#ifndef MP3TAGCONV_CONVERTER_H
#define MP3TAGCONV_CONVERTER_H

#include "mp3tagconv/id3v1.h"
#include "mp3tagconv/id3v2.h"

#include <stddef.h>
#include <stdint.h>
#include <stdio.h>

#ifdef __cplusplus
extern "C" {
#endif

/* Conversion status for a single field */
typedef enum {
	M3TC_STATUS_OK,	       /* already valid UTF-8, no change needed */
	M3TC_STATUS_CONVERTED, /* successfully converted to UTF-8 */
	M3TC_STATUS_RECOVERED, /* mojibake recovered to UTF-8 */
	M3TC_STATUS_FAILED,    /* conversion failed */
	M3TC_STATUS_EMPTY,     /* field is empty */
} m3tc_field_status;

/**
 * A single tag field after analysis/conversion.
 */
typedef struct {
	char *field_name;   /* e.g. "title", "artist", "TIT2" */
	char *original;	    /* original bytes as hex or lossy display */
	char *detected_enc; /* detected encoding name */
	char *converted;    /* UTF-8 result (NULL if failed) */
	m3tc_field_status status;
} m3tc_field_result;

/**
 * Full analysis result for one MP3 file.
 */
typedef struct {
	/* ID3v1 results */
	int has_id3v1;
	m3tc_field_result v1_fields[5]; /* title, artist, album, year, comment */
	int v1_field_count;

	/* ID3v2 results */
	int has_id3v2;
	m3tc_field_result *v2_fields; /* heap-allocated array */
	int v2_field_count;
} m3tc_result;

/**
 * Options controlling the conversion behavior.
 */
typedef struct {
	const char *force_encoding; /* if non-NULL, skip auto-detect and use this */
	int try_mojibake;	    /* attempt mojibake recovery (default: 1) */
	int dry_run;		    /* if 1, analyze only; if 0, write changes */
	int backup;		    /* if 1, create .bak before in-place edit */
	int verbose;		    /* verbosity level 0-2 */
} m3tc_options;

/**
 * Initialize options with sensible defaults.
 */
void m3tc_options_init(m3tc_options *opts);

/**
 * Analyze and optionally convert tags in an MP3 file.
 *
 * @param filepath  Path to the MP3 file.
 * @param opts      Conversion options.
 * @param result    Output result structure. Call m3tc_result_free() when done.
 * @return          0 on success, negative on error.
 */
int m3tc_convert_file(const char *filepath, const m3tc_options *opts, m3tc_result *result);

/**
 * Analyze and optionally convert tags from an in-memory MP3 buffer.
 *
 * @param data      MP3 file data.
 * @param size      Size of the data.
 * @param opts      Conversion options.
 * @param result    Output result.
 * @return          0 on success, negative on error.
 */
int m3tc_convert_buf(const uint8_t *data,
		     size_t size,
		     const m3tc_options *opts,
		     m3tc_result *result);

/**
 * Write the converted result back to a file.
 * Only writes fields with status CONVERTED or RECOVERED.
 *
 * @param filepath  Path to the MP3 file to modify.
 * @param result    Conversion result from m3tc_convert_file/buf.
 * @param backup    If non-zero, create a .bak copy first.
 * @return          0 on success, negative on error.
 */
int m3tc_write_file(const char *filepath, const m3tc_result *result, int backup);

/**
 * Free all heap memory in a result structure.
 */
void m3tc_result_free(m3tc_result *result);

#ifdef __cplusplus
}
#endif

#endif /* MP3TAGCONV_CONVERTER_H */
