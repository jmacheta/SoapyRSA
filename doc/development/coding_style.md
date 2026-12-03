# Coding style, formatting and linting

The style follows the embeNET Border Router, with a few changes that SoapySDR and the vendor API force, described at
the end. Formatting is part of every edit rather than a pass at the end: no formatter or linter runs in CI, so an edit
is done only when every file it touched is formatted. Run `clang-format -i` on each touched `.c`, `.h`, `.cpp` or `.hpp`
file and `cmake-format -i` on each touched `CMakeLists.txt` or `.cmake` file, except the vendored `cmake/CPM.cmake`. The
fake vendor header `tests/fake_rsa/include/RSA_API.h` is formatted with the rest.

| Tool | Configuration | Settings |
| --- | --- | --- |
| clang-format | `.clang-format` | LLVM base, 150 columns, `SpaceBeforeParens: Never` (`if(x)`), `QualifierAlignment: Right` (`Type const &`), `RemoveSemicolon`, newline at the end of the file |
| cmake-format | `.cmake-format` | 2 spaces, 150 columns, canonical command case, upper-case keywords, sorted arguments, a `CPMAddPackage` definition |

## Naming and static analysis

The naming defaults come from the `readability-identifier-naming` options in `.clangd`: `lower_case` for functions,
variables, parameters, members, constants (without a `k` prefix) and scoped enumerators; `CamelCase` for classes,
structs, enums, type aliases and template parameters; `UPPER_CASE` for macros and unscoped enumerators. Variables and
parameters need at least three characters, except loop counters, `ec`, `id`, `ip` and `ok`, although short math
variables such as `n` or `x` are fine where the formula reads better with them. Header guards are
`#ifndef SOAPY_RSA_<NAME>_HPP` rather than `#pragma once`.

clang-tidy runs in the editor through the `Diagnostics.ClangTidy` section of `.clangd`, not in CI. All checks are on
except a deny-list there, which is a deliberate project decision: do not re-enable its entries and do not propose it.
Within the enabled checks, silence a finding with `NOLINT` only when the check is a false positive here. Unlike the
border router, `bugprone-unchecked-optional-access` stays enabled: this module may throw, but its entry points must not,
so `has_value()` is the norm anyway. The vendor header `RSA_API.h` and its fake are exempt from the style checks. When
`cppcheck` is installed, `cmake/static_analysis.cmake` adds a `static_analysis` target, a local convenience that reports
and does not gate.

## Spelling and Markdown

cspell checks English in C++, C, Markdown, CMake, JSON and YAML files with the configuration in `.cspell.yml`. Run it
with the pinned version, and fix a misspelling or add a real project term to the `words` list rather than ignoring it
inline:

    npx --yes cspell@9.4.0 --no-progress "**/*.{md,cpp,hpp,h,cmake,txt,json,yml}"

Markdown files, `AGENTS.md` included, never use triple-backtick fences: indent a snippet by four spaces after a blank
line, or use an inline code span. Wrap prose at 120 columns and use `#` ATX headings; the documents are plain Markdown
without Doxygen. How to write the prose itself is in [documentation.md](documentation.md#writing).

## Where SoapySDR and the vendor API differ

The border router allocates nothing and throws nothing, which does not fit here: the SoapySDR interface takes and
returns `std::string`, `std::vector` and `std::map` and reports errors with exceptions, so the module allocates freely
and may throw, except from the entry points that hosts do not guard ([architecture](architecture.md)). Overrides of
`SoapySDR::Device` keep SoapySDR's camelCase names (`getDriverKey`, `setupStream`, parameters `timeNs`, `timeoutUs`),
and the vendor's names stay as they are: the `RSA_API` namespace, its functions such as `DEVICE_Connect`, its
enumerators and the entries of the `SOAPY_RSA_FUNCTIONS` list.

Private members of `RsaDevice` keep a trailing underscore (`mutex_`, `streaming_`), inherited from the original code and
kept to avoid renaming several hundred uses; new members follow it. Names carry their unit (`center_hz`,
`reference_dbm`, `base_rate_sps`), because SDR code mixes Hz, dBm, dBFS and ns, and the suffix is the cheapest check.
