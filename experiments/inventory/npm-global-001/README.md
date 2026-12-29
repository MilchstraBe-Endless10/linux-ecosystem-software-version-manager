# NPM-GLOBAL-001 — synthetic npm global inventory adapter

C++17 adapter for the JSON produced by:

```sh
npm ls -g --json --depth=0
```

This experiment is synthetic-fixture only. It does not run npm, read package
directories, install, uninstall, update, or modify system configuration.

## Official reference

- npm CLI `ls` command documentation:
  https://docs.npmjs.com/cli/latest/commands/npm-ls
- npm CLI source (`lib/commands/ls.js`):
  https://github.com/npm/cli/blob/latest/lib/commands/ls.js

Stable JSON contract used here: the output is a JSON object whose
`dependencies` field is an object mapping package names (including scoped
names such as `@scope/pkg`) to records containing at least `version`.
With `--depth=0`, only immediate global dependencies are represented.

## Identity rules

- `manager` is `npm`.
- `scope` is always `unknown`: a global npm prefix path cannot prove a
  user versus system installation.
- `install_root` follows this precedence: a non-empty explicit constructor
  prefix wins; otherwise the JSON root `path` field may supply the install
  root. If both are absent, no install root is synthesized and each
  dependency record returns `invalid_identity`. Different roots produce
  different instance identities.
- `package_id` is the dependency key, including scoped package names.
- Version strings are stored as opaque values.
- Version, resolved, extraneous, overridden, patched and similar fields are
  metadata or selectors and do not participate in identity.
- Update candidates are always empty; no upgrade is inferred.

## Build and test

```sh
rtk cmake -S experiments/inventory/npm-global-001 -B experiments/inventory/npm-global-001/build -DCMAKE_BUILD_TYPE=Release
rtk cmake --build experiments/inventory/npm-global-001/build --parallel 2
rtk ctest --test-dir experiments/inventory/npm-global-001/build --output-on-failure
```