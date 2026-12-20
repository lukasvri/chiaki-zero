#include "jsonrequester.h"
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QTimer>
#include <QJsonObject>
#include <QJsonValue>

namespace {
constexpr int kRequestTimeoutMs = 10000;
}

JsonRequester::JsonRequester(QObject* parent) : QObject(parent), networkManager(new QNetworkAccessManager(this)) {
    connect(networkManager, &QNetworkAccessManager::finished, this, &JsonRequester::onRequestFinished);
}

QString JsonRequester::generateBearerAuthHeader(QString bearerToken) {
    return QString("Bearer %1").arg(bearerToken);
}

QString JsonRequester::generateBasicAuthHeader(QString username, QString password) {
    QString combined = QString("%1:%2").arg(username).arg(password);
    QString authHeader = "Basic " + combined.toUtf8().toBase64();
    return authHeader;
}

void JsonRequester::makePostRequest(const QString& url, const QString& authHeader, const QString contentType,
                                    const QString body) {
    makeRequest(true, url, authHeader, contentType, body);
}

void JsonRequester::makeGetRequest(const QString& url, const QString& authHeader, const QString contentType) {
    makeRequest(false, url, authHeader, contentType, nullptr);
}

void JsonRequester::makeRequest(bool post, const QString& url, const QString& authHeader, const QString contentType,
                                const QString body) {
    QUrl q_url(url);
    QNetworkRequest request(q_url);
    request.setRawHeader("Authorization", authHeader.toUtf8());
    request.setRawHeader("Content-Type", contentType.toUtf8());

    QNetworkReply* reply;
    if (post) {
        QByteArray postData = body.toUtf8();
        reply = networkManager->post(request, postData);
    } else {
        reply = networkManager->get(request);
    }

    QTimer* timeoutTimer = new QTimer(reply);
    timeoutTimer->setSingleShot(true);
    connect(timeoutTimer, &QTimer::timeout, reply, [reply]() {
        if (!reply->isFinished()) {
            reply->setProperty("timed_out", true);
            reply->abort();
        }
    });
    timeoutTimer->start(kRequestTimeoutMs);

    currentReplies.insert(reply, url);
}

void JsonRequester::onRequestFinished(QNetworkReply* reply) {
    const QString url = currentReplies.value(reply);
    currentReplies.remove(reply);

    if (reply->error() == QNetworkReply::NoError) {
        const QByteArray data = reply->readAll();
        const QJsonDocument jsonDocument = QJsonDocument::fromJson(data);

        emit requestFinished(url, jsonDocument);
    } else {
        const bool timedOut = reply->property("timed_out").toBool();
        const int http_status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
        // Sony answers OAuth errors with a JSON body: {"error": "invalid_grant", "error_description": "...", ...}
        QString sony_error, sony_description;
        const QJsonDocument body = QJsonDocument::fromJson(reply->readAll());
        if (body.isObject()) {
            const QJsonObject o = body.object();
            sony_error = o.value(QStringLiteral("error")).toString();
            sony_description = o.value(QStringLiteral("error_description")).toString();
            if (sony_error.isEmpty() && o.value(QStringLiteral("error")).isObject()) {
                const QJsonObject e = o.value(QStringLiteral("error")).toObject();
                sony_error = e.value(QStringLiteral("code")).toVariant().toString();
                sony_description = e.value(QStringLiteral("message")).toString();
            }
        }
        const QString message = friendlyError(reply->error(), http_status, sony_error, sony_description, timedOut);
        emit requestError(url, message, reply->error(), http_status, sony_error);
    }

    reply->deleteLater();
}

QString JsonRequester::friendlyError(QNetworkReply::NetworkError err, int http_status, const QString &sony_error,
                                     const QString &sony_description, bool timed_out)
{
    const QString code = sony_error.toLower();
    const QString desc = sony_description.toLower();
    if (code == QLatin1String("invalid_grant") || desc.contains(QLatin1String("expired"))
        || desc.contains(QLatin1String("authorization code")))
        return tr("The login took too long or was already used - try again");
    if (code == QLatin1String("invalid_client") || code == QLatin1String("unauthorized_client"))
        return tr("PlayStation Network rejected this app's sign-in request (%1)").arg(sony_error);
    if (timed_out)
        return tr("PlayStation Network did not answer in time - check the internet connection and try again");
    switch (err) {
    case QNetworkReply::ConnectionRefusedError:
    case QNetworkReply::RemoteHostClosedError:
    case QNetworkReply::HostNotFoundError:
    case QNetworkReply::TimeoutError:
    case QNetworkReply::TemporaryNetworkFailureError:
    case QNetworkReply::NetworkSessionFailedError:
    case QNetworkReply::UnknownNetworkError:
    case QNetworkReply::ProxyConnectionRefusedError:
    case QNetworkReply::ProxyNotFoundError:
    case QNetworkReply::ProxyTimeoutError:
        return tr("No contact with PlayStation Network - check the internet connection");
    case QNetworkReply::SslHandshakeFailedError:
        return tr("Secure connection to PlayStation Network failed (check the PC's date and time)");
    default:
        break;
    }
    if (!sony_description.isEmpty())
        return tr("PlayStation Network: %1").arg(sony_description);
    if (!sony_error.isEmpty())
        return tr("PlayStation Network error: %1").arg(sony_error);
    if (http_status > 0)
        return tr("PlayStation Network answered with HTTP %1").arg(http_status);
    return tr("PlayStation Network request failed (network error %1)").arg(static_cast<int>(err));
}
