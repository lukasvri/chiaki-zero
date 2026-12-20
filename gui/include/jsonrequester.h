#ifndef JSONREQUESTER_H
#define JSONREQUESTER_H
#include <QObject>
#include <QJsonDocument>
#include <QNetworkAccessManager>
#include <QNetworkReply>

class JsonRequester : public QObject {
    Q_OBJECT

public:
    explicit JsonRequester(QObject* parent = nullptr);

    void makePostRequest(const QString& url, const QString& authHeader, QString contentType = "application/json",
    QString body = "");

    void makeGetRequest(const QString& url, const QString& authHeader, QString contentType = "application/json");

    static QString generateBearerAuthHeader(QString bearerToken);

    static QString generateBasicAuthHeader(QString username, QString password);

    // Plain-text description of a failed PSN request for the user. Never contains the URL (the account
    // info URL carries the access token).
    static QString friendlyError(QNetworkReply::NetworkError err, int http_status, const QString &sony_error,
                                 const QString &sony_description, bool timed_out);


signals:
    void requestFinished(const QString& url, const QJsonDocument& jsonDocument);
    // error: plain text (friendlyError). sony_error: the "error" field of Sony's JSON body ("" if none),
    // http_status: 0 when no HTTP answer arrived.
    void requestError(const QString& url, const QString& error, const QNetworkReply::NetworkError& err,
                      int http_status, const QString& sony_error);

private slots:
    void onRequestFinished(QNetworkReply* reply);

private:
    void makeRequest(bool post, const QString& url, const QString& authHeader, QString contentType,
                     QString body = nullptr);

    QNetworkAccessManager* networkManager;
    QHash<QNetworkReply *, QString> currentReplies;
};

#endif //JSONREQUESTER_H
