// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "appupdater.h"
#include "restartenv.h"
#include "settings.h"

#include <chiaki/launchspec.h>

#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QGuiApplication>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QStorageInfo>
#include <QTemporaryDir>
#include <QTimer>
#include <QUrl>
#include <QWindow>

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

namespace {
constexpr int kApiTimeoutMs = 15000;
constexpr int kDownloadStallMs = 30000;
constexpr int kUnpackTimeoutMs = 5 * 60 * 1000;
constexpr int kStartCheckTimeoutMs = 60000;
constexpr int kTrialTimeoutMs = 30000;

QString defaultCompiledRepo()
{
#ifdef CHIAKI_FORK_SOURCE_URL
	return AppUpdater::normalizeRepo(QString::fromUtf8(CHIAKI_FORK_SOURCE_URL));
#else
	return {};
#endif
}

QList<int> parseVersionParts(const QString &raw)
{
	QString s = raw.trimmed();
	if(s.startsWith(QLatin1Char('v'), Qt::CaseInsensitive))
		s = s.mid(1);
	// Drop any "-suffix" / "+build" tag for numeric comparison
	const int sep = s.indexOf(QRegularExpression(QStringLiteral("[-+ ]")));
	if(sep >= 0)
		s = s.left(sep);
	QList<int> parts;
	for(const QString &part : s.split(QLatin1Char('.'), Qt::SkipEmptyParts))
	{
		bool ok = false;
		const int v = part.toInt(&ok);
		if(!ok)
			return {};
		parts.append(v);
	}
	return parts;
}

// Part of Windows since 10 1803
QString tarPath()
{
	return qEnvironmentVariable("SystemRoot", QStringLiteral("C:\\Windows")) + QStringLiteral("\\System32\\tar.exe");
}
}

AppUpdater::AppUpdater(Settings *settings, QObject *parent)
	: QObject(parent)
	, m_settings(settings)
	, m_nam(new QNetworkAccessManager(this))
	, m_folder(QCoreApplication::applicationDirPath())
{
}

AppUpdater::~AppUpdater()
{
	cancel();
}

void AppUpdater::setSettings(Settings *settings)
{
	m_settings = settings;
	emit repoChanged();
}

QString AppUpdater::normalizeRepo(const QString &raw)
{
	QString s = raw.trimmed();
	if(s.isEmpty())
		return {};
	if(s.startsWith(QLatin1String("https://"), Qt::CaseInsensitive)
		|| s.startsWith(QLatin1String("http://"), Qt::CaseInsensitive))
	{
		const QUrl u(s);
		if(u.host().compare(QLatin1String("github.com"), Qt::CaseInsensitive) != 0)
			return {};
		s = u.path();
	}
	else if(s.startsWith(QLatin1String("github.com/"), Qt::CaseInsensitive))
	{
		s = s.mid(11);
	}
	while(s.startsWith(QLatin1Char('/')))
		s = s.mid(1);
	while(s.endsWith(QLatin1Char('/')))
		s.chop(1);
	if(s.endsWith(QLatin1String(".git"), Qt::CaseInsensitive))
		s.chop(4);
	// Keep only owner/repo if a subpath (e.g. /releases) was pasted
	const QStringList segs = s.split(QLatin1Char('/'), Qt::SkipEmptyParts);
	if(segs.size() < 2)
		return {};
	const QString candidate = segs[0] + QLatin1Char('/') + segs[1];
	static const QRegularExpression re(QStringLiteral("^[A-Za-z0-9._-]+/[A-Za-z0-9._-]+$"));
	return re.match(candidate).hasMatch() ? candidate : QString();
}

bool AppUpdater::isNewerVersion(const QString &latest, const QString &current)
{
	const QString l = latest.trimmed();
	const QString c = current.trimmed();
	if(l.isEmpty() || l.compare(c, Qt::CaseInsensitive) == 0)
		return false;
	const QString lNoV = l.startsWith(QLatin1Char('v'), Qt::CaseInsensitive) ? l.mid(1) : l;
	const QString cNoV = c.startsWith(QLatin1Char('v'), Qt::CaseInsensitive) ? c.mid(1) : c;
	if(lNoV.compare(cNoV, Qt::CaseInsensitive) == 0)
		return false;
	const QList<int> lp = parseVersionParts(l);
	const QList<int> cp = parseVersionParts(c);
	if(!lp.isEmpty() && !cp.isEmpty())
	{
		const int n = qMax(lp.size(), cp.size());
		for(int i = 0; i < n; i++)
		{
			const int lv = i < lp.size() ? lp[i] : 0;
			const int cv = i < cp.size() ? cp[i] : 0;
			if(lv != cv)
				return lv > cv;
		}
		return false;
	}
	return true;
}

QString AppUpdater::repo() const
{
	if(const char *env = chiaki_exp_get("CHIAKI_UPDATE_REPO"))
	{
		const QString r = normalizeRepo(QString::fromUtf8(env));
		if(!r.isEmpty())
			return r;
	}
	if(m_settings)
	{
		const QString stored = normalizeRepo(m_settings->GetUpdateRepo());
		if(!stored.isEmpty())
			return stored;
	}
	return defaultCompiledRepo();
}

void AppUpdater::setRepo(const QString &raw)
{
	if(!m_settings)
		return;
	const QString cleaned = raw.trimmed().isEmpty() ? QString() : normalizeRepo(raw);
	if(raw.trimmed().isEmpty() || !cleaned.isEmpty())
	{
		if(m_settings->GetUpdateRepo() != cleaned)
		{
			m_settings->SetUpdateRepo(cleaned);
			emit repoChanged();
		}
	}
}

bool AppUpdater::canInstallInPlace() const
{
	return !m_stream_active && m_asset.isValid() && m_install_blocked.isEmpty();
}

void AppUpdater::setStreamActive(bool active)
{
	if(m_stream_active == active)
		return;
	m_stream_active = active;
	if(active && m_state == QLatin1String("downloading"))
	{
		cancel();
		setState(QStringLiteral("available"),
			tr("The download of version %1 was stopped because a stream started. You can install it after the stream.").arg(m_latest_version));
		return;
	}
	if(!active && !m_package_dir.isEmpty() && m_state == QLatin1String("available"))
		m_status_text = tr("Version %1 is downloaded and ready to install.").arg(m_latest_version);
	emit stateChanged();
}

void AppUpdater::setState(const QString &state, const QString &status)
{
	m_state = state;
	m_status_text = status;
	emit stateChanged();
}

void AppUpdater::cancel()
{
	if(m_reply)
	{
		QNetworkReply *r = m_reply;
		m_reply = nullptr;
		r->disconnect(this);
		r->abort();
		r->deleteLater();
	}
	cleanupDownload();
	if(m_state == QLatin1String("downloading"))
		stopInstall(QStringLiteral("idle"), QString());
	else if(m_state == QLatin1String("checking"))
		setState(QStringLiteral("idle"), QString());
}

void AppUpdater::cleanupDownload()
{
	if(m_download_file)
	{
		m_download_file->close();
		delete m_download_file;
		m_download_file = nullptr;
	}
	if(m_download_progress != 0)
	{
		m_download_progress = 0;
		emit downloadProgressChanged();
	}
}

void AppUpdater::checkForUpdates()
{
	if(m_state == QLatin1String("checking") || m_state == QLatin1String("downloading") || m_state == QLatin1String("installing"))
		return;

	if(!m_package_dir.isEmpty())
	{
		m_package_dir.clear();
		m_folder.ClearStaging();
		m_folder.Unlock();
	}
	const QString r = repo();
	if(r.isEmpty())
	{
		setState(QStringLiteral("error"),
			tr("No GitHub repository configured yet. Enter owner/repo under About > Advanced > Updates."));
		return;
	}

	m_latest_version.clear();
	m_release_url.clear();
	m_release_notes.clear();
	m_asset = {};
	m_install_blocked.clear();
	setState(QStringLiteral("checking"), tr("Checking GitHub (%1)...").arg(r));

	const QUrl url(QStringLiteral("https://api.github.com/repos/%1/releases/latest").arg(r));
	QNetworkRequest req(url);
	req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::NoLessSafeRedirectPolicy);
	req.setRawHeader("Accept", "application/vnd.github+json");
	req.setRawHeader("User-Agent", "RemotePlay-Updater/1.0");

	m_reply = m_nam->get(req);
	QNetworkReply *reply = m_reply;
	QTimer *timer = new QTimer(reply);
	timer->setSingleShot(true);
	connect(timer, &QTimer::timeout, reply, [reply]() {
		if(!reply->isFinished())
		{
			reply->setProperty("timed_out", true);
			reply->abort();
		}
	});
	timer->start(kApiTimeoutMs);

	connect(reply, &QNetworkReply::finished, this, [this, reply]() {
		onCheckFinished(reply);
	});
}

void AppUpdater::onCheckFinished(QNetworkReply *reply)
{
	if(reply != m_reply)
	{
		reply->deleteLater();
		return;
	}
	m_reply = nullptr;
	const int http_status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
	const bool timed_out = reply->property("timed_out").toBool();
	const QByteArray body = reply->readAll();
	const QNetworkReply::NetworkError err = reply->error();
	reply->deleteLater();

	if(err != QNetworkReply::NoError)
	{
		if(timed_out)
			setState(QStringLiteral("error"), tr("Timed out while contacting GitHub."));
		else if(http_status == 404)
			setState(QStringLiteral("error"), tr("No releases found yet in %1.").arg(repo()));
		else if(http_status == 403)
			setState(QStringLiteral("error"), tr("GitHub rate limit reached. Try again later."));
		else
			setState(QStringLiteral("error"), tr("Could not reach GitHub (HTTP %1).").arg(http_status));
		return;
	}

	const QJsonDocument doc = QJsonDocument::fromJson(body);
	if(!doc.isObject())
	{
		setState(QStringLiteral("error"), tr("Unexpected answer from GitHub."));
		return;
	}

	const QJsonObject obj = doc.object();
	m_latest_version = obj.value(QStringLiteral("tag_name")).toString().trimmed();
	m_release_url = obj.value(QStringLiteral("html_url")).toString().trimmed();
	const QString notes = obj.value(QStringLiteral("body")).toString().trimmed();
	m_release_notes = notes.size() > 500 ? notes.left(500) + QStringLiteral("...") : notes;

	const QString current = QStringLiteral(CHIAKI_VERSION);
	const bool newer = isNewerVersion(m_latest_version, current);
	if(newer && SelectUpdateAsset(obj, &m_asset, &m_install_blocked))
	{
#ifdef Q_OS_WIN
		if(m_folder.AcceptsUpdates(&m_install_blocked) && !QFileInfo::exists(tarPath()))
			m_install_blocked = tr("This version of Windows can't unzip it from here.");
#else
		m_install_blocked = tr("It can only be installed from here on Windows.");
#endif
	}
	qCInfo(chiakiGui).noquote() << QStringLiteral("[updater] current=%1 latest=%2 newer=%3 blocked=%4")
		.arg(current, m_latest_version, newer ? QStringLiteral("yes") : QStringLiteral("no"),
			m_install_blocked.isEmpty() ? QStringLiteral("no") : m_install_blocked);

	if(newer)
		setState(QStringLiteral("available"), m_install_blocked.isEmpty()
			? tr("New version available: %1").arg(m_latest_version)
			: tr("New version available: %1. %2 Get it from the download page instead.")
				.arg(m_latest_version, m_install_blocked));
	else
		setState(QStringLiteral("up_to_date"), tr("You already have the latest version (%1).").arg(current));
}

void AppUpdater::downloadAndInstall()
{
	if(m_state != QLatin1String("available"))
		return;
	if(m_stream_active)
	{
		setState(QStringLiteral("available"), tr("Stop the stream before installing an update."));
		return;
	}
	if(!canInstallInPlace())
	{
		const QUrl rel(m_release_url);
		if(IsAllowedDownloadUrl(rel))
			QDesktopServices::openUrl(rel);
		else if(!m_release_url.isEmpty())
			setState(QStringLiteral("error"), tr("Refused to open unexpected release URL."));
		return;
	}
	if(!m_package_dir.isEmpty())
	{
		install();
		return;
	}

	if(!m_folder.Lock())
	{
		setState(QStringLiteral("error"), tr("Another copy of the app is installing an update."));
		return;
	}
	// The zip, the unpacked files and the previous version exist side by side
	const QStorageInfo storage(QCoreApplication::applicationDirPath());
	if(storage.isValid() && storage.bytesAvailable() < 4 * m_asset.size)
	{
		stopInstall(QStringLiteral("error"), tr("Not enough free disk space. The update needs %1 MB.").arg(4 * m_asset.size / (1024 * 1024)));
		return;
	}
	if(m_folder.CreateStaging())
	{
		m_download_file = new QFile(QDir(m_folder.StagingDir()).filePath(QStringLiteral("package.zip")), this);
		if(!m_download_file->open(QIODevice::WriteOnly | QIODevice::Truncate))
			cleanupDownload();
	}
	if(!m_download_file)
	{
		stopInstall(QStringLiteral("error"), tr("Could not create the update file in the app's folder."));
		return;
	}

	m_download_hash.reset();
	m_download_progress = 0;
	emit downloadProgressChanged();
	setState(QStringLiteral("downloading"), tr("Downloading %1...").arg(m_latest_version));

	QNetworkRequest req(m_asset.url);
	req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
	req.setRawHeader("User-Agent", "RemotePlay-Updater/1.0");
	req.setTransferTimeout(kDownloadStallMs);

	m_reply = m_nam->get(req);
	QNetworkReply *reply = m_reply;
	connect(reply, &QNetworkReply::redirected, this, [this, reply](const QUrl &target) {
		if(IsAllowedDownloadUrl(target))
		{
			emit reply->redirectAllowed();
		}
		else
		{
			cancel();
			setState(QStringLiteral("error"), tr("Refused redirect to unexpected host."));
		}
	});
	connect(reply, &QNetworkReply::readyRead, this, &AppUpdater::onDownloadReadyRead);
	connect(reply, &QNetworkReply::downloadProgress, this, &AppUpdater::onDownloadProgress);
	connect(reply, &QNetworkReply::finished, this, [this, reply]() {
		onDownloadFinished(reply);
	});
}

void AppUpdater::onDownloadReadyRead()
{
	if(!m_reply || !m_download_file)
		return;
	const QByteArray chunk = m_reply->readAll();
	if(m_download_file->size() + chunk.size() > m_asset.size)
	{
		cancel();
		setState(QStringLiteral("error"), tr("Update file is unexpectedly large; aborted."));
		return;
	}
	m_download_hash.addData(chunk);
	if(m_download_file->write(chunk) != chunk.size())
	{
		cancel();
		setState(QStringLiteral("error"), tr("Failed writing update file to disk."));
	}
}

void AppUpdater::onDownloadProgress(qint64 received, qint64 total)
{
	if(total <= 0)
		return;
	const int pct = static_cast<int>(qBound(qint64(0), (received * 100) / total, qint64(100)));
	if(pct != m_download_progress)
	{
		m_download_progress = pct;
		emit downloadProgressChanged();
	}
}

void AppUpdater::onDownloadFinished(QNetworkReply *reply)
{
	if(reply != m_reply)
	{
		reply->deleteLater();
		return;
	}
	onDownloadReadyRead();
	if(m_reply != reply)
	{
		reply->deleteLater();
		return;
	}
	m_reply = nullptr;
	const QNetworkReply::NetworkError err = reply->error();
	reply->deleteLater();

	const bool written = m_download_file && m_download_file->flush();
	const qint64 size = m_download_file ? m_download_file->size() : 0;
	cleanupDownload();
	if(err != QNetworkReply::NoError)
	{
		stopInstall(QStringLiteral("error"), tr("Download failed. Try again or open the GitHub page."));
		return;
	}
	if(!written || !DownloadMatches(m_asset, size, m_download_hash.result().toHex()))
	{
		stopInstall(QStringLiteral("error"), tr("The download is damaged. Nothing was changed, try again."));
		return;
	}
	unpack();
}

// Ends an installation that has not replaced anything
void AppUpdater::stopInstall(const QString &state, const QString &status)
{
	m_package_dir.clear();
	m_folder.ClearStaging();
	m_folder.Unlock();
	setState(state, status);
}

void AppUpdater::runStep(QProcess *process, int timeout_ms, void (AppUpdater::*done)())
{
	m_step = process;
	QTimer::singleShot(timeout_ms, process, [process]() { process->kill(); });
	// Also after errorOccurred(FailedToStart), which finished() does not follow
	connect(process, &QProcess::errorOccurred, this, [this, done](QProcess::ProcessError error) {
		if(error == QProcess::FailedToStart)
			(this->*done)();
	});
	connect(process, &QProcess::finished, this, [this, done]() { (this->*done)(); });
	StartWithoutDllDialog(process);
}

void AppUpdater::unpack()
{
	setState(QStringLiteral("installing"), tr("Unpacking and checking %1...").arg(m_latest_version));
	const QString unpacked = QDir(m_folder.StagingDir()).filePath(QStringLiteral("unpacked"));
	QDir().mkpath(unpacked);
	auto *tar = new QProcess(this);
	tar->setProgram(tarPath());
	// Relative, so that tar does not have to understand the name of the player's folder
	tar->setArguments({ QStringLiteral("-xf"), QStringLiteral("../package.zip") });
	tar->setWorkingDirectory(unpacked);
	tar->setStandardOutputFile(QProcess::nullDevice());
	tar->setStandardErrorFile(QProcess::nullDevice());
	runStep(tar, kUnpackTimeoutMs, &AppUpdater::checkPackage);
}

void AppUpdater::checkPackage()
{
	const bool unpacked = m_step->error() != QProcess::FailedToStart && m_step->exitStatus() == QProcess::NormalExit && m_step->exitCode() == 0;
	m_step->deleteLater();
	m_step = nullptr;
	const QString package = unpacked ? UpdateFolder::FindPackage(QDir(m_folder.StagingDir()).filePath(QStringLiteral("unpacked"))) : QString();
	if(package.isEmpty())
	{
		stopInstall(QStringLiteral("error"), tr("The update could not be unpacked. Nothing was changed."));
		return;
	}
	m_package_dir = package;
	auto *check = new QProcess(this);
	PrepareStartCheck(check, QDir(package).filePath(QStringLiteral("chiaki.exe")));
	runStep(check, kStartCheckTimeoutMs, &AppUpdater::install);
}

void AppUpdater::install()
{
	if(m_step) // the start check has just ended
	{
		const bool passed = m_step->error() != QProcess::FailedToStart && StartCheckPassed(m_step, m_latest_version);
		if(!passed)
			qCWarning(chiakiGui).noquote() << "[updater] start check failed, exit code" << m_step->exitCode() << m_step->readAllStandardError().trimmed();
		m_step->deleteLater();
		m_step = nullptr;
		if(!passed)
		{
			stopInstall(QStringLiteral("error"), tr("Version %1 does not start on this PC, so it was not installed.").arg(m_latest_version));
			return;
		}
	}
	if(m_stream_active || (m_busy && m_busy()))
	{
		setState(QStringLiteral("available"), m_stream_active
			? tr("Version %1 is downloaded. Stop the stream to install it.").arg(m_latest_version)
			: tr("Version %1 is downloaded. Install it when no stream is starting.").arg(m_latest_version));
		return;
	}

	setState(QStringLiteral("installing"), tr("Installing update and restarting..."));
	// Takes some seconds on this thread, so show the text first
	QTimer::singleShot(150, this, &AppUpdater::replaceFiles);
}

void AppUpdater::replaceFiles()
{
	if(m_stream_active || (m_busy && m_busy()))
	{
		install(); // says why it waits
		return;
	}
	const QString exe = QCoreApplication::applicationFilePath();
	QString why;
	if(!m_folder.Swap(m_package_dir, QFileInfo(exe).fileName(), QStringLiteral(CHIAKI_VERSION), &why))
	{
		qCWarning(chiakiGui).noquote() << "[updater] swap failed:" << why;
		stopInstall(QStringLiteral("error"), why);
		return;
	}
	m_package_dir.clear();
	qCInfo(chiakiGui).noquote() << "[updater] files replaced, starting" << m_latest_version;

	showWindows(false);
	auto *trial = new UpdateTrial(m_folder.StartedFile(), this);
	connect(trial, &UpdateTrial::finished, this, [this, trial, exe](bool ok) {
		trial->deleteLater();
		trialFinished(ok, exe);
	});
	if(!restart(exe, UPDATE_TRIAL_ENV, QStringLiteral("1"), trial))
		trialFinished(false, exe);
}

void AppUpdater::trialFinished(bool ok, const QString &exe)
{
	if(ok)
	{
		// The new version owns the marker now; closing this one must not clear it
		if(m_settings)
			m_settings->ReleaseVulkanStartupMarker();
		qCInfo(chiakiGui) << "[updater] the new version is up";
		QCoreApplication::quit();
		return;
	}
	if(m_settings)
	{
		// Left by the new version. It would make the old one give up on Vulkan.
		m_settings->SetVulkanStartupPending(false);
		m_settings->Sync();
	}
	QString why;
	const bool undone = m_folder.Undo(&why);
	const QString notice = undone
		? tr("Version %1 did not start, so version %2 is back.").arg(m_latest_version, QStringLiteral(CHIAKI_VERSION))
		: tr("Version %1 did not start, and version %2 could not be put back completely (%3). Run the latest Chiaki-Zero-Setup.exe, or unzip the latest zip over the folder of a portable copy.")
			.arg(m_latest_version, QStringLiteral(CHIAKI_VERSION), why);
	qCWarning(chiakiGui).noquote() << "[updater]" << notice;
	stopInstall(QStringLiteral("error"), notice);
	if(undone && restart(exe, UPDATE_NOTICE_ENV, notice, nullptr))
	{
		if(m_settings)
			m_settings->ReleaseVulkanStartupMarker();
		QCoreApplication::quit();
		return;
	}
	showWindows(true);
}

// Like QmlSettings::restartApplication(), but with a message to the new process
bool AppUpdater::restart(const QString &exe, const char *env_name, const QString &env_value, UpdateTrial *trial)
{
	if(m_settings)
	{
		if(m_settings->GetVulkanStartupPending())
			m_settings->SetVulkanStartupPending(false);
		m_settings->Sync();
	}
	QProcess process;
	process.setProgram(exe);
	process.setArguments(UpdateRestartArguments(QCoreApplication::arguments().mid(1)));
	QProcessEnvironment env = RestartEnvironment();
	env.insert(QLatin1String(env_name), env_value);
	process.setProcessEnvironment(env);
	return trial ? trial->Start(&process, kTrialTimeoutMs) : process.startDetached();
}

bool AppUpdater::SelfTest()
{
	bool all = true;
	auto report = [&all](const char *name, bool ok) {
		all = all && ok;
		qCInfo(chiakiGui).noquote() << "Updater selftest" << name << (ok ? "PASS" : "FAIL");
	};
	QTemporaryDir dir;
	if(!dir.isValid())
		return false;
	bool busy = false;
	AppUpdater updater(nullptr);
	updater.m_folder = UpdateFolder(dir.path());
	updater.setBusyCheck([&busy]() { return busy; });
	updater.m_latest_version = QStringLiteral("v9.0.0");
	updater.m_asset.url = QUrl(QStringLiteral("https://github.com/o/r/releases/download/v9/x.zip"));

	updater.m_folder.CreateStaging();
	updater.setState(QStringLiteral("downloading"), QString());
	updater.setStreamActive(true);
	report("a stream ends the download", updater.state() == QLatin1String("available") && !updater.canInstallInPlace()
		&& !QFileInfo::exists(updater.m_folder.StagingDir()));
	updater.setStreamActive(false);
	report("the update can be installed after the stream", updater.state() == QLatin1String("available") && updater.canInstallInPlace());

	// The package is checked, or already waits for its text to be drawn, when a stream is on its way
	for(void (AppUpdater::*step)() : { &AppUpdater::install, &AppUpdater::replaceFiles })
	{
		busy = true;
		updater.m_package_dir = dir.path();
		updater.setState(QStringLiteral("installing"), QString());
		(updater.*step)();
		report("a stream that is starting goes before the update", updater.state() == QLatin1String("available")
			&& updater.m_package_dir == dir.path());
	}
	return all;
}

void AppUpdater::showWindows(bool show)
{
	QGuiApplication::setQuitOnLastWindowClosed(show);
	if(show)
	{
		for(QWindow *window : std::as_const(m_hidden_windows))
			window->setVisible(true);
		m_hidden_windows.clear();
		return;
	}
	for(QWindow *window : QGuiApplication::topLevelWindows())
	{
		if(!window->isVisible())
			continue;
		m_hidden_windows.append(window);
		window->setVisible(false);
	}
}
