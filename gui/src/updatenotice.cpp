// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "updatenotice.h"
#include "appupdater.h"
#include "settings.h"

#include <QCoreApplication>
#include <QDateTime>
#include <QLoggingCategory>
#include <QSettings>
#include <QTimer>

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

namespace {
constexpr int kFirstStepMs = 5000; // the start itself comes first
constexpr int kBusyRetryMs = 30000;
constexpr qint64 kCheckEverySecs = 24 * 60 * 60;
}

UpdateNotice::UpdateNotice(AppUpdater *updater, Settings *settings, std::function<bool()> busy, QObject *parent)
	: QObject(parent)
	, m_updater(updater)
	, m_settings(settings)
	, m_busy(std::move(busy))
	, m_timer(new QTimer(this))
{
	m_timer->setSingleShot(true);
	connect(m_timer, &QTimer::timeout, this, &UpdateNotice::step);
	connect(m_updater, &AppUpdater::stateChanged, this, &UpdateNotice::onUpdaterChanged);
	m_timer->start(kFirstStepMs);
}

bool UpdateNotice::CheckDue(qint64 last_check, qint64 now)
{
	return last_check <= 0 || last_check > now || now - last_check >= kCheckEverySecs; // > now: the clock was put back
}

void UpdateNotice::onUpdaterChanged()
{
	if(m_asked)
		step();
	else if(m_updater->state() == QLatin1String("available")) // the player found it himself
		m_settings->SetUpdateNotifiedVersion(m_updater->latestVersion());
}

void UpdateNotice::step()
{
	const QString state = m_updater->state();
	if(!m_asked)
	{
		// Not idle: the player was faster, and the result of his check stays as it is
		const qint64 now = QDateTime::currentSecsSinceEpoch();
		if(InTestStore() || !m_settings->GetUpdateCheckOnStart() || !CheckDue(m_settings->GetUpdateLastCheck(), now)
			|| state != QLatin1String("idle") || m_updater->repo().isEmpty())
			return;
		if(m_busy())
		{
			m_timer->start(kBusyRetryMs);
			return;
		}
		// Saved before the answer, or a PC without internet would ask at every start
		m_settings->SetUpdateLastCheck(now);
		m_asked = true;
		qCInfo(chiakiGui) << "[updater] looking for a new version, as every day";
		m_updater->checkForUpdates();
		return;
	}

	if(state == QLatin1String("checking"))
		return; // onUpdaterChanged() follows
	const QString version = m_updater->latestVersion();
	if(state != QLatin1String("available") || version == m_settings->GetUpdateNotifiedVersion()
		|| !m_settings->GetUpdateCheckOnStart())
	{
		if(state == QLatin1String("error"))
			qCInfo(chiakiGui).noquote() << "[updater]" << m_updater->statusText();
		finish();
		return;
	}
	if(m_busy())
	{
		m_timer->start(kBusyRetryMs);
		return;
	}
	finish();
	m_settings->SetUpdateNotifiedVersion(version);
	emit found(version);
}

void UpdateNotice::finish()
{
	m_asked = false;
	m_timer->stop();
}

bool UpdateNoticeSelfTest()
{
	// Stands in for GitHub: counts the questions and answers when it is told to
	class FakeUpdater : public AppUpdater
	{
	public:
		using AppUpdater::AppUpdater;
		int asked = 0;
		void checkForUpdates() override
		{
			asked++;
			setState(QStringLiteral("checking"), QString());
		}
		void answer(const char *state, const char *version = "")
		{
			m_latest_version = QLatin1String(version);
			setState(QLatin1String(state), QLatin1String(state));
		}
	};

	bool all = true;
	auto report = [&all](const char *name, bool ok) {
		all = all && ok;
		qCInfo(chiakiGui).noquote() << "Update notice selftest" << name << (ok ? "PASS" : "FAIL");
	};

	const qint64 now = QDateTime::currentSecsSinceEpoch(), hour = 60 * 60;
	report("due when never checked", UpdateNotice::CheckDue(0, now));
	report("not due after 23 hours", !UpdateNotice::CheckDue(now - 23 * hour, now));
	report("due after 24 hours", UpdateNotice::CheckDue(now - 24 * hour, now));
	report("due when the clock was put back", UpdateNotice::CheckDue(now + hour, now));

	// A store of its own that is removed again
	const QString org = QCoreApplication::organizationName(), app = QCoreApplication::applicationName();
	QCoreApplication::setOrganizationName(QStringLiteral("ChiakiSelfTest"));
	QCoreApplication::setApplicationName(QStringLiteral("Notice%1").arg(QCoreApplication::applicationPid()));
	const QString name = QCoreApplication::applicationName();
	const QByteArray repo_env = qgetenv("CHIAKI_UPDATE_REPO");
	const bool repo_env_set = qEnvironmentVariableIsSet("CHIAKI_UPDATE_REPO");
	{
		Settings settings((QString()));
		{
			// Older versions let the player choose whose program is installed
			QSettings(QCoreApplication::organizationName(), name).setValue(QStringLiteral("settings/update_repo"), QStringLiteral("evil/repo"));
			qunsetenv("CHIAKI_UPDATE_REPO");
			report("a stored repository is ignored", AppUpdater(&settings).repo() == AppUpdater(nullptr).repo()
				&& AppUpdater(&settings).repo() != QLatin1String("evil/repo"));
			qputenv("CHIAKI_UPDATE_REPO", "test/mine"); // a build without a repository of its own does not check
			report("CHIAKI_UPDATE_REPO wins", AppUpdater(&settings).repo() == QLatin1String("test/mine"));
		}
		// One start of the app
		struct Start
		{
			bool busy = false;
			QStringList told;
			FakeUpdater updater;
			UpdateNotice notice;
			explicit Start(Settings *s) : updater(s), notice(&updater, s, [this]() { return busy; })
			{
				QObject::connect(&notice, &UpdateNotice::found, &notice, [this](const QString &v) { told.append(v); });
			}
		};
		auto forget = [&settings]() {
			settings.SetUpdateLastCheck(0);
			settings.SetUpdateNotifiedVersion(QString());
		};
		{
			Start s(&settings);
			s.notice.step();
			report("asks at start", s.updater.asked == 1 && s.updater.state() == QLatin1String("checking"));
			report("remembers the time before the answer", qAbs(settings.GetUpdateLastCheck() - now) < 60);
			s.updater.answer("available", "v9.0.0");
			report("tells about a new version", s.told == QStringList { QStringLiteral("v9.0.0") });
			report("does not download", s.updater.state() == QLatin1String("available"));
			s.updater.answer("available", "v9.0.0");
			s.notice.step();
			report("tells once", s.told.size() == 1 && s.updater.asked == 1);
		}
		{
			Start s(&settings);
			s.notice.step();
			report("does not ask twice a day", s.updater.asked == 0);
			Settings couch(QStringLiteral("Couch"));
			Start other(&couch);
			other.notice.step();
			report("does not ask again for another settings set", other.updater.asked == 0);
		}
		settings.SetUpdateLastCheck(now - 25 * hour);
		{
			Start s(&settings);
			s.notice.step();
			s.updater.answer("available", "v9.0.0");
			report("is silent about a version it told before", s.updater.asked == 1 && s.told.isEmpty());
		}
		settings.SetUpdateLastCheck(now - 25 * hour);
		{
			Start s(&settings);
			s.notice.step();
			s.updater.answer("available", "v9.1.0");
			report("tells about the version after that", s.told == QStringList { QStringLiteral("v9.1.0") });
		}
		for(const char *end : { "up_to_date", "error" })
		{
			forget();
			Start s(&settings);
			s.notice.step();
			s.updater.answer(end);
			s.notice.step();
			report("is silent without a new version", s.told.isEmpty() && s.updater.asked == 1
				&& settings.GetUpdateNotifiedVersion().isEmpty());
		}
		{
			forget();
			settings.SetUpdateCheckOnStart(false);
			Start s(&settings);
			s.notice.step();
			report("does not ask when switched off", s.updater.asked == 0 && settings.GetUpdateLastCheck() == 0);
			settings.SetUpdateCheckOnStart(true);
		}
		{
			// A stream is starting or running
			forget();
			Start s(&settings);
			s.busy = true;
			s.notice.step();
			report("does not ask during a stream", s.updater.asked == 0 && settings.GetUpdateLastCheck() == 0);
			s.busy = false;
			s.notice.step();
			report("asks after the stream", s.updater.asked == 1);
			s.busy = true;
			s.updater.answer("available", "v9.0.0");
			s.notice.step();
			report("does not tell during a stream", s.told.isEmpty() && settings.GetUpdateNotifiedVersion().isEmpty());
			s.busy = false;
			s.notice.step();
			report("tells after the stream", s.told.size() == 1 && s.updater.asked == 1);
		}
		{
			forget();
			Start s(&settings);
			s.notice.step();
			s.busy = true;
			s.updater.answer("available", "v9.0.0");
			settings.SetUpdateCheckOnStart(false);
			s.busy = false;
			s.notice.step();
			report("is silent when switched off during the stream", s.updater.asked == 1 && s.told.isEmpty());
			settings.SetUpdateCheckOnStart(true);
		}
		for(const char *state : { "checking", "available", "up_to_date", "error", "downloading", "installing" })
		{
			// The player pressed the button before the app looked by itself
			forget();
			Start s(&settings);
			s.updater.answer(state, "v9.0.0");
			s.notice.step();
			report("leaves the player's own check alone", s.updater.asked == 0 && s.updater.state() == QLatin1String(state)
				&& s.told.isEmpty());
		}
		{
			// Found, but the player started the download before the stream ended
			forget();
			Start s(&settings);
			s.notice.step();
			s.busy = true;
			s.updater.answer("available", "v9.0.0");
			s.updater.answer("downloading", "v9.0.0");
			s.busy = false;
			s.notice.step();
			report("is silent once the update is on its way", s.updater.asked == 1 && s.told.isEmpty());
		}
		{
			// What the player found himself is no news at the next start, for example after an update that did not start
			forget();
			{
				Start s(&settings);
				s.updater.checkForUpdates();
				s.updater.answer("available", "v9.0.0");
			}
			Start s(&settings);
			s.notice.step();
			s.updater.answer("available", "v9.0.0");
			report("is silent about a version the player found", s.updater.asked == 1 && s.told.isEmpty());
		}
	}
	for(const QString &set : { name, name + QStringLiteral("-Couch"), QStringLiteral("pl_render_params") })
		QSettings(QCoreApplication::organizationName(), set).clear();
	if(repo_env_set)
		qputenv("CHIAKI_UPDATE_REPO", repo_env);
	else
		qunsetenv("CHIAKI_UPDATE_REPO");
	QCoreApplication::setOrganizationName(org);
	QCoreApplication::setApplicationName(app);
	return all;
}
