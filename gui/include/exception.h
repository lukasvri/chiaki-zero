// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_EXCEPTION_H
#define CHIAKI_EXCEPTION_H

#include <exception>

#include <QString>

class Exception : public std::exception
{
	public:
		// What failed, for the text the player sees (PlayerErrorForStartFailure). what() is for the log.
		enum class Kind { Other, SavedLink, Address, Decoder, PsnConnection, PsnAccount, Wakeup };

	private:
		QByteArray msg;
		Kind kind;

	public:
		explicit Exception(const QString &msg, Kind kind = Kind::Other) : msg(msg.toLocal8Bit()), kind(kind) {}
		const char *what() const noexcept override { return msg.constData(); }
		Kind GetKind() const { return kind; }
};

#endif // CHIAKI_EXCEPTION_H
