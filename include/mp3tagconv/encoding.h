#ifndef MP3TAGCONV_ENCODING_H
#define MP3TAGCONV_ENCODING_H

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/**
 * Detect the encoding of a raw byte sequence using uchardet.
 *
 * @param data  Raw byte buffer.
 * @param len   Length of the buffer.
 * @return      Detected encoding name (e.g. "EUC-KR", "UTF-8").
 *              Returns "UNKNOWN" if detection fails.
 *              Caller must free() the returned string.
 */
char *m3tc_detect_encoding(const uint8_t *data, size_t len);

/**
 * Convert a byte sequence from src_encoding to UTF-8.
 *
 * @param data          Input byte buffer.
 * @param len           Length of the input buffer.
 * @param src_encoding  Source encoding name (iconv-compatible, e.g. "EUC-KR").
 * @param out_len       If non-NULL, receives the length of the output (excluding NUL).
 * @return              NUL-terminated UTF-8 string. Caller must free().
 *                      Returns NULL on failure.
 */
char *m3tc_to_utf8(const uint8_t *data, size_t len, const char *src_encoding, size_t *out_len);

/**
 * Recover mojibake: text that was originally in orig_encoding but was
 * misinterpreted as Latin-1 (ISO-8859-1) and then converted to UTF-8.
 *
 * Recovery process: UTF-8 -> Latin-1 bytes -> orig_encoding -> UTF-8.
 *
 * @param broken_utf8       The garbled UTF-8 string.
 * @param orig_encoding     The true original encoding (e.g. "EUC-KR").
 * @return                  Recovered UTF-8 string. Caller must free().
 *                          Returns NULL on failure.
 */
char *m3tc_recover_mojibake(const char *broken_utf8, const char *orig_encoding);

/**
 * Check whether a byte sequence is valid UTF-8.
 *
 * @param data  Byte buffer to check.
 * @param len   Length of the buffer.
 * @return      1 if valid UTF-8, 0 otherwise.
 */
int m3tc_is_valid_utf8(const uint8_t *data, size_t len);

#ifdef __cplusplus
}
#endif

#endif /* MP3TAGCONV_ENCODING_H */
