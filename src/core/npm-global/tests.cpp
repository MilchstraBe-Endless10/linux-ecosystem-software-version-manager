#include "npm_global_adapter.hpp"
#include "npm_query_authorization_store.hpp"

#include "core_model.hpp"

#include <QCoreApplication>
#include <QDateTime>
#include <QFile>
#include <QFileInfo>
#include <QDir>
#include <QHostAddress>
#include <QMutex>
#include <QMutexLocker>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QStandardPaths>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTemporaryDir>
#include <QThread>
#include <QWaitCondition>

#include <algorithm>
#include <cassert>
#include <iostream>
#include <string>
#include <thread>
#include <vector>

using namespace ecosystem::inventory::npm_global;
using namespace ecosystem::core;

static void check(bool condition, const char *message)
{
    if (!condition) {
        std::cerr << "FAIL: " << message << "\n";
        std::exit(1);
    }
}

static ProcessResult make_result(bool started, bool timed_out, bool truncated,
                                int exit_code, const std::string &stdout_text,
                                const std::string &stderr_text = {})
{
    ProcessResult result;
    result.started = started;
    result.timed_out = timed_out;
    result.output_truncated = truncated;
    result.exit_code = exit_code;
    result.std_out = QString::fromStdString(stdout_text);
    result.std_err = QString::fromStdString(stderr_text);
    return result;
}

static RegistryFetchResult registry_response(const QString &body, int status = 200,
                                             bool timed_out = false, bool truncated = false)
{
    RegistryFetchResult result;
    result.timed_out = timed_out;
    result.output_truncated = truncated;
    result.http_status = status;
    result.body = body;
    return result;
}

static RegistryFetcher fixed_registry_response(const QString &body, int status = 200)
{
    return [body, status](const QUrl &, int, int) {
        return registry_response(body, status);
    };
}

struct RecordedHttpRequest {
    QByteArray path;
    QByteArray headers;
};

class LocalRegistryServer final : public QThread {
public:
    explicit LocalRegistryServer(QByteArray body, QString redirect = {},
                                 int status = 200, QByteArray responseHeaders = {})
        : body_(std::move(body)), redirect_(std::move(redirect)),
          status_(status), response_headers_(std::move(responseHeaders))
    {
        start();
        QMutexLocker lock(&mutex_);
        while (!ready_)
            ready_condition_.wait(&mutex_);
    }

    ~LocalRegistryServer() override
    {
        quit();
        wait();
    }

    QString url() const
    {
        QMutexLocker lock(&mutex_);
        return QStringLiteral("http://127.0.0.1:%1/").arg(port_);
    }

    QVector<RecordedHttpRequest> requests() const
    {
        QMutexLocker lock(&mutex_);
        return requests_;
    }

protected:
    void run() override
    {
        QTcpServer server;
        connect(&server, &QTcpServer::newConnection, &server, [&] {
            while (server.hasPendingConnections()) {
                QTcpSocket *socket = server.nextPendingConnection();
                connect(socket, &QTcpSocket::readyRead, &server, [this, socket] {
                    const QByteArray request = socket->readAll();
                    const qsizetype headerEnd = request.indexOf("\r\n\r\n");
                    if (headerEnd < 0)
                        return;
                    const QByteArray headers = request.left(headerEnd);
                    const QByteArray requestLine = headers.left(headers.indexOf("\r\n"));
                    const QList<QByteArray> requestParts = requestLine.split(' ');
                    if (requestParts.size() >= 2) {
                        QMutexLocker lock(&mutex_);
                        requests_.push_back({requestParts[1], headers});
                    }

                    QByteArray response;
                    if (redirect_.isEmpty()) {
                        const QByteArray reason = status_ == 429
                            ? QByteArray("Too Many Requests")
                            : status_ == 403 ? QByteArray("Forbidden")
                                             : QByteArray("OK");
                        response = "HTTP/1.1 " + QByteArray::number(status_) + " "
                            + reason + "\r\nContent-Type: application/json\r\n";
                        response += response_headers_;
                        response += "Content-Length: " + QByteArray::number(body_.size()) + "\r\n";
                        response += "Connection: close\r\n\r\n" + body_;
                    } else {
                        const QByteArray target = redirect_.toUtf8();
                        response = "HTTP/1.1 302 Found\r\nLocation: " + target + "\r\n";
                        response += "Content-Length: 0\r\nConnection: close\r\n\r\n";
                    }
                    socket->write(response);
                    socket->flush();
                    socket->disconnectFromHost();
                    socket->deleteLater();
                });
            }
        });

        const bool listening = server.listen(QHostAddress::LocalHost, 0);
        {
            QMutexLocker lock(&mutex_);
            ready_ = true;
            port_ = listening ? server.serverPort() : 0;
            ready_condition_.wakeAll();
        }
        if (listening)
            exec();
    }

private:
    QByteArray body_;
    QString redirect_;
    int status_ = 200;
    QByteArray response_headers_;
    mutable QMutex mutex_;
    QWaitCondition ready_condition_;
    bool ready_ = false;
    quint16 port_ = 0;
    QVector<RecordedHttpRequest> requests_;
};

struct RecordedCall {
    QString program;
    QStringList arguments;
};

static void assert_ls_arguments(const RecordedCall &call)
{
    check(call.program == QStringLiteral("npm"), "npm ls must use npm executable");
    check(call.arguments.size() == 7, "npm ls must have seven arguments");
    check(call.arguments[0] == QStringLiteral("ls"), "first npm ls argument must be ls");
    check(call.arguments[1] == QStringLiteral("--global"), "second npm ls argument must be --global");
    check(call.arguments[2] == QStringLiteral("--depth=0"), "third npm ls argument must be --depth=0");
    check(call.arguments[3] == QStringLiteral("--json"), "fourth npm ls argument must be --json");
    check(call.arguments[4] == QStringLiteral("--offline"), "fifth npm ls argument must be --offline");
    check(call.arguments[5] == QStringLiteral("--logs-max=0"), "sixth npm ls argument must be --logs-max=0");
    check(call.arguments[6] == QStringLiteral("--loglevel=silent"), "seventh npm ls argument must be --loglevel=silent");
}

static void assert_root_arguments(const RecordedCall &call)
{
    check(call.program == QStringLiteral("npm"), "npm root must use npm executable");
    check(call.arguments.size() == 5, "npm root must have five arguments");
    check(call.arguments[0] == QStringLiteral("root"), "first npm root argument must be root");
    check(call.arguments[1] == QStringLiteral("--global"), "second npm root argument must be --global");
    check(call.arguments[2] == QStringLiteral("--offline"), "third npm root argument must be --offline");
    check(call.arguments[3] == QStringLiteral("--logs-max=0"), "fourth npm root argument must be --logs-max=0");
    check(call.arguments[4] == QStringLiteral("--loglevel=silent"), "fifth npm root argument must be --loglevel=silent");
}

static void test_successful_result()
{
    const std::string ls_json = R"({"dependencies": {"lodash": {"version": "4.17.21"}}})";
    const std::string root_output = "/fixture/nonexistent-npm-root\n";
    std::vector<RecordedCall> calls;

    auto runner = [&calls, ls_json, root_output](const QString &program, const QStringList &arguments, int, int) {
        RecordedCall call{program, arguments};
        calls.push_back(call);
        if (arguments.size() > 0 && arguments[0] == QStringLiteral("ls")) {
            return make_result(true, false, false, 0, ls_json);
        }
        return make_result(true, false, false, 0, root_output);
    };

    NpmGlobalAdapter adapter(runner);
    SnapshotInputs inputs;
    inputs.capture_id = "ok";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(calls.size() == 2, "successful collection must invoke ls and root");
    assert_ls_arguments(calls[0]);
    assert_root_arguments(calls[1]);
    check(snap.state == SnapshotState::complete, "successful npm result should be complete");
    check(snap.errors.empty(), "successful npm result should not error");
    check(snap.instances.size() == 1, "successful npm result should expose one instance");
    check(snap.instances[0].version.descriptor.raw == "4.17.21", "installed version should be preserved exactly");
    check(snap.instances[0].version.version_specifier.empty(),
          "an installed exact version must not be inferred as an installation constraint or pin");
    check(snap.instances[0].version.descriptor.scheme == version_id_001::VersionScheme::semver,
          "valid npm versions should use semantic version comparison");
    check(snap.instances[0].instance_id.value == "vi1:3:npm;7:unknown;29:/fixture/nonexistent-npm-root;0:;6:lodash;29:core-instance-v1|0:|0:|0:|0:|;",
          "instance identity should preserve global root");
    check(snap.instances[0].identity.manager == "npm", "instance should preserve its manager");
    check(snap.instances[0].identity.scope == "unknown", "instance should preserve the unresolved npm scope");
    check(snap.instances[0].identity.install_root == "/fixture/nonexistent-npm-root", "instance should preserve its npm root");
    check(snap.instances[0].identity.package_id == "lodash", "instance should preserve its package ID");
    std::cout << "PASS test_successful_result\n";
}

static void test_user_scope_requires_owned_existing_npm_root()
{
    QTemporaryDir temporary;
    check(temporary.isValid(), "isolated user npm prefix should exist");
    const QString root = temporary.path() + QStringLiteral("/lib/node_modules");
    check(QDir().mkpath(root), "isolated user npm prefix node_modules directory should exist");

    NpmGlobalAdapter adapter(
        R"({"dependencies":{"tool":{"version":"1.0.0"}}})",
        root.toStdString());
    SnapshotInputs inputs;
    inputs.capture_id = "owned-user-prefix";
    const auto snapshot = adapter.discover_instances(inputs);
    check(snapshot.instances.size() == 1, "owned user prefix should produce one npm instance");
    check(snapshot.instances.front().identity.scope == "user",
          "an existing npm root owned by the effective user should be classified as user scope");
    const auto stableId = make_install_instance_id(snapshot.instances.front().identity);
    check(stableId.id && stableId.id->value == snapshot.instances.front().instance_id.value,
          "user scope must be part of the stable npm installation identity");

    NpmGlobalAdapter missingRootAdapter(
        R"({"dependencies":{"tool":{"version":"1.0.0"}}})",
        (temporary.path() + QStringLiteral("/missing/node_modules")).toStdString());
    const auto missingRoot = missingRootAdapter.discover_instances(inputs);
    check(missingRoot.instances.size() == 1
              && missingRoot.instances.front().identity.scope == "unknown",
          "a missing npm prefix must remain unknown rather than inheriting user scope");
    std::cout << "PASS test_user_scope_requires_owned_existing_npm_root\\n";
}

static void test_package_bin_metadata_is_bound_to_the_npm_instance()
{
    QTemporaryDir temporary;
    check(temporary.isValid(), "isolated npm bin metadata directory should exist");
    const QString root = temporary.filePath(QStringLiteral("node_modules"));
    const QString packageRoot = QDir(root).filePath(QStringLiteral("@vendor/agent-tool"));
    check(QDir().mkpath(packageRoot), "isolated scoped npm package directory should exist");
    QFile manifest(QDir(packageRoot).filePath(QStringLiteral("package.json")));
    const QByteArray manifestText = R"({"bin":{"agent-tool":"bin/cli.js"}})";
    check(manifest.open(QIODevice::WriteOnly | QIODevice::Truncate)
              && manifest.write(manifestText) == manifestText.size(),
          "isolated package manifest with bin metadata should be written");
    manifest.close();

    const std::string lsJson = R"({"dependencies":{"@vendor/agent-tool":{"version":"1.2.3"}}})";
    const QString rootOutput = root + QLatin1Char('\n');
    auto runner = [lsJson, rootOutput](const QString &, const QStringList &arguments, int, int) {
        return arguments.front() == QStringLiteral("ls")
            ? make_result(true, false, false, 0, lsJson)
            : make_result(true, false, false, 0, rootOutput.toStdString());
    };
    NpmGlobalAdapter adapter(runner);
    SnapshotInputs inputs;
    inputs.capture_id = "npm-bin-fixture";
    inputs.generation = 1;
    const ScanSnapshot snapshot = adapter.discover_instances(inputs);
    check(snapshot.instances.size() == 1
              && snapshot.instances.front().executable_metadata_state
                  == ExecutableMetadataState::observed
              && snapshot.instances.front().executable_commands.size() == 1,
          "the npm production adapter projects bin metadata onto its exact installed instance");
    check(snapshot.instances.front().executable_commands.front().command == "agent-tool"
              && snapshot.instances.front().executable_commands.front().path
                  == QDir(packageRoot).filePath(QStringLiteral("bin/cli.js")).toStdString()
              && snapshot.instances.front().executable_commands.front().source == "package.json bin",
          "npm command and target are sourced from the package manifest, not guessed from its name");
}

static void test_start_failure()
{
    std::vector<RecordedCall> calls;
    auto runner = [&calls](const QString &program, const QStringList &arguments, int, int) {
        calls.push_back({program, arguments});
        ProcessResult result;
        result.started = false;
        result.std_err = QStringLiteral("npm not found");
        return result;
    };

    NpmGlobalAdapter adapter(runner);
    SnapshotInputs inputs;
    inputs.capture_id = "start-failure";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(calls.size() == 1, "start failure must stop after ls");
    assert_ls_arguments(calls[0]);
    check(snap.state == SnapshotState::partial, "start failure should be partial");
    check(!snap.errors.empty(), "start failure should produce an error");
    check(snap.errors.front().code == SourceErrorCode::unavailable, "start failure should be unavailable");
    check(snap.instances.empty(), "start failure should produce no instances");
    std::cout << "PASS test_start_failure\n";
}

static void test_timeout()
{
    std::vector<RecordedCall> calls;
    auto runner = [&calls](const QString &program, const QStringList &arguments, int, int) {
        calls.push_back({program, arguments});
        ProcessResult result;
        result.started = true;
        result.timed_out = true;
        result.exit_code = -1;
        return result;
    };

    NpmGlobalAdapter adapter(runner);
    SnapshotInputs inputs;
    inputs.capture_id = "timeout";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(calls.size() == 1, "timeout must stop after ls");
    assert_ls_arguments(calls[0]);
    check(snap.state == SnapshotState::partial, "timeout should be partial");
    check(!snap.errors.empty(), "timeout should produce an error");
    check(snap.errors.front().code == SourceErrorCode::unavailable, "timeout should be unavailable");
    check(snap.instances.empty(), "timeout should produce no instances");
    std::cout << "PASS test_timeout\n";
}

static void test_nonzero_exit_with_parseable_partial_output()
{
    const std::string ls_json = R"({"dependencies": {"lodash": {"version": "4.17.21"}}})";
    const std::string root_output = "/usr/lib/node_modules\n";
    std::vector<RecordedCall> calls;

    auto runner = [&calls, ls_json, root_output](const QString &program, const QStringList &arguments, int, int) {
        calls.push_back({program, arguments});
        if (arguments.size() > 0 && arguments[0] == QStringLiteral("ls")) {
            return make_result(true, false, false, 1, ls_json, "npm warn");
        }
        return make_result(true, false, false, 0, root_output);
    };

    NpmGlobalAdapter adapter(runner);
    SnapshotInputs inputs;
    inputs.capture_id = "nonzero";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(calls.size() == 2, "nonzero ls with parseable output should still query root");
    assert_ls_arguments(calls[0]);
    assert_root_arguments(calls[1]);
    check(snap.instances.size() == 1, "nonzero exit should still expose parseable instances");
    check(snap.errors.front().code == SourceErrorCode::unavailable, "nonzero exit should preserve command failure");
    check(snap.state == SnapshotState::partial, "nonzero exit should be partial");
    std::cout << "PASS test_nonzero_exit_with_parseable_partial_output\n";
}

static void test_missing_global_root()
{
    const std::string ls_json = R"({"dependencies": {"lodash": {"version": "4.17.21"}}})";
    std::vector<RecordedCall> calls;

    auto runner = [&calls, ls_json](const QString &program, const QStringList &arguments, int, int) {
        calls.push_back({program, arguments});
        if (arguments.size() > 0 && arguments[0] == QStringLiteral("ls")) {
            return make_result(true, false, false, 0, ls_json);
        }
        return make_result(true, false, false, 0, "");
    };

    NpmGlobalAdapter adapter(runner);
    SnapshotInputs inputs;
    inputs.capture_id = "missing-root";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(calls.size() == 2, "missing root must still invoke both commands");
    assert_ls_arguments(calls[0]);
    assert_root_arguments(calls[1]);
    check(snap.instances.empty(), "missing global root should produce no instances");
    check(!snap.errors.empty(), "missing global root should produce an error");
    check(snap.errors.back().code == SourceErrorCode::invalid_identity,
          "missing global root should be invalid_identity");
    check(snap.state == SnapshotState::partial, "missing global root should be partial");
    std::cout << "PASS test_missing_global_root\n";
}

static void test_root_command_failure()
{
    const std::string ls_json = R"({"dependencies": {"lodash": {"version": "4.17.21"}}})";
    std::vector<RecordedCall> calls;

    auto runner = [&calls, ls_json](const QString &program, const QStringList &arguments, int, int) {
        calls.push_back({program, arguments});
        if (arguments.size() > 0 && arguments[0] == QStringLiteral("ls")) {
            return make_result(true, false, false, 0, ls_json);
        }
        ProcessResult result;
        result.started = true;
        result.exit_code = 1;
        result.std_err = QStringLiteral("root failed");
        return result;
    };

    NpmGlobalAdapter adapter(runner);
    SnapshotInputs inputs;
    inputs.capture_id = "root-failure";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(calls.size() == 2, "root failure must invoke both commands");
    assert_ls_arguments(calls[0]);
    assert_root_arguments(calls[1]);
    check(snap.instances.empty(), "root failure should produce no instances");
    check(!snap.errors.empty(), "root failure should produce an error");
    check(snap.errors.back().code == SourceErrorCode::unavailable, "root failure should be unavailable");
    std::cout << "PASS test_root_command_failure\n";
}

static void test_malformed_output()
{
    std::vector<RecordedCall> calls;
    auto runner = [&calls](const QString &program, const QStringList &arguments, int, int) {
        calls.push_back({program, arguments});
        if (arguments.size() > 0 && arguments[0] == QStringLiteral("ls")) {
            return make_result(true, false, false, 0, "{not json", "bad");
        }
        return make_result(true, false, false, 0, "/usr/lib/node_modules\n");
    };

    NpmGlobalAdapter adapter(runner);
    SnapshotInputs inputs;
    inputs.capture_id = "malformed";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(calls.size() == 1, "malformed ls must stop before root");
    assert_ls_arguments(calls[0]);
    check(snap.state == SnapshotState::partial, "malformed output should be partial");
    check(!snap.errors.empty(), "malformed output should produce an error");
    check(snap.errors.front().code == SourceErrorCode::malformed_data, "malformed output should be malformed_data");
    check(snap.instances.empty(), "malformed output should produce no instances");
    std::cout << "PASS test_malformed_output\n";
}

static void test_stderr_does_not_contaminate_json()
{
    const std::string ls_json = R"({"dependencies": {"lodash": {"version": "4.17.21"}}})";
    std::vector<RecordedCall> calls;

    auto runner = [&calls, ls_json](const QString &program, const QStringList &arguments, int, int) {
        calls.push_back({program, arguments});
        if (arguments.size() > 0 && arguments[0] == QStringLiteral("ls")) {
            return make_result(true, false, false, 0, ls_json, "{not json on stderr");
        }
        return make_result(true, false, false, 0, "/usr/lib/node_modules\n");
    };

    NpmGlobalAdapter adapter(runner);
    SnapshotInputs inputs;
    inputs.capture_id = "stderr";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.state == SnapshotState::complete, "stderr must not make valid stdout malformed");
    check(snap.errors.empty(), "stderr must not create an error for valid stdout");
    check(snap.instances.size() == 1, "valid stdout should still produce an instance");
    std::cout << "PASS test_stderr_does_not_contaminate_json\n";
}

static void test_missing_dependencies_is_malformed()
{
    const std::string ls_json = R"({"path": "/ignored"})";
    std::vector<RecordedCall> calls;

    auto runner = [&calls, ls_json](const QString &program, const QStringList &arguments, int, int) {
        calls.push_back({program, arguments});
        if (arguments.size() > 0 && arguments[0] == QStringLiteral("ls")) {
            return make_result(true, false, false, 0, ls_json);
        }
        return make_result(true, false, false, 0, "/usr/lib/node_modules\n");
    };

    NpmGlobalAdapter adapter(runner);
    SnapshotInputs inputs;
    inputs.capture_id = "missing-deps";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(calls.size() == 1, "missing dependencies must stop before root");
    check(snap.state == SnapshotState::partial, "missing dependencies should be partial");
    check(!snap.errors.empty(), "missing dependencies should produce an error");
    check(snap.errors.front().code == SourceErrorCode::malformed_data, "missing dependencies should be malformed_data");
    check(snap.instances.empty(), "missing dependencies should produce no instances");
    std::cout << "PASS test_missing_dependencies_is_malformed\n";
}

static void test_empty_dependencies()
{
    const std::string ls_json = R"({"dependencies": {}})";
    std::vector<RecordedCall> calls;

    auto runner = [&calls, ls_json](const QString &program, const QStringList &arguments, int, int) {
        calls.push_back({program, arguments});
        if (arguments.size() > 0 && arguments[0] == QStringLiteral("ls")) {
            return make_result(true, false, false, 0, ls_json);
        }
        return make_result(true, false, false, 0, "/usr/lib/node_modules\n");
    };

    NpmGlobalAdapter adapter(runner);
    SnapshotInputs inputs;
    inputs.capture_id = "empty-deps";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(calls.size() == 2, "empty dependencies should still query root");
    check(snap.state == SnapshotState::complete, "empty dependencies should be complete");
    check(snap.errors.empty(), "empty dependencies should not error");
    check(snap.instances.empty(), "empty dependencies should produce no instances");
    const auto candidates = adapter.discover_candidates(inputs);
    check(candidates.candidates.empty(), "candidate discovery should be empty");
    std::cout << "PASS test_empty_dependencies\n";
}

static void test_origin_public_registry_tarball()
{
    const std::string ls_json = R"({"dependencies": {"lodash": {"version": "4.17.21", "resolved": "https://registry.npmjs.org/lodash/-/lodash-4.17.21.tgz", "integrity": "sha512-fixture"}}})";
    NpmGlobalAdapter adapter(ls_json, "/usr/lib/node_modules");
    SnapshotInputs inputs;
    inputs.capture_id = "origin-public";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.instances.size() == 1, "public tarball fixture should produce one instance");
    check(snap.instances[0].identity.origin == "https://registry.npmjs.org",
          "public registry root should be the stable identity origin");
    check(snap.instances[0].source_uri == "https://registry.npmjs.org/lodash/-/lodash-4.17.21.tgz",
          "exact public tarball URL should remain available as source evidence");
    check(snap.instances[0].historical_source.state
              == ecosystem::core::InstallSourceEvidenceState::manager_metadata_observed
              && snap.instances[0].historical_source.source_name == "https://registry.npmjs.org"
              && snap.instances[0].historical_source.source_uri
                  == "https://registry.npmjs.org/lodash/-/lodash-4.17.21.tgz",
          "npm install metadata should be explicitly classified as observed historical evidence");
    check(snap.instances[0].source_revision == "sha512-fixture",
          "npm package integrity should be retained as installed source revision evidence");
    NpmGlobalAdapter upgraded(
        R"({"dependencies": {"lodash": {"version": "4.17.22", "resolved": "https://registry.npmjs.org/lodash/-/lodash-4.17.22.tgz"}}})",
        "/usr/lib/node_modules");
    const auto upgraded_snapshot = upgraded.discover_instances(inputs);
    check(upgraded_snapshot.instances.size() == 1
              && upgraded_snapshot.instances[0].instance_id.value == snap.instances[0].instance_id.value,
          "npm instance ID remains stable when its versioned tarball changes");
    std::cout << "PASS test_origin_public_registry_tarball\\n";
}

static void test_origin_scoped_package_name()
{
    const std::string ls_json = R"({"dependencies": {"@scope/pkg": {"version": "1.2.3", "resolved": "https://registry.npmjs.org/@scope/pkg/-/pkg-1.2.3.tgz"}}})";
    NpmGlobalAdapter adapter(ls_json, "/usr/lib/node_modules");
    SnapshotInputs inputs;
    inputs.capture_id = "origin-scoped";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.instances.size() == 1, "scoped package fixture should produce one instance");
    check(snap.instances[0].identity.package_id == "@scope/pkg", "scoped package name should be preserved");
    check(snap.instances[0].identity.origin == "https://registry.npmjs.org",
          "scoped package registry root should be stable");
    check(snap.instances[0].source_uri == "https://registry.npmjs.org/@scope/pkg/-/pkg-1.2.3.tgz",
          "scoped package tarball URL should be preserved as source evidence");
    std::cout << "PASS test_origin_scoped_package_name\\n";
}

static void test_origin_private_registry_path_prefix()
{
    const std::string ls_json = R"({"dependencies": {"pkg": {"version": "1.0.0", "resolved": "https://npm.example.com/registry/pkg/-/pkg-1.0.0.tgz"}}})";
    NpmGlobalAdapter adapter(ls_json, "/usr/lib/node_modules");
    SnapshotInputs inputs;
    inputs.capture_id = "origin-private";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.instances.size() == 1, "private registry fixture should produce one instance");
    check(snap.instances[0].identity.origin == "https://npm.example.com/registry",
          "path-prefixed private registry root should preserve its path");
    check(snap.instances[0].source_uri == "https://npm.example.com/registry/pkg/-/pkg-1.0.0.tgz",
          "private registry tarball URL should remain available as source evidence");
    std::cout << "PASS test_origin_private_registry_path_prefix\\n";
}

static void test_origin_removes_credentials_query_and_fragment()
{
    const std::string ls_json = R"({"dependencies": {"pkg": {"version": "1.0.0", "resolved": "https://user:secret-token@npm.example.com/registry/pkg/-/pkg-1.0.0.tgz?_auth=abc#fragment"}}})";
    NpmGlobalAdapter adapter(ls_json, "/usr/lib/node_modules");
    SnapshotInputs inputs;
    inputs.capture_id = "origin-sanitized";
    inputs.generation = 1;
    const auto snap = adapter.discover_instances(inputs);

    check(snap.instances.size() == 1, "sanitized origin fixture should produce one instance");
    check(snap.instances[0].identity.origin == "https://npm.example.com/registry",
          "stable registry origin should remove userinfo, query, and fragment");
    check(snap.instances[0].source_uri == "https://npm.example.com/registry/pkg/-/pkg-1.0.0.tgz",
          "source URI should remove credentials, query, and fragment");
    check(snap.instances[0].source_uri.find("secret-token") == std::string::npos
              && snap.instances[0].source_uri.find("_auth") == std::string::npos,
          "sanitized source evidence must not retain credentials or tokens");
    std::cout << "PASS test_origin_removes_credentials_query_and_fragment\\n";
}

static void test_origin_absent_or_malformed_source()
{
    const std::string absent_json = R"({"dependencies": {"pkg": {"version": "1.0.0"}}})";
    const std::string malformed_json = R"({"dependencies": {"pkg": {"version": "1.0.0", "resolved": "not a url"}}})";

    for (const std::string &json_text : {absent_json, malformed_json}) {
        NpmGlobalAdapter adapter(json_text, "/usr/lib/node_modules");
        SnapshotInputs inputs;
        inputs.capture_id = "origin-empty";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);

        check(snap.instances.size() == 1, "absent or malformed source fixture should still produce one instance");
        check(snap.instances[0].identity.origin.empty(), "absent or malformed source should leave origin empty");
        check(snap.instances[0].source_uri.empty(), "absent or malformed source should leave source URI empty");
        check(snap.instances[0].historical_source.state
                  == ecosystem::core::InstallSourceEvidenceState::unknown,
              "missing install metadata must leave historical source unknown");
    }
    std::cout << "PASS test_origin_absent_or_malformed_source\\n";
}

static InstalledInstance npm_instance(const std::string &channel = "beta",
                                      const std::string &origin = "https://registry.example.invalid/")
{
    InstalledInstance instance;
    instance.software_id.value = "@scope/tool";
    instance.instance_id.value = "npm-user-tool";
    instance.version.descriptor = {"npm", "1.0.0", version_id_001::VersionScheme::semver};
    instance.identity = {"npm", "user", "/fixture/npm", "@scope/tool", channel,
                         "", "", "", origin};
    return instance;
}

static QString test_source_fingerprint(
    const InstalledInstance &instance, const QString &registry, const QString &channel,
    UpdateSourceEvidenceBasis basis = UpdateSourceEvidenceBasis::install_metadata,
    const std::string &configuration_key = {})
{
    return QString::fromStdString(NpmGlobalAdapter::source_fingerprint(
        instance.instance_id.value, instance.identity.package_id,
        registry.toStdString(), channel.toStdString(), basis, configuration_key));
}

static SourceQueryAuthorization npm_query_authorization(
    const InstalledInstance &instance, const std::string &registry = {},
    const std::string &channel = {}, const std::string &operation = "npm.view.dist-tags",
    const std::string &configuration_key = {})
{
    SourceQueryAuthorization authorization;
    authorization.source_id = "npm-global";
    authorization.instance_id = instance.instance_id.value;
    authorization.package_id = instance.identity.package_id;
    authorization.source_uri = registry.empty() ? instance.identity.origin : registry;
    authorization.channel = channel.empty()
        ? (instance.identity.channel.empty() ? std::string("latest") : instance.identity.channel)
        : channel;
    authorization.operation = operation;
    const auto basis = instance.identity.origin.empty()
        ? UpdateSourceEvidenceBasis::current_manager_configuration
        : UpdateSourceEvidenceBasis::install_metadata;
    std::string configurationKey = configuration_key;
    if (configurationKey.empty()
        && basis == UpdateSourceEvidenceBasis::current_manager_configuration) {
        const auto &package = instance.identity.package_id;
        const auto slash = package.find('/');
        configurationKey = !package.empty() && package.front() == '@'
                && slash != std::string::npos && slash > 1 && slash + 1 < package.size()
            ? package.substr(0, slash) + ":registry" : "registry";
    }
    authorization.source_fingerprint = NpmGlobalAdapter::source_fingerprint(
        authorization.instance_id, authorization.package_id, authorization.source_uri,
        authorization.channel, basis, configurationKey);
    return authorization;
}

static void authorize_npm_instance(SnapshotInputs &inputs, const InstalledInstance &instance,
                                   const std::string &registry = {},
                                   const std::string &channel = {},
                                   const std::string &operation = "npm.view.dist-tags",
                                   const std::string &configuration_key = {})
{
    inputs.query_authorizations.push_back(
        npm_query_authorization(instance, registry, channel, operation, configuration_key));
}

static void add_authorized_npm_instance(SnapshotInputs &inputs,
                                        const InstalledInstance &instance,
                                        const std::string &registry = {},
                                        const std::string &channel = {},
                                        const std::string &operation = "npm.view.dist-tags",
                                        const std::string &configuration_key = {})
{
    authorize_npm_instance(inputs, instance, registry, channel, operation, configuration_key);
    inputs.instances.push_back(instance);
}

static void test_query_requires_exact_instance_authorization()
{
    int fetch_count = 0;
    const RegistryFetcher fetcher = [&fetch_count](const QUrl &, int, int) {
        ++fetch_count;
        return registry_response(QStringLiteral(R"({"dist-tags":{"beta":"2.0.0"}})"));
    };
    NpmGlobalAdapter adapter({}, 10000, 1024 * 1024, fetcher);
    SnapshotInputs inputs;
    const auto instance = npm_instance();
    inputs.instances.push_back(instance);

    const auto snapshot = adapter.discover_candidates(inputs);
    check(fetch_count == 0 && snapshot.candidates.empty(),
          "a configured source without instance authorization must not be queried");
    check(snapshot.query_authorizations.size() == 1
              && snapshot.query_authorizations.front().state == QueryAuthorizationState::not_granted,
          "missing instance authorization should be explicit in the result");
    check(snapshot.update_checks.size() == 1
              && !snapshot.update_checks.front().request_attempted
              && snapshot.update_checks.front().detail.find("not been authorized") != std::string::npos,
          "an unauthorized instance should remain unavailable without a request attempt");
}

static void test_cancellation_stops_subsequent_registry_requests()
{
    int fetch_count = 0;
    auto cancellation = std::make_shared<ScanCancellationToken>();
    const RegistryFetcher fetcher = [&fetch_count, cancellation](const QUrl &, int, int) {
        ++fetch_count;
        cancellation->cancel();
        return registry_response(QStringLiteral(R"({"dist-tags":{"beta":"2.0.0"}})"));
    };
    NpmGlobalAdapter adapter({}, 10000, 1024 * 1024, fetcher);
    SnapshotInputs inputs;
    inputs.cancellation_token = cancellation;
    auto first = npm_instance();
    auto second = npm_instance();
    second.software_id.value = "@scope/other";
    second.identity.package_id = "@scope/other";
    second.instance_id.value = "npm-user-other";
    add_authorized_npm_instance(inputs, first);
    add_authorized_npm_instance(inputs, second);

    const auto snapshot = adapter.discover_candidates(inputs);
    check(fetch_count == 1,
          "cancelling during one request prevents a later instance request");
    check(snapshot.cancelled && snapshot.state == SnapshotState::partial,
          "the candidate snapshot reports cancellation as partial");
    check(snapshot.candidates.size() == 1
              && snapshot.candidates.front().instance_id.value == first.instance_id.value,
          "the in-flight request result remains available after cancellation");
    check(snapshot.update_checks.size() == 1
              && snapshot.update_checks.front().instance_id.value == second.instance_id.value
              && snapshot.update_checks.front().status == UpdateCheckStatus::cancelled
              && snapshot.update_checks.front().reason == UpdateCheckReason::cancelled
              && !snapshot.update_checks.front().request_attempted,
          "the next instance is explicitly cancelled without a request attempt");
}

static void test_concurrent_cancel_during_timeout_does_not_leak_to_next_scan()
{
    auto cancellation = std::make_shared<ScanCancellationToken>();
    QMutex gate;
    QWaitCondition requestStarted;
    QWaitCondition finishRequest;
    bool firstRequestEntered = false;
    bool finishFirstRequest = false;
    bool requestWaitTimedOut = false;
    int fetchCount = 0;
    const RegistryFetcher fetcher = [&](const QUrl &, int, int) {
        QMutexLocker lock(&gate);
        ++fetchCount;
        if (fetchCount == 1) {
            firstRequestEntered = true;
            requestStarted.wakeAll();
            while (!finishFirstRequest) {
                if (!finishRequest.wait(&gate, 5000)) {
                    requestWaitTimedOut = true;
                    break;
                }
            }
        }
        return registry_response({}, 0, true);
    };
    NpmGlobalAdapter adapter({}, 10000, 1024 * 1024, fetcher);
    SnapshotInputs inputs;
    inputs.capture_id = "cancel-during-timeout";
    inputs.generation = 1;
    inputs.cancellation_token = cancellation;
    const auto first = npm_instance();
    auto second = npm_instance();
    second.software_id.value = "@scope/second";
    second.identity.package_id = "@scope/second";
    second.instance_id.value = "npm-user-second";
    add_authorized_npm_instance(inputs, first);
    add_authorized_npm_instance(inputs, second);

    ScanSnapshot cancelledSnapshot;
    std::thread scan([&] { cancelledSnapshot = adapter.discover_candidates(inputs); });
    bool requestStartedInTime = false;
    {
        QMutexLocker lock(&gate);
        while (!firstRequestEntered) {
            if (!requestStarted.wait(&gate, 5000))
                break;
        }
        requestStartedInTime = firstRequestEntered;
    }
    if (!requestStartedInTime) {
        {
            QMutexLocker lock(&gate);
            finishFirstRequest = true;
            finishRequest.wakeAll();
        }
        scan.join();
        check(false, "the in-flight query should begin before concurrent cancellation");
    }

    cancellation->cancel();
    {
        QMutexLocker lock(&gate);
        finishFirstRequest = true;
        finishRequest.wakeAll();
    }
    scan.join();

    check(!requestWaitTimedOut && fetchCount == 1,
          "the cancelled in-flight request finishes once without starting the next instance");
    check(cancelledSnapshot.update_checks.size() == 2
              && cancelledSnapshot.update_checks[0].status == UpdateCheckStatus::unavailable
              && cancelledSnapshot.update_checks[0].request_attempted
              && cancelledSnapshot.update_checks[1].status == UpdateCheckStatus::cancelled
              && cancelledSnapshot.update_checks[1].reason == UpdateCheckReason::cancelled
              && !cancelledSnapshot.update_checks[1].request_attempted,
          "a timed-out in-flight request and later cancelled instance retain separate outcomes");

    SnapshotInputs nextScanInputs = inputs;
    nextScanInputs.capture_id = "cancel-during-timeout-next-scan";
    ++nextScanInputs.generation;
    nextScanInputs.cancellation_token = std::make_shared<ScanCancellationToken>();
    const auto nextScan = adapter.discover_candidates(nextScanInputs);
    check(!nextScan.cancelled && fetchCount == 3
              && nextScan.update_checks.size() == 2
              && std::all_of(nextScan.update_checks.cbegin(), nextScan.update_checks.cend(),
                  [](const UpdateCheckResult &check) {
                      return check.status == UpdateCheckStatus::unavailable
                          && check.request_attempted;
                  }),
          "a fresh scan token permits its own queries after a prior scan was cancelled");
}

static void test_changed_authorized_binding_is_rejected_before_request()
{
    const auto original = npm_instance();
    for (int changedField = 0; changedField < 4; ++changedField) {
        int fetch_count = 0;
        const RegistryFetcher fetcher = [&fetch_count](const QUrl &, int, int) {
            ++fetch_count;
            return registry_response(QStringLiteral(R"({"dist-tags":{"beta":"2.0.0"}})"));
        };
        NpmGlobalAdapter adapter({}, 10000, 1024 * 1024, fetcher);
        SnapshotInputs inputs;
        authorize_npm_instance(inputs, original);
        auto changed = original;
        switch (changedField) {
        case 0: changed.identity.package_id = "@scope/other"; break;
        case 1: changed.identity.origin = "https://other.example.invalid/"; break;
        case 2: changed.identity.channel = "latest"; break;
        case 3:
            inputs.query_authorizations.front().operation = "npm.install";
            break;
        }
        inputs.instances.push_back(changed);

        const auto snapshot = adapter.discover_candidates(inputs);
        check(fetch_count == 0 && snapshot.candidates.empty(),
              "a changed package, Registry, channel, or operation must invalidate authorization");
        check(snapshot.query_authorizations.size() == 1
                  && snapshot.query_authorizations.front().state == QueryAuthorizationState::invalidated,
              "changed authorization binding should report invalidated state");
        check(snapshot.update_checks.size() == 1
                  && !snapshot.update_checks.front().request_attempted,
              "changed authorization binding must fail before network access");
    }
}

static void test_changed_current_registry_configuration_invalidates_authorization()
{
    int fetch_count = 0;
    auto configRunner = [](const QString &, const QStringList &, int, int) {
        return make_result(true, false, false, 0,
                           "https://new-registry.example.invalid/npm/\n");
    };
    const RegistryFetcher fetcher = [&fetch_count](const QUrl &, int, int) {
        ++fetch_count;
        return registry_response(QStringLiteral(R"({"dist-tags":{"latest":"2.0.0"}})"));
    };
    NpmGlobalAdapter adapter(configRunner, 10000, 1024 * 1024, fetcher);
    SnapshotInputs inputs;
    auto instance = npm_instance();
    instance.identity.origin.clear();
    instance.identity.channel.clear();
    authorize_npm_instance(inputs, instance, "https://old-registry.example.invalid/", "latest");
    inputs.instances.push_back(instance);

    const auto snapshot = adapter.discover_candidates(inputs);
    check(fetch_count == 0 && snapshot.candidates.empty(),
          "a changed effective Registry setting must invalidate the previous grant");
    check(snapshot.query_authorizations.size() == 1
              && snapshot.query_authorizations.front().state == QueryAuthorizationState::invalidated
              && snapshot.update_checks.size() == 1
              && !snapshot.update_checks.front().request_attempted,
          "configuration change should be reported without sending to the new Registry");
}

static void test_duplicate_or_foreign_authorization_fails_closed()
{
    int fetch_count = 0;
    const RegistryFetcher fetcher = [&fetch_count](const QUrl &, int, int) {
        ++fetch_count;
        return registry_response(QStringLiteral(R"({"dist-tags":{"beta":"2.0.0"}})"));
    };
    NpmGlobalAdapter adapter({}, 10000, 1024 * 1024, fetcher);
    SnapshotInputs inputs;
    const auto instance = npm_instance();
    authorize_npm_instance(inputs, instance);
    authorize_npm_instance(inputs, instance);
    inputs.instances.push_back(instance);

    const auto snapshot = adapter.discover_candidates(inputs);
    check(fetch_count == 0 && snapshot.candidates.empty()
              && snapshot.state == SnapshotState::partial,
          "duplicate instance authorization must stop the entire batch before any request");
    check(snapshot.update_checks.size() == 1
              && !snapshot.update_checks.front().request_attempted,
          "invalid authorization scope should produce a no-request result");
}

static void test_query_authorization_store_persists_reconciles_and_revokes()
{
    QTemporaryDir directory;
    check(directory.isValid(), "authorization store test directory should be created");
    const QString path = directory.filePath(QStringLiteral("npm-query-authorizations.json"));
    NpmQueryAuthorizationStore store(path);
    check(store.ready() && store.authorizations().empty(),
          "a missing authorization file should load as an empty ready store");

    const auto instance = npm_instance();
    const QString instanceId = QString::fromStdString(instance.instance_id.value);
    const QString packageId = QString::fromStdString(instance.identity.package_id);
    const QString channel = QString::fromStdString(instance.identity.channel);
    const QString registry = QStringLiteral("https://registry.example.invalid/");
    const QString fingerprint = test_source_fingerprint(instance, registry, channel);
    check(store.authorizationStatus(instanceId, packageId, registry, channel, fingerprint)
              == QStringLiteral("not_authorized"),
          "an unapproved instance should be distinguishable from a stored grant");
    check(store.grantReadOnlyQuery(instanceId, packageId, registry, channel, fingerprint)
              && store.authorizations().size() == 1
              && store.authorizationStatus(instanceId, packageId, registry, channel, fingerprint)
                  == QStringLiteral("authorized"),
          "grant should persist the exact source, instance, package, channel, operation, and fingerprint");

    const QFileInfo savedFile(path);
    const auto sharedPermissions = QFileDevice::ReadGroup | QFileDevice::WriteGroup
        | QFileDevice::ExeGroup | QFileDevice::ReadOther | QFileDevice::WriteOther
        | QFileDevice::ExeOther;
    check(savedFile.isFile()
              && (savedFile.permissions() & sharedPermissions) == QFileDevice::Permissions{},
          "persisted authorization file should be owner-only");
    const QDir authorizationDirectory(directory.path());
    check(authorizationDirectory.entryList(QDir::Files | QDir::Hidden | QDir::NoDotAndDotDot)
              == QStringList{QStringLiteral("npm-query-authorizations.json")},
          "atomic authorization save should leave no temporary file behind");

    NpmQueryAuthorizationStore reloaded(path);
    check(reloaded.ready()
              && reloaded.authorizationStatus(instanceId, packageId, registry, channel, fingerprint)
                  == QStringLiteral("authorized"),
          "a new store instance should recover the persisted grant");
    const QString changedSourceFingerprint = test_source_fingerprint(
        instance, QStringLiteral("https://registry.example.invalid/"), channel,
        UpdateSourceEvidenceBasis::current_manager_configuration, "registry");
    check(reloaded.authorizationStatus(instanceId, packageId,
                  QStringLiteral("https://other.example.invalid/"), channel,
                  changedSourceFingerprint)
              == QStringLiteral("stale"),
          "a changed Registry should not match a persisted grant");

    RegistryAudit unchangedRegistry;
    unchangedRegistry.instance_id = instance.instance_id;
    unchangedRegistry.state = RegistryAuditState::custom_registry;
    unchangedRegistry.query_eligible = true;
    unchangedRegistry.source_evidence.source_uri = registry.toStdString();
    unchangedRegistry.source_evidence.channel = channel.toStdString();
    unchangedRegistry.source_evidence.basis = UpdateSourceEvidenceBasis::install_metadata;
    unchangedRegistry.source_fingerprint = fingerprint.toStdString();
    check(reloaded.reconcile({instance}, {unchangedRegistry})
              && reloaded.authorizations().size() == 1
              && reloaded.authorizationStatus(instanceId, packageId, registry, channel, fingerprint)
                  == QStringLiteral("authorized"),
          "an unchanged npm manager/source binding should retain its grant during reconciliation");

    RegistryAudit changedRegistry;
    changedRegistry.instance_id = instance.instance_id;
    changedRegistry.state = RegistryAuditState::public_registry;
    changedRegistry.query_eligible = true;
    changedRegistry.source_evidence.source_uri = "https://other.example.invalid/";
    changedRegistry.source_evidence.channel = channel.toStdString();
    changedRegistry.source_evidence.basis = UpdateSourceEvidenceBasis::install_metadata;
    changedRegistry.source_fingerprint = test_source_fingerprint(
        instance, QStringLiteral("https://other.example.invalid/"), channel).toStdString();
    check(reloaded.reconcile({instance}, {changedRegistry})
              && reloaded.authorizations().empty(),
          "an observed Registry change should permanently invalidate the old grant");
    NpmQueryAuthorizationStore afterReconcile(path);
    check(afterReconcile.ready() && afterReconcile.authorizations().empty(),
          "an invalidated grant should stay revoked after reopening the store");

    check(afterReconcile.grantReadOnlyQuery(instanceId, packageId, registry, channel, fingerprint)
              && afterReconcile.revoke(instanceId)
              && afterReconcile.authorizations().empty(),
          "revocation should persist and be idempotent for one exact installation instance");
    NpmQueryAuthorizationStore afterRevoke(path);
    check(afterRevoke.ready() && afterRevoke.authorizations().empty(),
          "revocation should survive restarting the authorization store");
}

static void test_query_authorization_store_rejects_shared_file_permissions()
{
    QTemporaryDir directory;
    check(directory.isValid(), "authorization permission test directory should be created");
    const QString path = directory.filePath(QStringLiteral("npm-query-authorizations.json"));
    NpmQueryAuthorizationStore store(path);
    const auto instance = npm_instance();
    const QString registry = QStringLiteral("https://registry.example.invalid/");
    const QString channel = QString::fromStdString(instance.identity.channel);
    const QString fingerprint = test_source_fingerprint(instance, registry, channel);
    check(store.grantReadOnlyQuery(
              QString::fromStdString(instance.instance_id.value),
              QString::fromStdString(instance.identity.package_id),
              registry, channel, fingerprint),
          "permission fixture grant should be saved before the mode check");
    check(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                    | QFileDevice::ReadGroup),
          "test should make the authorization file group-readable");
    NpmQueryAuthorizationStore unsafeStore(path);
    check(!unsafeStore.ready() && unsafeStore.authorizations().empty(),
          "a shared authorization file should fail closed instead of loading grants");

    check(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner),
          "test should restore private file permissions before checking its parent");
    const auto directoryPermissions = QFileInfo(directory.path()).permissions();
    check(QFile::setPermissions(directory.path(), directoryPermissions | QFileDevice::WriteGroup),
          "test should mark the authorization directory group-writable");
    NpmQueryAuthorizationStore unsafeDirectoryStore(path);
    check(!unsafeDirectoryStore.ready() && unsafeDirectoryStore.authorizations().empty(),
          "a group-writable authorization directory must fail closed on reload");
    QFile::setPermissions(directory.path(), directoryPermissions);
}

static void test_query_authorization_store_revokes_legacy_schema_v1()
{
    QTemporaryDir directory;
    check(directory.isValid(), "legacy authorization fixture directory should be created");
    const QString path = directory.filePath(QStringLiteral("npm-query-authorizations.json"));
    QFile legacyFile(path);
    check(legacyFile.open(QIODevice::WriteOnly), "legacy authorization fixture should be written");
    const QByteArray legacyJson = R"({"schema_version":1,"authorizations":[{"source_id":"npm-global","instance_id":"npm-user-tool","package_id":"@scope/tool","source_uri":"https://registry.example.invalid/","channel":"beta","operation":"npm.view.dist-tags"}]})";
    check(legacyFile.write(legacyJson) == legacyJson.size(),
          "legacy authorization fixture should be complete");
    legacyFile.close();
    check(QFile::setPermissions(path, QFileDevice::ReadOwner | QFileDevice::WriteOwner),
          "legacy authorization fixture should have private permissions");

    NpmQueryAuthorizationStore migrated(path);
    check(migrated.ready() && migrated.authorizations().empty() && !QFileInfo::exists(path),
          "schema v1 grants without a source fingerprint must be deleted and require reapproval");
}

static void test_query_authorization_store_invalidates_config_if_rewrite_fails()
{
    QTemporaryDir directory;
    check(directory.isValid(), "authorization invalidation fixture directory should be created");
    const QString path = directory.filePath(QStringLiteral("npm-query-authorizations.json"));
    NpmQueryAuthorizationStore store(path);
    const auto instance = npm_instance();
    const QString instanceId = QString::fromStdString(instance.instance_id.value);
    const QString packageId = QString::fromStdString(instance.identity.package_id);
    const QString channel = QString::fromStdString(instance.identity.channel);
    const QString registry = QStringLiteral("https://registry.example.invalid/");
    const QString oldFingerprint = test_source_fingerprint(instance, registry, channel);
    check(store.grantReadOnlyQuery(instanceId, packageId, registry, channel, oldFingerprint),
          "config invalidation fixture grant should be persisted");
    check(QFile::setPermissions(path, QFileDevice::ReadOwner),
          "test should prevent safe replacement of the persisted grant");

    RegistryAudit changedRegistry;
    changedRegistry.instance_id = instance.instance_id;
    changedRegistry.state = RegistryAuditState::public_registry;
    changedRegistry.query_eligible = true;
    changedRegistry.source_evidence.source_uri = "https://other.example.invalid/";
    changedRegistry.source_evidence.channel = channel.toStdString();
    changedRegistry.source_evidence.basis = UpdateSourceEvidenceBasis::install_metadata;
    changedRegistry.source_fingerprint = test_source_fingerprint(
        instance, QStringLiteral("https://other.example.invalid/"), channel).toStdString();
    check(store.reconcile({instance}, {changedRegistry}),
          "failed rewrite should fall back to removing all persisted grants");
    check(store.ready() && store.authorizations().empty() && !QFileInfo::exists(path),
          "changed Registry binding must stay revoked after the write failure fallback");
    NpmQueryAuthorizationStore reloaded(path);
    check(reloaded.ready() && reloaded.authorizations().empty(),
          "a failed config invalidation must not resurrect the old grant on reload");
}

static int verify_stale_authorization_after_restart(const QString &path)
{
    NpmQueryAuthorizationStore store(path);
    const auto instance = npm_instance("", "");
    const QString registry = QStringLiteral("https://registry.example.invalid/");
    const QString channel = QStringLiteral("latest");
    const QString currentFingerprint = test_source_fingerprint(
        instance, registry, channel,
        UpdateSourceEvidenceBasis::current_manager_configuration, "registry");
    check(store.ready() && store.authorizations().size() == 1
              && store.authorizationStatus(QString::fromStdString(instance.instance_id.value),
                  QString::fromStdString(instance.identity.package_id), registry, channel,
                  currentFingerprint) == QStringLiteral("stale"),
          "a separate process must load the old grant but classify its changed source fingerprint as stale");

    const ProcessRunner currentConfigRunner = [registry](
        const QString &program, const QStringList &arguments, int, int) {
        if (program != QStringLiteral("npm")
            || arguments.value(0) != QStringLiteral("config"))
            return make_result(true, false, false, 64, {}, "unexpected process call");
        if (arguments.value(2) == QStringLiteral("@scope:registry"))
            return make_result(true, false, false, 0, "undefined\n");
        if (arguments.value(2) == QStringLiteral("registry"))
            return make_result(true, false, false, 0, registry.toUtf8().toStdString() + "\n");
        return make_result(true, false, false, 64, {}, "unexpected npm config key");
    };
    int requestCount = 0;
    const RegistryFetcher fetcher = [&requestCount](const QUrl &, int, int) {
        ++requestCount;
        return registry_response(QStringLiteral(R"({"dist-tags":{"latest":"2.0.0"}})"));
    };
    NpmGlobalAdapter adapter(currentConfigRunner, 10000, 1024 * 1024, fetcher);
    SnapshotInputs inputs;
    inputs.capture_id = "npm-restarted-stale-authorization";
    inputs.generation = 1;
    inputs.instances.push_back(instance);
    inputs.query_authorizations = store.authorizations();
    const auto snapshot = adapter.discover_candidates(inputs);
    check(requestCount == 0 && snapshot.candidates.empty()
              && snapshot.query_authorizations.size() == 1
              && snapshot.query_authorizations.front().state == QueryAuthorizationState::invalidated
              && snapshot.update_checks.size() == 1
              && !snapshot.update_checks.front().request_attempted,
          "a separate process must reject the unchanged Registry with changed config-key fingerprint before any request");
    return 0;
}

static void test_query_authorization_fingerprint_rejects_old_grant_after_restart()
{
    QTemporaryDir directory;
    check(directory.isValid(), "cross-restart authorization fixture directory should be created");
    const QString path = directory.filePath(QStringLiteral("npm-query-authorizations.json"));
    auto instance = npm_instance("", "");
    instance.identity.channel.clear();
    instance.source_uri.clear();
    const QString instanceId = QString::fromStdString(instance.instance_id.value);
    const QString packageId = QString::fromStdString(instance.identity.package_id);
    const QString registry = QStringLiteral("https://registry.example.invalid/");
    const QString channel = QStringLiteral("latest");
    const auto basis = UpdateSourceEvidenceBasis::current_manager_configuration;
    const QString oldFingerprint = test_source_fingerprint(
        instance, registry, channel, basis, "@scope:registry");
    const QString currentFingerprint = test_source_fingerprint(
        instance, registry, channel, basis, "registry");
    check(oldFingerprint != currentFingerprint,
          "changing the effective configuration key must change the source fingerprint");
    RegistryAudit currentAudit;
    currentAudit.instance_id = instance.instance_id;
    currentAudit.state = RegistryAuditState::custom_registry;
    currentAudit.query_eligible = true;
    currentAudit.source_evidence.source_uri = registry.toStdString();
    currentAudit.source_evidence.channel = channel.toStdString();
    currentAudit.source_evidence.basis = basis;
    currentAudit.source_evidence.configuration_key = "registry";
    currentAudit.source_fingerprint = currentFingerprint.toStdString();
    {
        NpmQueryAuthorizationStore initialStore(path);
        check(initialStore.grantReadOnlyQuery(
                  instanceId, packageId, registry, channel, oldFingerprint),
              "old scoped Registry binding should be persisted before the simulated configuration change");
        const auto persistedAuthorization = initialStore.authorizationForInstance(instanceId);
        check(persistedAuthorization.has_value()
                  && instance.identity.manager == "npm"
                  && persistedAuthorization->source_uri == registry.toStdString()
                  && persistedAuthorization->channel == channel.toStdString()
                  && persistedAuthorization->source_fingerprint == oldFingerprint.toStdString()
                  && currentAudit.query_eligible
                  && currentAudit.source_fingerprint != persistedAuthorization->source_fingerprint,
              "restart fixture must differ only in the current configuration-key fingerprint");
    }

    // Keep the old valid file in place to model a failed deletion. A distinct
    // test process must rely on the current source fingerprint before any request.
    QProcess restartProbe;
    restartProbe.setProgram(QCoreApplication::applicationFilePath());
    restartProbe.setArguments({QStringLiteral("--verify-stale-authorization"), path});
    restartProbe.start();
    check(restartProbe.waitForStarted(5000),
          "a separate test process should start to validate persisted authorization");
    if (!restartProbe.waitForFinished(10000)) {
        restartProbe.kill();
        restartProbe.waitForFinished();
        check(false, "separate-process stale-authorization probe should finish promptly");
    }
    if (restartProbe.exitStatus() != QProcess::NormalExit || restartProbe.exitCode() != 0) {
        std::cerr << restartProbe.readAllStandardOutput().constData()
                  << restartProbe.readAllStandardError().constData();
        check(false, "a separate process must reject the stale persisted authorization");
    }

    NpmQueryAuthorizationStore restartedStore(path);
    check(restartedStore.ready() && restartedStore.authorizations().size() == 1
              && restartedStore.authorizationStatus(instanceId, packageId, registry, channel,
                                                    currentFingerprint) == QStringLiteral("stale"),
          "a reloaded old grant with the same Registry URL but a changed effective config key must be stale");

    check(restartedStore.reconcile({instance}, {currentAudit})
              && restartedStore.ready() && restartedStore.authorizations().empty(),
          "the stale grant should be coordinated and durably revoked after the failed-rewrite recovery");
    NpmQueryAuthorizationStore afterReconcile(path);
    check(afterReconcile.ready() && afterReconcile.authorizations().empty(),
          "the coordinated revocation should persist across another store reload");
}

static void test_revoke_does_not_cancel_captured_scan_requests()
{
    QTemporaryDir directory;
    check(directory.isValid(), "concurrent revocation fixture directory should be created");
    NpmQueryAuthorizationStore store(
        directory.filePath(QStringLiteral("npm-query-authorizations.json")));
    const QString registry = QStringLiteral("https://registry.example.invalid/");
    auto first = npm_instance("latest", registry.toStdString());
    auto second = first;
    second.software_id.value = "@scope/second-tool";
    second.instance_id.value = "npm-user-second-tool";
    second.identity.package_id = "@scope/second-tool";
    second.identity.install_root = "/fixture/npm-second";

    for (const auto &instance : {first, second}) {
        const QString fingerprint = test_source_fingerprint(
            instance, registry, QStringLiteral("latest"));
        check(store.grantReadOnlyQuery(
                  QString::fromStdString(instance.instance_id.value),
                  QString::fromStdString(instance.identity.package_id),
                  registry, QStringLiteral("latest"), fingerprint),
              "both synthetic scan instances should have separate persisted grants");
    }

    SnapshotInputs inputs;
    inputs.capture_id = "npm-revoke-during-captured-scan";
    inputs.generation = 1;
    inputs.instances = {first, second};
    inputs.query_authorizations = store.authorizations();

    QMutex gate;
    QWaitCondition firstRequestStarted;
    QWaitCondition releaseFirstRequest;
    bool firstRequestEntered = false;
    bool continueScan = false;
    int requestCount = 0;
    const RegistryFetcher fetcher = [&](const QUrl &, int, int) {
        QMutexLocker lock(&gate);
        ++requestCount;
        if (requestCount == 1) {
            firstRequestEntered = true;
            firstRequestStarted.wakeAll();
            while (!continueScan)
                releaseFirstRequest.wait(&gate);
        }
        return registry_response(QStringLiteral(R"({"dist-tags":{"latest":"2.0.0"}})"));
    };
    NpmGlobalAdapter adapter({}, 10000, 1024 * 1024, fetcher);
    ScanSnapshot snapshot;
    std::thread scan([&] { snapshot = adapter.discover_candidates(inputs); });

    bool requestStarted = false;
    {
        QMutexLocker lock(&gate);
        while (!firstRequestEntered) {
            if (!firstRequestStarted.wait(&gate, 5000))
                break;
        }
        requestStarted = firstRequestEntered;
    }
    if (!requestStarted) {
        {
            QMutexLocker lock(&gate);
            continueScan = true;
            releaseFirstRequest.wakeAll();
        }
        scan.join();
        check(false, "the first synthetic Registry request should enter the scan before revocation");
    }

    const bool revokeResult = store.revoke(QString::fromStdString(second.instance_id.value));
    {
        QMutexLocker lock(&gate);
        continueScan = true;
        releaseFirstRequest.wakeAll();
    }
    scan.join();

    check(revokeResult && store.authorizations().size() == 1,
          "the store should persist revocation while an already-started scan is active");
    check(requestCount == 2,
          "the active scan should still send the second captured request after revocation");
    check(snapshot.candidates.size() == 2,
          "both instances in the captured batch should produce their synthetic candidates");
}

static void test_candidate_query_uses_exact_registry_and_channel()
{
    QUrl requestedUrl;
    const RegistryFetcher fetcher = [&requestedUrl](const QUrl &url, int, int) {
        requestedUrl = url;
        return registry_response(
            QStringLiteral(R"({"dist-tags":{"latest":"2.0.0","beta":"1.5.0"}})"));
    };
    NpmGlobalAdapter adapter({}, 10000, 1024 * 1024, fetcher);
    SnapshotInputs inputs;
    inputs.source_id = "npm-global";
    inputs.capture_id = "npm-candidates";
    inputs.generation = 8;
    auto instance = npm_instance();
    instance.source_uri =
        "https://registry.example.invalid/@scope/tool/-/tool-1.0.0.tgz";
    add_authorized_npm_instance(inputs, instance);

    const auto snapshot = adapter.discover_candidates(inputs);
    check(requestedUrl.toString(QUrl::FullyEncoded)
              == QStringLiteral("https://registry.example.invalid/@scope%2Ftool"),
          "candidate query URL should preserve the authorized Registry and encode the scoped package path");
    check(snapshot.candidates.size() == 1, "known dist-tag should produce one update candidate");
    check(snapshot.candidates.front().instance_id.value == "npm-user-tool",
          "candidate should retain the exact installed instance identity");
    check(snapshot.candidates.front().version.descriptor.raw == "1.5.0",
          "candidate should use the selected beta dist-tag, not latest");
    check(snapshot.candidates.front().version.descriptor.scheme == version_id_001::VersionScheme::semver,
          "valid npm candidate should use semantic version comparison");
    check(snapshot.candidates.front().source_evidence.channel == "beta",
          "candidate evidence should retain the queried channel");
    check(snapshot.candidates.front().source_evidence.basis
              == ecosystem::core::UpdateSourceEvidenceBasis::install_metadata,
          "current npm query basis should identify its installed-metadata source evidence");
    check(snapshot.candidates.front().source_evidence.source_uri == "https://registry.example.invalid/",
          "candidate evidence should preserve the exact sanitized registry origin");
    check(snapshot.candidates.front().source_evidence.installation_scope == "user"
              && snapshot.candidates.front().source_evidence.installation_root == "/fixture/npm",
          "candidate Registry evidence should also bind the exact npm scope and prefix");
    check(snapshot.candidates.front().source_evidence.freshness == MetadataFreshness::unknown,
          "a Registry response does not prove metadata publication freshness");
    check(!snapshot.candidates.front().source_evidence.metadata_cached.has_value(),
          "metadata cache use remains unknown when it cannot be observed");
    check(snapshot.query_authorizations.size() == 1
              && snapshot.query_authorizations.front().state == QueryAuthorizationState::authorized,
          "the query result should record the exact instance-bound authorization");
    check(snapshot.capture_id == inputs.capture_id && snapshot.generation == inputs.generation,
          "candidate snapshot should preserve capture identity");
}

static void test_candidate_query_fails_closed_without_safe_registry()
{
    std::vector<RecordedCall> calls;
    auto runner = [&calls](const QString &program, const QStringList &arguments, int, int) {
        calls.push_back({program, arguments});
        return make_result(true, false, false, 0, R"({"latest":"2.0.0"})");
    };
    NpmGlobalAdapter adapter(runner);
    SnapshotInputs inputs;
    inputs.capture_id = "npm-unknown-origin";
    inputs.generation = 1;
    auto instance = npm_instance("", "https://user:secret@registry.example.invalid/?token=private");
    add_authorized_npm_instance(inputs, instance, instance.identity.origin);

    const auto snapshot = adapter.discover_candidates(inputs);
    check(calls.empty(), "credential-bearing registry URL must not trigger a process or network request");
    check(snapshot.candidates.empty(), "unsafe or unknown origin must not produce an update candidate");
    check(snapshot.update_checks.size() == 1
              && snapshot.update_checks.front().status == UpdateCheckStatus::unavailable,
          "unsafe origin should be explicitly marked unavailable");
    check(snapshot.update_checks.front().source_evidence.source_uri.empty(),
          "unsafe source URL must not be echoed into update evidence");
    check(!snapshot.update_checks.front().request_attempted,
          "unsafe endpoint rejection must happen before any request attempt");
}

static void test_unscoped_query_does_not_add_scope_override()
{
    QUrl requestedUrl;
    const RegistryFetcher fetcher = [&requestedUrl](const QUrl &url, int, int) {
        requestedUrl = url;
        return registry_response(QStringLiteral(R"({"dist-tags":{"latest":"2.0.0"}})"));
    };
    NpmGlobalAdapter adapter({}, 10000, 1024 * 1024, fetcher);
    SnapshotInputs inputs;
    inputs.capture_id = "npm-unscoped-registry-pin";
    auto instance = npm_instance("", "https://registry.npmjs.org/");
    instance.software_id.value = "tool";
    instance.identity.package_id = "tool";
    add_authorized_npm_instance(inputs, instance);

    const auto snapshot = adapter.discover_candidates(inputs);
    check(snapshot.candidates.size() == 1
              && requestedUrl.toString(QUrl::FullyEncoded)
                  == QStringLiteral("https://registry.npmjs.org/tool"),
          "unscoped package should use the exact authorized default Registry URL");
}

static void test_missing_install_origin_uses_scoped_current_registry()
{
    std::vector<RecordedCall> calls;
    auto runner = [&calls](const QString &program, const QStringList &arguments, int, int) {
        calls.push_back({program, arguments});
        if (arguments.value(0) == QStringLiteral("config"))
            return make_result(true, false, false, 0,
                               "https://packages.example.invalid/npm/\n");
        return make_result(true, false, false, 64, {}, "unexpected npm argv");
    };
    QUrl requestedUrl;
    NpmGlobalAdapter adapter(runner, 10000, 1024 * 1024,
        [&requestedUrl](const QUrl &url, int, int) {
            requestedUrl = url;
            return registry_response(QStringLiteral(R"({"dist-tags":{"latest":"2.0.0"}})"));
        });
    SnapshotInputs inputs;
    inputs.capture_id = "npm-current-scoped-registry";
    inputs.generation = 2;
    auto instance = npm_instance();
    instance.identity.origin.clear();
    instance.identity.channel.clear();
    instance.source_uri.clear();
    instance.historical_source = {};
    add_authorized_npm_instance(inputs, instance, "https://packages.example.invalid/npm/",
                                "latest");

    const auto snapshot = adapter.discover_candidates(inputs);
    check(calls.size() == 1
              && calls[0].arguments == QStringList{
                    QStringLiteral("config"), QStringLiteral("get"),
                    QStringLiteral("@scope:registry"), QStringLiteral("--logs-max=0"),
                    QStringLiteral("--loglevel=silent")},
          "an origin-less scoped package should query its exact scope Registry configuration");
    check(requestedUrl.toString(QUrl::FullyEncoded)
              == QStringLiteral("https://packages.example.invalid/npm/@scope%2Ftool"),
          "candidate lookup should retain the observed Registry prefix and scoped package identity");
    check(snapshot.candidates.size() == 1
              && snapshot.candidates.front().source_evidence.basis
                  == UpdateSourceEvidenceBasis::current_manager_configuration
              && snapshot.candidates.front().source_evidence.configuration_key == "@scope:registry"
              && snapshot.candidates.front().source_evidence.source_uri
                  == "https://packages.example.invalid/npm/",
          "candidate evidence should identify current scope configuration, not historical install origin");
    check(snapshot.candidates.front().trust_source == TrustSource::unknown
              && snapshot.candidates.front().risk == UpdateRisk::unknown,
          "a current Registry setting must not imply trust classification or update authorization");
}

static void test_missing_scoped_registry_falls_back_to_current_default()
{
    std::vector<RecordedCall> calls;
    auto runner = [&calls](const QString &program, const QStringList &arguments, int, int) {
        calls.push_back({program, arguments});
        if (arguments.value(0) == QStringLiteral("config")
            && arguments.value(2) == QStringLiteral("@scope:registry"))
            return make_result(true, false, false, 0, "undefined\n");
        if (arguments.value(0) == QStringLiteral("config")
            && arguments.value(2) == QStringLiteral("registry"))
            return make_result(true, false, false, 0, "https://registry.npmjs.org/\n");
        return make_result(true, false, false, 64, {}, "unexpected npm argv");
    };
    NpmGlobalAdapter adapter(runner, 10000, 1024 * 1024,
        fixed_registry_response(QStringLiteral(R"({"dist-tags":{"latest":"2.0.0"}})")));
    SnapshotInputs inputs;
    inputs.capture_id = "npm-current-default-registry";
    inputs.generation = 2;
    auto instance = npm_instance();
    instance.identity.origin.clear();
    instance.identity.channel.clear();
    add_authorized_npm_instance(inputs, instance, "https://registry.npmjs.org/", "latest",
                                "npm.view.dist-tags", "registry");

    const auto snapshot = adapter.discover_candidates(inputs);
    check(calls.size() == 2
              && calls[0].arguments.value(2) == QStringLiteral("@scope:registry")
              && calls[1].arguments.value(2) == QStringLiteral("registry"),
          "an unset scope Registry should fall back to the current default Registry before querying");
    check(snapshot.candidates.size() == 1
              && snapshot.candidates.front().source_evidence.configuration_key == "registry"
              && snapshot.candidates.front().source_evidence.basis
                  == UpdateSourceEvidenceBasis::current_manager_configuration,
          "fallback evidence should name the default configuration key actually used");
}

static void test_current_source_audit_is_offline_and_uses_effective_scope_fallback()
{
    std::vector<RecordedCall> calls;
    auto runner = [&calls](const QString &program, const QStringList &arguments, int, int) {
        calls.push_back({program, arguments});
        if (arguments.value(0) == QStringLiteral("config")
            && arguments.value(2) == QStringLiteral("@scope:registry"))
            return make_result(true, false, false, 0, "undefined\n");
        if (arguments.value(0) == QStringLiteral("config")
            && arguments.value(2) == QStringLiteral("registry"))
            return make_result(true, false, false, 0, "https://registry.npmjs.org/\n");
        return make_result(true, false, false, 64, {}, "unexpected or network npm command");
    };
    NpmGlobalAdapter adapter(runner);
    auto scoped = npm_instance();
    scoped.identity.origin.clear();
    auto anotherScoped = scoped;
    anotherScoped.instance_id.value = "npm-user-another-scope-package";
    anotherScoped.software_id.value = "@scope/another";
    anotherScoped.identity.package_id = "@scope/another";
    auto unscoped = scoped;
    unscoped.instance_id.value = "npm-user-freebuff";
    unscoped.software_id.value = "freebuff";
    unscoped.identity.package_id = "freebuff";

    const auto audits = adapter.audit_current_sources({scoped, anotherScoped, unscoped});
    check(calls.size() == 2
              && calls[0].arguments.value(0) == QStringLiteral("config")
              && calls[0].arguments.value(2) == QStringLiteral("@scope:registry")
              && calls[1].arguments.value(2) == QStringLiteral("registry"),
          "offline source audit reads each effective npm configuration key once and never runs npm view");
    check(audits.size() == 3
              && audits[0].state == RegistryAuditState::public_registry
              && audits[0].query_eligible
              && audits[0].source_evidence.configuration_key == "registry"
              && audits[0].source_evidence.basis
                  == UpdateSourceEvidenceBasis::current_manager_configuration
              && audits[0].source_evidence.checked_at_utc.empty()
              && audits[0].reason.find("explicit authorization") != std::string::npos
              && audits[1].state == RegistryAuditState::public_registry
              && audits[2].state == RegistryAuditState::public_registry,
          "source audit preserves scope fallback evidence without pretending a remote check occurred");
}

static void test_current_source_audit_flags_custom_registry_for_review()
{
    NpmGlobalAdapter adapter([](const QString &, const QStringList &arguments, int, int) {
        if (arguments.value(2) == QStringLiteral("@scope:registry"))
            return make_result(true, false, false, 0,
                               "https://private.example.invalid:8443/team/npm/\n");
        return make_result(true, false, false, 64, {}, "unexpected config fallback");
    });
    auto instance = npm_instance();
    instance.identity.origin.clear();
    const auto audits = adapter.audit_current_sources({instance});
    check(audits.size() == 1
              && audits.front().state == RegistryAuditState::custom_registry
              && audits.front().query_eligible
              && audits.front().source_evidence.source_uri
                  == "https://private.example.invalid:8443/team/npm/"
              && audits.front().reason.find("review endpoint") != std::string::npos,
          "custom Registry audit keeps port and path, flags review, and performs no remote query");
}

static void test_current_source_audit_redacts_unsafe_registry_credentials()
{
    NpmGlobalAdapter adapter([](const QString &, const QStringList &, int, int) {
        return make_result(true, false, false, 0,
                           "https://user:secret@example.invalid/npm/\n");
    });
    auto instance = npm_instance();
    instance.identity.origin.clear();
    const auto audits = adapter.audit_current_sources({instance});
    check(audits.size() == 1
              && audits.front().state == RegistryAuditState::unsafe
              && !audits.front().query_eligible
              && audits.front().source_evidence.source_uri.empty()
              && audits.front().reason.find("secret") == std::string::npos,
          "offline Registry audit must reject and redact credentials embedded in an endpoint");
}

static void test_unsafe_or_unreadable_registry_configuration_fails_closed()
{
    for (const ProcessResult &configuration : {
             make_result(true, false, false, 0,
                         "https://token:secret@registry.example.invalid/\n"),
             make_result(true, false, false, 1, {}, "configuration lookup failed")}) {
        std::vector<RecordedCall> calls;
        auto runner = [&calls, configuration](const QString &program,
                                               const QStringList &arguments, int, int) {
            calls.push_back({program, arguments});
            return configuration;
        };
        NpmGlobalAdapter adapter(runner);
        SnapshotInputs inputs;
        inputs.capture_id = "npm-current-registry-failure";
        inputs.generation = 2;
        auto instance = npm_instance();
        instance.identity.origin.clear();
        instance.identity.channel.clear();
        add_authorized_npm_instance(inputs, instance,
                                    "https://registry.npmjs.org/", "latest");

        const auto snapshot = adapter.discover_candidates(inputs);
        check(calls.size() == 1 && calls.front().arguments.value(0) == QStringLiteral("config"),
              "unsafe or unreadable scope configuration must stop before any registry query");
        check(snapshot.candidates.empty() && snapshot.state == SnapshotState::partial
                  && snapshot.update_checks.size() == 1
                  && snapshot.update_checks.front().status == UpdateCheckStatus::unavailable,
              "unsafe or unreadable Registry configuration must remain unavailable");
        check(snapshot.update_checks.front().source_evidence.source_uri.empty()
                  && snapshot.errors.front().message.find("secret") == std::string::npos,
              "Registry credentials must not enter evidence or diagnostic messages");
        check(!snapshot.update_checks.front().request_attempted,
              "invalid local Registry configuration must fail before network access");
    }
}

static void test_candidate_equal_version_is_explicitly_up_to_date()
{
    NpmGlobalAdapter adapter({}, 10000, 1024 * 1024,
        fixed_registry_response(QStringLiteral(R"({"dist-tags":{"beta":"1.5.0"}})")));
    SnapshotInputs inputs;
    inputs.capture_id = "npm-equal-dist-tag";
    inputs.generation = 1;
    auto instance = npm_instance();
    instance.version.descriptor = {"npm", "1.5.0", version_id_001::VersionScheme::semver};
    add_authorized_npm_instance(inputs, instance);

    const auto snapshot = adapter.discover_candidates(inputs);
    check(snapshot.candidates.empty(), "equal dist-tag version must not be emitted as an update candidate");
    check(snapshot.update_checks.size() == 1
              && snapshot.update_checks.front().instance_id.value == instance.instance_id.value
              && snapshot.update_checks.front().status == UpdateCheckStatus::up_to_date,
          "equal dist-tag version should mark the exact installed instance up to date");
    check(snapshot.update_checks.front().source_evidence.source_uri
                  == "https://registry.example.invalid/"
              && snapshot.update_checks.front().source_evidence.channel == "beta",
          "up-to-date check should preserve the sanitized registry and selected channel");
}

static void test_candidate_older_version_is_not_a_downgrade()
{
    NpmGlobalAdapter adapter({}, 10000, 1024 * 1024,
        fixed_registry_response(QStringLiteral(R"({"dist-tags":{"beta":"1.5.0"}})")));
    SnapshotInputs inputs;
    inputs.capture_id = "npm-older-dist-tag";
    inputs.generation = 1;
    auto instance = npm_instance();
    instance.version.descriptor = {"npm", "2.0.0", version_id_001::VersionScheme::semver};
    add_authorized_npm_instance(inputs, instance);

    const auto snapshot = adapter.discover_candidates(inputs);
    check(snapshot.candidates.empty(), "older dist-tag version must not be emitted as an update candidate");
    check(snapshot.state == SnapshotState::partial && !snapshot.errors.empty(),
          "older dist-tag should produce an explicit partial error instead of looking current");
    check(snapshot.update_checks.size() == 1
              && snapshot.update_checks.front().instance_id.value == instance.instance_id.value
              && snapshot.update_checks.front().status == UpdateCheckStatus::unavailable,
          "older dist-tag should be unavailable for the exact installed instance");
    check(snapshot.update_checks.front().source_evidence.source_uri
                  == "https://registry.example.invalid/",
          "downgrade refusal should retain only the sanitized registry evidence");
}

static void test_candidate_incomparable_version_is_unavailable()
{
    NpmGlobalAdapter adapter({}, 10000, 1024 * 1024,
        fixed_registry_response(QStringLiteral(R"({"dist-tags":{"beta":"1.5.0"}})")));
    SnapshotInputs inputs;
    inputs.capture_id = "npm-incomparable-dist-tag";
    inputs.generation = 1;
    auto instance = npm_instance();
    instance.version.descriptor = {"npm", "vendor-build-17", version_id_001::VersionScheme::opaque};
    add_authorized_npm_instance(inputs, instance);

    const auto snapshot = adapter.discover_candidates(inputs);
    check(snapshot.candidates.empty(), "incomparable versions must not produce an update candidate");
    check(snapshot.state == SnapshotState::partial && !snapshot.errors.empty(),
          "incomparable version should remain visible as an explicit source error");
    check(snapshot.update_checks.size() == 1
              && snapshot.update_checks.front().instance_id.value == instance.instance_id.value
              && snapshot.update_checks.front().status == UpdateCheckStatus::unavailable,
          "incomparable version should be unavailable for its exact installed instance");
}

static void test_candidate_prerelease_uses_custom_dist_tag()
{
    NpmGlobalAdapter adapter({}, 10000, 1024 * 1024,
        fixed_registry_response(QStringLiteral(
            R"({"dist-tags":{"next":"2.0.0-rc.2","latest":"2.0.0"}})")));
    SnapshotInputs inputs;
    inputs.capture_id = "npm-prerelease-channel";
    inputs.generation = 1;
    auto instance = npm_instance("next");
    instance.version.descriptor = {
        "npm", "2.0.0-rc.1", version_id_001::VersionScheme::semver};
    add_authorized_npm_instance(inputs, instance);

    const auto snapshot = adapter.discover_candidates(inputs);
    check(snapshot.candidates.size() == 1
              && snapshot.candidates.front().version.descriptor.raw == "2.0.0-rc.2"
              && snapshot.candidates.front().source_evidence.channel == "next",
          "SemVer prerelease ordering should create a candidate for the selected custom tag");
}

static void test_same_package_instances_keep_registry_and_channel_separate()
{
    QStringList requestedEndpoints;
    const RegistryFetcher fetcher = [&requestedEndpoints](const QUrl &url, int, int) {
        requestedEndpoints.push_back(url.toString(QUrl::FullyEncoded));
        if (url.host() == QStringLiteral("registry-one.invalid"))
            return registry_response(QStringLiteral(R"({"dist-tags":{"next":"1.2.0-beta.2"}})"));
        return registry_response(QStringLiteral(R"({"dist-tags":{"stable":"3.1.0"}})"));
    };
    NpmGlobalAdapter adapter({}, 10000, 1024 * 1024, fetcher);
    SnapshotInputs inputs;
    inputs.capture_id = "npm-same-name-multiple-instances";
    inputs.generation = 1;
    auto first = npm_instance("next", "https://registry-one.invalid/team/");
    first.instance_id.value = "npm-user-registry-one";
    first.identity.install_root = "/fixture/one/node_modules";
    first.version.descriptor = {
        "npm", "1.2.0-beta.1", version_id_001::VersionScheme::semver};
    auto second = npm_instance("stable", "https://registry-two.invalid/tenant/");
    second.instance_id.value = "npm-user-registry-two";
    second.identity.install_root = "/fixture/two/node_modules";
    second.version.descriptor = {
        "npm", "3.0.0", version_id_001::VersionScheme::semver};
    add_authorized_npm_instance(inputs, first);
    add_authorized_npm_instance(inputs, second);

    const auto snapshot = adapter.discover_candidates(inputs);
    check(requestedEndpoints.size() == 2, "each same-name installation should query its own registry");
    check(requestedEndpoints[0] == QStringLiteral("https://registry-one.invalid/team/@scope%2Ftool"),
          "the first instance query should keep its package and private registry prefix");
    check(requestedEndpoints[1] == QStringLiteral("https://registry-two.invalid/tenant/@scope%2Ftool"),
          "the second instance query should keep its distinct package registry");
    check(snapshot.candidates.size() == 2
              && snapshot.candidates[0].instance_id.value == "npm-user-registry-one"
              && snapshot.candidates[0].version.descriptor.raw == "1.2.0-beta.2"
              && snapshot.candidates[0].source_evidence.channel == "next"
              && snapshot.candidates[1].instance_id.value == "npm-user-registry-two"
              && snapshot.candidates[1].version.descriptor.raw == "3.1.0"
              && snapshot.candidates[1].source_evidence.channel == "stable",
          "same-name packages must retain per-instance candidate, registry, and channel identity");
}

static void test_registry_failure_is_unavailable_not_up_to_date()
{
    NpmGlobalAdapter adapter({}, 10000, 1024 * 1024,
        fixed_registry_response(QString{}, 503));
    SnapshotInputs inputs;
    inputs.capture_id = "npm-registry-unavailable";
    inputs.generation = 1;
    add_authorized_npm_instance(inputs, npm_instance("nightly"));

    const auto snapshot = adapter.discover_candidates(inputs);
    check(snapshot.candidates.empty() && snapshot.state == SnapshotState::partial,
          "a failed registry request must not produce a candidate or a complete result");
    check(snapshot.update_checks.size() == 1
              && snapshot.update_checks.front().status == UpdateCheckStatus::unavailable
              && snapshot.update_checks.front().source_evidence.channel == "nightly"
              && snapshot.update_checks.front().source_evidence.source_uri
                  == "https://registry.example.invalid/",
          "registry failure must remain unavailable with the exact channel and sanitized origin");
}

static void test_candidate_query_skips_other_managers_and_missing_channel()
{
    QString requestedPath;
    const RegistryFetcher fetcher = [&requestedPath](const QUrl &url, int, int) {
        requestedPath = url.toString(QUrl::FullyEncoded);
        return registry_response(QStringLiteral(R"({"dist-tags":{"latest":"2.0.0"}})"));
    };
    NpmGlobalAdapter adapter({}, 10000, 1024 * 1024, fetcher);
    SnapshotInputs inputs;
    inputs.capture_id = "npm-mixed-instances";
    inputs.generation = 1;
    auto other = npm_instance();
    other.identity.manager = "mise";
    inputs.instances.push_back(other);
    auto fileBacked = npm_instance("beta", "file:///local/archive");
    auto registryBacked = npm_instance("", "https://registry.example.invalid/");
    registryBacked.instance_id.value = "npm-user-tool-stable";
    add_authorized_npm_instance(inputs, fileBacked);
    add_authorized_npm_instance(inputs, registryBacked);

    const auto snapshot = adapter.discover_candidates(inputs);
    check(requestedPath == QStringLiteral("https://registry.example.invalid/@scope%2Ftool"),
          "only the authorized HTTP Registry-backed npm instance should be queried");
    check(snapshot.update_checks.size() == 1
              && snapshot.update_checks.front().status == UpdateCheckStatus::unavailable,
          "file-backed npm instance should have an explicit unavailable check");
    check(snapshot.errors.size() == 1,
          "irrelevant non-npm instances should be ignored without creating errors");
    check(snapshot.candidates.size() == 1
              && snapshot.candidates.front().version.descriptor.raw == "2.0.0"
              && snapshot.candidates.front().source_evidence.channel == "latest",
          "an unrecorded installation channel should be reported as the npm latest check channel");
}

static void test_real_http_queries_are_registry_pinned_and_ignore_npm_auth_and_proxy_state()
{
    const QByteArray packument = R"({"dist-tags":{"latest":"2.0.0","beta":"1.5.0"}})";
    LocalRegistryServer scopedRegistry(packument);
    LocalRegistryServer defaultRegistry(packument);

    QTemporaryDir privateHome;
    check(privateHome.isValid(), "temporary home should be available for the private npmrc fixture");
    QFile userNpmrc(privateHome.filePath(QStringLiteral(".npmrc")));
    check(userNpmrc.open(QIODevice::WriteOnly), "private npmrc fixture should be writable");
    const QByteArray secretConfig = "//127.0.0.1/:_authToken=must-not-be-sent\n";
    check(userNpmrc.write(secretConfig) == secretConfig.size(), "private npmrc fixture should be complete");
    userNpmrc.close();

    const bool hadRegistry = qEnvironmentVariableIsSet("NPM_CONFIG_REGISTRY");
    const QByteArray oldRegistry = qgetenv("NPM_CONFIG_REGISTRY");
    const bool hadScopedRegistry = qEnvironmentVariableIsSet("npm_config_@scope:registry");
    const QByteArray oldScopedRegistry = qgetenv("npm_config_@scope:registry");
    const bool hadToken = qEnvironmentVariableIsSet("NODE_AUTH_TOKEN");
    const QByteArray oldToken = qgetenv("NODE_AUTH_TOKEN");
    const bool hadProxy = qEnvironmentVariableIsSet("HTTPS_PROXY");
    const QByteArray oldProxy = qgetenv("HTTPS_PROXY");
    const bool hadHome = qEnvironmentVariableIsSet("HOME");
    const QByteArray oldHome = qgetenv("HOME");
    qputenv("NPM_CONFIG_REGISTRY", defaultRegistry.url().toUtf8());
    qputenv("npm_config_@scope:registry", defaultRegistry.url().toUtf8());
    qputenv("NODE_AUTH_TOKEN", "must-not-be-sent");
    qputenv("HTTPS_PROXY", defaultRegistry.url().toUtf8());
    qputenv("HOME", privateHome.path().toUtf8());

    SnapshotInputs inputs;
    inputs.capture_id = "npm-local-http-routing";
    inputs.generation = 1;
    auto scoped = npm_instance("beta", scopedRegistry.url().toStdString());
    auto unscoped = npm_instance("latest", defaultRegistry.url().toStdString());
    unscoped.instance_id.value = "npm-user-plain-package";
    unscoped.software_id.value = "plainpkg";
    unscoped.identity.package_id = "plainpkg";
    add_authorized_npm_instance(inputs, scoped);
    add_authorized_npm_instance(inputs, unscoped);
    NpmGlobalAdapter adapter({}, 5000, 4096);
    const auto snapshot = adapter.discover_candidates(inputs);

    if (hadRegistry) qputenv("NPM_CONFIG_REGISTRY", oldRegistry);
    else qunsetenv("NPM_CONFIG_REGISTRY");
    if (hadScopedRegistry) qputenv("npm_config_@scope:registry", oldScopedRegistry);
    else qunsetenv("npm_config_@scope:registry");
    if (hadToken) qputenv("NODE_AUTH_TOKEN", oldToken);
    else qunsetenv("NODE_AUTH_TOKEN");
    if (hadProxy) qputenv("HTTPS_PROXY", oldProxy);
    else qunsetenv("HTTPS_PROXY");
    if (hadHome) qputenv("HOME", oldHome);
    else
        qunsetenv("HOME");

    const auto scopedRequests = scopedRegistry.requests();
    const auto defaultRequests = defaultRegistry.requests();
    check(snapshot.candidates.size() == 2,
          "both authorized local Registry requests should produce their observed candidates");
    check(scopedRequests.size() == 1
              && scopedRequests.front().path == QByteArray("/@scope%2Ftool"),
          "scoped package request must reach only its exact authorized Registry endpoint");
    check(defaultRequests.size() == 1
              && defaultRequests.front().path == QByteArray("/plainpkg"),
          "unscoped package request must reach only its exact authorized Registry endpoint");
    for (const auto &request : {scopedRequests.front(), defaultRequests.front()}) {
        const QByteArray lowerHeaders = request.headers.toLower();
        check(!lowerHeaders.contains("authorization:") && !lowerHeaders.contains("cookie:"),
              "Registry requests must not inherit npmrc tokens, environment tokens, or cookies");
    }
}

static void test_redirect_to_second_registry_is_not_followed()
{
    LocalRegistryServer redirectTarget(
        R"({"dist-tags":{"beta":"9.0.0"}})");
    LocalRegistryServer authorizedRegistry({}, redirectTarget.url());
    NpmGlobalAdapter adapter({}, 5000, 4096);
    SnapshotInputs inputs;
    auto instance = npm_instance("beta", authorizedRegistry.url().toStdString());
    add_authorized_npm_instance(inputs, instance);

    const auto snapshot = adapter.discover_candidates(inputs);
    const auto targetRequests = redirectTarget.requests();
    check(targetRequests.empty(),
          "a Registry 302 must not cause any request to the redirect target");
    check(snapshot.candidates.empty() && snapshot.update_checks.size() == 1
              && snapshot.update_checks.front().status == UpdateCheckStatus::unavailable
              && snapshot.update_checks.front().request_attempted
              && snapshot.update_checks.front().detail.find("redirect was rejected") != std::string::npos,
          "a redirect response must be recorded as an attempted but unavailable query");
}

static void test_real_http_rate_limit_headers_are_structured_and_scope_throttled()
{
    LocalRegistryServer relativeReset({}, {}, 429,
        "Retry-After: 120\r\nRateLimit-Reset: 90\r\nRateLimit-Remaining: 0\r\n");
    const qint64 before = QDateTime::currentDateTimeUtc().toSecsSinceEpoch();
    SnapshotInputs sameScopeInputs;
    sameScopeInputs.capture_id = "npm-rate-limit-shared-scope";
    sameScopeInputs.generation = 1;
    auto first = npm_instance("beta", relativeReset.url().toStdString());
    first.instance_id.value = "npm-user-rate-limit-first";
    first.identity.install_root = "/fixture/first/node_modules";
    auto second = npm_instance("beta", relativeReset.url().toStdString());
    second.instance_id.value = "npm-user-rate-limit-second";
    second.identity.install_root = "/fixture/second/node_modules";
    add_authorized_npm_instance(sameScopeInputs, first);
    add_authorized_npm_instance(sameScopeInputs, second);
    NpmGlobalAdapter adapter({}, 5000, 4096);
    const auto sharedScope = adapter.discover_candidates(sameScopeInputs);
    const auto sharedRequests = relativeReset.requests();
    check(sharedRequests.size() == 1,
          "a received 429 must stop another instance from querying the same Registry scope");
    check(sharedScope.update_checks.size() == 2
              && sharedScope.update_checks[0].request_attempted
              && sharedScope.update_checks[0].retryable
              && sharedScope.update_checks[0].rate_limited
              && sharedScope.update_checks[0].rate_limit_time_known
              && sharedScope.update_checks[0].rate_limit_until_epoch_seconds >= before + 119
              && sharedScope.update_checks[0].rate_limit_until_epoch_seconds <= before + 122
              && sharedScope.update_checks[0].rate_limit_scope
                    == relativeReset.url().toStdString()
              && !sharedScope.update_checks[1].request_attempted
              && sharedScope.update_checks[1].rate_limited
              && sharedScope.update_checks[1].rate_limit_time_known,
          "Retry-After and relative RateLimit-Reset evidence must reach per-instance results with the exact shared scope");

    const qint64 resetEpoch = QDateTime::currentDateTimeUtc().toSecsSinceEpoch() + 180;
    const QByteArray epochHeader = "X-RateLimit-Reset: "
        + QByteArray::number(resetEpoch) + "\r\n";
    LocalRegistryServer epochReset({}, {}, 429, epochHeader);
    SnapshotInputs epochInputs;
    epochInputs.capture_id = "npm-rate-limit-epoch-reset";
    epochInputs.generation = 1;
    auto epochInstance = npm_instance("beta", epochReset.url().toStdString());
    epochInstance.instance_id.value = "npm-user-rate-limit-epoch";
    add_authorized_npm_instance(epochInputs, epochInstance);
    const auto epochResult = adapter.discover_candidates(epochInputs);
    check(epochResult.update_checks.size() == 1
              && epochResult.update_checks.front().rate_limit_time_known
              && epochResult.update_checks.front().rate_limit_until_epoch_seconds
                    >= resetEpoch - 1
              && epochResult.update_checks.front().rate_limit_until_epoch_seconds
                    <= resetEpoch + 1,
          "legacy X-RateLimit-Reset must be interpreted as a Unix epoch, not a delay");
}

static void test_default_process_reads_registry_config_then_uses_local_http()
{
    QTemporaryDir directory;
    check(directory.isValid(), "temporary directory should be available for synthetic npm executable");
    LocalRegistryServer registry(R"({"dist-tags":{"latest":"2.0.0"}})");
    const QString npmPath = directory.filePath(QStringLiteral("npm"));
    const QString capturedArgsPath = directory.filePath(QStringLiteral("calls.txt"));
    QFile npmScript(npmPath);
    check(npmScript.open(QIODevice::WriteOnly), "synthetic npm executable should be writable during setup");
    QByteArray script =
        "#!/bin/sh\nprintf 'CALL\\n' >> \"$COSMOS_TEST_NPM_CALLS\"\nprintf '%s\\n' \"$@\" >> \"$COSMOS_TEST_NPM_CALLS\"\n"
        "if [ \"$1\" = config ] && [ \"$2\" = get ] && [ \"$3\" = @scope:registry ]; then\n"
        "  printf '%s\\n' '";
    script += registry.url().toUtf8();
    script += "'\nelse\n  exit 64\nfi\n";
    check(npmScript.write(script) == script.size(), "synthetic npm executable should be fully written");
    npmScript.close();
    check(npmScript.setPermissions(QFileDevice::ReadOwner | QFileDevice::WriteOwner
                                    | QFileDevice::ExeOwner),
          "synthetic npm executable should be runnable");

    const bool hadPath = qEnvironmentVariableIsSet("PATH");
    const QByteArray oldPath = qgetenv("PATH");
    const bool hadCapturePath = qEnvironmentVariableIsSet("COSMOS_TEST_NPM_CALLS");
    const QByteArray oldCapturePath = qgetenv("COSMOS_TEST_NPM_CALLS");
    qputenv("PATH", directory.path().toUtf8());
    qputenv("COSMOS_TEST_NPM_CALLS", capturedArgsPath.toUtf8());

    SnapshotInputs inputs;
    inputs.capture_id = "npm-default-config-runner";
    inputs.generation = 1;
    auto instance = npm_instance();
    instance.identity.origin.clear();
    instance.identity.channel.clear();
    add_authorized_npm_instance(inputs, instance,
                                registry.url().toStdString(), "latest");
    NpmGlobalAdapter adapter({}, 3000, 4096);
    const auto snapshot = adapter.discover_candidates(inputs);

    if (hadPath)
        qputenv("PATH", oldPath);
    else
        qunsetenv("PATH");
    if (hadCapturePath)
        qputenv("COSMOS_TEST_NPM_CALLS", oldCapturePath);
    else
        qunsetenv("COSMOS_TEST_NPM_CALLS");

    QFile capturedCalls(capturedArgsPath);
    check(capturedCalls.open(QIODevice::ReadOnly), "synthetic npm executable should have captured config argv");
    const QByteArray calls = capturedCalls.readAll();
    const QStringList callLines = QString::fromUtf8(calls).split(QLatin1Char('\n'));
    check(callLines.mid(0, 6) == QStringList{
              QStringLiteral("CALL"), QStringLiteral("config"), QStringLiteral("get"),
              QStringLiteral("@scope:registry"), QStringLiteral("--logs-max=0"),
              QStringLiteral("--loglevel=silent")}
              && registry.requests().size() == 1,
          "QProcess should read the effective scope Registry locally, then Qt Network should query that endpoint");
    check(snapshot.candidates.size() == 1
              && snapshot.candidates.front().version.descriptor.raw == "2.0.0"
              && snapshot.candidates.front().source_evidence.configuration_key == "@scope:registry",
          "the candidate should retain the configuration key used to select its Registry");
}

int main(int argc, char **argv)
{
    QCoreApplication application(argc, argv);
    if (argc == 3 && QString::fromLocal8Bit(argv[1])
            == QStringLiteral("--verify-stale-authorization"))
        return verify_stale_authorization_after_restart(QString::fromLocal8Bit(argv[2]));

    test_successful_result();
    test_user_scope_requires_owned_existing_npm_root();
    test_package_bin_metadata_is_bound_to_the_npm_instance();
    test_start_failure();
    test_timeout();
    test_nonzero_exit_with_parseable_partial_output();
    test_missing_global_root();
    test_root_command_failure();
    test_malformed_output();
    test_stderr_does_not_contaminate_json();
    test_missing_dependencies_is_malformed();
    test_empty_dependencies();
    test_origin_public_registry_tarball();
    test_origin_scoped_package_name();
    test_origin_private_registry_path_prefix();
    test_origin_removes_credentials_query_and_fragment();
    test_origin_absent_or_malformed_source();
    test_query_requires_exact_instance_authorization();
    test_cancellation_stops_subsequent_registry_requests();
    test_concurrent_cancel_during_timeout_does_not_leak_to_next_scan();
    test_changed_authorized_binding_is_rejected_before_request();
    test_changed_current_registry_configuration_invalidates_authorization();
    test_duplicate_or_foreign_authorization_fails_closed();
    test_query_authorization_store_persists_reconciles_and_revokes();
    test_query_authorization_store_rejects_shared_file_permissions();
    test_query_authorization_store_revokes_legacy_schema_v1();
    test_query_authorization_store_invalidates_config_if_rewrite_fails();
    test_query_authorization_fingerprint_rejects_old_grant_after_restart();
    test_revoke_does_not_cancel_captured_scan_requests();
    test_candidate_query_uses_exact_registry_and_channel();
    test_candidate_query_fails_closed_without_safe_registry();
    test_unscoped_query_does_not_add_scope_override();
    test_missing_install_origin_uses_scoped_current_registry();
    test_missing_scoped_registry_falls_back_to_current_default();
    test_current_source_audit_is_offline_and_uses_effective_scope_fallback();
    test_current_source_audit_flags_custom_registry_for_review();
    test_current_source_audit_redacts_unsafe_registry_credentials();
    test_unsafe_or_unreadable_registry_configuration_fails_closed();
    test_candidate_equal_version_is_explicitly_up_to_date();
    test_candidate_older_version_is_not_a_downgrade();
    test_candidate_incomparable_version_is_unavailable();
    test_candidate_prerelease_uses_custom_dist_tag();
    test_same_package_instances_keep_registry_and_channel_separate();
    test_registry_failure_is_unavailable_not_up_to_date();
    test_candidate_query_skips_other_managers_and_missing_channel();
    test_real_http_queries_are_registry_pinned_and_ignore_npm_auth_and_proxy_state();
    test_redirect_to_second_registry_is_not_followed();
    test_real_http_rate_limit_headers_are_structured_and_scope_throttled();
    test_default_process_reads_registry_config_then_uses_local_http();
    std::cout << "ALL TESTS PASSED\n";
    return 0;
}
