// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#pragma once

#include <QObject>
#include <QString>

class Settings;
class QNetworkAccessManager;
class QNetworkReply;
class QFile;

// Checks GitHub Releases for a newer build and (on Windows, when a standalone chiaki.exe asset is
// attached) downloads it with a timestamped backup and restarts the app. Never touches the exe
// while a stream session is active.
class AppUpdater : public QObject
{
	Q_OBJECT
	Q_PROPERTY(QString repo READ repo WRITE setRepo NOTIFY repoChanged)
	Q_PROPERTY(QString state READ state NOTIFY stateChanged)
	Q_PROPERTY(QString statusText READ statusText NOTIFY stateChanged)
	Q_PROPERTY(QString latestVersion READ latestVersion NOTIFY stateChanged)
	Q_PROPERTY(QString releaseUrl READ releaseUrl NOTIFY stateChanged)
	Q_PROPERTY(QString releaseNotes READ releaseNotes NOTIFY stateChanged)
	Q_PROPERTY(int downloadProgress READ downloadProgress NOTIFY downloadProgressChanged)
	Q_PROPERTY(bool canInstallInPlace READ canInstallInPlace NOTIFY stateChanged)

public:
	explicit AppUpdater(Settings *settings, QObject *parent = nullptr);
	~AppUpdater() override;

	QString repo() const;
	void setRepo(const QString &repo);

	QString state() const { return m_state; }
	QString statusText() const { return m_status_text; }
	QString latestVersion() const { return m_latest_version; }
	QString releaseUrl() const { return m_release_url; }
	QString releaseNotes() const { return m_release_notes; }
	int downloadProgress() const { return m_download_progress; }
	bool canInstallInPlace() const;

	void setStreamActive(bool active);

	Q_INVOKABLE void checkForUpdates();
	Q_INVOKABLE void downloadAndInstall();
	Q_INVOKABLE void cancel();

	static QString normalizeRepo(const QString &raw);
	static bool isNewerVersion(const QString &latest, const QString &current);

signals:
	void repoChanged();
	void stateChanged();
	void downloadProgressChanged();

private:
	void setState(const QString &state, const QString &status);
	void onCheckFinished(QNetworkReply *reply);
	void onDownloadReadyRead();
	void onDownloadProgress(qint64 received, qint64 total);
	void onDownloadFinished(QNetworkReply *reply);
	bool launchWindowsSwapScript(const QString &staged_exe, QString *error_out);
	void cleanupDownload();

	Settings *m_settings = nullptr;
	QNetworkAccessManager *m_nam = nullptr;
	QNetworkReply *m_reply = nullptr;
	QFile *m_download_file = nullptr;
	QString m_staged_path;

	QString m_state = QStringLiteral("idle");
	QString m_status_text;
	QString m_latest_version;
	QString m_release_url;
	QString m_release_notes;
	QString m_asset_url;
	QString m_asset_name;
	int m_download_progress = 0;
	bool m_stream_active = false;
};
