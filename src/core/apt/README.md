# DPKG inventory adapter (read-only, local query)

Read-only adapter that queries the local Debian/Ubuntu package database using a
strict, non-shell `dpkg-query -W` invocation, and parses its tab-delimited
output. The adapter never starts a shell; the format string is passed as a
single process argument. No version comparison, update inference, or sorting is
performed; versions are stored as opaque descriptors.

## Query contract

Command (no shell, read-only):

```
dpkg-query -W -f='${binary:Package}\t${Architecture}\t${Version}\t${db:Status-Abbrev}\n'
```

Output: one package per line, four tab-separated fields:

```
name \t architecture \t version \t status-abbreviation
```

Only rows whose status abbreviation indicates an installed package (second
character `i`) are included. Empty successful output represents an empty
inventory. A failed or unavailable query is reported as an error, never as an
empty inventory.

## Behavior

- Default constructor uses a real QProcess-backed runner. Tests inject a fake
  runner; tests never execute the host `dpkg-query` and never touch the package
  database.
- Failures (dpkg-query missing, start failure, non-zero exit, timeout, truncated
  output, parse error) produce a partial snapshot with a SourceError.
- Versions are opaque descriptors. Instance identity includes name,
  architecture, version and installed state via the qualifier dimension.
- `software_id` remains the package name; `discover_candidates` returns none.

## References

- dpkg-query man page (primary source): https://manpages.debian.org/dpkg-query
- dpkg status abbreviations: https://manpages.debian.org/dpkg