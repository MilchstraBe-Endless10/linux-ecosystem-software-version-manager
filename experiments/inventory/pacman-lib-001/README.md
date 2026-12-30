# pacman-lib-001

Read-only C++17 SourceAdapter for installed packages via libalpm.

## API
- `PacmanPackageRecord { name, version, architecture }`
- `map_pacman_package(record)` pure mapping: returns `PacmanMappingResult` with either `InstalledInstance` or `SourceError`.
- `PacmanLibAdapter(root, dbpath)` RAII libalpm handle; `source_id()` = "pacman-lib".

## Read-only boundaries
- No writes to host package database; no pacman invocation; no sudo.
- Enumeration is read-only over local db/pkgcache.
- The adapter only calls `alpm_initialize`, `alpm_get_localdb`, `alpm_db_get_pkgcache`, package accessors, and `alpm_release`.

## Finite enumeration / bounded reads
- Iterates pkgcache list once; no unbounded recursion.
- Fixture test uses one package record under a unique temporary directory and removes it on success or failure.

## Fixture-backed evidence
- Offline test creates `var/lib/pacman/local/bash-5.2.21-1/desc` under `std::filesystem::temp_directory_path()`.
- It asserts `discover_instances` returns one complete instance with no errors, maps `bash` / `5.2.21-1`, and preserves architecture in identity.
- It asserts no `db.lck` before or after the read path.
- Access boundary: fixture root/dbpath are temporary and unrelated to the host pacman database; the host DB is never opened or scanned.

## Lockfile contract
- The fixture verifies no `db.lck` before or after read-only enumeration.
- Official lockfile contract reserves `db.lck` for committing transactions; this adapter's initialization/enumeration path does not create it.
- References: Arch `alpm-db-desc(5)` (https://man.archlinux.org/man/alpm-db-desc.5) and libalpm `alpm.h` (https://gitlab.archlinux.org/pacman/pacman/-/blob/master/lib/libalpm/alpm.h).

## Limitations
- Identity uses package name + architecture; manager "pacman"; scope "system"; local provenance only.
- No UpdateCandidate produced.
- libalpm 16.0.1 API used: alpm_initialize, alpm_get_localdb, alpm_db_get_pkgcache, alpm_pkg_get_name/version/arch, alpm_release, alpm_strerror.

## License review
- Unresolved libalpm license review; no project-wide licensing decision made.