# pipx-json-001 — fixture-only pipx inventory adapter

Read-only C++17 SourceAdapter that parses a synthetic pipx installed-snapshot JSON
into the existing Core contract. No host pipx directory, environment variables, or
pipx/uv/pip commands are used.

## Official sources

- https://pipx.pypa.io/stable/reference/json-output.html
- https://pipx.pypa.io/stable/reference/metadata.html

The installed snapshot uses `pipx_spec_version` "0.1" with a `venvs` map; each entry
nests `metadata`. Metadata documents `pipx_metadata_version` "0.12", `environment`,
`main_package`, and `package_version`. Schema evolution is possible; unsupported
top-level snapshot versions and metadata versions are rejected as malformed data.

## Identity rules

- The exact venv map key is the environment identity.
- `install_root` is built lexically from the explicit pipx home plus the venv key.
- `package_id` uses the documented canonical `main_package.package` name.
- `package_version` is preserved as opaque text (`opaque` scheme).
- Missing or contradictory identity fields yield a typed source error and a partial
  snapshot; no guessing from `package_or_url` or other source strings.

## Privacy

`package_or_url`, `pip_args`, and other source/argument fields are never copied,
displayed, or logged. Fixtures are synthetic and contain no secrets.

## Build/test

```sh
rtk cmake -S experiments/inventory/pipx-json-001 -B experiments/inventory/pipx-json-001/build -DCMAKE_BUILD_TYPE=Release
rtk cmake --build experiments/inventory/pipx-json-001/build --parallel 2
rtk ctest --test-dir experiments/inventory/pipx-json-001/build --output-on-failure
```

Candidate snapshot is always empty and update status remains unknown.