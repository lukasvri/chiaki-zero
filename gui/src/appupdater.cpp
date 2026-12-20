// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "appupdater.h"
#include "settings.h"

#include <chiaki/launchspec.h>

#include <QCoreApplication>
#include <QDateTime>
#include <QDesktopServices>
#include <QDir>
#include <QFile>
#include <QFileInfo>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLoggingCategory>
#include <QNetworkAccessManager>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QProcess>
#include <QRegularExpression>
#include <QTimer>
#include <QUrl>

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

namespace {
constexpr int kApiTimeoutMs = 15000;
constexpr qint64 kMinExeBytes = 1024 * 1024;       // 1 MB sanity floor for chiaki.exe
constexpr qint64 kMaxDownloadBytes = 250LL * 1024 * 1024; // 250 MB safety cap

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

bool isAllowedDownloadUrl(const QUrl &url)
{
	if(!url.isValid() || url.scheme() != QLatin1String("https"))
		return false;
	const QString host = url.host().toLower();
	return host == QLatin1String("github.com")
		|| host == QLatin1String("api.github.com")
		|| host.endsWith(QLatin1String(".githubusercontent.com"));
}
}

AppUpdater::AppUpdater(Settings *settings, QObject *parent)
	: QObject(parent)
	, m_settings(settings)
	, m_nam(new QNetworkAccessManager(this))
{
}

AppUpdater::~AppUpdater()
{
	cancel();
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
#ifdef Q_OS_WIN
	return !m_stream_active && !m_asset_url.isEmpty()
		&& m_asset_name.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive);
#else
	return false;
#endif
}

void AppUpdater::setStreamActive(bool active)
{
	if(m_stream_active == active)
		return;
	m_stream_active = active;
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
	if(m_state == QLatin1String("checking") || m_state == QLatin1String("downloading"))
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
	if(m_state == QLatin1String("checking") || m_state == QLatin1String("downloading"))
		return;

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
	m_asset_url.clear();
	m_asset_name.clear();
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

	// Prefer a direct chiaki.exe asset on Windows; fall back to any .exe asset.
	const QJsonArray assets = obj.value(QStringLiteral("assets")).toArray();
	QString fallback_exe_url, fallback_exe_name;
	for(const QJsonValue &v : assets)
	{
		const QJsonObject a = v.toObject();
		const QString name = a.value(QStringLiteral("name")).toString();
		const QString dl = a.value(QStringLiteral("browser_download_url")).toString();
		if(name.compare(QLatin1String("chiaki.exe"), Qt::CaseInsensitive) == 0)
		{
			m_asset_name = name;
			m_asset_url = dl;
			break;
		}
		if(fallback_exe_url.isEmpty() && name.endsWith(QLatin1String(".exe"), Qt::CaseInsensitive))
		{
			fallback_exe_name = name;
			fallback_exe_url = dl;
		}
	}
	if(m_asset_url.isEmpty() && !fallback_exe_url.isEmpty())
	{
		m_asset_name = fallback_exe_name;
		m_asset_url = fallback_exe_url;
	}

	const QString current = QStringLiteral(CHIAKI_VERSION);
	qCInfo(chiakiGui).noquote() << QStringLiteral("[updater] current=%1 latest=%2 asset=%3")
		.arg(current, m_latest_version, m_asset_name.isEmpty() ? QStringLiteral("none") : m_asset_name);

	if(isNewerVersion(m_latest_version, current))
		setState(QStringLiteral("available"), tr("New version available: %1").arg(m_latest_version));
	else
		setState(QStringLiteral("up_to_date"), tr("You already have the latest version (%1).").arg(current));
}

void AppUpdater::downloadAndInstall()
{
	if(m_state == QLatin1String("downloading"))
		return;
	if(m_stream_active)
	{
		setState(QStringLiteral("available"), tr("Stop the stream before installing an update."));
		return;
	}
	if(!canInstallInPlace())
	{
		const QUrl rel(m_release_url);
		if(isAllowedDownloadUrl(rel))
			QDesktopServices::openUrl(rel);
		else if(!m_release_url.isEmpty())
			setState(QStringLiteral("error"), tr("Refused to open unexpected release URL."));
		return;
	}

	const QUrl url(m_asset_url);
	if(!isAllowedDownloadUrl(url))
	{
		setState(QStringLiteral("error"), tr("Refused download from unexpected host."));
		return;
	}

	const QString dir_path = QDir::temp().filePath(QStringLiteral("remoteplay_update"));
	QDir().mkpath(dir_path);
	m_staged_path = QDir(dir_path).filePath(QStringLiteral("chiaki.new.exe"));
	QFile::remove(m_staged_path);

	m_download_file = new QFile(m_staged_path, this);
	if(!m_download_file->open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		cleanupDownload();
		setState(QStringLiteral("error"), tr("Could not create temporary update file."));
		return;
	}

	m_download_progress = 0;
	emit downloadProgressChanged();
	setState(QStringLiteral("downloading"), tr("Downloading %1...").arg(m_latest_version));

	QNetworkRequest req(url);
	req.setAttribute(QNetworkRequest::RedirectPolicyAttribute, QNetworkRequest::UserVerifiedRedirectPolicy);
	req.setRawHeader("User-Agent", "RemotePlay-Updater/1.0");

	m_reply = m_nam->get(req);
	QNetworkReply *reply = m_reply;
	connect(reply, &QNetworkReply::redirected, this, [this, reply](const QUrl &target) {
		if(isAllowedDownloadUrl(target))
		{
			emit reply->redirectAllowed();
		}
		else
		{
			cancel();
			QFile::remove(m_staged_path);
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
	if(m_download_file->size() + chunk.size() > kMaxDownloadBytes)
	{
		cancel();
		QFile::remove(m_staged_path);
		setState(QStringLiteral("error"), tr("Update file is unexpectedly large; aborted."));
		return;
	}
	if(m_download_file->write(chunk) != chunk.size())
	{
		cancel();
		QFile::remove(m_staged_path);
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

	if(m_download_file)
	{
		m_download_file->flush();
		m_download_file->close();
		delete m_download_file;
		m_download_file = nullptr;
	}

	if(err != QNetworkReply::NoError)
	{
		QFile::remove(m_staged_path);
		setState(QStringLiteral("error"), tr("Download failed. Try again or open the GitHub page."));
		return;
	}

	// Basic integrity check: size floor + Windows PE "MZ" magic bytes.
	QFile verify(m_staged_path);
	if(!verify.open(QIODevice::ReadOnly) || verify.size() < kMinExeBytes || verify.read(2) != QByteArray("MZ", 2))
	{
		verify.close();
		QFile::remove(m_staged_path);
		setState(QStringLiteral("error"), tr("Downloaded file is not a valid Windows executable."));
		return;
	}
	verify.close();

	if(m_stream_active)
	{
		setState(QStringLiteral("available"), tr("Stop the stream before installing an update."));
		return;
	}

	QString launch_err;
	if(!launchWindowsSwapScript(m_staged_path, &launch_err))
	{
		setState(QStringLiteral("error"), launch_err);
		return;
	}

	setState(QStringLiteral("ready"), tr("Installing update and restarting..."));
	QTimer::singleShot(150, qApp, &QCoreApplication::quit);
}

bool AppUpdater::launchWindowsSwapScript(const QString &staged_exe, QString *error_out)
{
#ifdef Q_OS_WIN
	const QString current_exe = QDir::toNativeSeparators(QCoreApplication::applicationFilePath());
	const QString staged_native = QDir::toNativeSeparators(staged_exe);
	const QString stamp = QDateTime::currentDateTime().toString(QStringLiteral("yyyyMMdd-HHmmss"));
	const QString backup_exe = current_exe + QStringLiteral(".bak-") + stamp;
	const qint64 pid = QCoreApplication::applicationPid();

	const QString bat_path = QDir(QFileInfo(staged_exe).absolutePath()).filePath(QStringLiteral("apply_update.bat"));
	QFile bat(bat_path);
	if(!bat.open(QIODevice::WriteOnly | QIODevice::Truncate))
	{
		if(error_out)
			*error_out = tr("Could not write updater helper script.");
		return false;
	}

	auto escBat = [](QString s) {
		return s.replace(QLatin1Char('%'), QStringLiteral("%%"));
	};

	// Wait for the current process to exit, keep a timestamped backup, swap in the new exe, and relaunch.
	const QString script = QStringLiteral(
		"@echo off\r\n"
		"chcp 65001 >nul\r\n"
		"setlocal\r\n"
		"set \"TARGET=%1\"\r\n"
		"set \"STAGED=%2\"\r\n"
		"set \"BACKUP=%3\"\r\n"
		"for /L %%i in (1,1,30) do (\r\n"
		"  tasklist /FI \"PID eq %4\" 2>nul | find \"%4\" >nul\r\n"
		"  if errorlevel 1 goto :ready\r\n"
		"  ping -n 2 127.0.0.1 >nul\r\n"
		")\r\n"
		":ready\r\n"
		"move /Y \"%TARGET%\" \"%BACKUP%\" >nul 2>&1\r\n"
		"if errorlevel 1 (\r\n"
		"  start \"\" \"%TARGET%\"\r\n"
		"  exit /b 1\r\n"
		")\r\n"
		"copy /Y \"%STAGED%\" \"%TARGET%\" >nul 2>&1\r\n"
		"if errorlevel 1 (\r\n"
		"  move /Y \"%BACKUP%\" \"%TARGET%\" >nul 2>&1\r\n"
		"  start \"\" \"%TARGET%\"\r\n"
		"  exit /b 1\r\n"
		")\r\n"
		"del /F /Q \"%STAGED%\" >nul 2>&1\r\n"
		"start \"\" \"%TARGET%\"\r\n"
		"del /F /Q \"%~f0\" >nul 2>&1\r\n"
	).arg(escBat(current_exe), escBat(staged_native), escBat(backup_exe), QString::number(pid));

	bat.write(script.toUtf8());
	bat.close();

	if(!QProcess::startDetached(QStringLiteral("cmd.exe"), { QStringLiteral("/c"), QDir::toNativeSeparators(bat_path) }))
	{
		if(error_out)
			*error_out = tr("Could not start updater helper.");
		return false;
	}
	qCInfo(chiakiGui).noquote() << QStringLiteral("[updater] launched swap script for %1 (backup %2)").arg(current_exe, backup_exe);
	return true;
#else
	Q_UNUSED(staged_exe);
	if(error_out)
		*error_out = tr("In-place updates are only supported on Windows.");
	return false;
#endif
}
