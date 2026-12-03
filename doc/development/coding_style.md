# Coding style, formatting and linting

The code is formatted by tools rather than by hand: `.clang-format` (LLVM based, 150 columns) covers C and C++ and
`.cmake-format` covers CMake, and those files are the reference for every layout rule. Formatting is part of every edit
rather than a pass at the end, since no formatter or linter runs in CI, so an edit is done only when every file it
touched is formatted. Run `clang-format -i` on each touched `.c`, `.h`, `.cpp` or `.hpp` file and `cmake-format -i` on
each touched `CMakeLists.txt` or `.cmake` file, except the vendored `cmake/CPM.cmake`. The fake vendor header
`tests/fake_rsa/include/RSA_API.h` is formatted with the rest.

## Naming and static analysis

The naming defaults come from the `readability-identifier-naming` options in `.clangd`: `lower_case` for functions,
variables, parameters, members, constants (without a `k` prefix) and scoped enumerators; `CamelCase` for classes,
structs, enums, type aliases and template parameters; `UPPER_CASE` for macros and unscoped enumerators. Variables and
parameters need at least three characters, except loop counters, `ec`, `id`, `ip` and `ok`, although short math
variables such as `n` or `x` are fine where the formula reads better with them. Header guards are
`#ifndef SOAPY_RSA_<NAME>_HPP` rather than `#pragma once`.

clang-tidy runs in the editor through the `Diagnostics.ClangTidy` section of `.clangd`, not in CI. All checks are on
except those on the deny-list there, which the project chose on purpose, so do not re-enable or propose any of them.
Within the enabled checks, silence a finding with `NOLINT` only when the check is a false positive here.
`bugprone-unchecked-optional-access` stays enabled, and `has_value()` before access is the norm. The vendor header
`RSA_API.h` and its fake are exempt from the style checks. When `cppcheck` is installed, `cmake/static_analysis.cmake`
adds a `static_analysis` target, a local convenience that reports and does not gate.

## Where SoapySDR and the vendor API set the rules

SoapySDR's interface takes and returns `std::string`, `std::vector` and `std::map` and reports errors with exceptions,
so the module allocates freely and may throw, except from the entry points that hosts do not guard
([architecture](architecture.md#design-assumptions-to-preserve)). Overrides of `SoapySDR::Device` keep SoapySDR's
camelCase names (`getDriverKey`, `setupStream`, parameters `timeNs`, `timeoutUs`), and the vendor's names stay as they
are: the `RSA_API` namespace, its functions such as `DEVICE_Connect`, its enumerators and the entries of the
`SOAPY_RSA_FUNCTIONS` list.

Private members of `RsaDevice` carry a trailing underscore (`mutex_`, `streaming_`), and new members follow it. Names
carry their unit (`center_hz`, `reference_dbm`, `base_rate_sps`), because SDR code mixes Hz, dBm, dBFS and ns, and the
suffix is the cheapest check.

## Spelling

cspell checks English in C++, C, Markdown, CMake, JSON and YAML files with the configuration in `.cspell.yml`. Run it
with the pinned version, and fix a misspelling or add a real project term to the `words` list rather than ignoring it
inline:

    npx --yes cspell@9.4.0 --no-progress "**/*.{md,cpp,hpp,h,cmake,txt,json,yml}"

The rules for Markdown files and for comments are in [documentation.md](documentation.md).
