// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#pragma once

#include "updateinstall.h"

#include <QCryptographicHash>
#include <QObject>
#include <QString>

#include <functional>

class Settings;
class QNetworkAccessManager;
class QNetworkReply;
class QFile;
class QProcess;
class QWindow;

// Checks GitHub Releases for a newer build. On Windows it can install the complete package: download, compare
// the checksum, unpack, let the new version prove that it starts, swap all files and start it. The old version
// waits until the new one is on screen and goes back if it never gets there. Never touches a file while a stream
// session is active. The steps that need no network are in updateinstall.h.
class AppUpdater : public QObject
{
	Q_OBJECT
	Q_PROPERTY(QString repo READ repo CONSTANT)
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
	void setSettings(Settings *settings);

	/** "owner/repo" on GitHub: the one compiled in (CHIAKI_FORK_SOURCE_URL), or CHIAKI_UPDATE_REPO for a local build. */
	QString repo() const;

	QString state() const { return m_state; }
	QString statusText() const { return m_status_text; }
	QString latestVersion() const { return m_latest_version; }
	QString releaseUrl() const { return m_release_url; }
	QString releaseNotes() const { return m_release_notes; }
	int downloadProgress() const { return m_download_progress; }
	bool canInstallInPlace() const;

	/** Whether a session exists. One that starts ends a running download, which would take its bandwidth. */
	void setStreamActive(bool active);
	/** busy: whether a stream runs or is on its way, also before there is a session. The files are not replaced then. */
	void setBusyCheck(std::function<bool()> busy) { m_busy = std::move(busy); }

	Q_INVOKABLE virtual void checkForUpdates(); // virtual for UpdateNoticeSelfTest
	Q_INVOKABLE void downloadAndInstall();
	Q_INVOKABLE void cancel();

	static QString normalizeRepo(const QString &raw);
	static bool isNewerVersion(const QString &latest, const QString &current);
	// Runs in chiaki.exe --test-stream-profiles
	static bool SelfTest();

signals:
	void stateChanged();
	void downloadProgressChanged();

protected:
	void setState(const QString &state, const QString &status);
	QString m_latest_version;

private:
	void onCheckFinished(QNetworkReply *reply);
	void onDownloadReadyRead();
	void onDownloadProgress(qint64 received, qint64 total);
	void onDownloadFinished(QNetworkReply *reply);
	void cleanupDownload();
	void unpack();
	void checkPackage();
	void install();
	void replaceFiles();
	void trialFinished(bool ok, const QString &exe);
	void stopInstall(const QString &state, const QString &status);
	/** Runs a step of the installation; done(true) if it ended by itself. */
	void runStep(QProcess *process, int timeout_ms, void (AppUpdater::*done)());
	void showWindows(bool show);
	bool restart(const QString &exe, const char *env_name, const QString &env_value, UpdateTrial *trial);

	Settings *m_settings = nullptr;
	QNetworkAccessManager *m_nam = nullptr;
	QNetworkReply *m_reply = nullptr;
	QFile *m_download_file = nullptr;
	QCryptographicHash m_download_hash { QCryptographicHash::Sha256 };
	UpdateFolder m_folder;
	QProcess *m_step = nullptr;
	QString m_package_dir; // unpacked and checked, waits to be installed
	QList<QWindow *> m_hidden_windows;

	QString m_state = QStringLiteral("idle");
	QString m_status_text;
	QString m_release_url;
	QString m_release_notes;
	UpdateAsset m_asset;
	QString m_install_blocked; // why the player has to download by hand
	int m_download_progress = 0;
	bool m_stream_active = false;
	std::function<bool()> m_busy;
};
