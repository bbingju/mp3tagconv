#include "mp3tagconv/encoding.h"

#include <errno.h>
#include <iconv.h>
#include <stdlib.h>
#include <string.h>
#include <uchardet/uchardet.h>

char *m3tc_detect_encoding(const uint8_t *data, size_t len)
{
	if (!data || len == 0)
		return strdup("UNKNOWN");

	uchardet_t ud = uchardet_new();
	if (!ud)
		return strdup("UNKNOWN");

	int ret = uchardet_handle_data(ud, (const char *)data, len);
	uchardet_data_end(ud);

	char *result;
	if (ret != 0) {
		result = strdup("UNKNOWN");
	} else {
		const char *charset = uchardet_get_charset(ud);
		if (charset && charset[0] != '\0')
			result = strdup(charset);
		else
			result = strdup("UNKNOWN");
	}

	uchardet_delete(ud);
	return result;
}

char *m3tc_to_utf8(const uint8_t *data, size_t len, const char *src_encoding, size_t *out_len)
{
	if (!data || len == 0 || !src_encoding)
		return NULL;

	iconv_t cd = iconv_open("UTF-8", src_encoding);
	if (cd == (iconv_t)-1)
		return NULL;

	/* Allocate output buffer: UTF-8 can expand up to 4x for single-byte encodings */
	size_t out_alloc = len * 4 + 4;
	char *out_buf = malloc(out_alloc);
	if (!out_buf) {
		iconv_close(cd);
		return NULL;
	}

	char *in_ptr = (char *)data;
	size_t in_left = len;
	char *out_ptr = out_buf;
	size_t out_left = out_alloc - 1; /* reserve space for NUL */

	size_t conv_ret = iconv(cd, &in_ptr, &in_left, &out_ptr, &out_left);
	iconv_close(cd);

	if (conv_ret == (size_t)-1) {
		free(out_buf);
		return NULL;
	}

	*out_ptr = '\0';
	size_t result_len = (size_t)(out_ptr - out_buf);

	if (out_len)
		*out_len = result_len;

	return out_buf;
}

char *m3tc_recover_mojibake(const char *broken_utf8, const char *orig_encoding)
{
	if (!broken_utf8 || !orig_encoding)
		return NULL;

	size_t broken_len = strlen(broken_utf8);
	if (broken_len == 0)
		return NULL;

	/*
	 * Step 1: Convert the broken UTF-8 back to Latin-1 bytes.
	 * This reverses the incorrect "Latin-1 -> UTF-8" conversion.
	 */
	size_t latin1_len = 0;
	char *latin1 =
		m3tc_to_utf8((const uint8_t *)broken_utf8,
			     broken_len,
			     /* Note: we convert FROM UTF-8 TO Latin-1, but m3tc_to_utf8 always
         * outputs UTF-8. So we use iconv directly here. */
			     NULL,
			     NULL /* unused — we'll do it manually */
		);
	/* Actually, m3tc_to_utf8 always targets UTF-8, so do this step manually */
	free(latin1); /* was NULL anyway */

	iconv_t cd1 = iconv_open("ISO-8859-1", "UTF-8");
	if (cd1 == (iconv_t)-1)
		return NULL;

	size_t alloc1 = broken_len + 1;
	char *buf1 = malloc(alloc1);
	if (!buf1) {
		iconv_close(cd1);
		return NULL;
	}

	char *in_ptr = (char *)broken_utf8;
	size_t in_left = broken_len;
	char *out_ptr = buf1;
	size_t out_left = alloc1 - 1;

	size_t ret = iconv(cd1, &in_ptr, &in_left, &out_ptr, &out_left);
	iconv_close(cd1);

	if (ret == (size_t)-1) {
		free(buf1);
		return NULL;
	}

	latin1_len = (size_t)(out_ptr - buf1);

	/*
	 * Step 2: Now we have the original encoding bytes.
	 * Convert from the original encoding to UTF-8.
	 */
	char *result = m3tc_to_utf8((const uint8_t *)buf1, latin1_len, orig_encoding, NULL);
	free(buf1);
	return result;
}

int m3tc_is_valid_utf8(const uint8_t *data, size_t len)
{
	size_t i = 0;
	while (i < len) {
		uint8_t b = data[i];
		size_t seq_len;

		if (b <= 0x7F) {
			seq_len = 1;
		} else if ((b & 0xE0) == 0xC0) {
			seq_len = 2;
			if (b < 0xC2)
				return 0; /* overlong */
		} else if ((b & 0xF0) == 0xE0) {
			seq_len = 3;
		} else if ((b & 0xF8) == 0xF0) {
			seq_len = 4;
			if (b > 0xF4)
				return 0; /* beyond Unicode */
		} else {
			return 0; /* invalid leading byte */
		}

		if (i + seq_len > len)
			return 0; /* truncated */

		/* Validate continuation bytes */
		for (size_t j = 1; j < seq_len; j++) {
			if ((data[i + j] & 0xC0) != 0x80)
				return 0;
		}

		/* Check for overlong sequences and surrogates */
		if (seq_len == 3) {
			uint32_t cp = ((uint32_t)(data[i] & 0x0F) << 12) |
				      ((uint32_t)(data[i + 1] & 0x3F) << 6) | (data[i + 2] & 0x3F);
			if (cp < 0x0800)
				return 0; /* overlong */
			if (cp >= 0xD800 && cp <= 0xDFFF)
				return 0; /* surrogate */
		} else if (seq_len == 4) {
			uint32_t cp = ((uint32_t)(data[i] & 0x07) << 18) |
				      ((uint32_t)(data[i + 1] & 0x3F) << 12) |
				      ((uint32_t)(data[i + 2] & 0x3F) << 6) | (data[i + 3] & 0x3F);
			if (cp < 0x10000 || cp > 0x10FFFF)
				return 0;
		}

		i += seq_len;
	}
	return 1;
}
