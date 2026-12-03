# Style and checks

The tool configurations are the reference: `.clang-format` and `.cmake-format` for layout, `.clangd` for naming and
clang-tidy (its deny-list is deliberate; use `NOLINT` only for false positives), `.cspell.yml` for spelling (add real
project terms to its `words` list). CI runs these checks; run them before committing:

    git ls-files '*.cpp' '*.hpp' '*.h' '*.c' | xargs clang-format --dry-run --Werror
    git ls-files 'CMakeLists.txt' '*.cmake' | grep -v CPM.cmake | xargs cmake-format --check
    npx --yes cspell@9.4.0 --no-progress "**/*.{md,cpp,hpp,h,cmake,txt,json,yml}"

Two rules no tool checks: names carry their unit (`center_hz`, `reference_dbm`), and overrides of `SoapySDR::Device`
keep SoapySDR's camelCase names.

## Documentation

Code comments use Doxygen `///` in the public header `src/include/soapy_rsa/rsa_device.hpp` and plain comments
elsewhere. Match the style of the existing documents. Each fact has one owner:

- user-visible behavior (settings, limits) goes in `doc/user_guide.md`, updated in the same commit as the code;
- hardware and vendor-library measurements go in `doc/rsa507a.md`, with the API version and date;
- design reasons go in a comment next to the code, or in `doc/development/architecture.md` if they span files.
