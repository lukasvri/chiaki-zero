// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#pragma once

#include <QObject>
#include <QString>

#include <functional>

class AppUpdater;
class Settings;
class QTimer;

// Looks for a new version after the start and tells the player once per version. It asks GitHub at most once a day,
// can be switched off, and never downloads anything. While a stream runs or is starting it waits.
class UpdateNotice : public QObject
{
	Q_OBJECT

public:
	// busy: whether a stream runs or is starting
	UpdateNotice(AppUpdater *updater, Settings *settings, std::function<bool()> busy, QObject *parent = nullptr);
	void setSettings(Settings *settings) { m_settings = settings; }

	// Times in seconds since 1970, last_check 0 = never
	static bool CheckDue(qint64 last_check, qint64 now);
	// Asks, tells or waits, whichever is next. Runs by itself, public only for the self-test.
	void step();

signals:
	void found(const QString &version);

private:
	void onUpdaterChanged();
	void finish();

	AppUpdater *m_updater;
	Settings *m_settings;
	std::function<bool()> m_busy;
	QTimer *m_timer;
	bool m_asked = false; // the updater is answering, or has answered, this object's question
};

// Runs in chiaki.exe --test-stream-profiles
bool UpdateNoticeSelfTest();
