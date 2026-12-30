#include "npm_global_adapter.hpp"

#include "cli_path.hpp"

#include "core_model.hpp"

#include "version_id.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QEventLoop>
#include <QJsonDocument>
#include <QJsonObject>
#include <QJsonValue>
#include <QNetworkAccessManager>
#include <QNetworkProxy>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <cctype>
#include <limits>
#include <map>
#include <set>
#include <sstream>
#include <string>
#include <utility>
#include <vector>
#include <unistd.h>

namespace ecosystem::inventory::npm_global {
namespace {

const QStringList npmLsArguments{
    QStringLiteral("ls"),
    QStringLiteral("--global"),
    QStringLiteral("--depth=0"),
    QStringLiteral("--json"),
    QStringLiteral("--offline"),
    QStringLiteral("--logs-max=0"),
    QStringLiteral("--loglevel=silent")
};

const QStringList npmRootArguments{
    QStringLiteral("root"),
    QStringLiteral("--global"),
    QStringLiteral("--offline"),
    QStringLiteral("--logs-max=0"),
    QStringLiteral("--loglevel=silent")
};

std::string string_field(const QJsonObject &object, const QString &field)
{
    const QJsonValue value = object.value(field);
    return value.isString() ? value.toString().toStdString() : std::string{};
}

std::string trimmed(std::string value)
{
    const auto first = value.find_first_not_of(" \t\r\n");
    if (first == std::string::npos) {
        return {};
    }
    const auto last = value.find_last_not_of(" \t\r\n");
    return value.substr(first, last - first + 1);
}

std::string npm_install_scope(const std::string &root)
{
    const QFileInfo rootInfo(QString::fromStdString(root));
    if (!rootInfo.exists() || !rootInfo.isDir() || rootInfo.isSymLink())
        return "unknown";

    const uint ownerId = rootInfo.ownerId();
    if (ownerId == std::numeric_limits<uint>::max()
        || ownerId == static_cast<uint>(-2)
        || ownerId != static_cast<uint>(::geteuid()))
        return "unknown";

    return "user";
}

struct ResolvedSource {
    std::string stable_origin;
    std::string source_uri;
};

QUrl sanitized_url(QUrl url)
{
    url.setUserName(QString());
    url.setPassword(QString());
    url.setQuery(QString());
    url.setFragment(QString());
    return url;
}

ResolvedSource resolved_source(const std::string &resolved,
                               const std::string &package_name)
{
    const QString value = QString::fromStdString(resolved).trimmed();
    if (value.isEmpty())
        return {};

    const QUrl url(value);
    if (!url.isValid() || url.scheme().isEmpty())
        return {};
    const QUrl safeUrl = sanitized_url(url);
    const std::string sourceUri = safeUrl.toString(QUrl::FullyEncoded).toStdString();

    if (url.scheme() == QStringLiteral("file") && url.isLocalFile()) {
        const QFileInfo file(url.toLocalFile());
        const QString directory = file.absolutePath();
        return {QUrl::fromLocalFile(directory).toString(QUrl::FullyEncoded).toStdString(),
                sourceUri};
    }

    if (url.host().isEmpty())
        return {{}, sourceUri};

    // Keep a registry's path prefix, but strip the package/version-specific
    // tarball suffix so the installation identity does not change on upgrade.
    if (url.scheme() == QStringLiteral("http") || url.scheme() == QStringLiteral("https")) {
        const QString decodedPath = url.path(QUrl::FullyDecoded);
        const QString packageSuffix = QStringLiteral("/")
            + QString::fromStdString(package_name) + QStringLiteral("/-/");
        const qsizetype suffixAt = decodedPath.lastIndexOf(packageSuffix);
        if (suffixAt < 0 || suffixAt + packageSuffix.size() >= decodedPath.size())
            return {{}, sourceUri};

        QUrl registry = safeUrl;
        registry.setPath(decodedPath.left(suffixAt));
        return {registry.toString(QUrl::FullyEncoded).toStdString(), sourceUri};
    }

    // Git sources are stable at repository URL granularity; refs and secrets
    // in the query or fragment were removed by sanitized_url().
    if (url.scheme().startsWith(QStringLiteral("git+")))
        return {safeUrl.toString(QUrl::FullyEncoded).toStdString(), sourceUri};

    return {{}, sourceUri};
}

std::optional<QString> scoped_registry_key(const std::string &package_name)
{
    if (package_name.empty() || package_name.front() != '@')
        return QString{};
    const std::size_t slash = package_name.find('/');
    if (slash <= 1 || slash + 1 >= package_name.size()
        || package_name.find('/', slash + 1) != std::string::npos)
        return std::nullopt;
    return QString::fromStdString(package_name.substr(0, slash) + ":registry");
}

struct RegistryConfigValue {
    enum class State { found, unset, unavailable, unsafe } state = State::unavailable;
    QString uri;
};

RegistryConfigValue parse_registry_config(const ProcessResult &process)
{
    if (!process.started || process.timed_out || process.output_truncated
        || process.exit_code != 0)
        return {};

    const QString value = QString::fromStdString(trimmed(process.std_out.toStdString()));
    if (value.isEmpty() || value.compare(QStringLiteral("undefined"), Qt::CaseInsensitive) == 0
        || value.compare(QStringLiteral("null"), Qt::CaseInsensitive) == 0)
        return {RegistryConfigValue::State::unset, {}};

    const QUrl url(value, QUrl::StrictMode);
    if (!url.isValid()
        || (url.scheme() != QStringLiteral("http") && url.scheme() != QStringLiteral("https"))
        || url.host().isEmpty() || !url.userName().isEmpty() || !url.password().isEmpty()
        || !url.query().isEmpty() || !url.fragment().isEmpty())
        return {RegistryConfigValue::State::unsafe, {}};

    return {RegistryConfigValue::State::found,
            sanitized_url(url).toString(QUrl::FullyEncoded)};
}

struct RegistrySelection {
    bool available = false;
    QString uri;
    std::string configuration_key;
    std::string error;
    RegistryAuditState failure_state = RegistryAuditState::unavailable;
};

RegistryConfigValue read_registry_config(const QString &key, const ProcessRunner &runner,
                                         int timeout_ms, int max_output_bytes,
                                         std::map<std::string, RegistryConfigValue> &cache)
{
    const std::string cacheKey = key.toStdString();
    const auto cached = cache.find(cacheKey);
    if (cached != cache.end())
        return cached->second;

    const QStringList arguments{
        QStringLiteral("config"), QStringLiteral("get"), key,
        QStringLiteral("--logs-max=0"), QStringLiteral("--loglevel=silent")
    };
    const ProcessResult process = runner(QStringLiteral("npm"), arguments,
                                         timeout_ms, max_output_bytes);
    const RegistryConfigValue value = parse_registry_config(process);
    cache.emplace(cacheKey, value);
    return value;
}

RegistrySelection current_registry_for(const std::string &packageName,
                                       const ProcessRunner &runner, int timeout_ms,
                                       int max_output_bytes,
                                       std::map<std::string, RegistryConfigValue> &cache)
{
    RegistrySelection selection;
    const auto scopeKey = scoped_registry_key(packageName);
    if (!scopeKey) {
        selection.error = "npm package scope is malformed; Registry configuration cannot be selected";
        selection.failure_state = RegistryAuditState::invalid_identity;
        return selection;
    }

    if (!scopeKey->isEmpty()) {
        const RegistryConfigValue scoped = read_registry_config(
            *scopeKey, runner, timeout_ms, max_output_bytes, cache);
        if (scoped.state == RegistryConfigValue::State::found) {
            selection.available = true;
            selection.uri = scoped.uri;
            selection.configuration_key = scopeKey->toStdString();
            return selection;
        }
        if (scoped.state == RegistryConfigValue::State::unsafe) {
            selection.error = "npm scoped Registry configuration is unsafe or contains credentials";
            selection.failure_state = RegistryAuditState::unsafe;
            return selection;
        }
        if (scoped.state == RegistryConfigValue::State::unavailable) {
            selection.error = "npm scoped Registry configuration could not be queried";
            return selection;
        }
    }

    const RegistryConfigValue configuredDefault = read_registry_config(
        QStringLiteral("registry"), runner, timeout_ms, max_output_bytes, cache);
    selection.configuration_key = "registry";
    if (configuredDefault.state == RegistryConfigValue::State::found) {
        selection.available = true;
        selection.uri = configuredDefault.uri;
    } else if (configuredDefault.state == RegistryConfigValue::State::unsafe) {
        selection.error = "npm default Registry configuration is unsafe or contains credentials";
        selection.failure_state = RegistryAuditState::unsafe;
    } else if (configuredDefault.state == RegistryConfigValue::State::unset) {
        selection.error = "npm default Registry configuration is not set";
    } else {
        selection.error = "npm default Registry configuration could not be queried";
    }
    return selection;
}

RegistryAuditState classify_registry(const QUrl &url)
{
    const QString path = url.path();
    if (url.scheme() == QStringLiteral("https")
        && url.host().compare(QStringLiteral("registry.npmjs.org"), Qt::CaseInsensitive) == 0
        && url.port(-1) == -1 && (path.isEmpty() || path == QStringLiteral("/")))
        return RegistryAuditState::public_registry;
    return RegistryAuditState::custom_registry;
}

version_id_001::VersionDescriptor npm_version_descriptor(const std::string &raw)
{
    version_id_001::VersionDescriptor descriptor;
    descriptor.manager = "npm";
    descriptor.raw = raw;
    descriptor.scheme = version_id_001::VersionScheme::semver;
    if (version_id_001::parseVersion(descriptor).status != version_id_001::ParseStatus::valid)
        descriptor.scheme = version_id_001::VersionScheme::opaque;
    return descriptor;
}

ProcessResult run_process(const QString &program, const QStringList &arguments,
                          int timeout_ms, int max_output_bytes)
{
    ProcessResult result;
    if (timeout_ms <= 0 || max_output_bytes <= 0) {
        result.std_err = QStringLiteral("timeout and output limit must be positive");
        return result;
    }

    QProcess process;
    process.setProgram(program);
    process.setArguments(arguments);
    process.setProcessChannelMode(QProcess::SeparateChannels);
    QProcessEnvironment environment = QProcessEnvironment::systemEnvironment();
    environment.insert(QStringLiteral("LC_ALL"), QStringLiteral("C.UTF-8"));
    process.setProcessEnvironment(environment);

    QElapsedTimer timer;
    timer.start();
    process.start();
    if (!process.waitForStarted(std::min(timeout_ms, 5000))) {
        result.std_err = process.errorString();
        return result;
    }
    result.started = true;

    QByteArray stdout_output;
    QByteArray stderr_output;
    bool outputLimitReached = false;
    const auto drainOutput = [&] {
        const QByteArray stdout_chunk = process.readAllStandardOutput();
        const QByteArray stderr_chunk = process.readAllStandardError();

        qsizetype remaining = max_output_bytes - stdout_output.size() - stderr_output.size();
        if (remaining < 0)
            remaining = 0;

        if (stdout_chunk.size() > remaining) {
            if (remaining > 0)
                stdout_output.append(stdout_chunk.constData(), remaining);
            outputLimitReached = true;
            remaining = 0;
        } else {
            stdout_output.append(stdout_chunk);
            remaining -= stdout_chunk.size();
        }

        if (stderr_chunk.size() > remaining) {
            if (remaining > 0)
                stderr_output.append(stderr_chunk.constData(), remaining);
            if (!stderr_chunk.isEmpty())
                outputLimitReached = true;
        } else {
            stderr_output.append(stderr_chunk);
        }
    };

    while (process.state() != QProcess::NotRunning) {
        drainOutput();
        if (outputLimitReached) {
            process.kill();
            process.waitForFinished(1000);
            drainOutput();
            result.output_truncated = true;
            break;
        }

        const int remainingMs = timeout_ms - static_cast<int>(timer.elapsed());
        if (remainingMs <= 0) {
            process.kill();
            process.waitForFinished(1000);
            drainOutput();
            result.timed_out = true;
            break;
        }
        process.waitForReadyRead(std::min(remainingMs, 50));
    }
    drainOutput();

    result.exit_code = process.exitCode();
    result.std_out = QString::fromUtf8(stdout_output);
    result.std_err = QString::fromUtf8(stderr_output);
    if (process.exitStatus() == QProcess::CrashExit && result.std_err.isEmpty())
        result.std_err = QStringLiteral("npm process crashed");
    return result;
}

QUrl registry_package_url(const QUrl &registry, const std::string &package_name)
{
    QByteArray encoded = registry.toEncoded(QUrl::FullyEncoded);
    if (!encoded.endsWith('/'))
        encoded.append('/');
    encoded += QUrl::toPercentEncoding(QString::fromStdString(package_name), QByteArray("@"));
    return QUrl::fromEncoded(encoded, QUrl::StrictMode);
}

RegistryFetchResult fetch_registry_packument(const QUrl &url, int timeout_ms,
                                             int max_output_bytes)
{
    RegistryFetchResult result;
    QNetworkAccessManager manager;
    manager.setProxy(QNetworkProxy(QNetworkProxy::NoProxy));

    QNetworkRequest request(url);
    request.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                         QNetworkRequest::ManualRedirectPolicy);
    request.setAttribute(QNetworkRequest::AuthenticationReuseAttribute,
                         QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieLoadControlAttribute,
                         QNetworkRequest::Manual);
    request.setAttribute(QNetworkRequest::CookieSaveControlAttribute,
                         QNetworkRequest::Manual);
    request.setRawHeader("Accept", "application/vnd.npm.install-v1+json, application/json");

    QNetworkReply *reply = manager.get(request);
    QByteArray body;
    QEventLoop loop;
    QTimer timer;
    timer.setSingleShot(true);
    QObject::connect(reply, &QNetworkReply::readyRead, &loop, [&] {
        body += reply->readAll();
        if (body.size() > max_output_bytes) {
            result.output_truncated = true;
            reply->abort();
        }
    });
    QObject::connect(reply, &QNetworkReply::finished, &loop, &QEventLoop::quit);
    QObject::connect(&timer, &QTimer::timeout, &loop, [&] {
        result.timed_out = true;
        reply->abort();
    });
    timer.start(timeout_ms);
    loop.exec();
    timer.stop();
    body += reply->readAll();
    if (body.size() > max_output_bytes)
        result.output_truncated = true;
    result.http_status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const qint64 receivedAt = QDateTime::currentDateTimeUtc().toSecsSinceEpoch();
    const auto retryAtFromHeader = [receivedAt](const QByteArray &header)
        -> std::optional<std::int64_t> {
        const QByteArray value = header.trimmed();
        if (value.isEmpty())
            return std::nullopt;
        bool numeric = true;
        for (const char character : value) {
            if (character < '0' || character > '9') {
                numeric = false;
                break;
            }
        }
        if (numeric) {
            bool parsed = false;
            const qint64 delta = value.toLongLong(&parsed, 10);
            if (!parsed || delta < 0
                || receivedAt > std::numeric_limits<qint64>::max() - delta)
                return std::nullopt;
            return receivedAt + delta;
        }
        const QDateTime date = QDateTime::fromString(QString::fromLatin1(value),
                                                     Qt::RFC2822Date);
        if (!date.isValid())
            return std::nullopt;
        return date.toUTC().toSecsSinceEpoch();
    };
    const auto relativeResetFromHeader = [receivedAt](const QByteArray &header)
        -> std::optional<std::int64_t> {
        const QByteArray value = header.trimmed();
        if (value.isEmpty())
            return std::nullopt;
        bool parsed = false;
        const qint64 delta = value.toLongLong(&parsed, 10);
        if (!parsed || delta < 0
            || receivedAt > std::numeric_limits<qint64>::max() - delta)
            return std::nullopt;
        return receivedAt + delta;
    };
    const auto epochResetFromHeader = [](const QByteArray &header)
        -> std::optional<std::int64_t> {
        const QByteArray value = header.trimmed();
        if (value.isEmpty())
            return std::nullopt;
        bool parsed = false;
        const qint64 epoch = value.toLongLong(&parsed, 10);
        if (!parsed || epoch < 0)
            return std::nullopt;
        return epoch;
    };
    std::optional<std::int64_t> nextAllowed;
    const auto includeLaterTime = [&nextAllowed](
            const std::optional<std::int64_t> &candidate) {
        if (candidate && (!nextAllowed || *candidate > *nextAllowed))
            nextAllowed = candidate;
    };
    includeLaterTime(retryAtFromHeader(reply->rawHeader("Retry-After")));
    // RFC RateLimit-Reset is a relative number of seconds; the legacy
    // X-RateLimit-Reset commonly carries a Unix epoch timestamp.
    includeLaterTime(relativeResetFromHeader(reply->rawHeader("RateLimit-Reset")));
    includeLaterTime(epochResetFromHeader(reply->rawHeader("X-RateLimit-Reset")));
    const QByteArray remaining = reply->rawHeader("RateLimit-Remaining").trimmed();
    const QByteArray legacyRemaining = reply->rawHeader("X-RateLimit-Remaining").trimmed();
    bool remainingParsed = false;
    const qint64 remainingValue = !remaining.isEmpty()
        ? remaining.toLongLong(&remainingParsed, 10) : -1;
    bool legacyRemainingParsed = false;
    const qint64 legacyRemainingValue = !legacyRemaining.isEmpty()
        ? legacyRemaining.toLongLong(&legacyRemainingParsed, 10) : -1;
    const bool quotaExhausted = (remainingParsed && remainingValue == 0)
        || (legacyRemainingParsed && legacyRemainingValue == 0);
    result.rate_limited = result.http_status == 403 || result.http_status == 429
        || quotaExhausted || nextAllowed.has_value();
    result.retry_after_known = nextAllowed.has_value();
    result.retry_after_epoch_seconds = nextAllowed.value_or(0);
    result.body = QString::fromUtf8(body);
    if (result.http_status == 0 && !result.timed_out && !result.output_truncated)
        result.error = QStringLiteral("Registry request failed before receiving an HTTP response");
    delete reply;
    return result;
}

} // namespace

ProcessResult NpmGlobalAdapter::run_npm_ls(int timeout_ms, int max_output_bytes)
{
    return run_process(QStringLiteral("npm"), npmLsArguments, timeout_ms, max_output_bytes);
}

ProcessResult NpmGlobalAdapter::run_npm_root(int timeout_ms, int max_output_bytes)
{
    return run_process(QStringLiteral("npm"), npmRootArguments, timeout_ms, max_output_bytes);
}

NpmGlobalAdapter::NpmGlobalAdapter(ProcessRunner runner, int timeout_ms, int max_output_bytes,
                                   RegistryFetcher registry_fetcher)
    : runner_(runner ? std::move(runner) : ProcessRunner(
          [](const QString &program, const QStringList &arguments, int timeout, int outputLimit) {
              if (!arguments.isEmpty() && arguments.front() == QStringLiteral("ls"))
                  return run_npm_ls(timeout, outputLimit);
              if (!arguments.isEmpty() && arguments.front() == QStringLiteral("root"))
                  return run_npm_root(timeout, outputLimit);
              return run_process(program, arguments, timeout, outputLimit);
          })),
      registry_fetcher_(registry_fetcher ? std::move(registry_fetcher)
                                        : RegistryFetcher(fetch_registry_packument)),
      timeout_ms_(std::clamp(timeout_ms, 1, 30000)),
      max_output_bytes_(std::clamp(max_output_bytes, 1, 16 * 1024 * 1024))
{
}

NpmGlobalAdapter::NpmGlobalAdapter(std::string json_text)
    : json_text_(std::move(json_text)), fixture_mode_(true)
{
}

NpmGlobalAdapter::NpmGlobalAdapter(std::string json_text, std::string global_prefix)
    : json_text_(std::move(json_text)), global_prefix_(std::move(global_prefix)), fixture_mode_(true)
{
}

std::string NpmGlobalAdapter::source_id() const
{
    return "npm-global";
}

std::string NpmGlobalAdapter::source_fingerprint(
    const std::string &instance_id, const std::string &package_id,
    const std::string &source_uri, const std::string &channel,
    ecosystem::core::UpdateSourceEvidenceBasis basis,
    const std::string &configuration_key)
{
    const auto basisName = [basis] {
        switch (basis) {
        case ecosystem::core::UpdateSourceEvidenceBasis::install_metadata:
            return std::string("install_metadata");
        case ecosystem::core::UpdateSourceEvidenceBasis::current_manager_configuration:
            return std::string("current_manager_configuration");
        default:
            return std::string("unsupported");
        }
    }();

    QByteArray payload;
    const auto append = [&payload](const std::string &field) {
        const QByteArray bytes = QByteArray::fromStdString(field);
        payload += QByteArray::number(bytes.size());
        payload += ':';
        payload += bytes;
        payload += ';';
    };
    append("cosmos-npm-query-source-v1");
    append("npm-global");
    append(instance_id);
    append(package_id);
    append(source_uri);
    append(channel);
    append("npm.view.dist-tags");
    append(basisName);
    append(configuration_key);
    return "sha256:" + QCryptographicHash::hash(payload, QCryptographicHash::Sha256)
                              .toHex().toStdString();
}

ecosystem::core::ScanSnapshot NpmGlobalAdapter::discover_instances(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;
    result.cancellation_token = snapshot_inputs.cancellation_token;

    std::string json_text;
    std::string forced_prefix;

    if (fixture_mode_) {
        json_text = json_text_;
        forced_prefix = global_prefix_;
    } else {
        const ProcessResult ls_process = runner_(QStringLiteral("npm"), npmLsArguments,
                                                timeout_ms_, max_output_bytes_);
        const auto addError = [&](ecosystem::core::SourceOperation operation,
                                  ecosystem::core::SourceErrorCode code,
                                  const std::string &message, bool retryable) {
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back({result.source_id, operation, code, message, retryable});
        };

        if (!ls_process.started) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::unavailable,
                     "npm ls did not start: " + ls_process.std_err.toStdString(), true);
            return result;
        }
        if (ls_process.timed_out) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::unavailable,
                     "npm ls timed out", true);
            return result;
        }
        if (ls_process.output_truncated) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::malformed_data,
                     "npm ls output exceeded the configured byte limit", false);
            return result;
        }

        json_text = ls_process.std_out.toStdString();
        const bool nonzero_exit = ls_process.exit_code != 0;
        if (nonzero_exit) {
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back({result.source_id,
                                    ecosystem::core::SourceOperation::discover_instances,
                                    ecosystem::core::SourceErrorCode::unavailable,
                                    "npm ls exited with code " + std::to_string(ls_process.exit_code),
                                    true});
        }

        QJsonParseError probe_error;
        const QJsonDocument probe = QJsonDocument::fromJson(
            QByteArray(json_text.data(), static_cast<int>(json_text.size())), &probe_error);
        if (probe_error.error != QJsonParseError::NoError || !probe.isObject()) {
            addError(ecosystem::core::SourceOperation::parse,
                     ecosystem::core::SourceErrorCode::malformed_data,
                     "npm ls JSON output must be an object", false);
            return result;
        }

        const QJsonValue dependencies_value = probe.object().value(QStringLiteral("dependencies"));
        if (dependencies_value.isUndefined() || dependencies_value.isNull()) {
            addError(ecosystem::core::SourceOperation::parse,
                     ecosystem::core::SourceErrorCode::malformed_data,
                     "npm ls output is missing the dependencies object", false);
            return result;
        }
        if (!dependencies_value.isObject()) {
            addError(ecosystem::core::SourceOperation::parse,
                     ecosystem::core::SourceErrorCode::malformed_data,
                     "npm ls 'dependencies' field must be an object", false);
            return result;
        }

        const ProcessResult root_process = runner_(QStringLiteral("npm"), npmRootArguments,
                                                 timeout_ms_, max_output_bytes_);
        if (!root_process.started) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::unavailable,
                     "npm root --global did not start: " + root_process.std_err.toStdString(), true);
            return result;
        }
        if (root_process.timed_out) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::unavailable,
                     "npm root --global timed out", true);
            return result;
        }
        if (root_process.output_truncated) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::malformed_data,
                     "npm root --global output exceeded the configured byte limit", false);
            return result;
        }
        if (root_process.exit_code != 0) {
            addError(ecosystem::core::SourceOperation::discover_instances,
                     ecosystem::core::SourceErrorCode::unavailable,
                     "npm root --global exited with code " + std::to_string(root_process.exit_code),
                     true);
            return result;
        }
        forced_prefix = trimmed(root_process.std_out.toStdString());
    }

    QJsonParseError parse_error;
    const QJsonDocument document = QJsonDocument::fromJson(
        QByteArray(json_text.data(), static_cast<int>(json_text.size())), &parse_error);
    if (parse_error.error != QJsonParseError::NoError || !document.isObject()) {
        ecosystem::core::SourceError error;
        error.source_id = source_id();
        error.operation = ecosystem::core::SourceOperation::parse;
        error.code = ecosystem::core::SourceErrorCode::malformed_data;
        error.message = "npm ls JSON output must be an object";
        error.retryable = false;
        result.state = ecosystem::core::SnapshotState::partial;
        result.errors.push_back(std::move(error));
        return result;
    }

    const QJsonObject root = document.object();

    std::string prefix = trimmed(forced_prefix);
    const QJsonValue dependencies_value = root.value(QStringLiteral("dependencies"));
    if (dependencies_value.isUndefined() || dependencies_value.isNull()) {
        ecosystem::core::SourceError error;
        error.source_id = source_id();
        error.operation = ecosystem::core::SourceOperation::parse;
        error.code = ecosystem::core::SourceErrorCode::malformed_data;
        error.message = "npm ls output is missing the dependencies object";
        error.retryable = false;
        result.state = ecosystem::core::SnapshotState::partial;
        result.errors.push_back(std::move(error));
        return result;
    }
    if (!dependencies_value.isObject()) {
        ecosystem::core::SourceError error;
        error.source_id = source_id();
        error.operation = ecosystem::core::SourceOperation::parse;
        error.code = ecosystem::core::SourceErrorCode::malformed_data;
        error.message = "npm ls 'dependencies' field must be an object";
        error.retryable = false;
        result.state = ecosystem::core::SnapshotState::partial;
        result.errors.push_back(std::move(error));
        return result;
    }

    const QJsonObject dependencies = dependencies_value.toObject();
    for (auto it = dependencies.begin(); it != dependencies.end(); ++it) {
        const std::string package_name = it.key().toStdString();
        const QJsonValue record_value = it.value();
        if (!record_value.isObject()) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::malformed_data;
            error.message = "npm ls record for '" + package_name + "' must be an object";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }

        const QJsonObject record = record_value.toObject();
        const std::string version = string_field(record, QStringLiteral("version"));
        if (package_name.empty() || version.empty()) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::invalid_identity;
            error.message = "npm global record requires package name and version";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }

        if (prefix.empty()) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::invalid_identity;
            error.message = "npm root --global did not report an installation root";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }

        const ResolvedSource source = resolved_source(
            string_field(record, QStringLiteral("resolved")), package_name);
        ecosystem::core::InstanceIdentity identity;
        identity.manager = "npm";
        // npm root --global gives the active prefix. Treat it as user scope
        // only when the resolved installation directory is owned by the
        // effective user running this read-only discovery; all other cases
        // remain unknown rather than assuming a user or system prefix.
        identity.scope = npm_install_scope(prefix);
        identity.install_root = prefix;
        identity.package_id = package_name;
        identity.channel = "";
        identity.qualifier = "";
        identity.architecture = "";
        identity.branch = "";
        identity.origin = source.stable_origin;
        const auto identity_result = ecosystem::core::make_install_instance_id(identity);
        if (!identity_result.id) {
            ecosystem::core::SourceError error;
            error.source_id = source_id();
            error.operation = ecosystem::core::SourceOperation::parse;
            error.code = ecosystem::core::SourceErrorCode::invalid_identity;
            error.message = "npm global record for '" + package_name + "' produced invalid identity";
            error.retryable = false;
            result.state = ecosystem::core::SnapshotState::partial;
            result.errors.push_back(std::move(error));
            continue;
        }

        ecosystem::core::InstalledInstance instance;
        instance.software_id.value = package_name;
        instance.instance_id = *identity_result.id;
        instance.version.descriptor = npm_version_descriptor(version);
        instance.trust_source = ecosystem::core::TrustSource::unknown;
        instance.risk = source.stable_origin.empty()
            ? ecosystem::core::UpdateRisk::unknown
            : classify_registry(QUrl(QString::fromStdString(source.stable_origin)))
                    == RegistryAuditState::public_registry
                ? ecosystem::core::UpdateRisk::low
                : ecosystem::core::UpdateRisk::medium;
        instance.identity = identity;
        instance.source_revision = string_field(record, QStringLiteral("integrity"));
        instance.source_uri = source.source_uri;
        if (!fixture_mode_) {
            const ecosystem::core::NodeExecutableMetadata executableMetadata =
                ecosystem::core::read_node_executable_metadata(
                    QString::fromStdString(identity.install_root),
                    QString::fromStdString(package_name));
            instance.executable_metadata_state = executableMetadata.state;
            instance.executable_metadata_detail = executableMetadata.detail.toStdString();
            instance.executable_commands = executableMetadata.commands;
        }
        if (!source.source_uri.empty()) {
            instance.historical_source.state =
                ecosystem::core::InstallSourceEvidenceState::manager_metadata_observed;
            instance.historical_source.source_name = source.stable_origin;
            instance.historical_source.source_uri = source.source_uri;
        }
        result.instances.push_back(std::move(instance));
    }

    if (!result.errors.empty()) {
        result.state = ecosystem::core::SnapshotState::partial;
    }
    return result;
}

std::vector<RegistryAudit> NpmGlobalAdapter::audit_current_sources(
    const std::vector<ecosystem::core::InstalledInstance> &instances) const
{
    std::vector<RegistryAudit> result;
    result.reserve(instances.size());
    std::map<std::string, RegistryConfigValue> registryConfigCache;

    for (const auto &instance : instances) {
        if (instance.identity.manager != "npm")
            continue;

        RegistryAudit audit;
        audit.instance_id = instance.instance_id;
        audit.source_evidence.installation_scope = instance.identity.scope;
        audit.source_evidence.installation_root = instance.identity.install_root;
        if (instance.instance_id.value.empty() || instance.identity.package_id.empty()) {
            audit.state = RegistryAuditState::invalid_identity;
            audit.reason = "npm package instance identity is incomplete";
            result.push_back(std::move(audit));
            continue;
        }

        QString registryValue = QString::fromStdString(instance.identity.origin);
        if (instance.identity.origin.empty()) {
            const RegistrySelection selection = current_registry_for(
                instance.identity.package_id, runner_, timeout_ms_, max_output_bytes_,
                registryConfigCache);
            if (!selection.available) {
                audit.state = selection.failure_state;
                audit.reason = selection.error;
                audit.source_evidence.basis =
                    ecosystem::core::UpdateSourceEvidenceBasis::current_manager_configuration;
                audit.source_evidence.configuration_key = selection.configuration_key;
                result.push_back(std::move(audit));
                continue;
            }
            registryValue = selection.uri;
            audit.source_evidence.basis =
                ecosystem::core::UpdateSourceEvidenceBasis::current_manager_configuration;
            audit.source_evidence.configuration_key = selection.configuration_key;
        } else {
            audit.source_evidence.basis = ecosystem::core::UpdateSourceEvidenceBasis::install_metadata;
        }

        const QUrl url(registryValue, QUrl::StrictMode);
        const bool valid = url.isValid()
            && (url.scheme() == QStringLiteral("http")
                || url.scheme() == QStringLiteral("https"))
            && !url.host().isEmpty() && url.userName().isEmpty()
            && url.password().isEmpty() && url.query().isEmpty()
            && url.fragment().isEmpty();
        if (!valid) {
            audit.state = RegistryAuditState::unsafe;
            audit.reason = "Registry endpoint is unsafe or malformed; no remote query was made";
            result.push_back(std::move(audit));
            continue;
        }

        const QUrl safeUrl = sanitized_url(url);
        audit.state = classify_registry(safeUrl);
        audit.query_eligible = true;
        audit.source_evidence.source_name = safeUrl.host().toStdString();
        audit.source_evidence.source_uri = safeUrl.toString(QUrl::FullyEncoded).toStdString();
        audit.source_evidence.channel = instance.identity.channel.empty()
            ? std::string("latest") : instance.identity.channel;
        audit.source_fingerprint = source_fingerprint(
            instance.instance_id.value, instance.identity.package_id,
            audit.source_evidence.source_uri, audit.source_evidence.channel,
            audit.source_evidence.basis, audit.source_evidence.configuration_key);
        audit.reason = audit.state == RegistryAuditState::public_registry
            ? "safe public npm Registry selected; remote query still requires this instance's explicit authorization"
            : "custom npm Registry selected; review endpoint and authentication scope before authorizing this instance";
        result.push_back(std::move(audit));
    }
    return result;
}

ecosystem::core::ScanSnapshot NpmGlobalAdapter::discover_candidates(
    const ecosystem::core::SnapshotInputs &snapshot_inputs) const
{
    ecosystem::core::ScanSnapshot result;
    result.source_id = source_id();
    result.capture_id = snapshot_inputs.capture_id;
    result.generation = snapshot_inputs.generation;
    result.state = ecosystem::core::SnapshotState::complete;
    result.cancellation_token = snapshot_inputs.cancellation_token;

    const auto checkedAt = QDateTime::currentDateTimeUtc()
        .toString(Qt::ISODateWithMs).toStdString();
    const auto addError = [&](ecosystem::core::SourceErrorCode code,
                              const std::string &message, bool retryable) {
        result.state = ecosystem::core::SnapshotState::partial;
        result.errors.push_back({result.source_id,
                                ecosystem::core::SourceOperation::discover_candidates,
                                code, message, retryable});
    };
    const auto cancellationRequested = [&] {
        return result.cancellation_token && result.cancellation_token->is_cancelled();
    };
    const auto addCancelledCheck = [&](const ecosystem::core::InstalledInstance &instance) {
        ecosystem::core::UpdateCheckResult check{instance.instance_id,
            ecosystem::core::UpdateCheckStatus::cancelled, {}};
        check.reason = ecosystem::core::UpdateCheckReason::cancelled;
        check.detail = "检查已取消，未发起后续 Registry 请求";
        check.request_attempted = false;
        result.update_checks.push_back(std::move(check));
        result.cancelled = true;
        result.state = ecosystem::core::SnapshotState::partial;
    };

    constexpr std::string_view queryOperation = "npm.view.dist-tags";
    const auto addAuthorizationResult = [&](const ecosystem::core::InstalledInstance &instance,
                                            ecosystem::core::QueryAuthorizationState state,
                                            const std::string &detail) {
        result.query_authorizations.push_back({instance.instance_id, state,
                                               std::string(queryOperation), detail});
    };

    std::set<std::string> installedNpmIds;
    for (const auto &instance : snapshot_inputs.instances) {
        if (instance.identity.manager == "npm")
            installedNpmIds.insert(instance.instance_id.value);
    }
    std::map<std::string, const ecosystem::core::SourceQueryAuthorization *> authorizationById;
    bool invalidAuthorizationScope = false;
    for (const auto &authorization : snapshot_inputs.query_authorizations) {
        if (authorization.source_id != source_id()
            || authorization.instance_id.empty()
            || !installedNpmIds.contains(authorization.instance_id)
            || authorizationById.contains(authorization.instance_id)) {
            invalidAuthorizationScope = true;
            break;
        }
        authorizationById.emplace(authorization.instance_id, &authorization);
    }
    if (invalidAuthorizationScope) {
        addError(ecosystem::core::SourceErrorCode::invalid_identity,
                 "npm query authorization contains an unknown, duplicate, or foreign source instance; no Registry request was made",
                 false);
        for (const auto &instance : snapshot_inputs.instances) {
            if (instance.identity.manager == "npm") {
                addAuthorizationResult(instance,
                    ecosystem::core::QueryAuthorizationState::invalidated,
                    "authorization scope is invalid; no Registry request was made");
                ecosystem::core::UpdateCheckResult check{instance.instance_id,
                    ecosystem::core::UpdateCheckStatus::unavailable, {}};
                check.detail = "authorization scope is invalid; no Registry request was made";
                check.request_attempted = false;
                result.update_checks.push_back(std::move(check));
            }
        }
        result.state = ecosystem::core::SnapshotState::partial;
        return result;
    }

    std::map<std::string, RegistryConfigValue> registryConfigCache;
    struct ThrottleEvidence {
        bool time_known = false;
        std::int64_t until_epoch_seconds = 0;
    };
    std::map<std::string, ThrottleEvidence> throttledScopes;

    for (const auto &instance : snapshot_inputs.instances) {
        if (instance.identity.manager != "npm")
            continue;

        if (cancellationRequested()) {
            addCancelledCheck(instance);
            continue;
        }

        if (instance.instance_id.value.empty() || instance.identity.package_id.empty()) {
            addError(ecosystem::core::SourceErrorCode::invalid_identity,
                     "npm candidate check received an incomplete installed identity", false);
            if (!instance.instance_id.value.empty()) {
                addAuthorizationResult(instance,
                    ecosystem::core::QueryAuthorizationState::invalidated,
                    "installed npm identity is incomplete; no Registry request was made");
                ecosystem::core::UpdateCheckResult check{instance.instance_id,
                    ecosystem::core::UpdateCheckStatus::unavailable, {}};
                check.request_attempted = false;
                result.update_checks.push_back(std::move(check));
            }
            continue;
        }

        const auto authorizationIt = authorizationById.find(instance.instance_id.value);
        if (authorizationIt == authorizationById.end()) {
            addAuthorizationResult(instance,
                ecosystem::core::QueryAuthorizationState::not_granted,
                "this install instance has no read-only Registry query authorization");
            ecosystem::core::UpdateCheckResult check{instance.instance_id,
                ecosystem::core::UpdateCheckStatus::unavailable, {}};
            check.detail = "source is configured, but this install instance has not been authorized";
            check.request_attempted = false;
            result.update_checks.push_back(std::move(check));
            continue;
        }
        const auto &authorization = *authorizationIt->second;

        QString registryValue = QString::fromStdString(instance.identity.origin);
        std::string configurationKey;
        ecosystem::core::UpdateSourceEvidenceBasis evidenceBasis =
            ecosystem::core::UpdateSourceEvidenceBasis::install_metadata;
        if (instance.identity.origin.empty()) {
            const RegistrySelection selection = current_registry_for(
                instance.identity.package_id, runner_, timeout_ms_, max_output_bytes_,
                registryConfigCache);
            if (!selection.available) {
                addError(ecosystem::core::SourceErrorCode::unavailable,
                         selection.error.empty()
                             ? "npm current Registry configuration is unavailable"
                             : selection.error,
                         selection.failure_state == RegistryAuditState::unavailable);
                addAuthorizationResult(instance,
                    ecosystem::core::QueryAuthorizationState::invalidated,
                    "authorized Registry configuration is unavailable; no request was made");
                ecosystem::core::UpdateCheckResult check{instance.instance_id,
                    ecosystem::core::UpdateCheckStatus::unavailable, {}};
                check.detail = "authorized Registry configuration is unavailable; no request was made";
                check.request_attempted = false;
                result.update_checks.push_back(std::move(check));
                continue;
            }
            registryValue = selection.uri;
            configurationKey = selection.configuration_key;
            evidenceBasis = ecosystem::core::UpdateSourceEvidenceBasis::current_manager_configuration;
        }

        const QUrl registryUrl(registryValue, QUrl::StrictMode);
        const bool hasSafeRegistryOrigin = registryUrl.isValid()
            && (registryUrl.scheme() == QStringLiteral("http")
                || registryUrl.scheme() == QStringLiteral("https"))
            && !registryUrl.host().isEmpty()
            && registryUrl.userName().isEmpty()
            && registryUrl.password().isEmpty()
            && registryUrl.query().isEmpty()
            && registryUrl.fragment().isEmpty();
        // A Registry request needs a known HTTP origin. Only a missing install
        // origin may use current npm configuration; explicit Git/file or
        // malformed origins must never be silently redirected to another source.
        if (!hasSafeRegistryOrigin) {
            addError(ecosystem::core::SourceErrorCode::unavailable,
                     instance.identity.origin.empty()
                         ? "npm current Registry configuration is unsafe or malformed"
                         : "npm installation metadata has no safe HTTP Registry origin",
                     false);
            ecosystem::core::UpdateSourceEvidence evidence;
            evidence.source_uri = instance.source_uri;
            evidence.checked_at_utc = checkedAt;
            evidence.freshness = ecosystem::core::MetadataFreshness::unknown;
            evidence.basis = evidenceBasis;
            evidence.configuration_key = configurationKey;
            addAuthorizationResult(instance,
                ecosystem::core::QueryAuthorizationState::invalidated,
                "authorized Registry endpoint is no longer safe; no request was made");
            ecosystem::core::UpdateCheckResult check{instance.instance_id,
                ecosystem::core::UpdateCheckStatus::unavailable, evidence};
            check.detail = "authorized Registry endpoint is no longer safe; no request was made";
            check.request_attempted = false;
            result.update_checks.push_back(std::move(check));
            continue;
        }

        const std::string origin = registryUrl.toString(QUrl::FullyEncoded).toStdString();
        const std::string channel = instance.identity.channel.empty()
            ? std::string("latest") : instance.identity.channel;
        ecosystem::core::UpdateSourceEvidence evidence;
        evidence.source_name = registryUrl.host().toStdString();
        evidence.source_uri = origin;
        evidence.channel = channel;
        evidence.checked_at_utc = checkedAt;
        evidence.freshness = ecosystem::core::MetadataFreshness::unknown;
        evidence.basis = evidenceBasis;
        evidence.configuration_key = configurationKey;
        evidence.installation_scope = instance.identity.scope;
        evidence.installation_root = instance.identity.install_root;
        evidence.rate_limit_scope = origin;
        const std::string sourceFingerprint = source_fingerprint(
            instance.instance_id.value, instance.identity.package_id, origin,
            channel, evidenceBasis, configurationKey);

        const bool authorizationMatches = authorization.package_id == instance.identity.package_id
            && authorization.source_uri == origin
            && authorization.channel == channel
            && authorization.operation == queryOperation
            && authorization.source_fingerprint == sourceFingerprint;
        if (!authorizationMatches) {
            addAuthorizationResult(instance,
                ecosystem::core::QueryAuthorizationState::invalidated,
                "package, Registry, channel, configuration source, or operation fingerprint changed; no request was made");
            ecosystem::core::UpdateCheckResult check{instance.instance_id,
                ecosystem::core::UpdateCheckStatus::unavailable, evidence};
            check.detail = "package, Registry, channel, configuration source, or operation fingerprint changed; no request was made";
            check.request_attempted = false;
            result.update_checks.push_back(std::move(check));
            continue;
        }
        const QUrl requestUrl = registry_package_url(registryUrl, instance.identity.package_id);
        if (!requestUrl.isValid()) {
            addError(ecosystem::core::SourceErrorCode::invalid_identity,
                     "npm package identity could not be converted to a Registry request path", false);
            addAuthorizationResult(instance,
                ecosystem::core::QueryAuthorizationState::invalidated,
                "package request path is invalid; no Registry request was made");
            ecosystem::core::UpdateCheckResult check{instance.instance_id,
                ecosystem::core::UpdateCheckStatus::unavailable, evidence};
            check.detail = "package request path is invalid; no Registry request was made";
            check.request_attempted = false;
            result.update_checks.push_back(std::move(check));
            continue;
        }

        if (cancellationRequested()) {
            addCancelledCheck(instance);
            continue;
        }

        const auto blockedScope = throttledScopes.find(origin);
        if (blockedScope != throttledScopes.end()) {
            ecosystem::core::UpdateCheckResult check{instance.instance_id,
                ecosystem::core::UpdateCheckStatus::unavailable, evidence};
            check.detail = "同一 Registry 限流范围已推迟；本实例未发起后续请求。";
            check.request_attempted = false;
            check.rate_limited = true;
            check.rate_limit_time_known = blockedScope->second.time_known;
            check.rate_limit_until_epoch_seconds = blockedScope->second.until_epoch_seconds;
            check.rate_limit_scope = origin;
            result.update_checks.push_back(std::move(check));
            continue;
        }

        addAuthorizationResult(instance,
            ecosystem::core::QueryAuthorizationState::authorized,
            "exact instance, package, Registry URL, channel, source fingerprint, and read-only operation matched authorization");

        // Qt Network is pinned to the authorized URL, bypasses inherited
        // proxies and npmrc/auth state, and returns redirects without following.
        const RegistryFetchResult response = registry_fetcher_(requestUrl,
                                                               timeout_ms_,
                                                               max_output_bytes_);
        const bool explicitRateLimit = response.rate_limited
            || response.http_status == 403 || response.http_status == 429
            || response.retry_after_known;
        if (explicitRateLimit) {
            throttledScopes[origin] = {response.retry_after_known,
                response.retry_after_epoch_seconds};
        }
        if (response.timed_out || response.output_truncated
            || response.http_status < 200 || response.http_status >= 300) {
            const bool redirected = response.http_status >= 300 && response.http_status < 400;
            const std::string message = response.timed_out
                ? "npm Registry request timed out"
                : response.output_truncated
                    ? "npm Registry response exceeded the configured byte limit"
                    : redirected
                        ? "npm Registry redirect was rejected; the authorized endpoint was not changed"
                        : response.http_status == 0
                            ? "npm Registry request failed before receiving an HTTP response"
                            : "npm Registry returned HTTP status "
                                + std::to_string(response.http_status);
            addError(response.output_truncated
                         ? ecosystem::core::SourceErrorCode::malformed_data
                         : ecosystem::core::SourceErrorCode::unavailable,
                     message, !response.output_truncated);
            ecosystem::core::UpdateCheckResult check{instance.instance_id,
                ecosystem::core::UpdateCheckStatus::unavailable, evidence};
            check.detail = message;
            check.request_attempted = true;
            check.rate_limited = explicitRateLimit;
            check.rate_limit_time_known = response.retry_after_known;
            check.rate_limit_until_epoch_seconds = response.retry_after_epoch_seconds;
            check.rate_limit_scope = explicitRateLimit ? origin : std::string{};
            const int status = response.http_status;
            check.retryable = !response.output_truncated
                && (response.timed_out || (status == 0 && !response.error.isEmpty())
                    || status == 408 || status == 425 || status == 500
                    || status == 502 || status == 503 || status == 504
                    || (explicitRateLimit && response.retry_after_known));
            result.update_checks.push_back(std::move(check));
            continue;
        }

        QJsonParseError parse_error;
        const QJsonDocument document = QJsonDocument::fromJson(
            response.body.toUtf8(), &parse_error);
        if (parse_error.error != QJsonParseError::NoError || !document.isObject()) {
            const std::string message = "npm Registry packument JSON could not be parsed";
            addError(ecosystem::core::SourceErrorCode::malformed_data, message, false);
            ecosystem::core::UpdateCheckResult check{instance.instance_id,
                ecosystem::core::UpdateCheckStatus::unavailable, evidence};
            check.detail = message;
            check.request_attempted = true;
            result.update_checks.push_back(std::move(check));
            continue;
        }

        QJsonObject distTags;
        if (document.isObject()) {
            const QJsonObject object = document.object();
            const QJsonValue nestedTags = object.value(QStringLiteral("dist-tags"));
            distTags = nestedTags.isObject() ? nestedTags.toObject() : object;
        }
        const QJsonValue selectedTag = distTags.value(QString::fromStdString(channel));
        const std::string candidate_version = selectedTag.isString()
            ? trimmed(selectedTag.toString().toStdString()) : std::string{};

        if (candidate_version.empty()) {
            addError(ecosystem::core::SourceErrorCode::unavailable,
                     "npm registry does not publish the selected dist-tag", false);
            result.update_checks.push_back({instance.instance_id,
                ecosystem::core::UpdateCheckStatus::unavailable, evidence});
            continue;
        }

        const auto candidateVersion = npm_version_descriptor(candidate_version);
        const auto comparison = version_id_001::compareVersions(
            instance.version.descriptor, candidateVersion);
        if (comparison == version_id_001::Comparison::equal) {
            result.update_checks.push_back({instance.instance_id,
                ecosystem::core::UpdateCheckStatus::up_to_date, evidence});
            continue;
        }
        if (comparison == version_id_001::Comparison::greater
            || comparison == version_id_001::Comparison::incomparable) {
            const bool downgrade = comparison == version_id_001::Comparison::greater;
            addError(ecosystem::core::SourceErrorCode::unavailable,
                     downgrade
                         ? "selected npm dist-tag is older than the installed version; downgrade suppressed"
                         : "installed npm version is not comparable to the selected dist-tag; candidate suppressed",
                     false);
            result.update_checks.push_back({instance.instance_id,
                ecosystem::core::UpdateCheckStatus::unavailable, evidence});
            continue;
        }

        ecosystem::core::UpdateCandidate candidate;
        candidate.software_id = instance.software_id;
        candidate.instance_id = instance.instance_id;
        candidate.version.descriptor = candidateVersion;
        candidate.trust_source = ecosystem::core::TrustSource::unknown;
        candidate.risk = instance.risk;
        candidate.source_evidence = evidence;
        result.candidates.push_back(std::move(candidate));
    }

    if (cancellationRequested()) {
        result.cancelled = true;
        result.state = ecosystem::core::SnapshotState::partial;
    }
    if (!result.errors.empty())
        result.state = ecosystem::core::SnapshotState::partial;
    // If there were no instances, remain complete with no candidates.
    return result;
}

} // namespace ecosystem::inventory::npm_global
