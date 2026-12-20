#include "psnaccountid.h"
#include "jsonrequester.h"

#include <qjsonobject.h>
#include <QObject>
#include <QDebug>
#include <QLoggingCategory>

#include <stdexcept>

Q_DECLARE_LOGGING_CATEGORY(chiakiGui);
PSNAccountID::PSNAccountID(Settings *settings, QObject *parent)
    : QObject(parent)
    , settings(settings)
{
    basicAuthHeader = JsonRequester::generateBasicAuthHeader(PSNAuth::CLIENT_ID, PSNAuth::CLIENT_SECRET);
}

void PSNAccountID::GetPsnAccountId(QString redirectCode) {
    QString body = QString("grant_type=authorization_code&code=%1&scope=psn:clientapp referenceDataService:countryConfig.read pushNotification:webSocket.desktop.connect sessionManager:remotePlaySession.system.update&redirect_uri=https://remoteplay.dl.playstation.net/remoteplay/redirect&").arg(redirectCode);
    JsonRequester* requester = new JsonRequester(this);
    connect(requester, &JsonRequester::requestFinished, this, &PSNAccountID::handleAccessTokenResponse);
    connect(requester, &JsonRequester::requestError, this, &PSNAccountID::handleErrorResponse);
    requester->makePostRequest(PSNAuth::TOKEN_URL, basicAuthHeader, "application/x-www-form-urlencoded", std::move(body));
}

void PSNAccountID::handleAccessTokenResponse(const QString& url, const QJsonDocument& jsonDocument) {
    QJsonObject object = jsonDocument.object();
    QString access_token = object.value("access_token").toString();
    QString refresh_token = object.value("refresh_token").toString();
    if (access_token.isEmpty() || refresh_token.isEmpty()) {
        emit AccountIDError(QString(), tr("PlayStation Network did not return a sign-in token - try again"));
        emit Finished();
        return;
    }
    QDateTime currentTime = QDateTime::currentDateTime();
    auto secondsLeft = object.value("expires_in").toInt();
    QDateTime expiry = currentTime.addSecs(secondsLeft);
    QString access_token_expiry = expiry.toString(settings->GetTimeFormat());
    settings->SetPsnAuthToken(access_token);
    settings->SetPsnRefreshToken(std::move(refresh_token));
    settings->SetPsnAuthTokenExpiry(std::move(access_token_expiry));
    emit TokenReceived();

    QString accountInfoUrl = QString("%1/%2").arg(PSNAuth::TOKEN_URL).arg(access_token);
    JsonRequester* requester = new JsonRequester(this);
    connect(requester, &JsonRequester::requestFinished, this, &PSNAccountID::handUserIDResponse);
    connect(requester, &JsonRequester::requestError, this, &PSNAccountID::handleErrorResponse);
    requester->makeGetRequest(accountInfoUrl, basicAuthHeader, "application/json");
}

void PSNAccountID::handUserIDResponse(const QString& url, const QJsonDocument& jsonDocument) {
    QJsonObject object = jsonDocument.object();
    QString user_id = object.value("user_id").toString();
    long long user_id_number = 0;
    try {
        size_t used = 0;
        user_id_number = std::stoll(user_id.toStdString(), &used);
        if (used != static_cast<size_t>(user_id.size()))
            throw std::invalid_argument("trailing characters");
    } catch (const std::exception &) {
        qCWarning(chiakiGui) << "PSN account info has no valid user_id";
        emit AccountIDError(QString(), tr("PlayStation Network returned no valid account ID - try again"));
        emit Finished();
        return;
    }
    QByteArray byte_representation = to_bytes_little_endian(user_id_number, 8);
    // online_id is part of the token info on current servers; keep "" when it is missing.
    settings->SetPsnOnlineId(object.value("online_id").toString());
    settings->SetPsnAccountId(byte_representation.toBase64());
    emit AccountIDResponse(byte_representation.toBase64());
    emit Finished();
}

void PSNAccountID::handleErrorResponse(const QString& url, const QString& error, const QNetworkReply::NetworkError& err,
                                       int http_status, const QString& sony_error) {
    Q_UNUSED(err);
    qCWarning(chiakiGui).nospace() << "PSN sign-in request failed: HTTP " << http_status
                                   << (sony_error.isEmpty() ? QString() : QStringLiteral(" (%1)").arg(sony_error));
    // The account info URL contains the access token: never pass it on.
    Q_UNUSED(url);
    emit AccountIDError(QString(), error);
    emit Finished();
}
