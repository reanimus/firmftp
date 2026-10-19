# C/C++ maintenance style

Project-owned C/C++ follows the formatting guidance in the
[OpenTitan C/C++ style guide](https://opentitan.org/book/doc/contributing/style_guides/c_cpp_coding_style.html).
The existing compiler language standards, ABI, memory placement and upstream
interfaces remain unchanged. This policy does not apply to Python.

## Automatic formatting

Use **clang-format 23.1.3** with the checked-in `.clang-format`:

```sh
make format        # Rewrite project-owned C/C++ files
make check-format  # Check without writing; fail on drift
```

Select a separately installed executable with
`CLANG_FORMAT=/path/to/clang-format make check-format`. The helper checks the
version and never installs or downloads tools. Formatting is a maintenance/CI
check, not a prerequisite for building the FIRM.

The configuration uses Google's base with two-space indentation, an 80-column
target, attached braces, explicit braces around control-flow bodies, pointer
stars beside declarators, and expanded function bodies. Long calls and parameter
lists break across lines. `Standard: Latest` selects formatter syntax support;
it does not change any compiler's language-standard option.

`tools/format_code.py` selects files under `source/`, `include/` and `tests/host/`.
It excludes generated protocol vectors, upstream compilation wrappers and the
verbatim imported supplicant helper. `.clang-format-ignore` also excludes
dependency trees, build products and private working directories for editor and
recursive formatter use. Never reformat pinned upstream sources or regenerate
dependency patches just to change their style.

## Names and structure

- Name objects for their role: `session`, `transport`, `storage_result` and
  `record_bytes` communicate more than `s`, `t`, `r` and `n`. Short loop indices
  are fine within small loops; avoid abbreviations that require another file to
  decipher. Use units in names where a value could mean bytes, ticks or time.
- Retain established public type names, uppercase constants and platform API
  spellings. Renaming a local variable must not change a protocol field, INI key,
  log message, serialized format or imported interface.
- Give public function parameters names in headers. Separate declarations and
  logical steps with whitespace; avoid packing unrelated statements on a line.
- Keep error paths and resource ownership visible. Prefer a few clear steps to
  expressions that combine state mutation, arithmetic and callback invocation.
- Keep include order when platform headers or configuration macros depend on it.
  The formatter deliberately does not sort includes. Existing include search
  paths and `#pragma once` remain in use.

## Comments and contracts

Use `//` for explanatory comments and `/** ... */` for public API documentation.
Preserve upstream notices and SPDX/license blocks. Explain why a constraint
exists, rather than narrating an obvious assignment. Put long explanations above
the declaration instead of forcing the declaration into a narrow trailing column.

For stateful interfaces, describe the execution context, borrowed/owned buffers,
maximum sizes, return values, progress/cancellation and completion conditions.
In particular, distinguish TCP-acknowledged, filesystem-written and synchronized
bytes. Document register provenance, cache-line ownership and protocol invariants
where they constrain a maintainer's choices. Never put credentials in examples or
comments.

Formatting cannot enforce naming quality or correct comments. Review both when
changing an interface; keep comments synchronized with the implementation and
test behavior with the existing host suite and native builds.
