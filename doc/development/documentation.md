# Comments, file headers and documents

This document covers how code is commented, which files carry a header, and which document holds what. The short form
is in [AGENTS.md](../../AGENTS.md).

## File headers

- The public header `src/include/soapy_rsa/rsa_device.hpp` starts with a Doxygen `@file` block with `@brief` and a
  description of its role. The module has no installed headers, so there are no `${PROJECT_...}` license placeholders (the
  border router substitutes them when it installs headers). The license is `LICENSE.txt` (BSL-1.0).
- Private headers (`src/include_private/**`) and sources do not carry the `@file` block. They may start with a plain
  `//` or `/** ... */` comment when a design rationale is worth recording (see `rsa_api.hpp`, `library.hpp`).
- Headers use `#ifndef` include guards.

## Comments

- Public declarations use `///` Doxygen comments. Doxygen is not run in this repository (the module has no API
  documentation to publish), so the markup only has to read well in an editor.
- Comments say why, not what: the API quirks and the measured numbers behind a constant (the AGC thresholds in
  `rsa_device.hpp`, the preamp threshold, the never-ALIGN rule) stay next to the code. When a comment states a measured fact,
  also keep it in [rsa507a.md](../rsa507a.md).
- Do not leave `see README` pointers: documents are named by path (`doc/user_guide.md`).

## Which document says what

- `README.md`: what it is, a quick start, where the documents are.
- `doc/user_guide.md`: everything a user needs: install, the Tektronix library, hosts, settings, limits.
- `doc/rsa507a.md`: hardware and vendor API facts and measurements, with the unit, API version and date.
- `doc/development/*`: layout, build and test, style, this document.
- `AGENTS.md` is a table of contents only. A rule goes into one of the documents above and `AGENTS.md` points to it.

When behavior visible to a user changes (a setting, a mapping, a limit), update `doc/user_guide.md` in the same change.
Mark what was not tested on the bench.

## Related

- Style and Markdown rules: [coding_style.md](coding_style.md)
- Layout: [architecture.md](architecture.md)
