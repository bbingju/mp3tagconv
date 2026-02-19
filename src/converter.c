#include "mp3tagconv/converter.h"
#include "mp3tagconv/encoding.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>

static void free_field_result(m3tc_field_result *fr);

/**
 * Check if an encoding name is a single-byte encoding (ISO-8859-x, Windows-125x).
 */
static int is_single_byte_encoding(const char *enc)
{
	if (!enc)
		return 0;
	if (strncasecmp(enc, "ISO-8859-", 9) == 0)
		return 1;
	if (strncasecmp(enc, "WINDOWS-125", 11) == 0)
		return 1;
	return 0;
}

/**
 * Find the most frequently detected non-trivial encoding across fields.
 * Skips ASCII, UTF-8, UNKNOWN, empty fields, and mojibake-tagged encodings.
 * Requires at least 2 fields to agree before returning a dominant encoding.
 * Returns a pointer to the encoding string within the results (do not free),
 * or NULL if no dominant encoding is found.
 */
static const char *find_dominant_encoding(const m3tc_field_result *fields1,
					  int count1,
					  const m3tc_field_result *fields2,
					  int count2)
{
	const char *best = NULL;
	int best_count = 0;

	for (int pass = 0; pass < 2; pass++) {
		const m3tc_field_result *fields = pass ? fields2 : fields1;
		int count = pass ? count2 : count1;
		if (!fields)
			continue;

		for (int i = 0; i < count; i++) {
			const char *enc = fields[i].detected_enc;
			if (!enc || fields[i].status == M3TC_STATUS_EMPTY)
				continue;
			if (strcasecmp(enc, "ASCII") == 0 || strcasecmp(enc, "UTF-8") == 0 ||
			    strcmp(enc, "UNKNOWN") == 0)
				continue;
			if (strncmp(enc, "mojibake(", 9) == 0)
				continue;

			/* Count across both arrays */
			int cnt = 0;
			for (int p = 0; p < 2; p++) {
				const m3tc_field_result *fa = p ? fields2 : fields1;
				int ca = p ? count2 : count1;
				if (!fa)
					continue;
				for (int j = 0; j < ca; j++) {
					if (fa[j].detected_enc &&
					    strcasecmp(fa[j].detected_enc, enc) == 0)
						cnt++;
				}
			}
			if (cnt > best_count) {
				best_count = cnt;
				best = enc;
			}
		}
	}

	return (best_count >= 2) ? best : NULL;
}

void m3tc_options_init(m3tc_options *opts)
{
	if (!opts)
		return;
	memset(opts, 0, sizeof(*opts));
	opts->force_encoding = NULL;
	opts->try_mojibake = 1;
	opts->dry_run = 1;
	opts->backup = 1;
	opts->verbose = 0;
}

/**
 * Analyze a single raw byte field and produce a field_result.
 */
static m3tc_field_result analyze_field(const uint8_t *data,
				       size_t len,
				       const char *field_name,
				       const char *declared_enc,
				       const m3tc_options *opts,
				       const char *encoding_hint)
{
	m3tc_field_result r;
	memset(&r, 0, sizeof(r));
	r.field_name = strdup(field_name ? field_name : "unknown");

	if (!data || len == 0) {
		r.status = M3TC_STATUS_EMPTY;
		return r;
	}

	/* Store a hex representation of original bytes for diagnostics */
	r.original = malloc(len * 3 + 1);
	if (r.original) {
		for (size_t i = 0; i < len; i++)
			sprintf(r.original + i * 3, "%02X ", data[i]);
		r.original[len * 3 - 1] = '\0'; /* trim trailing space */
	}

	/* If already valid UTF-8 and encoding declares UTF-8, nothing to do */
	if (m3tc_is_valid_utf8(data, len) && declared_enc && strcmp(declared_enc, "UTF-8") == 0) {
		r.status = M3TC_STATUS_OK;
		r.detected_enc = strdup("UTF-8");
		r.converted = malloc(len + 1);
		if (r.converted) {
			memcpy(r.converted, data, len);
			r.converted[len] = '\0';
		}
		return r;
	}

	/* Determine source encoding */
	const char *src_enc = NULL;
	if (opts->force_encoding) {
		src_enc = opts->force_encoding;
		r.detected_enc = strdup(src_enc);
	} else if (encoding_hint) {
		src_enc = encoding_hint;
		r.detected_enc = strdup(src_enc);
	} else {
		r.detected_enc = m3tc_detect_encoding(data, len);
		src_enc = r.detected_enc;
	}

	/* Check if it's already valid UTF-8 content (regardless of declared encoding) */
	if (m3tc_is_valid_utf8(data, len) && r.detected_enc &&
	    strcmp(r.detected_enc, "UTF-8") == 0) {
		r.status = M3TC_STATUS_OK;
		r.converted = malloc(len + 1);
		if (r.converted) {
			memcpy(r.converted, data, len);
			r.converted[len] = '\0';
		}
		return r;
	}

	/* Try direct conversion */
	if (src_enc && strcmp(src_enc, "UNKNOWN") != 0) {
		r.converted = m3tc_to_utf8(data, len, src_enc, NULL);
		if (r.converted) {
			r.status = M3TC_STATUS_CONVERTED;
			return r;
		}
	}

	/*
     * Try mojibake recovery: the bytes might be valid UTF-8 but represent
     * garbled text from a wrong Latin-1 -> UTF-8 conversion.
     */
	if (opts->try_mojibake && m3tc_is_valid_utf8(data, len)) {
		/* Temporarily treat as broken UTF-8 string */
		char *tmp = malloc(len + 1);
		if (tmp) {
			memcpy(tmp, data, len);
			tmp[len] = '\0';

			/* Try recovering with the detected or forced encoding */
			const char *try_enc =
				opts->force_encoding ? opts->force_encoding : "EUC-KR";
			char *recovered = m3tc_recover_mojibake(tmp, try_enc);
			free(tmp);

			if (recovered) {
				r.converted = recovered;
				r.status = M3TC_STATUS_RECOVERED;
				free(r.detected_enc);
				r.detected_enc = malloc(strlen(try_enc) + 16);
				if (r.detected_enc)
					sprintf(r.detected_enc, "mojibake(%s)", try_enc);
				return r;
			}
		}
	}

	/* Last resort: try common Korean encodings */
	static const char *fallback_encodings[] = {"EUC-KR", "CP949", "ISO-8859-1", NULL};
	for (int i = 0; fallback_encodings[i]; i++) {
		r.converted = m3tc_to_utf8(data, len, fallback_encodings[i], NULL);
		if (r.converted) {
			r.status = M3TC_STATUS_CONVERTED;
			free(r.detected_enc);
			r.detected_enc = strdup(fallback_encodings[i]);
			return r;
		}
	}

	r.status = M3TC_STATUS_FAILED;
	return r;
}

/**
 * Helper: analyze an ID3v1 field.
 */
static m3tc_field_result analyze_v1_field(const uint8_t *data,
					  size_t len,
					  const char *name,
					  const m3tc_options *opts,
					  const char *encoding_hint)
{
	/* ID3v1 has no declared encoding; assume Latin-1 by spec */
	return analyze_field(data, len, name, "ISO-8859-1", opts, encoding_hint);
}

int m3tc_convert_buf(const uint8_t *data,
		     size_t size,
		     const m3tc_options *opts,
		     m3tc_result *result)
{
	if (!data || !opts || !result)
		return -1;

	memset(result, 0, sizeof(*result));

	/* === Pass 1: Analyze all fields === */

	/* --- ID3v1 --- */
	m3tc_id3v1_tag v1;
	if (m3tc_id3v1_read_buf(data, size, &v1) == 0) {
		result->has_id3v1 = 1;
		result->v1_field_count = 5;

		result->v1_fields[0] =
			analyze_v1_field(v1.title, v1.title_len, "title", opts, NULL);
		result->v1_fields[1] =
			analyze_v1_field(v1.artist, v1.artist_len, "artist", opts, NULL);
		result->v1_fields[2] =
			analyze_v1_field(v1.album, v1.album_len, "album", opts, NULL);
		result->v1_fields[3] = analyze_v1_field(v1.year, v1.year_len, "year", opts, NULL);
		result->v1_fields[4] =
			analyze_v1_field(v1.comment, v1.comment_len, "comment", opts, NULL);
	}

	/* --- ID3v2 --- */
	int has_v2_parsed = 0;
	m3tc_id3v2_tag v2;
	if (m3tc_id3v2_read_buf(data, size, &v2) == 0) {
		has_v2_parsed = 1;
		result->has_id3v2 = 1;

		if (v2.frame_count > 0) {
			result->v2_fields =
				calloc((size_t)v2.frame_count, sizeof(m3tc_field_result));
			result->v2_field_count = v2.frame_count;

			for (int i = 0; i < v2.frame_count; i++) {
				const m3tc_id3v2_frame *f = &v2.frames[i];
				const char *dec_enc = m3tc_id3v2_encoding_name(f->encoding);
				result->v2_fields[i] = analyze_field(
					f->data, f->data_len, f->id, dec_enc, opts, NULL);
			}
		}
	}

	/* === Pass 2: Re-analyze suspect fields with encoding hint === */
	if (!opts->force_encoding) {
		const char *dominant =
			find_dominant_encoding(result->v1_fields,
					       result->has_id3v1 ? result->v1_field_count : 0,
					       result->v2_fields,
					       result->v2_field_count);

		if (dominant) {
			/* Re-analyze ID3v1 suspect fields */
			if (result->has_id3v1) {
				const uint8_t *v1_data[] = {
					v1.title, v1.artist, v1.album, v1.year, v1.comment};
				const size_t v1_lens[] = {v1.title_len,
							  v1.artist_len,
							  v1.album_len,
							  v1.year_len,
							  v1.comment_len};
				const char *v1_names[] = {
					"title", "artist", "album", "year", "comment"};

				for (int i = 0; i < 5; i++) {
					m3tc_field_result *fr = &result->v1_fields[i];
					if (fr->status == M3TC_STATUS_EMPTY || !fr->detected_enc)
						continue;
					if (strcasecmp(fr->detected_enc, dominant) == 0)
						continue;
					if (!is_single_byte_encoding(fr->detected_enc))
						continue;

					m3tc_field_result hint_r = analyze_v1_field(v1_data[i],
										    v1_lens[i],
										    v1_names[i],
										    opts,
										    dominant);
					if (hint_r.status == M3TC_STATUS_CONVERTED ||
					    hint_r.status == M3TC_STATUS_RECOVERED) {
						free_field_result(fr);
						*fr = hint_r;
					} else {
						free_field_result(&hint_r);
					}
				}
			}

			/* Re-analyze ID3v2 suspect fields */
			if (has_v2_parsed) {
				for (int i = 0; i < v2.frame_count; i++) {
					m3tc_field_result *fr = &result->v2_fields[i];
					if (fr->status == M3TC_STATUS_EMPTY || !fr->detected_enc)
						continue;
					if (strcasecmp(fr->detected_enc, dominant) == 0)
						continue;
					if (!is_single_byte_encoding(fr->detected_enc))
						continue;

					const m3tc_id3v2_frame *f = &v2.frames[i];
					const char *dec_enc = m3tc_id3v2_encoding_name(f->encoding);
					m3tc_field_result hint_r = analyze_field(f->data,
										 f->data_len,
										 f->id,
										 dec_enc,
										 opts,
										 dominant);
					if (hint_r.status == M3TC_STATUS_CONVERTED ||
					    hint_r.status == M3TC_STATUS_RECOVERED) {
						free_field_result(fr);
						*fr = hint_r;
					} else {
						free_field_result(&hint_r);
					}
				}
			}
		}
	}

	if (has_v2_parsed)
		m3tc_id3v2_free(&v2);

	return 0;
}

int m3tc_convert_file(const char *filepath, const m3tc_options *opts, m3tc_result *result)
{
	if (!filepath || !opts || !result)
		return -1;

	FILE *fp = fopen(filepath, "rb");
	if (!fp)
		return -2;

	/* Read entire file into memory */
	fseek(fp, 0, SEEK_END);
	long file_size = ftell(fp);
	fseek(fp, 0, SEEK_SET);

	if (file_size <= 0) {
		fclose(fp);
		return -2;
	}

	uint8_t *buf = malloc((size_t)file_size);
	if (!buf) {
		fclose(fp);
		return -2;
	}

	if (fread(buf, 1, (size_t)file_size, fp) != (size_t)file_size) {
		free(buf);
		fclose(fp);
		return -2;
	}
	fclose(fp);

	int ret = m3tc_convert_buf(buf, (size_t)file_size, opts, result);
	free(buf);
	return ret;
}

int m3tc_write_file(const char *filepath, const m3tc_result *result, int backup)
{
	if (!filepath || !result)
		return -1;

	/* Create backup if requested */
	if (backup) {
		size_t bak_len = strlen(filepath) + 5;
		char *bak_path = malloc(bak_len);
		if (!bak_path)
			return -2;
		snprintf(bak_path, bak_len, "%s.bak", filepath);

		FILE *src = fopen(filepath, "rb");
		FILE *dst = fopen(bak_path, "wb");
		free(bak_path);
		if (!src || !dst) {
			if (src)
				fclose(src);
			if (dst)
				fclose(dst);
			return -2;
		}
		uint8_t buf[8192];
		size_t n;
		while ((n = fread(buf, 1, sizeof(buf), src)) > 0)
			fwrite(buf, 1, n, dst);
		fclose(src);
		fclose(dst);
	}

	/* Read the original file */
	FILE *fp = fopen(filepath, "rb");
	if (!fp)
		return -2;

	fseek(fp, 0, SEEK_END);
	long fsize = ftell(fp);
	fseek(fp, 0, SEEK_SET);

	uint8_t *file_data = malloc((size_t)fsize);
	if (!file_data) {
		fclose(fp);
		return -2;
	}
	fread(file_data, 1, (size_t)fsize, fp);
	fclose(fp);

	/*
     * ID3v1 rewrite: overwrite the last 128 bytes with converted fields.
     * We only update text fields; keep genre and track as-is.
     */
	if (result->has_id3v1 && (size_t)fsize >= ID3V1_TAG_SIZE) {
		uint8_t *v1_block = file_data + fsize - ID3V1_TAG_SIZE;
		if (v1_block[0] == 'T' && v1_block[1] == 'A' && v1_block[2] == 'G') {
			/* Helper to write a converted field into a fixed-size slot */
			struct {
				size_t offset;
				size_t max_len;
				int idx;
			} v1_map[] = {
				{3, ID3V1_TITLE_LEN, 0},
				{33, ID3V1_ARTIST_LEN, 1},
				{63, ID3V1_ALBUM_LEN, 2},
				{93, ID3V1_YEAR_LEN, 3},
				{97, ID3V1_COMMENT_LEN, 4},
			};
			for (int i = 0; i < 5; i++) {
				const m3tc_field_result *fr = &result->v1_fields[v1_map[i].idx];
				if ((fr->status == M3TC_STATUS_CONVERTED ||
				     fr->status == M3TC_STATUS_RECOVERED) &&
				    fr->converted) {
					size_t slen = strlen(fr->converted);
					size_t copy_len =
						slen < v1_map[i].max_len ? slen : v1_map[i].max_len;
					memset(v1_block + v1_map[i].offset, 0, v1_map[i].max_len);
					memcpy(v1_block + v1_map[i].offset,
					       fr->converted,
					       copy_len);
				}
			}
		}
	}

	/*
     * ID3v2 rewrite: rebuild the entire tag with updated text frames.
     * If the new tag fits within the original tag area (including padding),
     * rewrite in-place. Otherwise, rebuild the entire file.
     */
	if (result->has_id3v2) {
		/* Parse the original tag to get frame structure */
		m3tc_id3v2_tag v2;
		if (m3tc_id3v2_read_buf(file_data, (size_t)fsize, &v2) == 0) {
			/*
             * Rebuild the tag: we reconstruct all frames, substituting
             * converted text where available, and keep non-text frames as-is.
             */
			size_t new_frames_size = 0;

			/* First pass: calculate total frame data size */
			for (int i = 0; i < v2.frame_count; i++) {
				int hdr_size = (v2.version_major == 2) ? 6 : 10;
				size_t text_len;

				if (i < result->v2_field_count && result->v2_fields[i].converted &&
				    (result->v2_fields[i].status == M3TC_STATUS_CONVERTED ||
				     result->v2_fields[i].status == M3TC_STATUS_RECOVERED)) {
					text_len = strlen(result->v2_fields[i].converted);
				} else {
					text_len = v2.frames[i].data_len;
				}
				/* frame header + encoding byte + text */
				new_frames_size += (size_t)hdr_size + 1 + text_len;
			}

			int fits_in_place = (new_frames_size <= v2.tag_size);

			/* Allocate new tag body */
			uint32_t new_tag_size =
				fits_in_place ? v2.tag_size
					      : (uint32_t)(new_frames_size + 256); /* add padding */
			size_t new_tag_total = 10 + new_tag_size;
			uint8_t *new_tag = calloc(new_tag_total, 1);

			if (new_tag) {
				/* Write ID3v2 header */
				new_tag[0] = 'I';
				new_tag[1] = 'D';
				new_tag[2] = '3';
				new_tag[3] = v2.version_major;
				new_tag[4] = v2.version_minor;
				new_tag[5] = v2.flags & (uint8_t)~0x40; /* clear ext header flag */
				/* Syncsafe encode tag size */
				new_tag[6] = (uint8_t)((new_tag_size >> 21) & 0x7F);
				new_tag[7] = (uint8_t)((new_tag_size >> 14) & 0x7F);
				new_tag[8] = (uint8_t)((new_tag_size >> 7) & 0x7F);
				new_tag[9] = (uint8_t)(new_tag_size & 0x7F);

				/* Write frames */
				size_t pos = 10;
				for (int i = 0; i < v2.frame_count; i++) {
					m3tc_id3v2_frame *f = &v2.frames[i];
					int id_len = (v2.version_major == 2) ? 3 : 4;

					const uint8_t *text_data;
					size_t text_len;
					uint8_t enc_byte;

					if (i < result->v2_field_count &&
					    result->v2_fields[i].converted &&
					    (result->v2_fields[i].status == M3TC_STATUS_CONVERTED ||
					     result->v2_fields[i].status ==
						     M3TC_STATUS_RECOVERED)) {
						text_data = (const uint8_t *)result->v2_fields[i]
								    .converted;
						text_len = strlen(result->v2_fields[i].converted);
						enc_byte = ID3V2_ENC_UTF8;
					} else {
						text_data = f->data;
						text_len = f->data_len;
						enc_byte = f->encoding;
					}

					uint32_t frame_data_size = 1 + (uint32_t)text_len;

					/* Frame ID */
					memcpy(new_tag + pos, f->id, (size_t)id_len);
					pos += (size_t)id_len;

					/* Frame size */
					if (v2.version_major == 2) {
						new_tag[pos++] = (uint8_t)(frame_data_size >> 16);
						new_tag[pos++] = (uint8_t)(frame_data_size >> 8);
						new_tag[pos++] = (uint8_t)(frame_data_size);
					} else if (v2.version_major == 3) {
						new_tag[pos++] = (uint8_t)(frame_data_size >> 24);
						new_tag[pos++] = (uint8_t)(frame_data_size >> 16);
						new_tag[pos++] = (uint8_t)(frame_data_size >> 8);
						new_tag[pos++] = (uint8_t)(frame_data_size);
						/* Flags */
						new_tag[pos++] = 0;
						new_tag[pos++] = 0;
					} else {
						/* v2.4: syncsafe frame size */
						new_tag[pos++] =
							(uint8_t)((frame_data_size >> 21) & 0x7F);
						new_tag[pos++] =
							(uint8_t)((frame_data_size >> 14) & 0x7F);
						new_tag[pos++] =
							(uint8_t)((frame_data_size >> 7) & 0x7F);
						new_tag[pos++] = (uint8_t)(frame_data_size & 0x7F);
						new_tag[pos++] = 0;
						new_tag[pos++] = 0;
					}

					/* Encoding byte + text data */
					new_tag[pos++] = enc_byte;
					if (text_len > 0) {
						memcpy(new_tag + pos, text_data, text_len);
						pos += text_len;
					}
				}
				/* Remaining bytes are already zeroed (padding) */

				if (fits_in_place) {
					/* Simply overwrite the tag area */
					memcpy(file_data, new_tag, new_tag_total);
				} else {
					/* Need to rebuild the entire file: new tag + audio data */
					size_t audio_start = v2.raw_tag_size;
					size_t audio_len = (size_t)fsize - audio_start;
					size_t new_fsize = new_tag_total + audio_len;

					uint8_t *new_file = malloc(new_fsize);
					if (new_file) {
						memcpy(new_file, new_tag, new_tag_total);
						memcpy(new_file + new_tag_total,
						       file_data + audio_start,
						       audio_len);
						free(file_data);
						file_data = new_file;
						fsize = (long)new_fsize;
					}
				}
				free(new_tag);
			}

			m3tc_id3v2_free(&v2);
		}
	}

	/* Write the modified data back */
	fp = fopen(filepath, "wb");
	if (!fp) {
		free(file_data);
		return -2;
	}

	size_t written = fwrite(file_data, 1, (size_t)fsize, fp);
	fclose(fp);
	free(file_data);

	return (written == (size_t)fsize) ? 0 : -2;
}

static void free_field_result(m3tc_field_result *fr)
{
	free(fr->field_name);
	free(fr->original);
	free(fr->detected_enc);
	free(fr->converted);
	memset(fr, 0, sizeof(*fr));
}

void m3tc_result_free(m3tc_result *result)
{
	if (!result)
		return;

	for (int i = 0; i < result->v1_field_count; i++)
		free_field_result(&result->v1_fields[i]);

	if (result->v2_fields) {
		for (int i = 0; i < result->v2_field_count; i++)
			free_field_result(&result->v2_fields[i]);
		free(result->v2_fields);
	}

	memset(result, 0, sizeof(*result));
}
