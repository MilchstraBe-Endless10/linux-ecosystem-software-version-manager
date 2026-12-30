#include "project_dependency_audit.hpp"

#include <QDir>
#include <QFile>
#include <QTemporaryDir>

#include <cstdlib>
#include <iostream>

using ecosystem::core::ProjectDependencyAuditResult;
using ecosystem::core::auditNpmProjectReadOnly;

namespace {

void check(bool condition, const char *message, int *failures)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << '\n';
        ++*failures;
    }
}

bool writeFile(const QString &path, const QByteArray &contents)
{
    QFile file(path);
    if (!file.open(QIODevice::WriteOnly | QIODevice::Truncate))
        return false;
    return file.write(contents) == contents.size();
}

QByteArray readFile(const QString &path)
{
    QFile file(path);
    if (!file.open(QIODevice::ReadOnly))
        return {};
    return file.readAll();
}

const ecosystem::core::ProjectDependencyEvidence *findDependency(
    const ProjectDependencyAuditResult &result, const QString &name)
{
    for (const auto &dependency : result.dependencies) {
        if (dependency.name == name)
            return &dependency;
    }
    return nullptr;
}

void testResolvedDirectDependencies(int *failures)
{
    QTemporaryDir temporary;
    check(temporary.isValid(), "temporary project directory created", failures);
    const QString root = temporary.path();
    const QByteArray manifest = R"({
      "name":"fixture-a",
      "dependencies":{"alpha":"^1.2.0","@scope/beta":"~2.0"},
      "devDependencies":{"test-tool":"workspace:*"},
      "optionalDependencies":{"optional-tool":"^4"}
    })";
    const QByteArray lock = R"({
      "name":"fixture-a","lockfileVersion":3,
      "packages":{
        "":{"name":"fixture-a","dependencies":{"alpha":"^1.2.0","@scope/beta":"~2.0"}},
        "node_modules/alpha":{"version":"1.5.0"},
        "node_modules/@scope/beta":{"version":"2.0.4"},
        "node_modules/test-tool":{"version":"0.3.1"},
        "node_modules/optional-tool":{"version":"4.2.0"},
        "node_modules/alpha/node_modules/nested-copy":{"version":"99.0.0"}
      }
    })";
    check(writeFile(QDir(root).filePath(QStringLiteral("package.json")), manifest),
          "manifest fixture written", failures);
    check(writeFile(QDir(root).filePath(QStringLiteral("package-lock.json")), lock),
          "lock fixture written", failures);

    const ProjectDependencyAuditResult result = auditNpmProjectReadOnly(
        QStringLiteral("project-a"), QStringLiteral("request-a"), root,
        QStringLiteral("2026-11-15T12:00:00Z"));
    check(result.state == QStringLiteral("complete"),
          "valid manifest and v3 lock produce a complete read-only audit", failures);
    check(result.projectId == QStringLiteral("project-a")
              && result.requestId == QStringLiteral("request-a"),
          "result retains project and request identities", failures);
    check(result.dependencies.size() == 4,
          "direct dependencies are listed without nested duplicates", failures);
    bool alphaFound = false;
    bool scopedFound = false;
    bool latestUnknown = true;
    bool installedUnknown = true;
    for (const auto &dependency : result.dependencies) {
        if (dependency.name == QStringLiteral("alpha")) {
            alphaFound = dependency.declaredConstraint == QStringLiteral("^1.2.0")
                && dependency.lockedVersion == QStringLiteral("1.5.0");
        }
        if (dependency.name == QStringLiteral("@scope/beta"))
            scopedFound = dependency.lockedVersion == QStringLiteral("2.0.4");
        latestUnknown = latestUnknown
            && dependency.latestVersion == QStringLiteral("未知（未联网检查）");
        installedUnknown = installedUnknown
            && dependency.installedVersion
                == QStringLiteral("未知（未取得可核验的本地安装版本）")
            && dependency.installedEvidenceState == QStringLiteral("missing");
    }
    check(alphaFound && scopedFound,
          "manifest constraints and exact root lock resolutions remain separate", failures);
    check(latestUnknown && installedUnknown,
          "latest and installed versions are not guessed from lock data", failures);
    check(readFile(QDir(root).filePath(QStringLiteral("package.json"))) == manifest
              && readFile(QDir(root).filePath(QStringLiteral("package-lock.json"))) == lock,
          "audit leaves manifest and lock bytes unchanged", failures);
}

void testInstalledDirectDependencyEvidence(int *failures)
{
    QTemporaryDir temporary;
    const QString root = QDir(temporary.path()).filePath(QStringLiteral("registered"));
    const QString outside = QDir(temporary.path()).filePath(QStringLiteral("outside"));
    const QString nodeModules = QDir(root).filePath(QStringLiteral("node_modules"));
    QDir().mkpath(nodeModules);
    QDir().mkpath(outside);

    const QByteArray manifest = R"({"name":"local-evidence",
      "dependencies":{"alpha":"^1.0.0","@scope/beta":"~2.0",
        "gamma":"^3","@escape/outside":"^4","delta":"^5",
        "broken":"^6","mismatch":"^7","missing":"^8","../escape":"^9"}})";
    const QByteArray lock = R"({"lockfileVersion":3,"packages":{
      "node_modules/alpha":{"version":"1.2.3"},
      "node_modules/@scope/beta":{"version":"2.0.4"}}})";
    const auto packageMetadata = [](const QString &name, const QString &version) {
        return QStringLiteral("{\"name\":\"%1\",\"version\":\"%2\"}")
            .arg(name, version).toUtf8();
    };
    writeFile(QDir(root).filePath(QStringLiteral("package.json")), manifest);
    writeFile(QDir(root).filePath(QStringLiteral("package-lock.json")), lock);
    QDir().mkpath(QDir(nodeModules).filePath(QStringLiteral("alpha")));
    writeFile(QDir(nodeModules).filePath(QStringLiteral("alpha/package.json")),
              packageMetadata(QStringLiteral("alpha"), QStringLiteral("2.0.0")));
    QDir().mkpath(QDir(nodeModules).filePath(QStringLiteral("@scope/beta")));
    writeFile(QDir(nodeModules).filePath(QStringLiteral("@scope/beta/package.json")),
              packageMetadata(QStringLiteral("@scope/beta"), QStringLiteral("2.1.0")));

    const QString outsidePackage = QDir(outside).filePath(QStringLiteral("gamma"));
    QDir().mkpath(outsidePackage);
    const QByteArray outsideGamma = packageMetadata(QStringLiteral("gamma"),
                                                     QStringLiteral("3.1.0"));
    writeFile(QDir(outsidePackage).filePath(QStringLiteral("package.json")), outsideGamma);
    const bool packageLinkCreated = QFile::link(outsidePackage,
        QDir(nodeModules).filePath(QStringLiteral("gamma")));

    const QString outsideScope = QDir(outside).filePath(QStringLiteral("scope"));
    QDir().mkpath(QDir(outsideScope).filePath(QStringLiteral("outside")));
    const QByteArray outsideScoped = packageMetadata(QStringLiteral("@escape/outside"),
                                                      QStringLiteral("4.1.0"));
    writeFile(QDir(outsideScope).filePath(QStringLiteral("outside/package.json")),
              outsideScoped);
    const bool scopeLinkCreated = QFile::link(outsideScope,
        QDir(nodeModules).filePath(QStringLiteral("@escape")));

    const QString deltaDirectory = QDir(nodeModules).filePath(QStringLiteral("delta"));
    QDir().mkpath(deltaDirectory);
    const QString outsideDelta = QDir(outside).filePath(QStringLiteral("delta.json"));
    const QByteArray deltaMetadata = packageMetadata(QStringLiteral("delta"),
                                                      QStringLiteral("5.1.0"));
    writeFile(outsideDelta, deltaMetadata);
    const bool metadataLinkCreated = QFile::link(outsideDelta,
        QDir(deltaDirectory).filePath(QStringLiteral("package.json")));

    QDir().mkpath(QDir(nodeModules).filePath(QStringLiteral("broken")));
    writeFile(QDir(nodeModules).filePath(QStringLiteral("broken/package.json")),
              QByteArrayLiteral("{not-json"));
    QDir().mkpath(QDir(nodeModules).filePath(QStringLiteral("mismatch")));
    writeFile(QDir(nodeModules).filePath(QStringLiteral("mismatch/package.json")),
              packageMetadata(QStringLiteral("different-name"), QStringLiteral("7.1.0")));

    check(packageLinkCreated && scopeLinkCreated && metadataLinkCreated,
          "all node_modules symlink fixtures created", failures);
    const ProjectDependencyAuditResult result = auditNpmProjectReadOnly(
        QStringLiteral("project-local-evidence"), QStringLiteral("request-local-evidence"),
        root, QStringLiteral("2026-11-15T12:00:00Z"));

    const auto *alpha = findDependency(result, QStringLiteral("alpha"));
    check(alpha && alpha->declaredConstraint == QStringLiteral("^1.0.0")
              && alpha->lockedVersion == QStringLiteral("1.2.3")
              && alpha->installedVersion == QStringLiteral("2.0.0")
              && alpha->installedEvidence == QStringLiteral("node_modules/alpha/package.json")
              && alpha->installedEvidenceState == QStringLiteral("valid"),
          "manifest constraint, lock version and exact local metadata version are independent", failures);

    const auto *scoped = findDependency(result, QStringLiteral("@scope/beta"));
    check(scoped && scoped->lockedVersion == QStringLiteral("2.0.4")
              && scoped->installedVersion == QStringLiteral("2.1.0")
              && scoped->installedEvidence
                  == QStringLiteral("node_modules/@scope/beta/package.json")
              && scoped->installedEvidenceState == QStringLiteral("valid"),
          "scoped dependency metadata is read from its exact scope/name path", failures);

    const auto *gamma = findDependency(result, QStringLiteral("gamma"));
    const auto *escapedScope = findDependency(result, QStringLiteral("@escape/outside"));
    const auto *delta = findDependency(result, QStringLiteral("delta"));
    check(gamma && gamma->installedEvidenceState == QStringLiteral("unsafe_path")
              && gamma->installedVersion.contains(QStringLiteral("未知"))
              && escapedScope
              && escapedScope->installedEvidenceState == QStringLiteral("unsafe_path")
              && delta && delta->installedEvidenceState == QStringLiteral("unsafe_path"),
          "package, scope and package.json symlinks are rejected without following targets", failures);

    const auto *broken = findDependency(result, QStringLiteral("broken"));
    const auto *mismatch = findDependency(result, QStringLiteral("mismatch"));
    const auto *missing = findDependency(result, QStringLiteral("missing"));
    const auto *invalidName = findDependency(result, QStringLiteral("../escape"));
    check(broken && broken->installedEvidenceState == QStringLiteral("invalid")
              && mismatch
              && mismatch->installedEvidenceState == QStringLiteral("identity_mismatch")
              && missing && missing->installedEvidenceState == QStringLiteral("missing")
              && missing->installedEvidenceDetail.contains(QStringLiteral("不证明"))
              && invalidName
              && invalidName->installedEvidenceState == QStringLiteral("unsupported_name")
              && invalidName->installedEvidence.contains(QStringLiteral("未访问")),
          "malformed, mismatched, missing and unsafe package names preserve unknown evidence", failures);
    check(readFile(QDir(root).filePath(QStringLiteral("package.json"))) == manifest
              && readFile(QDir(root).filePath(QStringLiteral("package-lock.json"))) == lock
              && readFile(QDir(outsidePackage).filePath(QStringLiteral("package.json")))
                  == outsideGamma
              && readFile(QDir(outsideScope).filePath(QStringLiteral("outside/package.json")))
                  == outsideScoped
              && readFile(outsideDelta) == deltaMetadata,
          "local evidence audit leaves project and out-of-root fixture files unchanged", failures);

    const QString linkedRoot = QDir(temporary.path()).filePath(QStringLiteral("linked-root"));
    const QString externalNodeModules = QDir(outside).filePath(QStringLiteral("node_modules"));
    const QString externalPackage = QDir(externalNodeModules).filePath(QStringLiteral("external"));
    QDir().mkpath(linkedRoot);
    QDir().mkpath(externalPackage);
    const QByteArray linkedManifest = R"({"dependencies":{"external":"^1"}})";
    const QByteArray externalPackageMetadata = packageMetadata(
        QStringLiteral("external"), QStringLiteral("1.0.0"));
    writeFile(QDir(linkedRoot).filePath(QStringLiteral("package.json")), linkedManifest);
    writeFile(QDir(externalPackage).filePath(QStringLiteral("package.json")),
              externalPackageMetadata);
    const bool nodeModulesLinkCreated = QFile::link(externalNodeModules,
        QDir(linkedRoot).filePath(QStringLiteral("node_modules")));
    check(nodeModulesLinkCreated, "node_modules root symlink fixture created", failures);
    if (nodeModulesLinkCreated) {
        const ProjectDependencyAuditResult linked = auditNpmProjectReadOnly(
            QStringLiteral("project-linked-node-modules"),
            QStringLiteral("request-linked-node-modules"), linkedRoot, {});
        const auto *externalEvidence = findDependency(linked,
            QStringLiteral("external"));
        check(externalEvidence
                  && externalEvidence->installedEvidenceState
                      == QStringLiteral("unsafe_path")
                  && externalEvidence->installedVersion.contains(QStringLiteral("未知"))
                  && readFile(QDir(externalPackage).filePath(
                      QStringLiteral("package.json"))) == externalPackageMetadata,
              "node_modules root link is rejected before opening an outside package", failures);
    }
}

void testMissingAndCorruptEvidence(int *failures)
{
    QTemporaryDir temporary;
    const QString root = temporary.path();
    const QByteArray manifest = R"({"dependencies":{"kept":"^3.0"}})";
    writeFile(QDir(root).filePath(QStringLiteral("package.json")), manifest);

    ProjectDependencyAuditResult result = auditNpmProjectReadOnly(
        QStringLiteral("project-missing-lock"), QStringLiteral("req-1"), root, {});
    check(result.state == QStringLiteral("partial")
              && result.lockState == QStringLiteral("missing")
              && result.dependencies.size() == 1
              && result.dependencies.front().lockedVersion.isEmpty(),
          "missing lock is distinct from an empty dependency set", failures);

    writeFile(QDir(root).filePath(QStringLiteral("package-lock.json")), QByteArray("{bad"));
    result = auditNpmProjectReadOnly(
        QStringLiteral("project-corrupt-lock"), QStringLiteral("req-2"), root, {});
    check(result.state == QStringLiteral("partial")
              && result.manifestState == QStringLiteral("valid")
              && result.lockState == QStringLiteral("invalid")
              && result.dependencies.size() == 1
              && result.dependencies.front().declaredConstraint == QStringLiteral("^3.0"),
          "corrupt lock preserves valid manifest constraints and marks resolution unknown", failures);

    writeFile(QDir(root).filePath(QStringLiteral("package.json")), QByteArray("[]"));
    result = auditNpmProjectReadOnly(
        QStringLiteral("project-corrupt-manifest"), QStringLiteral("req-3"), root, {});
    check(result.state == QStringLiteral("unavailable")
              && result.manifestState == QStringLiteral("invalid")
              && result.dependencies.isEmpty(),
          "corrupt manifest is not reported as no dependencies", failures);

    QTemporaryDir noManifest;
    result = auditNpmProjectReadOnly(
        QStringLiteral("project-no-manifest"), QStringLiteral("req-4"),
        noManifest.path(), {});
    check(result.state == QStringLiteral("unsupported")
              && result.manifestState == QStringLiteral("missing")
              && result.detail.contains(QStringLiteral("未据此推断项目没有依赖")),
          "missing manifest is explicit and never represented as empty", failures);
}

void testSymlinkBoundaryAndProjectIsolation(int *failures)
{
    QTemporaryDir temporary;
    const QString projectA = QDir(temporary.path()).filePath(QStringLiteral("a"));
    const QString projectB = QDir(temporary.path()).filePath(QStringLiteral("b"));
    QDir().mkpath(projectA);
    QDir().mkpath(projectB);
    const QByteArray externalManifest = R"({"dependencies":{"outside":"9.9.9"}})";
    const QString outside = QDir(temporary.path()).filePath(QStringLiteral("outside.json"));
    writeFile(outside, externalManifest);
    const QString symlinkManifest = QDir(projectA).filePath(QStringLiteral("package.json"));
    const bool symlinkCreated = QFile::link(outside, symlinkManifest);
    check(symlinkCreated, "outside manifest symlink fixture created", failures);
    if (symlinkCreated) {
        const ProjectDependencyAuditResult unsafe = auditNpmProjectReadOnly(
            QStringLiteral("project-a"), QStringLiteral("req-a"), projectA, {});
        check(unsafe.state == QStringLiteral("unavailable")
                  && unsafe.manifestState == QStringLiteral("unsafe_path")
                  && unsafe.dependencies.isEmpty(),
              "manifest symlink outside registered root is not followed", failures);
    }

    writeFile(QDir(projectB).filePath(QStringLiteral("package.json")),
              R"({"dependencies":{"inside":"^2"}})");
    writeFile(QDir(projectB).filePath(QStringLiteral("package-lock.json")),
              R"({"lockfileVersion":3,"packages":{"node_modules/inside":{"version":"2.4.0"}}})");
    const ProjectDependencyAuditResult b = auditNpmProjectReadOnly(
        QStringLiteral("project-b"), QStringLiteral("req-b"), projectB, {});
    check(b.state == QStringLiteral("complete") && b.dependencies.size() == 1
              && b.dependencies.front().name == QStringLiteral("inside")
              && b.dependencies.front().lockedVersion == QStringLiteral("2.4.0"),
          "second project result is limited to its own registered root", failures);
    check(readFile(outside) == externalManifest,
          "outside file remains unchanged after rejected symlink", failures);

    const QString danglingRoot = QDir(temporary.path()).filePath(QStringLiteral("dangling"));
    QDir().mkpath(danglingRoot);
    writeFile(QDir(danglingRoot).filePath(QStringLiteral("package.json")),
              R"({"dependencies":{"pkg":"^1"}})");
    const bool danglingLinkCreated = QFile::link(
        QDir(temporary.path()).filePath(QStringLiteral("not-present.json")),
        QDir(danglingRoot).filePath(QStringLiteral("package-lock.json")));
    check(danglingLinkCreated, "dangling lockfile symlink fixture created", failures);
    if (danglingLinkCreated) {
        const ProjectDependencyAuditResult dangling = auditNpmProjectReadOnly(
            QStringLiteral("project-dangling"), QStringLiteral("req-dangling"),
            danglingRoot, {});
        check(dangling.state == QStringLiteral("partial")
                  && dangling.lockState == QStringLiteral("unsafe_path"),
              "dangling lockfile symlink is unsafe evidence, not a missing lock", failures);
    }

    const QString symlinkRoot = QDir(temporary.path()).filePath(QStringLiteral("root-link"));
    const bool symlinkRootCreated = QFile::link(projectB, symlinkRoot);
    check(symlinkRootCreated, "registered root symlink fixture created", failures);
    if (symlinkRootCreated) {
        const ProjectDependencyAuditResult unsafeRoot = auditNpmProjectReadOnly(
            QStringLiteral("project-root-link"), QStringLiteral("req-root-link"),
            symlinkRoot, {});
        check(unsafeRoot.state == QStringLiteral("unsafe_path")
                  && unsafeRoot.manifestState == QStringLiteral("not_checked"),
              "a symlink cannot extend the registered project root", failures);
    }

    const QString conflictRoot = QDir(temporary.path()).filePath(QStringLiteral("conflict"));
    QDir().mkpath(conflictRoot);
    const QByteArray conflictManifest = R"({"dependencies":{"pkg":"^1"}})";
    const QByteArray conflictLock = R"({"lockfileVersion":3,"packages":{"node_modules/pkg":{"version":"1.2.0"}}})";
    const QByteArray competingLock = QByteArrayLiteral("lockfileVersion: 9\n");
    writeFile(QDir(conflictRoot).filePath(QStringLiteral("package.json")), conflictManifest);
    writeFile(QDir(conflictRoot).filePath(QStringLiteral("package-lock.json")), conflictLock);
    writeFile(QDir(conflictRoot).filePath(QStringLiteral("pnpm-lock.yaml")), competingLock);
    const ProjectDependencyAuditResult conflict = auditNpmProjectReadOnly(
        QStringLiteral("project-conflict"), QStringLiteral("request-conflict"),
        conflictRoot, {});
    check(conflict.state == QStringLiteral("partial")
              && conflict.lockState == QStringLiteral("conflict")
              && conflict.dependencies.size() == 1
              && conflict.dependencies.front().lockedVersion.isEmpty()
              && conflict.lockEvidence.contains(QStringLiteral("package-lock.json"))
              && conflict.lockEvidence.contains(QStringLiteral("pnpm-lock.yaml")),
          "multiple lockfile candidates do not select one parser or claim a resolved version", failures);
    check(readFile(QDir(conflictRoot).filePath(QStringLiteral("package-lock.json"))) == conflictLock
              && readFile(QDir(conflictRoot).filePath(QStringLiteral("pnpm-lock.yaml")))
                  == competingLock,
          "lockfile conflict inspection leaves both files unchanged", failures);
}

} // namespace

int main()
{
    int failures = 0;
    testResolvedDirectDependencies(&failures);
    testInstalledDirectDependencyEvidence(&failures);
    testMissingAndCorruptEvidence(&failures);
    testSymlinkBoundaryAndProjectIsolation(&failures);
    if (failures != 0)
        return EXIT_FAILURE;
    std::cout << "project_dependency_audit_tests: all checks passed\n";
    return EXIT_SUCCESS;
}
