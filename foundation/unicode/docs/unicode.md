@page unicode Unicode

`GameWIP::Unicode` is the platform-neutral Unicode text-processing library and GameWIP's sole maintained encoding-conversion authority. Use its
caller-backed measure/convert APIs; platform backends bridge the resulting code units to native representations at their boundary.
For allocating string conversion, include `unicode/strings.h` and link the
separate `GameWIP::UnicodeStrings` package.

It provides strict UTF-8 and UTF-16 scalar operations, validation and conversion, UTF-8 code-point traversal, and Unicode 18.0.0 default extended
grapheme-cluster traversal, including caller-backed indexed grapheme traversal for repeated movement. UTF-8 is the canonical public text representation;
UTF-16 is an explicit bridge for boundaries that require it.

## How the library is organized

`Utf8` and `Utf16` validate, decode, encode, and convert scalar values. The grapheme APIs group already valid UTF-8 into user-perceived text
elements. Results report both outcome and completed progress, so a caller can tell malformed input from a valid truncated prefix.

## Consumer manual

- @subpage unicode_quick_start - Include, link, validate, convert, and traverse
  text in a minimal program.
- @subpage unicode_public_api - Find each type and operation by capability and
  understand the shared result model.
- @subpage unicode_examples - See validation, conversion, scalar iteration, and
  grapheme traversal in context.
- @subpage unicode_troubleshooting - Diagnose malformed input, insufficient
  output space, overlap, and grapheme-boundary surprises.

## Maintainer validation

- @subpage unicode_testing - Understand conformance data, automated coverage,
  generator verification, and performance checks.

## Generated API reference

Use @ref GameWIP::Unicode for scalar and version helpers, @ref GameWIP::Unicode::Utf8 for UTF-8 and text-boundary operations, @ref
GameWIP::Unicode::Utf16 for UTF-16 operations, and @ref GameWIP::Unicode::Types for shared outcomes plus the organized `Types::Utf8` and
`Types::Utf16` result families.

The generated reference documents every public declaration from `unicode/unicode.h`. The manual explains how those declarations compose, which failure
and progress guarantees callers can rely on, and which policies intentionally remain outside the library.

## Key behavior

- Unicode scalar values are `U+0000` through `U+10FFFF`, excluding the surrogate range `U+D800` through `U+DFFF`.
- UTF-8 and UTF-16 decoding are strict. Complete input, valid incomplete prefixes, and malformed encodings have distinct deterministic outcomes.
- Empty ranges and embedded `U+0000` values are valid input.
- Primitive operations in `unicode/unicode.h` are `noexcept` and perform no implementation-owned dynamic allocation.
- `Utf8::boundedPrefixBytes()` backs a byte limit over continuation bytes without validating the input; use `validate()` when validity matters.
- The optional string bridge allocates, distinguishes incomplete and malformed input, and leaves its destination unchanged on failure.
- Conversion writes only complete encoded scalars, appends no terminator, preserves completed progress, and leaves destination elements after the
  reported written extent untouched.
- Overlapping conversion source and destination ranges are rejected before output is written.
- UTF-8 grapheme traversal implements Unicode 18.0.0 default extended grapheme-cluster rules using checked-in generated property data.
- Stateless grapheme queries restart from the nearest provably safe local boundary when possible instead of always reconstructing context from byte 0.
- `Utf8::GraphemeCursor` indexes into caller-owned storage once, then supports constant-time forward/backward stepping and constant-time suffix-index
  discard without implementation-owned allocation.
- Independent calls use immutable data and no mutable process-wide or thread-local last-error state.
- Unicode does not define replacement or recovery policy, normalization, case conversion, collation, editing, rendering, locale behavior, or
  terminal-cell width.

## Dependency boundary

Unicode is installed as the static `GameWIP::Unicode` library with no reusable/public GameWIP library dependency. Its implementation may consume
narrow source-tree-only `GameWIP::Base` mechanisms such as checked arithmetic; Base is not exposed by the installed package. The installed consumer
entry point is `unicode/unicode.h`; generated property tables, internal codec helpers, and the generator are source-tree implementation details.
`GameWIP::UnicodeStrings` is a separate static package that depends on Unicode;
its UTF-8/UTF-16 string helpers retain embedded NULs and return explicit
conversion, size, and allocation outcomes. The caller owns the output string.
On Windows, `win32_support/unicode.h` and `GameWIP::Win32Support` bridge those
conversions to `std::wstring`. The bridge preserves embedded NULs and leaves
NUL-termination and native error policies to the calling component.

Unicode owns only reusable text algorithms. Platform API calls, filesystem path semantics, terminal sessions and editing, cursor/redraw behavior,
status translation, and terminal-cell-width policy remain with their owning components.
