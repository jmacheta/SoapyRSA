# Style and checks

The tool configurations are the reference: `.clang-format` and `.cmake-format` for layout, `.clangd` for naming and
clang-tidy (its deny-list and options are deliberate and say why), `.cspell.yml` for spelling (add real project terms
to its `words` list). CI runs these checks; run them before committing:

    git ls-files '*.cpp' '*.hpp' '*.h' '*.c' | xargs clang-format --dry-run --Werror
    git ls-files '*CMakeLists.txt' '*.cmake' | grep -v CPM.cmake | xargs cmake-format --check
    npx --yes cspell@9.4.0 --no-progress "**/*.{md,cpp,hpp,h,cmake,txt,json,yml}"

Rules no tool checks:

- names carry their unit (`center_hz`, `reference_dbm`);
- data members have no prefix or suffix (`agc_seconds`, not `agc_seconds_` or `m_agc_seconds`);
- overrides of `SoapySDR::Device` keep SoapySDR's camelCase names;
- a function that returns a value is `[[nodiscard]]`; a result that is not needed is consumed with `std::ignore =` and
  a comment saying why;
- a function that answers a yes/no question is named as one (`is_streaming`, `is_tg_installed`);
- a class definition holds declarations only; a function that must be inline is defined after the class, marked
  `inline`;
- a header carries only what its users need: constants and helpers used by one source file live in that file's
  anonymous namespace;
- an unused parameter keeps its name and is consumed with `std::ignore = name;` at the top of the body;
- an `std::expected`, `std::optional` or pointer is tested explicitly (`has_value()`, `== nullptr`), never with `!` or
  as a bare condition;
- a `NOLINT`, `NOLINTNEXTLINE` or `NOLINTBEGIN` names its check and gives the reason in the same comment. It is for code
  that follows an outside interface (the vendor C API, SoapySDR, POSIX) or a false positive, not for a finding that a
  rewrite would fix.

## Documentation

A function documented in a header gets a Doxygen `/** */` block: the brief, then the `@param` lines, then `@return`
and `@throws` where they apply, with an empty ` *` line between these sections. Every other comment, including general notes in a header, is a plain `//` comment or a block of them. Match
the style of the existing documents. Each fact has one owner:

- user-visible behavior (settings, limits) goes in `doc/user_guide.md`, updated in the same commit as the code;
- hardware and vendor-library behavior goes in `doc/rsa507a.md`, a tested library version in its table, without dates
  or measurement logs;
- design reasons go in a comment next to the code, or in `doc/development/architecture.md` if they span files.
