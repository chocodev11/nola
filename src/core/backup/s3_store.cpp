#include "s3_store.h"

#include "network/curl_runtime.h"
#include "network/url_policy.h"

#include <QCryptographicHash>
#include <QDeadlineTimer>
#include <QElapsedTimer>
#include <QFile>
#include <QRandomGenerator>
#include <QRegularExpression>
#include <QSaveFile>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QXmlStreamReader>

#include <algorithm>

namespace Zalos::Core::Backup {

namespace Curl = Network::Curl;

namespace {

constexpr qint64 kMaxObjectSize = 5LL * 1024 * 1024 * 1024;
constexpr qsizetype kMaxReplySize = 16 * 1024 * 1024;
constexpr qsizetype kHashChunk = 1024 * 1024;

StoreResult success() {
    return {true, false, {}, StoreError::None};
}

StoreResult failure(StoreError category, const QString& error, bool retryable = false) {
    return {false, retryable, error, category};
}

StoreResult cancelledResult() {
    return failure(StoreError::Other, QStringLiteral("Cancelled"));
}

QString xmlText(const QByteArray& body, QLatin1String element) {
    QXmlStreamReader xml(body);
    while (!xml.atEnd()) {
        if (xml.readNext() == QXmlStreamReader::StartElement && xml.name() == element) return xml.readElementText();
    }
    return {};
}

StoreResult serverFailure(int status, const QByteArray& body) {
    QString code = xmlText(body, QLatin1String("Code"));
    if (code.isEmpty()) code = QStringLiteral("HTTP %1").arg(status);
    const auto is = [&code](std::initializer_list<const char*> names) {
        return std::any_of(names.begin(), names.end(), [&code](const char* name) { return code == QLatin1String(name); });
    };
    if (is({"RequestTimeTooSkewed", "RequestExpired"})) return failure(StoreError::ClockSkew, code);
    if (status == 507 || is({"QuotaExceeded", "EntityTooLarge", "XMinioStorageFull", "XMinioAdminBucketQuotaExceeded"}))
        return failure(StoreError::Quota, code);
    if (status == 401 || status == 403
        || is({"ExpiredToken", "InvalidToken", "TokenRefreshRequired", "InvalidAccessKeyId", "SignatureDoesNotMatch",
               "AuthorizationHeaderMalformed"}))
        return failure(StoreError::Auth, code);
    if (status == 404) return failure(is({"NoSuchBucket"}) ? StoreError::Other : StoreError::NotFound, code);
    if (status == 412) return failure(StoreError::PreconditionFailed, code);
    const bool retryable = status == 408 || status == 429 || (status >= 500 && status != 501)
                           || is({"RequestTimeout", "SlowDown", "OperationAborted", "ConditionalRequestConflict"});
    return failure(StoreError::Other, code, retryable);
}

StoreResult transportFailure(const Curl::Result& result) {
    switch (result.code) {
    case Curl::CouldntResolveProxy:
    case Curl::CouldntResolveHost:
    case Curl::CouldntConnect:
        return failure(StoreError::Network, QStringLiteral("Offline"), true);
    case Curl::SslConnectError:
    case Curl::SslCertProblem:
    case Curl::SslCipher:
    case Curl::PeerFailedVerification:
    case Curl::SslCacertBadFile:
    case Curl::SslIssuerError:
    case Curl::SslPinnedPubKeyNotMatch:
    case Curl::SslInvalidCertStatus:
        return failure(StoreError::Network, QStringLiteral("TlsError"));
    case Curl::UnsupportedProtocol:
    case Curl::NotBuiltIn:
    case Curl::UnknownOption:
        return failure(StoreError::Other, result.message);
    case Curl::UrlMalformat:
        return failure(StoreError::Other, QStringLiteral("InvalidConfig"));
    default:
        return failure(StoreError::Network, QStringLiteral("ConnectionLost"), true);
    }
}

bool isValidName(const QString& name) {
    const QStringList parts = name.split(QLatin1Char('/'));
    const bool badPart = std::any_of(parts.begin(), parts.end(), [](const QString& part) {
        return part.isEmpty() || part == QLatin1String(".") || part == QLatin1String("..");
    });
    return !badPart && std::none_of(name.begin(), name.end(), [](QChar c) { return c.unicode() < 0x20 || c.unicode() == 0x7f; });
}

}

S3Store::S3Store(S3Config config)
    : m_config(std::move(config)) {
    if (m_config.region.isEmpty()) m_config.region = QStringLiteral("us-east-1");
    while (m_config.prefix.startsWith(QLatin1Char('/'))) m_config.prefix.remove(0, 1);
    while (m_config.prefix.endsWith(QLatin1Char('/'))) m_config.prefix.chop(1);
}

void S3Store::setCancelCheck(std::function<bool()> cancelled) {
    m_cancelled = std::move(cancelled);
}

void S3Store::setUploadProgress(std::function<void(qint64, qint64)> progress) {
    m_progress = std::move(progress);
}

StoreResult S3Store::put(const QString& name, const QString& sourcePath) {
    return upload(name, sourcePath, false);
}

StoreResult S3Store::putIfAbsent(const QString& name, const QString& sourcePath) {
    return upload(name, sourcePath, true);
}

StoreResult S3Store::upload(const QString& name, const QString& sourcePath, bool createOnly) {
    if (!isValidName(name)) return failure(StoreError::Other, QStringLiteral("InvalidName"));
    QFile file(sourcePath);
    if (!file.open(QIODevice::ReadOnly)) return failure(StoreError::Other, QStringLiteral("LocalReadFailed"));
    if (file.size() > kMaxObjectSize) return failure(StoreError::Quota, QStringLiteral("EntityTooLarge"));

    QCryptographicHash hash(QCryptographicHash::Sha256);
    QByteArray chunk(kHashChunk, Qt::Uninitialized);
    for (;;) {
        if (cancelled()) return cancelledResult();
        const qint64 read = file.read(chunk.data(), chunk.size());
        if (read < 0) return failure(StoreError::Other, QStringLiteral("LocalReadFailed"));
        if (read == 0) break;
        hash.addData(QByteArrayView(chunk.constData(), read));
    }

    Request request;
    request.method = "PUT";
    request.key = objectKey(name);
    request.upload = &file;
    request.payloadHash = hash.result().toHex();
    request.createOnly = createOnly;
    return send(request);
}

StoreResult S3Store::get(const QString& name, const QString& destPath) {
    if (!isValidName(name)) return failure(StoreError::Other, QStringLiteral("InvalidName"));
    Request request;
    request.method = "GET";
    request.key = objectKey(name);
    request.destPath = destPath;
    return send(request);
}

StoreResult S3Store::remove(const QString& name) {
    if (!isValidName(name)) return failure(StoreError::Other, QStringLiteral("InvalidName"));
    Request request;
    request.method = "DELETE";
    request.key = objectKey(name);
    return send(request);
}

StoreResult S3Store::list(const QString& prefix, QStringList* names) {
    names->clear();
    const QString root = objectKey({});
    const QByteArray encodedPrefix = QUrl::toPercentEncoding(root + prefix);
    QStringList found;
    QString token;
    for (;;) {
        Request request;
        request.method = "GET";
        if (!token.isEmpty()) request.query = "continuation-token=" + QUrl::toPercentEncoding(token) + '&';
        request.query += "list-type=2&prefix=" + encodedPrefix;
        QByteArray body;
        const StoreResult result = send(request, &body);
        if (!result.ok) return result;

        QXmlStreamReader xml(body);
        bool truncated = false;
        QString next;
        if (!xml.readNextStartElement() || xml.name() != QLatin1String("ListBucketResult"))
            return failure(StoreError::Other, QStringLiteral("InvalidResponse"));
        while (xml.readNextStartElement()) {
            if (xml.name() == QLatin1String("Contents")) {
                while (xml.readNextStartElement()) {
                    if (xml.name() != QLatin1String("Key")) {
                        xml.skipCurrentElement();
                        continue;
                    }
                    const QString key = xml.readElementText();
                    if (key.startsWith(root)) found << key.mid(root.size());
                }
            } else if (xml.name() == QLatin1String("IsTruncated")) {
                truncated = xml.readElementText() == QLatin1String("true");
            } else if (xml.name() == QLatin1String("NextContinuationToken")) {
                next = xml.readElementText();
            } else {
                xml.skipCurrentElement();
            }
        }
        if (xml.hasError() || (truncated && (next.isEmpty() || next == token)))
            return failure(StoreError::Other, QStringLiteral("InvalidResponse"));
        if (!truncated) break;
        token = next;
    }
    *names = found;
    return success();
}

StoreResult S3Store::testConnection() {
    QTemporaryDir dir;
    const QByteArray payload = QByteArray::number(QRandomGenerator::system()->generate64(), 16);
    const QString source = dir.filePath(QStringLiteral("out"));
    const QString copy = dir.filePath(QStringLiteral("in"));
    QFile file(source);
    if (!dir.isValid() || !file.open(QIODevice::WriteOnly) || file.write(payload) != payload.size())
        return failure(StoreError::Other, QStringLiteral("LocalWriteFailed"));
    file.close();

    const QString folder = QStringLiteral("connection-test/");
    const QString name = folder + QString::number(QRandomGenerator::system()->generate64(), 16);
    StoreResult result = put(name, source);
    if (!result.ok) return result;

    result = get(name, copy);
    if (result.ok) {
        QFile received(copy);
        if (!received.open(QIODevice::ReadOnly) || received.readAll() != payload)
            result = failure(StoreError::Other, QStringLiteral("InvalidResponse"));
    }
    if (result.ok) {
        QStringList names;
        result = list(folder, &names);
        if (result.ok && !names.contains(name)) result = failure(StoreError::Other, QStringLiteral("InvalidResponse"));
    }
    const StoreResult removed = remove(name);
    return result.ok ? removed : result;
}

Versioning S3Store::versioning(StoreResult* result) {
    Request request;
    request.method = "GET";
    request.query = "versioning=";
    QByteArray body;
    StoreResult outcome = send(request, &body);
    Versioning state = Versioning::Unknown;
    if (outcome.ok) {
        QXmlStreamReader xml(body);
        if (xml.readNextStartElement() && xml.name() == QLatin1String("VersioningConfiguration")) {
            QString status;
            while (xml.readNextStartElement()) {
                if (xml.name() == QLatin1String("Status")) status = xml.readElementText();
                else xml.skipCurrentElement();
            }
            if (status == QLatin1String("Enabled")) state = Versioning::Enabled;
            else if (status == QLatin1String("Suspended")) state = Versioning::Suspended;
            else if (status.isEmpty() && !xml.hasError()) state = Versioning::Off;
        } else {
            outcome = failure(StoreError::Other, QStringLiteral("InvalidResponse"));
        }
    }
    if (result) *result = outcome;
    return state;
}

StoreResult S3Store::checkConfig() const {
    const QUrl& endpoint = m_config.endpoint;
    static const QRegularExpression bucketRe(QStringLiteral(R"(^[A-Za-z0-9][A-Za-z0-9._-]*$)"));
    static const QRegularExpression regionRe(QStringLiteral(R"(^[A-Za-z0-9_-]+$)"));
    if (!Network::UrlPolicy::isWebUrl(endpoint) || !endpoint.userInfo().isEmpty() || endpoint.hasQuery() || endpoint.hasFragment()
        || !bucketRe.match(m_config.bucket).hasMatch() || !regionRe.match(m_config.region).hasMatch()
        || m_config.accessKey.isEmpty() || m_config.accessKey.contains(QLatin1Char(':')) || m_config.secretKey.isEmpty()
        || (!m_config.prefix.isEmpty() && !isValidName(m_config.prefix)))
        return failure(StoreError::Other, QStringLiteral("InvalidConfig"));
    if (endpoint.scheme() == QLatin1String("http")
        && (!m_config.allowPlainHttp || Network::UrlPolicy::isAllowedRemoteLiteral(endpoint)))
        return failure(StoreError::Other, QStringLiteral("InsecureEndpoint"));
    return success();
}

QString S3Store::objectKey(const QString& name) const {
    return m_config.prefix.isEmpty() ? name : m_config.prefix + QLatin1Char('/') + name;
}

QByteArray S3Store::url(const Request& request) const {
    const QUrl& endpoint = m_config.endpoint;
    QByteArray out = endpoint.scheme().toLatin1() + "://";
    if (!m_config.pathStyle) out += m_config.bucket.toLatin1() + '.';
    out += endpoint.authority(QUrl::FullyEncoded).toLatin1();
    QByteArray path = endpoint.path(QUrl::FullyEncoded).toLatin1();
    while (path.endsWith('/')) path.chop(1);
    if (m_config.pathStyle) path += '/' + m_config.bucket.toLatin1();
    if (!request.key.isEmpty()) path += '/' + QUrl::toPercentEncoding(request.key, "/");
    out += path.isEmpty() ? QByteArray("/") : path;
    if (!request.query.isEmpty()) out += '?' + request.query;
    return out;
}

bool S3Store::cancelled() const {
    return m_cancelled && m_cancelled();
}

bool S3Store::waitBeforeRetry(int ms) const {
    QSemaphore never;
    for (QDeadlineTimer deadline(ms); !deadline.hasExpired();) {
        if (cancelled()) return false;
        never.tryAcquire(1, int(qBound(qint64(0), deadline.remainingTime(), qint64(50))));
    }
    return !cancelled();
}

StoreResult S3Store::send(const Request& request, QByteArray* body) {
    const StoreResult config = checkConfig();
    if (!config.ok) return config;
    QElapsedTimer elapsed;
    elapsed.start();
    int delay = m_config.retryDelayMs;
    for (int tries = 1;; ++tries) {
        if (cancelled()) return cancelledResult();
        const StoreResult result = attempt(request, body);
        if (result.ok || !result.retryable || tries >= m_config.maxAttempts
            || elapsed.elapsed() + delay > m_config.retryWindowMs)
            return result;
        if (!waitBeforeRetry(delay)) return cancelledResult();
        delay *= 2;
    }
}

StoreResult S3Store::attempt(const Request& request, QByteArray* body) {
    Curl::Transfer transfer;
    transfer.url = url(request);
    transfer.proxy = m_config.proxy;
    transfer.direct = m_config.endpoint.scheme() == QLatin1String("http") && m_config.proxy.isEmpty();
    transfer.decodeContent = false;
    transfer.connectTimeoutMs = m_config.connectTimeoutMs;
    transfer.stallTimeoutMs = m_config.stallTimeoutMs;
    transfer.awsSigV4 = "aws:amz:" + m_config.region.toLatin1() + ":s3";
    transfer.userPassword = (m_config.accessKey + QLatin1Char(':') + m_config.secretKey).toUtf8();
    const QByteArray hash = request.payloadHash.isEmpty()
                                ? QCryptographicHash::hash({}, QCryptographicHash::Sha256).toHex()
                                : request.payloadHash;
    transfer.headers << "x-amz-content-sha256: " + hash;
    if (request.createOnly) transfer.headers << "If-None-Match: *";

    Curl::Callbacks callbacks;
    callbacks.cancelled = m_cancelled;
    bool localReadFailed = false;
    if (request.upload) {
        QIODevice* source = request.upload;
        if (!source->seek(0)) return failure(StoreError::Other, QStringLiteral("LocalReadFailed"));
        transfer.uploadSize = source->size();
        callbacks.read = [source, &localReadFailed, size = transfer.uploadSize](char* data, qint64 capacity) {
            const qint64 read = source->read(data, capacity);
            localReadFailed = read < 0 || (read == 0 && source->pos() < size);
            return localReadFailed ? qint64(-1) : read;
        };
        callbacks.seek = [source](qint64 offset) { return source->seek(offset); };
        callbacks.uploadProgress = m_progress;
    } else if (request.method != "GET") {
        transfer.method = request.method;
    }

    QSaveFile file(request.destPath);
    if (!request.destPath.isEmpty() && !file.open(QIODevice::WriteOnly))
        return failure(StoreError::Other, QStringLiteral("LocalWriteFailed"));

    int status = 0;
    QByteArray reply;
    bool localWriteFailed = false;
    bool replyTooLarge = false;
    callbacks.headerLine = [&status](const QByteArray& line) {
        if (line.startsWith("HTTP/")) status = line.split(' ').value(1).trimmed().toInt();
    };
    callbacks.data = [&](const char* data, qsizetype size) {
        if (status / 100 == 2 && !request.destPath.isEmpty()) {
            localWriteFailed = file.write(data, size) != size;
            return !localWriteFailed;
        }
        replyTooLarge = reply.size() + size > kMaxReplySize;
        if (!replyTooLarge) reply.append(data, size);
        return !replyTooLarge;
    };

    const Curl::Result result = Curl::perform(transfer, callbacks);
    if (localReadFailed) return failure(StoreError::Other, QStringLiteral("LocalReadFailed"));
    if (localWriteFailed) return failure(StoreError::Other, QStringLiteral("LocalWriteFailed"));
    if (replyTooLarge) return failure(StoreError::Other, QStringLiteral("InvalidResponse"));
    if (result.code != Curl::Ok && cancelled()) return cancelledResult();
    if (result.httpStatus >= 300) return serverFailure(result.httpStatus, reply);
    if (result.code != Curl::Ok) return transportFailure(result);
    if (result.httpStatus / 100 != 2) return failure(StoreError::Other, QStringLiteral("InvalidResponse"));
    if (!request.destPath.isEmpty() && !file.commit()) return failure(StoreError::Other, QStringLiteral("LocalWriteFailed"));
    if (body) *body = reply;
    return success();
}

}
