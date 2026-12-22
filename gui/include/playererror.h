// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PLAYERERROR_H
#define CHIAKI_PLAYERERROR_H

#include "exception.h"

#include <chiaki/session.h>

#include <QString>

// What the player reads when something fails: what happened and what to do next. The technical text
// (chiaki_quit_reason_string, Exception::what) belongs in the log, so callers must write it there.
struct PlayerError
{
	QString title;
	QString text;
};

// was_connected: the stream was running before it ended
// linking: the session was only there to link the console over PlayStation Network
PlayerError PlayerErrorForQuit(ChiakiQuitReason reason, bool was_connected, bool linking = false);
PlayerError PlayerErrorForStartFailure(Exception::Kind kind);

// Why linking with a code fails, for QmlBackend::registrationFinished. Call it for each log line of the
// library (regist.c / session.c texts) with the reason so far; returns the reason from then on.
QString RegistReasonFromLog(const QString &reason, const QString &line);

// Runs in chiaki.exe --test-stream-profiles
bool PlayerErrorSelfTest();

#endif // CHIAKI_PLAYERERROR_H
