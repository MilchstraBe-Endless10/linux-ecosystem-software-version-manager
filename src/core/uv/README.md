# uv tool inventory and candidate adapter

Inventory reads the installed uv tool receipt and version-constraint metadata
with `uv tool list --show-paths --show-version-specifiers --color never`.
The inventory call is local and does not query package indexes.

## Exact-instance read-only checks

- A candidate check requires one exact tool selection; it never runs the
  unfiltered `uv tool list --outdated` against the user's complete tool set.
- The adapter builds a temporary `UV_TOOL_DIR` containing only the selected
  installation. Its `bin` and `lib` trees are linked for inspection, while
  `pyvenv.cfg` and `uv-receipt.toml` are copied into the temporary directory.
- Any non-empty install version specifier makes the check unavailable without
  an index request. This preserves exact pins and avoids claiming range
  compatibility that the adapter has not evaluated.
- The uv subprocess receives `--no-config`, `--no-cache`, and an explicit
  `UV_DEFAULT_INDEX=https://pypi.org/simple`. `UV_*`, `PIP_*`, proxy, and custom
  CA override variables are removed; keyring credentials are disabled.
- Only `uv tool list --outdated` output for the selected tool can produce a
  candidate. The installed version must match the captured instance and uv
  must provide its candidate version.
- The query records PyPI as the current queried source. It does not prove the
  historical install source, freshness of index metadata, or permission to
  execute an update.

The report entry point requires an exact selection:
`--update-managers uv --uv-tools <tool-name>`.
