# RPM inventory adapter (read-only, local query)

Read-only adapter that queries the local RPM database using a strict, non-shell
`rpm -qa --queryformat` invocation, and parses its tab-delimited output. The
adapter never starts a shell; the query format string is passed as a single
process argument. No version comparison or update-candidate inference is
performed; versions are stored as opaque descriptors.

## Query contract

Command (no shell, read-only):

```
rpm -qa --queryformat '%{NAME}\t%{EPOCH}\t%{VERSION}\t%{RELEASE}\t%{ARCH}\n'
```

Output: one package per line, five tab-separated fields:

```
name \t epoch \t version \t release \t architecture
```

A missing epoch is emitted by rpm as `(none)` and is normalized to an empty
epoch. Empty input represents an empty inventory only when the query itself
succeeds (exit code 0, no timeout/truncation). A failed or unavailable query
is reported as an error, never as an empty inventory.

## Behavior

- Default constructor uses a real QProcess-backed runner. Tests inject a fake
  runner; tests never execute the host `rpm` and never touch the install
  database.
- Failures (rpm missing, start failure, non-zero exit, timeout, truncated
  output, parse error) produce a partial snapshot with a SourceError.
- Versions are opaque EVR strings `epoch:version-release` (epoch omitted when
  absent). Instance identity includes this EVR via the qualifier dimension.
- `software_id` remains the package name; `discover_candidates` returns none.

## References

- https://rpm.org/docs/6.0.x/man/rpm-queryformat.7