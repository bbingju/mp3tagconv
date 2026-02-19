#include "mp3tagconv/converter.h"
#include "mp3tagconv/encoding.h"

#include <getopt.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static const char *STATUS_LABELS[] = {
	[M3TC_STATUS_OK] = "OK",
	[M3TC_STATUS_CONVERTED] = "CONVERTED",
	[M3TC_STATUS_RECOVERED] = "RECOVERED",
	[M3TC_STATUS_FAILED] = "FAILED",
	[M3TC_STATUS_EMPTY] = "EMPTY",
};

static void print_usage(const char *prog)
{
	fprintf(stderr,
		"Usage: %s [OPTIONS] [FILE ...]\n"
		"\n"
		"Convert MP3 ID3 tag encodings to UTF-8.\n"
		"\n"
		"Options:\n"
		"  -e, --encoding ENC   Force source encoding (e.g. EUC-KR, "
		"CP949)\n"
		"  -w, --write          Write changes (default: dry-run "
		"preview)\n"
		"  -b, --no-backup      Don't create .bak files when writing\n"
		"  -m, --no-mojibake    Disable mojibake recovery\n"
		"  -v, --verbose        Increase verbosity (repeat for more)\n"
		"  -s, --stdin          Read MP3 data from stdin\n"
		"  -h, --help           Show this help\n"
		"\n"
		"If no files are given and --stdin is not set, reads file list "
		"from stdin\n"
		"(one path per line).\n",
		prog);
}

static void print_field(const m3tc_field_result *f, int verbose)
{
	if (f->status == M3TC_STATUS_EMPTY)
		return;

	const char *status = STATUS_LABELS[f->status];

	printf("  %-10s [%s] ", f->field_name, status);

	if (f->detected_enc)
		printf("(enc: %s) ", f->detected_enc);

	if (f->converted)
		printf("-> \"%s\"", f->converted);

	printf("\n");

	if (verbose >= 2 && f->original)
		printf("             raw: %s\n", f->original);
}

static int process_file(const char *filepath, const m3tc_options *opts)
{
	m3tc_result result;
	int ret;

	printf("=== %s ===\n", filepath);

	ret = m3tc_convert_file(filepath, opts, &result);
	if (ret != 0) {
		fprintf(stderr, "  Error: could not read file (code %d)\n", ret);
		return ret;
	}

	int any_changes = 0;

	/* Print ID3v1 results */
	if (result.has_id3v1) {
		printf("  [ID3v1%s]\n",
		       result.v1_fields[0].status != M3TC_STATUS_EMPTY ? "" : " (empty)");
		for (int i = 0; i < result.v1_field_count; i++) {
			print_field(&result.v1_fields[i], opts->verbose);
			if (result.v1_fields[i].status == M3TC_STATUS_CONVERTED ||
			    result.v1_fields[i].status == M3TC_STATUS_RECOVERED)
				any_changes = 1;
		}
	} else {
		printf("  [No ID3v1 tag]\n");
	}

	/* Print ID3v2 results */
	if (result.has_id3v2) {
		printf("  [ID3v2]\n");
		for (int i = 0; i < result.v2_field_count; i++) {
			print_field(&result.v2_fields[i], opts->verbose);
			if (result.v2_fields[i].status == M3TC_STATUS_CONVERTED ||
			    result.v2_fields[i].status == M3TC_STATUS_RECOVERED)
				any_changes = 1;
		}
	} else {
		printf("  [No ID3v2 tag]\n");
	}

	/* Write changes if not dry-run */
	if (!opts->dry_run && any_changes) {
		ret = m3tc_write_file(filepath, &result, opts->backup);
		if (ret == 0)
			printf("  -> Changes written to file.\n");
		else
			fprintf(stderr, "  -> Error writing changes (code %d)\n", ret);
	} else if (opts->dry_run && any_changes) {
		printf("  (dry-run: no changes written. Use -w to apply.)\n");
	}

	printf("\n");
	m3tc_result_free(&result);
	return 0;
}

static int process_stdin_as_mp3(const m3tc_options *opts)
{
	/* Read all of stdin into a buffer */
	size_t cap = 1024 * 1024; /* 1 MB initial */
	size_t len = 0;
	uint8_t *buf = malloc(cap);
	if (!buf) {
		fprintf(stderr, "Error: out of memory\n");
		return -1;
	}

	size_t n;
	while ((n = fread(buf + len, 1, cap - len, stdin)) > 0) {
		len += n;
		if (len == cap) {
			cap *= 2;
			uint8_t *tmp = realloc(buf, cap);
			if (!tmp) {
				free(buf);
				fprintf(stderr, "Error: out of memory\n");
				return -1;
			}
			buf = tmp;
		}
	}

	printf("=== <stdin> (%zu bytes) ===\n", len);

	m3tc_result result;
	int ret = m3tc_convert_buf(buf, len, opts, &result);
	free(buf);

	if (ret != 0) {
		fprintf(stderr, "  Error: could not parse MP3 data (code %d)\n", ret);
		return ret;
	}

	if (result.has_id3v1) {
		printf("  [ID3v1]\n");
		for (int i = 0; i < result.v1_field_count; i++)
			print_field(&result.v1_fields[i], opts->verbose);
	}
	if (result.has_id3v2) {
		printf("  [ID3v2]\n");
		for (int i = 0; i < result.v2_field_count; i++)
			print_field(&result.v2_fields[i], opts->verbose);
	}

	printf("  (stdin mode: read-only, changes not written)\n\n");
	m3tc_result_free(&result);
	return 0;
}

int main(int argc, char *argv[])
{
	m3tc_options opts;
	m3tc_options_init(&opts);

	int read_stdin = 0;

	static struct option long_opts[] = {{"encoding", required_argument, 0, 'e'},
					    {"write", no_argument, 0, 'w'},
					    {"no-backup", no_argument, 0, 'b'},
					    {"no-mojibake", no_argument, 0, 'm'},
					    {"verbose", no_argument, 0, 'v'},
					    {"stdin", no_argument, 0, 's'},
					    {"help", no_argument, 0, 'h'},
					    {0, 0, 0, 0}};

	int c;
	while ((c = getopt_long(argc, argv, "e:wbmvsh", long_opts, NULL)) != -1) {
		switch (c) {
		case 'e':
			opts.force_encoding = optarg;
			break;
		case 'w':
			opts.dry_run = 0;
			break;
		case 'b':
			opts.backup = 0;
			break;
		case 'm':
			opts.try_mojibake = 0;
			break;
		case 'v':
			opts.verbose++;
			break;
		case 's':
			read_stdin = 1;
			break;
		case 'h':
			print_usage(argv[0]);
			return 0;
		default:
			print_usage(argv[0]);
			return 1;
		}
	}

	/* If --stdin, read MP3 data from stdin */
	if (read_stdin)
		return process_stdin_as_mp3(&opts);

	/* If file arguments given, process them */
	if (optind < argc) {
		int errors = 0;
		for (int i = optind; i < argc; i++) {
			if (process_file(argv[i], &opts) != 0)
				errors++;
		}
		return errors > 0 ? 1 : 0;
	}

	/* No files and no --stdin: read file paths from stdin, one per line */
	if (isatty(STDIN_FILENO)) {
		print_usage(argv[0]);
		return 1;
	}

	char line[4096];
	int errors = 0;
	while (fgets(line, sizeof(line), stdin)) {
		/* Strip trailing newline */
		size_t l = strlen(line);
		while (l > 0 && (line[l - 1] == '\n' || line[l - 1] == '\r'))
			line[--l] = '\0';
		if (l == 0)
			continue;

		if (process_file(line, &opts) != 0)
			errors++;
	}
	return errors > 0 ? 1 : 0;
}
