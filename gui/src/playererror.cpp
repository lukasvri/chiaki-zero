// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "playererror.h"

#include <QCoreApplication>
#include <QLoggingCategory>

#include <cstring>

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

static QString tr(const char *text)
{
	return QCoreApplication::translate("PlayerError", text);
}

PlayerError PlayerErrorForQuit(ChiakiQuitReason reason, bool was_connected, bool linking)
{
	const PlayerError lost = { tr("Connection lost"),
		tr("The connection to the console was lost. Check the network or Wi-Fi, then connect again.") };
	const QString not_connected = tr("Could not connect");
	// No default: the compiler then reports a new reason that has no text here
	switch(reason)
	{
		case CHIAKI_QUIT_REASON_STOPPED:
		case CHIAKI_QUIT_REASON_STREAM_CONNECTION_REMOTE_SHUTDOWN:
			return {}; // not errors
		case CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_IN_USE:
			return { not_connected, tr("Someone is already using Remote Play on this console. Close it there, then try again.") };
		case CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_CRASH:
			return { not_connected, tr("Remote Play stopped working on the console. Restart the console, then try again.") };
		case CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_VERSION_MISMATCH:
			return { not_connected, tr("The console and this app do not understand each other. Update the console's system software and this app.") };
		case CHIAKI_QUIT_REASON_PSN_REGIST_FAILED:
			// Every session over PSN registers first, also with a console that has long been linked
			if(!linking)
				return { not_connected, tr("Connecting over PlayStation Network failed. Check the internet connection and try again.") };
			return { not_connected, tr("Linking over PlayStation Network failed. Sign in again, or link with the 8-digit code.") };
		case CHIAKI_QUIT_REASON_STREAM_CONNECTION_REMOTE_DISCONNECTED:
			return { tr("Remote Play ended"),
				tr("The console ended Remote Play. Someone may have started it on another device or stopped it on the console.") };
		case CHIAKI_QUIT_REASON_CTRL_CONNECT_FAILED:
			if(was_connected)
				return lost;
			// The console answered the request before this one, so it is on and reachable
			return { not_connected, tr("The console did not accept the connection. Wait a few seconds and try again. Restart the console if it keeps happening.") };
		case CHIAKI_QUIT_REASON_STREAM_CONNECTION_UNKNOWN:
			if(was_connected)
				return lost;
			return { not_connected, tr("The stream from the console did not start. Check the network or Wi-Fi, then try again.") };
		case CHIAKI_QUIT_REASON_STREAM_CONNECTION_LOST:
			return lost; // only a stream that ran can be lost
		case CHIAKI_QUIT_REASON_NONE:
		case CHIAKI_QUIT_REASON_SESSION_REQUEST_UNKNOWN:
		case CHIAKI_QUIT_REASON_SESSION_REQUEST_CONNECTION_REFUSED:
		case CHIAKI_QUIT_REASON_CTRL_UNKNOWN:
		case CHIAKI_QUIT_REASON_CTRL_CONNECTION_REFUSED:
			break;
	}
	if(was_connected)
		return lost;
	// These reasons cover many causes, so this is a list of things to check
	return { not_connected, tr("The console did not answer, or it refused the connection. Check that it is on or in rest mode, that Remote Play is enabled on it and that this PC can reach it, then try again. If it is on, link the console again.") };
}

PlayerError PlayerErrorForStartFailure(Exception::Kind kind)
{
	const QString title = tr("The stream could not start");
	switch(kind)
	{
		case Exception::Kind::SavedLink:
			return { title, tr("The saved link to this console is damaged. Link the console again.") };
		case Exception::Kind::Address:
			return { title, tr("The address of this console was not found. Check the address and the network, then try again.") };
		case Exception::Kind::Decoder:
			return { title, tr("The video decoder could not start. Set Video decoder to Automatic in Settings and try again.") };
		case Exception::Kind::PsnConnection:
			return { title, tr("Connecting over PlayStation Network failed. Check the internet connection and try again.") };
		case Exception::Kind::PsnAccount:
			return { title, tr("Your PlayStation sign-in is not complete. Sign in again, then try again.") };
		case Exception::Kind::Wakeup:
			return { tr("Could not wake the console"), tr("The wake-up signal could not be sent. Check the network connection and try again.") };
		case Exception::Kind::Other:
			break;
	}
	return { title, tr("Something went wrong in the app. Restart it and try again.") };
}

static QString RegistReasonInLine(const QString &line)
{
	const struct { const char *text, *reason; } reasons[] = {
		{ "probably invalid PIN", "wrongPin" },
		{ "Invalid PSN ID", "psnFailed" },
		{ "HTTP code 403", "wrongPin" },
		{ "refused the registration search", "notInLinkMode" },
		{ "timed out waiting for search response", "notInLinkMode" },
		{ "failed to getaddrinfo", "unreachable" },
		{ "eventually failed to connect", "unreachable" },
		{ "tried all addresses", "unreachable" },
		{ "Regist connect failed", "unreachable" },
		{ "failed to send search", "unreachable" },
		{ "Remote is already in use", "inUse" },
		{ "Remote Play on Console crashed", "crashed" },
		{ "RP-Version mismatch", "versionMismatch" },
	};
	for(const auto &r : reasons)
		if(line.contains(QLatin1String(r.text)))
			return QLatin1String(r.reason);
	return QString();
}

QString RegistReasonFromLog(const QString &reason, const QString &line)
{
	const QString found = RegistReasonInLine(line);
	if(found.isEmpty())
		return reason;
	// The application reason line (wrong PIN, PSN id, in use, crash, version) is more specific than the HTTP
	// code line before it
	if(reason.isEmpty() || line.contains(QLatin1String("Application Reason"))
		|| found == QLatin1String("wrongPin") || found == QLatin1String("psnFailed"))
		return found;
	return reason;
}

bool PlayerErrorSelfTest()
{
	bool all = true;
	auto fail = [&all](const QString &what, const PlayerError &e) {
		all = false;
		qCWarning(chiakiGui).noquote() << "Player error selftest FAIL:" << what << "->" << e.title << "/" << e.text;
	};
	auto plain = [](const PlayerError &e) {
		if(e.title.isEmpty() || e.text.isEmpty())
			return false;
		for(const char *word : { "Ctrl", "RP-Version", "Session", "Unknown", "Regist", "Stream Connection", "invalid" })
			if((e.title + e.text).contains(QLatin1String(word)))
				return false;
		return true;
	};
	for(int r = CHIAKI_QUIT_REASON_NONE;; r++)
	{
		const auto reason = static_cast<ChiakiQuitReason>(r);
		if(r != CHIAKI_QUIT_REASON_NONE && !strcmp(chiaki_quit_reason_string(reason), "Unknown"))
			break; // past the last reason
		if(!chiaki_quit_reason_is_error(reason))
			continue;
		for(bool was_connected : { false, true })
		{
			const PlayerError e = PlayerErrorForQuit(reason, was_connected);
			if(!plain(e))
				fail(QStringLiteral("quit reason %1, connected %2").arg(r).arg(was_connected), e);
		}
	}
	for(auto kind : { Exception::Kind::Other, Exception::Kind::SavedLink, Exception::Kind::Address, Exception::Kind::Decoder,
			Exception::Kind::PsnConnection, Exception::Kind::PsnAccount, Exception::Kind::Wakeup })
	{
		const PlayerError e = PlayerErrorForStartFailure(kind);
		if(!plain(e))
			fail(QStringLiteral("start failure %1").arg(static_cast<int>(kind)), e);
	}

	// The console ending the session is not a network fault, and must not send the player looking for one
	const PlayerError ended = PlayerErrorForQuit(CHIAKI_QUIT_REASON_STREAM_CONNECTION_REMOTE_DISCONNECTED, true);
	if(ended.text.contains(QLatin1String("network"), Qt::CaseInsensitive) || ended.text.contains(QLatin1String("Wi-Fi"))
		|| !ended.text.contains(QLatin1String("another device")))
		fail(QStringLiteral("ended by the console"), ended);
	const PlayerError lost = PlayerErrorForQuit(CHIAKI_QUIT_REASON_STREAM_CONNECTION_UNKNOWN, true);
	if(!lost.text.contains(QLatin1String("network")))
		fail(QStringLiteral("lost connection"), lost);
	const PlayerError psn = PlayerErrorForQuit(CHIAKI_QUIT_REASON_PSN_REGIST_FAILED, false);
	if(psn.text.contains(QLatin1String("link"), Qt::CaseInsensitive) || psn.text.contains(QLatin1String("code"))
		|| !psn.text.contains(QLatin1String("try again")))
		fail(QStringLiteral("stream over PSN"), psn);
	const PlayerError link = PlayerErrorForQuit(CHIAKI_QUIT_REASON_PSN_REGIST_FAILED, false, true);
	if(!plain(link) || !link.text.contains(QLatin1String("8-digit code")))
		fail(QStringLiteral("linking over PSN"), link);
	// These two have a cause the player can act on
	const PlayerError no_answer = PlayerErrorForQuit(CHIAKI_QUIT_REASON_SESSION_REQUEST_UNKNOWN, false);
	for(auto reason : { CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_IN_USE, CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_VERSION_MISMATCH })
	{
		const PlayerError e = PlayerErrorForQuit(reason, false);
		if(e.text == no_answer.text)
			fail(QStringLiteral("quit reason %1 has the general text").arg(reason), e);
	}
	// The library also uses this reason when a console that no longer knows this PC refuses the request
	if(!no_answer.text.contains(QLatin1String("refused")) || !no_answer.text.contains(QLatin1String("link the console again")))
		fail(QStringLiteral("refused request"), no_answer);

	// Linking with a code: the console answers HTTP 403 for all of these, its own reason comes after it
	const struct { uint32_t code; const char *want; } regist[] = {
		{ CHIAKI_RP_APPLICATION_REASON_REGIST_FAILED, "wrongPin" },
		{ CHIAKI_RP_APPLICATION_REASON_INVALID_PSN_ID, "psnFailed" },
		{ CHIAKI_RP_APPLICATION_REASON_IN_USE, "inUse" },
		{ CHIAKI_RP_APPLICATION_REASON_CRASH, "crashed" },
		{ CHIAKI_RP_APPLICATION_REASON_RP_VERSION, "versionMismatch" },
		{ CHIAKI_RP_APPLICATION_REASON_UNKNOWN, "wrongPin" },
	};
	for(const auto &c : regist)
	{
		QString got = RegistReasonFromLog(QString(), QStringLiteral("Regist received HTTP code 403"));
		got = RegistReasonFromLog(got, QStringLiteral("Reported Application Reason: 0x%1 (%2)").arg(c.code, 0, 16)
			.arg(QLatin1String(chiaki_rp_application_reason_string(c.code))));
		got = RegistReasonFromLog(got, QStringLiteral("Regist eventually failed"));
		if(got == QLatin1String(c.want))
			continue;
		all = false;
		qCWarning(chiakiGui).noquote() << "Player error selftest FAIL: linking, application reason" << Qt::hex << c.code
			<< "->" << got << "want" << c.want;
	}
	qCInfo(chiakiGui) << "Player error selftest:" << (all ? "PASS" : "FAIL");
	return all;
}
