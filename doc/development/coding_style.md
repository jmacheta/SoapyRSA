# Coding style, formatting and linting

This document covers formatting, naming, static analysis and spell checking. The rules follow the style of the embeNET
Border Router; the few places where SoapySDR or the vendor API force something else are listed at the end. The short form
is in [AGENTS.md](../../AGENTS.md).

## Format as you edit

Apply formatting as part of every edit, not as a pass at the end. An edit is not done until the file it touched is
formatted.

- After touching any `.c`, `.h`, `.cpp` or `.hpp` file, run `clang-format -i <file>`.
- After touching any `CMakeLists.txt` or `.cmake` file (except the vendored `cmake/CPM.cmake`), run `cmake-format -i <file>`.

No linter or formatter runs in CI: applying them as you edit is the only check. `tests/fake_rsa/include/RSA_API.h`
imitates the vendor header and is formatted with the rest.

## C++ formatting: clang-format

`.clang-format`: LLVM base style, 150 column limit, `SpaceBeforeParens: Never` (so `if(x)`, `while(x)`),
`RemoveSemicolon: true`, `QualifierAlignment: Right` (`Type const &`), a newline at the end of the file.

## CMake formatting: cmake-format

`.cmake-format`: tab size 2, line width 150, canonical command case, upper-case keywords, sorted arguments, a `CPMAddPackage`
command definition.

## Naming

Defaults come from the `readability-identifier-naming` options in `.clangd`: `lower_case` for functions, variables,
parameters, members and constants (no `k` prefix); `CamelCase` for classes, structs, enums and type aliases;
`UPPER_CASE` for macros and unscoped enumerators. Header guards are `#ifndef SOAPY_RSA_<NAME>_HPP`, not `#pragma once`.

## Static analysis: clang-tidy

- clang-tidy is configured through `.clangd` (`Diagnostics.ClangTidy`), consumed by the editor, not by CI.
- All checks are enabled except an explicit deny-list in `.clangd` (the same policy as the border router): `google-*`,
  `llvm*`, `fuchsia-*`, `abseil-*`, `altera-*`, `android-*`, `zircon-*`, magic numbers aliases, trailing return types,
  `owning-memory`, the `pro-bounds-*` family and `non-private-member-variables`. The deny-list is a deliberate project
  decision: do not re-enable entries and do not propose it.
- `bugprone-unchecked-optional-access` is not denied here (it is in the border router, which has no exceptions and uses
  `value()` as a hazard): this module may throw, but the rule that entry points do not throw makes `has_value()` the norm anyway.
- The border router's C ruleset and its examples ruleset are dropped (no C sources, no examples). The vendor header
  `RSA_API.h` and its fake are exempt from the style checks.
- Within the enabled checks, do not silence a real finding with `NOLINT` unless the check is a false positive here.

## cppcheck

`cmake/static_analysis.cmake` adds an optional `static_analysis` target when `cppcheck` is installed: a local convenience
that reports and does not gate.

## Spell check: cspell

Config is `.cspell.yml` (English; cpp, c, markdown, cmake, json, yaml). Run it with a pinned version:

    npx --yes cspell@9.4.0 --no-progress "**/*.{md,cpp,hpp,h,cmake,txt,json,yml}"

Add project terms to the `words` list rather than inline ignores. Keep the repository clean: fix or add the word.

## Markdown: no code fences

Do not use triple-backtick fences in Markdown files, including `AGENTS.md`. Indent a snippet by four spaces after a blank
line, or use an inline code span. Wrap prose at 120 columns. Headings are `#` ATX headings; documents are plain Markdown
(no Doxygen). Tone: short, factual, say what was measured and what was not.

## Where SoapySDR or the vendor API force something else

- **Exceptions and standard strings.** The SoapySDR interface takes and returns `std::string`, `std::vector`,
  `std::map` and throws; the module allocates freely. The border router's "no dynamic allocation, no exceptions" does not
  apply. What does apply: entry points that hosts do not guard never throw ([architecture](architecture.md)).
- **Method names of `SoapySDR::Device`** are camelCase (`getDriverKey`, `setupStream`, parameters `timeNs`, `timeoutUs`):
  overrides keep them.
- **Vendor names.** The `RSA_API` namespace, its functions (`DEVICE_Connect`) and enumerators are the vendor's, and so are
  the entries of the `SOAPY_RSA_FUNCTIONS` list.
- **Private members keep a trailing underscore** (`mutex_`, `streaming_`): inherited from the original code, kept to
  avoid a rename of several hundred uses; use the same in new members of `RsaDevice`.
- **Units in names** (`center_hz`, `reference_dbm`, `base_rate_sps`) are a deliberate choice: SDR code mixes Hz, dBm, dBFS
  and ns, and the suffix is the cheapest check.
- Short loop and math variables (`n`, `i`, `x`) are fine; the `identifier-length` minimum is 3 for other variables.

## Related

- Headers and comments: [documentation.md](documentation.md)
- Building and testing: [building_and_testing.md](building_and_testing.md)
