# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

**mp3tagconv** is a C library and CLI tool for converting MP3 ID3 tag encodings to UTF-8 with automatic detection and mojibake recovery. It handles both ID3v1 and ID3v2 tags, targeting the common problem of Korean/CJK tags encoded in EUC-KR/CP949 but declared as Latin-1.

## Build Commands

```bash
# Configure
cmake -B build

# Build
cmake --build build

# Run tests
ctest --test-dir build        # summary
ctest --test-dir build -V     # verbose

# Run a single test
ctest --test-dir build -R test_encoding -V
```

CMake options (pass with `-D`): `BUILD_TESTS=ON` (default), `BUILD_CLI=ON` (default).

## Dependencies

- **uchardet** — automatic encoding detection (pkg-config)
- **iconv** — character conversion (built into glibc)
- **cmocka** — unit test framework (pkg-config, tests only)
- CMake 3.14+, pkg-config, C11 compiler

## Architecture

Four modules, each with a public header in `include/mp3tagconv/` and implementation in `src/`:

- **converter** (`converter.h/.c`) — Core orchestration. `m3tc_convert_file()`/`m3tc_convert_buf()` analyze tags; `m3tc_write_file()` writes back. Always emits ID3v2.4 when rewriting (v2.2/v2.3 tags are upgraded; v2.2 frame IDs are mapped via `m3tc_id3v2_map_v22_to_v24()`). Central `m3tc_options` controls behavior (force encoding, mojibake recovery, dry-run, backup). Returns per-field status (OK/CONVERTED/RECOVERED/FAILED/EMPTY). Uses two-pass encoding hint propagation: pass 1 detects encodings per field, determines the dominant encoding across all fields, then pass 2 re-analyzes fields misdetected as single-byte (ISO-8859-x, Windows-125x) using the dominant encoding as a hint.
- **encoding** (`encoding.h/.c`) — `m3tc_detect_encoding()` via uchardet, `m3tc_to_utf8()` via iconv, `m3tc_recover_mojibake()` for garbled text (UTF-8 → Latin-1 → original → UTF-8), `m3tc_is_valid_utf8()`.
- **id3v1** (`id3v1.h/.c`) — ID3v1.0/v1.1 parser. Fixed 128-byte tag at EOF with 30-byte fields. Read/write support.
- **id3v2** (`id3v2.h/.c`) — ID3v2.2/v2.3/v2.4 parser. Handles different frame sizes, syncsafe encoding, and text encoding indicators (Latin-1, UTF-16 with BOM, UTF-16BE, UTF-8). Includes `m3tc_id3v2_map_v22_to_v24()` for mapping v2.2 3-char frame IDs to v2.4 4-char equivalents.

**CLI** (`cli/main.c`) — `mp3tagconv` executable. Non-destructive by default (dry-run); use `-w` to write. Supports file args, stdin paths, or binary stdin (`-s`).

## Conventions

- All code is C11. Public headers have C++ compatibility guards.
- All API symbols are prefixed `m3tc_`.
- Tests use CMocka framework, one test file per module in `tests/`.
- **Linux kernel coding style** enforced via `.clang-format`:
  - Tabs for indentation (8-wide)
  - 100 column limit
  - K&R braces: same line for control flow, next line for functions
  - No single-line short forms (if, case, loops always on separate lines)
  - Pointers attach to variable: `char *name`
  - One argument per line when function arguments don't fit on a single line (`BinPackArguments: false`)
- In test files, `cmocka.h` must be included **after** standard headers (`stddef.h`, `stdarg.h`, `setjmp.h`, etc.) due to missing forward declarations in cmocka.
