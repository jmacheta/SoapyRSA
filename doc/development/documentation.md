# Comments, file headers and documents

## Code

The interface header `src/include/soapy_rsa/rsa_device.hpp` opens with a Doxygen `@file` block whose `@brief` and
description state its role, and its declarations use `///` comments. Doxygen is never run, because the module publishes
no API, so the markup only has to read well in an editor. Private headers under `src/include_private/` and the sources
carry no `@file` block, but they may open with a plain `//` or `/** ... */` comment when a design reason is worth
keeping, as `rsa_api.hpp` and `library.hpp` do. All headers use `#ifndef` guards, and the project license is
`LICENSE.txt` (BSL-1.0).

A comment explains why the code does what it does, and in this module the why is often a quirk of the vendor API or a
number from the bench. Such a fact has one owner. The design of a mechanism, such as the AGC thresholds and the reasons
for them, belongs in the comment next to its constants; a measurement belongs in [rsa507a.md](../rsa507a.md) with the
unit, the API version and the date, and the code comment states the number it relies on without retelling the
experiment. Name documents by their path (`doc/user_guide.md`) rather than writing "see README".

## Documents

Each fact is written once, in the document that owns it, and every other place links there. The user guide owns what a
user sees: installation, hosts, settings and limits. A change to a setting, a mapping or a limit therefore updates
`doc/user_guide.md` in the same commit, and anything not tried on the bench is marked as such, with the list of what was
never verified kept in `doc/rsa507a.md`. Build and configure rules belong to `development/building_and_testing.md`, the
reasons behind the code to `development/architecture.md`. `AGENTS.md` only maps tasks to documents, so a rule for agents
goes into one of these documents and the table points to it.

Markdown files, `AGENTS.md` included, are plain Markdown with `#` headings and never use triple-backtick fences: a
snippet is indented by four spaces after a blank line, or written as an inline code span. Prose is wrapped at 120
columns without breaking a code span, while table rows and indented code may run longer.

## Writing

The reader is an engineer who wants to use or extend the driver, and the text should read like a colleague explaining it
at the bench. Start a section with the problem it solves, so that each new mechanism arrives because the reader has just
asked for it, and let each paragraph follow from the one before. An outline turned into one paragraph per bullet reads
as a checklist, and so does a list of bold terms followed by fragments.

Write full sentences in the order a person would say them aloud, with the real actor as the subject: the module, the
analyzer, the host or you. Join related ideas with a colon, "while", "so" or "which" instead of stringing short
sentences that all open the same way, and vary their length. An explanation added at the end of a sentence goes after an
em dash. Explain a mechanism concretely, with the call, the number and the consequence, and leave out what an engineer
already knows, such as how SoapySDR finds plugins in general.

Never mention the document itself, write no summary at the end and no "Related" footer, and do not phrase anything
relative to an earlier version of the code or the text. Tables are for reference listings (settings, sensors, presets,
options, paths, layout); explanations and comparisons are prose. Use few headings and make each one name a real topic,
so that no section is two sentences long.
