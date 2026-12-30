#include "mise_adapter.hpp"

#include "core_model.hpp"

#include <QDir>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScopeGuard>
#include "../model/readonly_query_proxy.hpp"
#include <QTemporaryDir>

#include <cassert>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

using namespace ecosystem::inventory::mise;
using namespace ecosystem::core;

static void check(bool cond, const std::string &msg)
{
    if (!cond) {
        std::cerr << "FAIL: " << msg << "\n";
        std::exit(1);
    }
}

static void authorizeMiseInputs(SnapshotInputs &inputs)
{
    for (const auto &instance : inputs.instances) {
        if (const auto authorization = make_mise_query_authorization(instance))
            inputs.query_authorizations.push_back(*authorization);
    }
}

static void checkReceiptStates()
{
    QTemporaryDir directory;
    check(directory.isValid(), "temporary receipt directory");
    const QDir root(directory.path());
    struct ReceiptCase {
        const char *tool;
        const char *backend;
        ManagerToolBackendState state;
        UpstreamIdentityState upstream;
    };
    const ReceiptCase cases[]{
        {"unknown", nullptr, ManagerToolBackendState::unknown, UpstreamIdentityState::unknown},
        {"codex", "aqua:openai/codex", ManagerToolBackendState::verified, UpstreamIdentityState::verified},
        {"absent", nullptr, ManagerToolBackendState::absent, UpstreamIdentityState::unknown},
        {"unreadable", nullptr, ManagerToolBackendState::unreadable, UpstreamIdentityState::unknown},
        {"malformed", nullptr, ManagerToolBackendState::malformed, UpstreamIdentityState::unknown},
        {"mismatched", "aqua:openai/codex", ManagerToolBackendState::mismatched, UpstreamIdentityState::unknown},
        {"unmapped", "aqua:example/tool", ManagerToolBackendState::verified, UpstreamIdentityState::mapping_missing},
        {"ambiguous", "aqua:example//tool", ManagerToolBackendState::verified, UpstreamIdentityState::ambiguous},
    };
    for (const auto &entry : cases) {
        const QString tool = QString::fromLatin1(entry.tool);
        const QString installPath = root.filePath(tool + "/1");
        if (tool != "unknown")
            check(root.mkpath(installPath), "create receipt test install root");
        const QString receiptPath = root.filePath(tool + "/.mise.backend.toml");
        if (tool == "unreadable") {
            check(root.mkpath(receiptPath), "create non-regular receipt");
        } else if (tool == "malformed" || entry.backend) {
            QFile receipt(receiptPath);
            check(receipt.open(QIODevice::WriteOnly), "create receipt");
            const QByteArray shortName = tool == "mismatched" ? "other" : tool.toLatin1();
            const QByteArray content = entry.backend
                ? "short = \"" + shortName + "\"\nfull = \"" + entry.backend
                    + "\"\nexplicit_backend = true\n"
                : QByteArray("invalid");
            check(receipt.write(content) == content.size(), "write receipt");
        }
        const QJsonObject ls{{tool, QJsonArray{QJsonObject{
            {"version", "1"}, {"requested_version", "latest"}, {"install_path", installPath},
            {"source", QJsonObject{{"type", "mise.toml"}, {"path", "/fixture/mise.toml"}}}
        }}}};
        const auto scan = MiseAdapter(QJsonDocument(ls).toJson().toStdString()).discover_instances({});
        check(scan.instances.size() == 1, "receipt case discovers one instance");
        const auto &instance = scan.instances.front();
        const bool verified = entry.state == ManagerToolBackendState::verified;
        check(instance.manager_tool_backend_evidence.state == entry.state
                  && !instance.manager_tool_backend_evidence.detail.empty()
                  && instance.manager_tool_backend == (verified ? entry.backend : ""),
              std::string(entry.tool) + " records receipt state and detail");
        check(instance.upstream_identity_state == entry.upstream
                  && instance.upstream_identity == (tool == "codex" ? "github:openai/codex" : "")
                  && !instance.upstream_identity_basis.empty(),
              std::string(entry.tool) + " records independent upstream evidence");
        check(instance.manager_configuration_path == "/fixture/mise.toml"
                  && instance.historical_source.state == InstallSourceEvidenceState::unknown
                  && instance.historical_source.source_name.empty()
                  && instance.historical_source.source_uri.empty(),
              "configuration and backend never establish historical install source");
        check(mise_rate_limit_scope(instance) == (tool == "codex" ? "mise:aqua:openai/codex"
                  : tool == "unmapped" ? "mise:aqua:example/tool" : "mise:tool-backends"),
              "limiter scope uses a verified coordinate or the shared conservative bucket");
    }
}

static void checkQualifiedReceiptStates()
{
    QTemporaryDir directory;
    check(directory.isValid(), "temporary qualified receipt directory");
    const QDir root(directory.path());
    struct ReceiptCase {
        QString tool;
        QString toolDirectory;
        QByteArray receipt;
        ManagerToolBackendState state;
        const char *detail;
    };
    using State = ManagerToolBackendState;
    const QByteArray codex = "short = \"codex\"\nfull = \"aqua:openai/codex\"\nexplicit_backend = true\n";
    const ReceiptCase cases[]{
        {"http:demo", "http-demo", "short = \"http:demo\"\nfull = \"http:demo\"\nexplicit_backend = true\n",
         State::verified, "short"},
        {"http:demo", "http:demo", "short = \"http:demo\"\nfull = \"http:demo\"\nexplicit_backend = true\n",
         State::verified, "short"},
        {"http:absent", "http-absent", {}, State::absent, "没有 .mise.backend.toml"},
        {"http:demo", "other", "short = \"http:demo\"\nfull = \"http:demo\"\nexplicit_backend = true\n",
         State::mismatched, "工具目录名"},
        {"codex", "codex", "revision = 2\n" + codex + "opts = { bin = \"codex#cli\" }\n",
         State::verified, "short"},
        {"codex", "codex", "# tool receipt\r\nexplicit_backend = false # comment\r\n"
         "full = 'aqua:openai/codex'\r\nshort\t=\t\"codex\"\r\n"
         "\r\n[opts]\r\nurl = \"https://example.invalid/#file\"\r\n"
         "[opts.platforms.linux-x64]\r\nshort = \"nested\"\r\n",
         State::verified, "short"},
        {"codex", "codex", "full = \"aqua:openai/codex\"\nexplicit_backend = true\n",
         State::malformed, "缺少 short"},
        {"codex", "codex", "short = \"codex\"\nexplicit_backend = true\n",
         State::malformed, "缺少 full"},
        {"codex", "codex", "short = \"codex\"\nfull = \"aqua:openai/codex\"\n"
         "[opts]\nexplicit_backend = true\n", State::malformed, "缺少 explicit_backend"},
        {"codex", "codex", "short = true\nfull = \"aqua:openai/codex\"\nexplicit_backend = true\n",
         State::malformed, "short"},
        {"codex", "codex", "short = \"codex\"\nfull = []\nexplicit_backend = true\n",
         State::malformed, "full"},
        {"codex", "codex", "short = \"codex\"\nfull = \"aqua:openai/codex\"\nexplicit_backend = \"true\"\n",
         State::malformed, "explicit_backend"},
        {"codex", "codex", codex + "short = \"codex\"\n", State::malformed, "重复 short"},
        {"codex", "codex", codex + QByteArray(1024, ' '), State::malformed, "大小限制"},
        {"a/b", "b", codex, State::unknown, "路径分隔符"},
        {"a\\b", "b", codex, State::unknown, "路径分隔符"},
        {"foo..bar", "foo..bar", codex, State::unknown, ".."},
        {":demo", "demo", codex, State::unknown, "空前缀"},
        {"a\nb", "b", codex, State::unknown, "控制字符"},
    };
    int number = 0;
    for (const auto &entry : cases) {
        const QString toolPath = QString::number(number++) + '/' + entry.toolDirectory;
        const QString installPath = root.filePath(toolPath + "/1");
        check(root.mkpath(installPath), "create qualified receipt install directory");
        if (!entry.receipt.isEmpty()) {
            QFile receipt(root.filePath(toolPath + "/.mise.backend.toml"));
            check(receipt.open(QIODevice::WriteOnly) && receipt.write(entry.receipt) == entry.receipt.size(),
                  "write qualified receipt fixture");
        }
        if (entry.tool == "http:demo") {
            QFile executable(installPath + "/http:demo");
            check(executable.open(QIODevice::WriteOnly), "create qualified executable fixture");
            executable.close();
            check(executable.setPermissions(QFileDevice::ReadOwner | QFileDevice::ExeOwner),
                  "mark qualified executable fixture executable");
        }
        const QJsonObject ls{{entry.tool, QJsonArray{
            QJsonObject{{"version", "1"}, {"install_path", installPath}}
        }}};
        const auto scan = MiseAdapter(QJsonDocument(ls).toJson().toStdString()).discover_instances({});
        const std::string label = "qualified receipt case " + std::to_string(number);
        check(scan.instances.size() == 1, label + " retains inventory");
        const auto &instance = scan.instances.front();
        const auto &receipt = instance.manager_tool_backend_evidence;
        check(receipt.state == entry.state && receipt.detail.find(entry.detail) != std::string::npos,
              label + " records expected receipt state and detail");
        const bool mapped = entry.state == State::verified && entry.tool == "codex";
        check(instance.manager_tool_backend == (mapped ? "aqua:openai/codex"
                  : entry.state == State::verified ? "http:demo" : ""), label + " records backend");
        check(instance.upstream_identity_state == (mapped ? UpstreamIdentityState::verified
                  : entry.state == State::verified ? UpstreamIdentityState::mapping_missing
                                                  : UpstreamIdentityState::unknown),
              label + " records upstream state");
        check(instance.executable_commands.empty(), label + " records no executable");
    }
}

static void checkOutdatedContracts()
{
    SnapshotInputs base;
    base.capture_id = "mise-contracts";
    base.generation = 9;
    base.instances = MiseAdapter(R"({"demo":[{"version":"old","requested_version":"latest",
        "install_path":"/fixture/demo/old","source":"fixture-config"}]})").discover_instances(base).instances;
    check(base.instances.size() == 1, "contract fixture contains one instance");
    authorizeMiseInputs(base);
    check(base.query_authorizations.size() == 1, "complete input produces an exact grant");
    const QString valid = QStringLiteral(
        R"({"demo":{"current":"old","latest":"next","requested":"latest","source":"fixture-config"}})");
    struct ContractCase {
        QString output;
        UpdateCheckReason reason;
        const char *detail;
    };
    const ContractCase contracts[]{
        {"{", UpdateCheckReason::failed, "invalid JSON"},
        {"[]", UpdateCheckReason::failed, "root must be an object"},
        {"null", UpdateCheckReason::failed, "root must be an object"},
        {"{}", UpdateCheckReason::unspecified, "omitted the selected tool"},
        {R"({"demo":null})", UpdateCheckReason::failed, "explicit null"},
        {R"({"other":{}})", UpdateCheckReason::failed, "only other tools"},
        {R"({"demo":[]})", UpdateCheckReason::failed, "entry must be an object"},
        {R"({"demo":{}})", UpdateCheckReason::failed, "missing required fields"},
        {R"({"demo":{"current":"old","latest":"next","source":"fixture-config"}})",
            UpdateCheckReason::failed, "missing required fields"},
        {R"({"demo":{"current":"wrong","latest":"next","requested":"latest","source":"fixture-config"}})",
            UpdateCheckReason::source_stale, "installed version changed"},
        {R"({"demo":{"current":"old","latest":"next","requested":"latest","source":"changed-config"}})",
            UpdateCheckReason::source_stale, "configuration source changed"},
        {R"({"demo":{"current":"old","latest":"next","requested":"different","source":"fixture-config"}})",
            UpdateCheckReason::source_stale, "requested version changed"},
        {R"({"demo":{"current":"old","latest":"old","requested":"latest","source":"fixture-config"}})",
            UpdateCheckReason::unspecified, "latest equals current"},
    };
    int calls = 0;
    ProcessResult process{true, false, false, 0, valid, {}};
    MiseAdapter adapter([&](const QString &program, const QStringList &arguments, int, int) {
        ++calls;
        check(program == "mise" && arguments == QStringList{"outdated", "--global", "demo", "--json"},
              "contract query uses exact argv");
        return process;
    }, 5000, 1024, {"demo"});
    for (const auto &test : contracts) {
        process.std_out = test.output;
        const int before = calls;
        const auto scan = adapter.discover_candidates(base);
        check(scan.candidates.empty() && scan.update_checks.size() == 1, "one terminal contract result");
        const auto &result = scan.update_checks.front();
        const auto expectedStatus = test.reason == UpdateCheckReason::unspecified
            ? UpdateCheckStatus::no_candidate : UpdateCheckStatus::unavailable;
        check(calls == before + 1 && result.status == expectedStatus && result.reason == test.reason
                  && result.detail.find(test.detail) != std::string::npos && result.request_attempted
                  && !result.source_evidence.checked_at_utc.empty()
                  && result.source_evidence.basis == UpdateSourceEvidenceBasis::current_manager_query
                  && result.source_evidence.freshness == MetadataFreshness::unknown,
              std::string("outdated contract: ") + test.detail);
    }
    process.std_out = valid;
    const int beforeCandidate = calls;
    const auto success = adapter.discover_candidates(base);
    check(calls == beforeCandidate + 1 && success.candidates.size() == 1
              && success.query_authorizations.size() == 1
              && success.query_authorizations.front().state == QueryAuthorizationState::authorized,
          "authorized native observation produces one candidate");
    const auto &candidate = success.candidates.front();
    check(candidate.version.descriptor.scheme == version_id_001::VersionScheme::unknown
              && !candidate.source_evidence.checked_at_utc.empty()
              && candidate.source_evidence.basis == UpdateSourceEvidenceBasis::current_manager_query,
          "candidate preserves native observation with unknown ordering");

    const auto checkGate = [&](const MiseAdapter &gateAdapter, const SnapshotInputs &inputs,
                               UpdateCheckReason reason, UpdateCheckStatus status,
                               QueryAuthorizationState authorization, const char *detail,
                               UpdateSourceEvidenceBasis basis, int runnerCalls) {
        const int before = calls;
        const auto scan = gateAdapter.discover_candidates(inputs);
        check(calls == before + runnerCalls && scan.candidates.empty()
                  && scan.update_checks.size() == 1 && scan.query_authorizations.size() == 1,
              std::string("gated query: ") + detail);
        const auto &result = scan.update_checks.front();
        check(result.status == status && result.reason == reason && !result.request_attempted
                  && result.detail.find(detail) != std::string::npos
                  && result.source_evidence.checked_at_utc.empty()
                  && result.source_evidence.basis == basis
                  && scan.query_authorizations.front().state == authorization,
              std::string("gated query evidence: ") + detail);
    };
    const auto configured = UpdateSourceEvidenceBasis::current_manager_configuration;
    const auto unavailable = UpdateCheckStatus::unavailable;
    auto inputs = base;
    inputs.query_authorizations.clear();
    checkGate(adapter, inputs, UpdateCheckReason::not_authorized, unavailable,
              QueryAuthorizationState::not_granted, "no read-only query authorization", configured, 0);
    inputs = base;
    inputs.query_authorizations.front().source_fingerprint = "old-config";
    checkGate(adapter, inputs, UpdateCheckReason::not_authorized, unavailable,
              QueryAuthorizationState::invalidated, "does not match", configured, 0);
    checkGate(MiseAdapter{}, base, UpdateCheckReason::not_attempted, unavailable,
              QueryAuthorizationState::authorized, "not selected", configured, 0);
    inputs = base;
    inputs.state = SnapshotState::partial;
    checkGate(adapter, inputs, UpdateCheckReason::not_attempted, unavailable,
              QueryAuthorizationState::authorized, "inventory is incomplete", configured, 0);
    inputs = base;
    inputs.instances.front().identity.origin.clear();
    checkGate(adapter, inputs, UpdateCheckReason::not_attempted, unavailable,
              QueryAuthorizationState::invalidated, "no explicit configuration source",
              UpdateSourceEvidenceBasis::unknown, 0);
    inputs = base;
    inputs.instances.front().identity.channel.clear();
    checkGate(adapter, inputs, UpdateCheckReason::not_attempted, unavailable,
              QueryAuthorizationState::invalidated, "no requested version", configured, 0);
    inputs = base;
    inputs.cancellation_token = std::make_shared<ScanCancellationToken>();
    inputs.cancellation_token->cancel();
    checkGate(adapter, inputs, UpdateCheckReason::cancelled, UpdateCheckStatus::cancelled,
              QueryAuthorizationState::authorized, "cancelled", configured, 0);
    process.started = false;
    checkGate(adapter, base, UpdateCheckReason::failed, unavailable,
              QueryAuthorizationState::authorized, "did not start", configured, 1);
}

static void checkDefaultRunner()
{
    QTemporaryDir directory;
    check(directory.isValid(), "temporary fake mise PATH");
    QSettings::setPath(QSettings::IniFormat, QSettings::UserScope, directory.path());
    QSettings isolated(QSettings::IniFormat, QSettings::UserScope, "Cosmos", "cosmos-software-version-manager");
    isolated.setValue("Network/managerProxyPort", "3128/unsafe");
    isolated.sync();
    auto untouched = QProcessEnvironment::systemEnvironment();
    check(!apply_query_proxy(untouched), "corrupt proxy must not allow query dispatch");
    isolated.setValue("Network/managerProxyPort", 31416);
    isolated.sync();
    QFile executable(QDir(directory.path()).filePath("mise"));
    check(executable.open(QIODevice::WriteOnly), "create fake mise CLI");
    executable.write(R"(#!/bin/sh
if [ "$#" = 3 ] && [ "$1" = ls ] && [ "$2" = --json ] && [ "$3" = --installed ]; then
    [ "$MISE_OFFLINE" = 1 ] || exit 90
    [ "$https_proxy" != "http://127.0.0.1:31416" ] || exit 92
    printf '%s\n' '{"demo":[{"version":"old","requested_version":"latest","install_path":"/fixture/demo/old","source":"fixture-config"}]}'
elif [ "$#" = 4 ] && [ "$1" = outdated ] && [ "$2" = --global ] && [ "$3" = demo ] && [ "$4" = --json ]; then
    [ "$MISE_OFFLINE" = 0 ] || exit 91
    [ "$https_proxy" = "http://127.0.0.1:31416" ] || exit 93
    [ "$HTTPS_PROXY" = "$https_proxy" ] || exit 94
    printf '%s\n' '{"demo":{"current":"old","latest":"next","requested":"latest","source":"fixture-config"}}'
else
    exit 89
fi
)");
    executable.close();
    check(executable.setPermissions(QFileDevice::ReadOwner | QFileDevice::ExeOwner),
          "make fake mise executable");
    const QByteArray priorPath = qgetenv("PATH");
    const QByteArray priorOffline = qgetenv("MISE_OFFLINE");
    qputenv("MISE_OFFLINE", "0");
    const auto restorePath = qScopeGuard([&] {
        if (priorOffline.isNull())
            qunsetenv("MISE_OFFLINE");
        else
            qputenv("MISE_OFFLINE", priorOffline);
        if (priorPath.isNull())
            qunsetenv("PATH");
        else
            qputenv("PATH", priorPath);
    });
    qputenv("PATH", QFile::encodeName(directory.path()));

    MiseAdapter adapter({}, 5000, 4096, {"demo"});
    SnapshotInputs inputs;
    inputs.capture_id = "mise-default-runner";
    const auto installed = adapter.discover_instances(inputs);
    check(installed.state == SnapshotState::complete && installed.instances.size() == 1,
          "default runner parses fake mise inventory");
    inputs.instances = installed.instances;
    authorizeMiseInputs(inputs);
    const auto queried = adapter.discover_candidates(inputs);
    const auto core = reconcile_snapshots(installed, queried);
    check(core.records.size() == 1 && core.records.front().candidate
              && core.records.front().candidate->version.descriptor.raw == "next",
          "default runner feeds a native fake query into Core");
}

int main()
{
    checkReceiptStates();
    checkQualifiedReceiptStates();
    checkOutdatedContracts();
    checkDefaultRunner();
    {
        using ecosystem::core::ExecutableMetadataState;
        QTemporaryDir directory;
        check(directory.isValid(), "temporary mise install roots");
        const auto makeExecutable = [](const QString &path) {
            QFile file(path);
            check(file.open(QIODevice::WriteOnly), "create executable evidence fixture");
            file.close();
            check(file.setPermissions(QFileDevice::ReadOwner | QFileDevice::ExeOwner),
                  "mark fixture executable");
        };
        const QDir root(directory.path());
        check(root.mkpath("demo/one/bin") && root.mkpath("demo/two/bin") && root.mkpath("other/three/bin"),
              "create independent install roots");
        QFile receipt(root.filePath("demo/.mise.backend.toml"));
        check(receipt.open(QIODevice::WriteOnly), "create shared backend receipt");
        receipt.write("short = \"demo\"\nfull = \"aqua:example/demo\"\nexplicit_backend = false\n");
        receipt.close();
        makeExecutable(root.filePath("demo/one/bin/demo"));
        makeExecutable(root.filePath("demo/two/demo"));
        makeExecutable(root.filePath("demo/two/bin/demo"));
        check(QFile::link(root.filePath("demo/one/bin/demo"), root.filePath("other/three/bin/demo")),
              "create out-of-root symlink fixture");

        QJsonArray versions;
        for (const QString &relativePath : {QStringLiteral("demo/one"), QStringLiteral("demo/two"),
                                           QStringLiteral("other/three")}) {
            versions.append(QJsonObject{{"version", relativePath.section('/', -1)},
                                        {"install_path", root.filePath(relativePath)},
                                        {"source", QJsonObject{{"type", "mise.toml"},
                                                               {"path", root.filePath("mise.toml")}}}});
        }
        const auto bytes = QJsonDocument(QJsonObject{{"demo", versions}}).toJson();
        const auto scan = MiseAdapter(bytes.toStdString()).discover_instances({});
        check(scan.instances.size() == 3, "three independent instances survive discovery");
        const auto &first = scan.instances[0];
        check(first.executable_metadata_state == ExecutableMetadataState::observed
              && first.executable_commands.size() == 1
              && first.executable_commands.front().path.ends_with("/one/bin/demo"),
              "observe the exact local executable");
        check(first.manager_configuration_path.ends_with("/mise.toml")
              && first.historical_source.source_name.empty(), "config is separate from provenance");
        check(first.manager_tool_backend == "aqua:example/demo"
              && scan.instances[1].manager_tool_backend == first.manager_tool_backend
              && scan.instances[2].manager_tool_backend.empty(), "receipt is tool-scoped only");
        check(scan.instances[1].executable_metadata_state == ExecutableMetadataState::unknown
              && scan.instances[1].executable_commands.empty(), "distinct same-name files stay ambiguous");
        check(scan.instances[2].executable_metadata_state == ExecutableMetadataState::unknown
              && scan.instances[2].executable_commands.empty(), "outside executable supplies no evidence");
    }

    // 1. Valid empty: object with no tools.
    {
        const std::string json = "{}";
        const auto parsed = MiseAdapter::parse(QString::fromStdString(json));
        check(parsed.ok, "empty object parses");
        check(parsed.rows.empty(), "empty object has no rows");
        MiseAdapter adapter(json);
        ecosystem::core::SnapshotInputs inputs;
        inputs.capture_id = "t";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == ecosystem::core::SnapshotState::complete, "empty complete");
        check(snap.instances.empty(), "empty no instances");
        check(snap.errors.empty(), "empty no errors");
    }

    // 2. Multiple tools and versions.
    {
        const std::string json =
            "{"
            "  \"node\": ["
            "    {\"version\":\"20.0.0\",\"installed\":true,\"install_path\":\"/home/u/.local/share/mise/installs/node/20.0.0\",\"requested_version\":\"20\",\"source\":\"mise.toml\"},"
            "    {\"version\":\"18.0.0\",\"installed\":true,\"install_path\":\"/home/u/.local/share/mise/installs/node/18.0.0\"}"
            "  ],"
            "  \"python\": ["
            "    {\"version\":\"3.12.0\",\"installed\":true,\"install_path\":\"/opt/mise/installs/python/3.12.0\"}"
            "  ]"
            "}";
        const auto parsed = MiseAdapter::parse(QString::fromStdString(json));
        check(parsed.ok, "multi parses");
        check(parsed.rows.size() == 3, "multi row count");
        MiseAdapter adapter(json);
        ecosystem::core::SnapshotInputs inputs;
        inputs.capture_id = "t";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == ecosystem::core::SnapshotState::complete, "multi complete");
        check(snap.instances.size() == 3, "multi instances");
        check(snap.instances[0].instance_id.value != snap.instances[1].instance_id.value,
              "different installed versions keep distinct identities");
        // candidate versions remain empty
        check(snap.candidates.empty(), "no candidates");
    }

    // 3. Installed version participates in identity even if a source repeats a path.
    {
        const std::string json =
            "{\"node\":["
            "{\"version\":\"20.0.0\",\"installed\":true,\"install_path\":\"/mise/installs/node/current\"},"
            "{\"version\":\"21.0.0\",\"installed\":true,\"install_path\":\"/mise/installs/node/current\"}]}";
        MiseAdapter adapter(json);
        ecosystem::core::SnapshotInputs inputs;
        inputs.capture_id = "t";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.instances.size() == 2, "same tool and path with different versions remain separate");
        check(snap.instances[0].instance_id.value != snap.instances[1].instance_id.value,
              "version is part of the stable installation identity");
    }

    // 4. Missing/error fields.
    {
        const std::string json =
            "{\"node\":[{\"version\":\"20.0.0\",\"installed\":true}]}"; // missing install_path
        const auto parsed = MiseAdapter::parse(QString::fromStdString(json));
        check(!parsed.ok, "missing install_path fails");
    }
    {
        const std::string json =
            "{\"node\":[{\"installed\":true,\"install_path\":\"/x\"}]}"; // missing version
        const auto parsed = MiseAdapter::parse(QString::fromStdString(json));
        check(!parsed.ok, "missing version fails");
    }
    {
        const std::string json =
            "{\"node\":\"not-array\"}";
        const auto parsed = MiseAdapter::parse(QString::fromStdString(json));
        check(!parsed.ok, "non-array versions fails");
    }
    {
        const std::string json =
            "{\"node\":[{\"version\":\"20.0.0\",\"installed\":\"true\",\"install_path\":\"/x\"}]}";
        const auto parsed = MiseAdapter::parse(QString::fromStdString(json));
        check(!parsed.ok, "wrong-type installed flag fails");
    }

    // 5. Invalid JSON.
    {
        const std::string json = "{not json";
        const auto parsed = MiseAdapter::parse(QString::fromStdString(json));
        check(!parsed.ok, "invalid json fails");
        MiseAdapter adapter(json);
        ecosystem::core::SnapshotInputs inputs;
        inputs.capture_id = "t";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == ecosystem::core::SnapshotState::partial, "invalid json partial");
        check(snap.instances.empty(), "invalid json no instances");
    }

    // 6. Command unavailable (runner returns not started).
    {
        auto runner = [](const QString &, const QStringList &, int, int) {
            ProcessResult r;
            r.started = false;
            r.std_err = "mise not found";
            return r;
        };
        MiseAdapter adapter(runner);
        ecosystem::core::SnapshotInputs inputs;
        inputs.capture_id = "t";
        inputs.generation = 1;
        const auto snap = adapter.discover_instances(inputs);
        check(snap.state == ecosystem::core::SnapshotState::partial, "unavailable partial");
        check(snap.instances.empty(), "unavailable no instances");
        check(!snap.errors.empty(), "unavailable has error");
    }

    // 7. installed:false filtered out; all installed false -> empty but ok.
    {
        const std::string json =
            "{\"node\":[{\"version\":\"20.0.0\",\"installed\":false,\"install_path\":\"/x\"}]}";
        const auto parsed = MiseAdapter::parse(QString::fromStdString(json));
        check(parsed.ok, "installed false parses ok");
        check(parsed.rows.empty(), "installed false filtered");
    }

    // 8. A selected configured tool is queried with exact argv and maps back
    //    to the one installed instance without claiming fresh metadata.
    {
        const QString installedJson = QStringLiteral(
            "{\"uv\":[{\"version\":\"0.13.0\",\"requested_version\":\"latest\","
            "\"install_path\":\"/fixture/mise/installs/uv/0.13.0\","
            "\"source\":{\"type\":\"mise.toml\",\"path\":\"/fixture/config.toml\"},"
            "\"installed\":true,\"active\":true}]} ");
        const QString outdatedJson = QStringLiteral(
            "{\"uv\":{\"current\":\"0.13.0\",\"latest\":\"0.13.6\","
            "\"requested\":\"latest\",\"source\":{\"type\":\"mise.toml\","
            "\"path\":\"/fixture/config.toml\"},"
            "\"release_url\":\"https://github.com/astral-sh/uv/releases/tag/0.13.6\"}}");
        std::vector<QStringList> calls;
        auto runner = [&](const QString &program, const QStringList &arguments, int, int) {
            check(program == QStringLiteral("mise"), "mise command name is fixed");
            calls.push_back(arguments);
            ProcessResult result;
            result.started = true;
            result.exit_code = 0;
            if (arguments == QStringList{QStringLiteral("ls"), QStringLiteral("--json"),
                                         QStringLiteral("--installed")}) {
                result.std_out = installedJson;
            } else {
                result.std_out = outdatedJson;
            }
            return result;
        };
        MiseAdapter adapter(runner, 5000, 1024 * 1024, {QStringLiteral("uv")});
        ecosystem::core::SnapshotInputs installedInputs;
        installedInputs.capture_id = "mise-candidate-test";
        installedInputs.generation = 4;
        const auto installed = adapter.discover_instances(installedInputs);
        check(installed.state == ecosystem::core::SnapshotState::complete,
              "selected tool inventory complete");
        check(installed.instances.size() == 1, "selected tool has one installed instance");
        auto candidateInputs = installedInputs;
        candidateInputs.instances = installed.instances;
        authorizeMiseInputs(candidateInputs);
        const auto candidates = adapter.discover_candidates(candidateInputs);
        check(candidates.state == ecosystem::core::SnapshotState::complete,
              "selected tool candidate check complete");
        check(candidates.candidates.size() == 1, "higher configured version becomes candidate");
        check(candidates.candidates.front().instance_id.value
                  == installed.instances.front().instance_id.value,
              "candidate maps to exact installed instance ID");
        check(candidates.candidates.front().version.descriptor.raw == "0.13.6",
              "candidate version retained");
        check(candidates.candidates.front().source_evidence.checked_at_utc.size() > 10,
              "candidate carries observation time");
        check(candidates.candidates.front().source_evidence.freshness
                  == ecosystem::core::MetadataFreshness::unknown,
              "candidate freshness stays unknown");
        check(calls.size() == 2, "inventory and one selected candidate command executed");
        check(calls.back() == QStringList{QStringLiteral("outdated"), QStringLiteral("--global"),
                                          QStringLiteral("uv"), QStringLiteral("--json")},
              "mise outdated argv is scoped to the selected tool");
    }

    // 9. A successful empty outdated result is no-candidate, never up-to-date.
    {
        const QString installedJson = QStringLiteral(
            "{\"uv\":[{\"version\":\"0.13.0\",\"requested_version\":\"latest\","
            "\"install_path\":\"/fixture/mise/uv/0.13.0\","
            "\"source\":{\"type\":\"mise.toml\",\"path\":\"/fixture/config.toml\"}}]}");
        auto runner = [&](const QString &, const QStringList &arguments, int, int) {
            ProcessResult result;
            result.started = true;
            result.exit_code = 0;
            result.std_out = arguments.front() == QStringLiteral("ls")
                ? installedJson : QStringLiteral("{}");
            return result;
        };
        MiseAdapter adapter(runner, 5000, 1024 * 1024, {QStringLiteral("uv")});
        ecosystem::core::SnapshotInputs inputs;
        inputs.capture_id = "mise-no-candidate";
        inputs.generation = 1;
        const auto installed = adapter.discover_instances(inputs);
        inputs.instances = installed.instances;
        authorizeMiseInputs(inputs);
        const auto result = adapter.discover_candidates(inputs);
        check(result.candidates.empty(), "empty outdated response has no candidate");
        check(result.update_checks.size() == 1
                  && result.update_checks.front().status
                      == ecosystem::core::UpdateCheckStatus::no_candidate,
              "empty outdated response is not a latest-version assertion");
        check(result.update_checks.front().request_attempted,
              "successful empty query records an attempted request");
    }

    // 10. Mismatched installed version or configuration source fails closed.
    {
        const QString installedJson = QStringLiteral(
            "{\"uv\":[{\"version\":\"0.13.0\",\"requested_version\":\"latest\","
            "\"install_path\":\"/fixture/mise/uv/0.13.0\","
            "\"source\":{\"type\":\"mise.toml\",\"path\":\"/fixture/config.toml\"}}]}");
        const QStringList badResults{
            QStringLiteral("{\"uv\":{\"current\":\"0.12.0\",\"latest\":\"0.13.6\","
                           "\"requested\":\"latest\",\"source\":{\"type\":\"mise.toml\","
                           "\"path\":\"/fixture/config.toml\"}}}"),
            QStringLiteral("{\"uv\":{\"current\":\"0.13.0\",\"latest\":\"0.13.6\","
                           "\"requested\":\"latest\",\"source\":{\"type\":\"mise.toml\","
                           "\"path\":\"/other/config.toml\"}}}")
        };
        for (const QString &badResult : badResults) {
            auto runner = [&](const QString &, const QStringList &arguments, int, int) {
                ProcessResult result;
                result.started = true;
                result.exit_code = 0;
                result.std_out = arguments.front() == QStringLiteral("ls")
                    ? installedJson : badResult;
                return result;
            };
            MiseAdapter adapter(runner, 5000, 1024 * 1024, {QStringLiteral("uv")});
            ecosystem::core::SnapshotInputs inputs;
            inputs.capture_id = "mise-mismatch";
            inputs.generation = 1;
            const auto installed = adapter.discover_instances(inputs);
            inputs.instances = installed.instances;
            authorizeMiseInputs(inputs);
            const auto result = adapter.discover_candidates(inputs);
            check(result.candidates.empty(), "mismatched result creates no candidate");
            check(result.state == ecosystem::core::SnapshotState::partial
                      && result.update_checks.size() == 1
                      && result.update_checks.front().status
                          == ecosystem::core::UpdateCheckStatus::unavailable,
                  "mismatched current version or config source becomes unavailable");
        }
    }

    // 11. A tool with several installed versions is queried once and every
    // installed version receives its own result.
    {
        const QString installedJson = QStringLiteral(
            "{\"uv\":["
            "{\"version\":\"0.13.0\",\"requested_version\":\"latest\","
            "\"install_path\":\"/fixture/uv/0.13.0\","
            "\"source\":{\"type\":\"mise.toml\",\"path\":\"/fixture/config.toml\"}},"
            "{\"version\":\"0.12.0\",\"install_path\":\"/fixture/uv/0.12.0\"}]}");
        int outdatedCalls = 0;
        auto runner = [&](const QString &, const QStringList &arguments, int, int) {
            ProcessResult result;
            result.started = true;
            result.exit_code = 0;
            if (arguments.front() == QStringLiteral("ls")) {
                result.std_out = installedJson;
            } else {
                ++outdatedCalls;
                result.std_out = QStringLiteral(
                    "{\"uv\":{\"name\":\"uv\",\"requested\":\"latest\",\"current\":\"0.13.0\","
                    "\"latest\":\"0.14.0\",\"source\":{\"type\":\"mise.toml\","
                    "\"path\":\"/fixture/config.toml\"}}}");
            }
            return result;
        };
        MiseAdapter adapter(runner, 5000, 1024 * 1024, {QStringLiteral("uv")});
        ecosystem::core::SnapshotInputs inputs;
        inputs.capture_id = "mise-multi-version";
        inputs.generation = 1;
        const auto installed = adapter.discover_instances(inputs);
        check(installed.instances.size() == 2, "both installed versions discovered");
        check(installed.instances[1].identity.channel == "latest"
              && !installed.instances[1].identity.origin.empty(),
              "older installed version inherits the tool configuration");
        inputs.instances = installed.instances;
        authorizeMiseInputs(inputs);
        const auto result = adapter.discover_candidates(inputs);
        check(outdatedCalls == 1, "a multi-version tool is queried once");
        check(result.candidates.size() == 2, "every installed version receives the candidate");
        for (const auto &candidate : result.candidates)
            check(candidate.version.descriptor.raw == "0.14.0",
                  "candidate version is the tool latest");
        check(result.update_checks.empty(), "candidate results do not add unavailable checks");
    }

    // 11b. An absent tool selection is not queried.
    {
        int outdatedCalls = 0;
        auto runner = [&](const QString &, const QStringList &arguments, int, int) {
            ProcessResult result;
            result.started = true;
            result.exit_code = 0;
            if (arguments.front() == QStringLiteral("ls"))
                result.std_out = QStringLiteral("{\"uv\":[]}");
            else
                ++outdatedCalls;
            return result;
        };
        MiseAdapter adapter(runner, 5000, 1024 * 1024, {QStringLiteral("uv")});
        ecosystem::core::SnapshotInputs inputs;
        inputs.capture_id = "mise-selection";
        inputs.generation = 1;
        const auto installed = adapter.discover_instances(inputs);
        inputs.instances = installed.instances;
        authorizeMiseInputs(inputs);
        const auto result = adapter.discover_candidates(inputs);
        check(result.state == ecosystem::core::SnapshotState::partial,
              "absent selection is partial");
        check(outdatedCalls == 0, "absent selection is not queried");
        check(result.candidates.empty(), "absent selection has no candidate");
    }

    // 12. Cancellation is checked before starting a selected request.
    {
        const QString installedJson = QStringLiteral(
            "{\"uv\":[{\"version\":\"0.13.0\",\"requested_version\":\"latest\","
            "\"install_path\":\"/fixture/mise/uv/0.13.0\","
            "\"source\":{\"type\":\"mise.toml\",\"path\":\"/fixture/config.toml\"}}]}");
        int outdatedCalls = 0;
        auto runner = [&](const QString &, const QStringList &arguments, int, int) {
            ProcessResult result;
            result.started = true;
            result.exit_code = 0;
            if (arguments.front() == QStringLiteral("ls"))
                result.std_out = installedJson;
            else
                ++outdatedCalls;
            return result;
        };
        MiseAdapter adapter(runner, 5000, 1024 * 1024, {QStringLiteral("uv")});
        ecosystem::core::SnapshotInputs inputs;
        inputs.capture_id = "mise-cancelled";
        inputs.generation = 1;
        const auto installed = adapter.discover_instances(inputs);
        inputs.instances = installed.instances;
        authorizeMiseInputs(inputs);
        inputs.cancellation_token = std::make_shared<ecosystem::core::ScanCancellationToken>();
        inputs.cancellation_token->cancel();
        const auto result = adapter.discover_candidates(inputs);
        check(outdatedCalls == 0, "cancelled query does not start mise outdated");
        check(result.update_checks.size() == 1
                  && result.update_checks.front().status
                      == ecosystem::core::UpdateCheckStatus::cancelled
                  && result.update_checks.front().reason
                      == ecosystem::core::UpdateCheckReason::cancelled
                  && !result.update_checks.front().request_attempted,
              "cancelled query has explicit reason and no attempted request");
    }

    // 13. Process timeout and CLI failure stay unavailable and retain attempt state.
    {
        const QString installedJson = QStringLiteral(
            "{\"uv\":[{\"version\":\"0.13.0\",\"requested_version\":\"latest\","
            "\"install_path\":\"/fixture/mise/uv/0.13.0\","
            "\"source\":{\"type\":\"mise.toml\",\"path\":\"/fixture/config.toml\"}}]}");
        for (const bool timeout : {false, true}) {
            auto runner = [&](const QString &, const QStringList &arguments, int, int) {
                ProcessResult result;
                result.started = true;
                result.exit_code = timeout ? -1 : 1;
                if (arguments.front() == QStringLiteral("ls")) {
                    result.exit_code = 0;
                    result.std_out = installedJson;
                } else {
                    result.timed_out = timeout;
                    result.std_err = timeout ? QStringLiteral("timeout")
                                             : QStringLiteral("mise failed");
                }
                return result;
            };
            MiseAdapter adapter(runner, 5000, 1024 * 1024, {QStringLiteral("uv")});
            ecosystem::core::SnapshotInputs inputs;
            inputs.capture_id = "mise-process-failure";
            inputs.generation = 1;
            const auto installed = adapter.discover_instances(inputs);
            inputs.instances = installed.instances;
            authorizeMiseInputs(inputs);
            const auto result = adapter.discover_candidates(inputs);
            check(result.state == ecosystem::core::SnapshotState::partial
                      && result.update_checks.size() == 1
                      && result.update_checks.front().status
                          == ecosystem::core::UpdateCheckStatus::unavailable
                      && result.update_checks.front().request_attempted,
                  "process timeout/CLI error is unavailable after a started command");
            check(result.candidates.empty(), "process failure does not invent a candidate");
        }
    }

    std::cout << "mise adapter tests passed\n";
    return 0;
}
