// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "playertext.h"

#include <QCoreApplication>
#include <QLoggingCategory>

Q_DECLARE_LOGGING_CATEGORY(chiakiGui)

QString PlayerVisibleName(const QString &name, const QString &address, bool streamer)
{
	if(!name.isEmpty() && name.compare(address, Qt::CaseInsensitive) != 0)
		return name;
	if(streamer && !address.isEmpty())
		return QCoreApplication::translate("PlayerText", "Console (address hidden)");
	return address;
}

bool PlayerTextSelfTest()
{
	bool all = true;
	const QString hidden = QStringLiteral("Console (address hidden)");
	const struct { const char *name, *address; bool streamer; QString want; } names[] = {
		{ "", "192.0.2.7", true, hidden },
		{ "192.0.2.7", "192.0.2.7", true, hidden },
		{ "2001:db8::7", "2001:DB8::7", true, hidden },
		{ "", "ps5.example.net", true, hidden },
		{ "Living room", "192.0.2.7", true, QStringLiteral("Living room") },
		{ "Living room", "", true, QStringLiteral("Living room") },
		{ "", "192.0.2.7", false, QStringLiteral("192.0.2.7") },
		{ "Living room", "192.0.2.7", false, QStringLiteral("Living room") },
		{ "", "", true, QString() },
	};
	for(const auto &c : names)
	{
		const QString got = PlayerVisibleName(QString::fromLatin1(c.name), QString::fromLatin1(c.address), c.streamer);
		if(got == c.want)
			continue;
		all = false;
		qCWarning(chiakiGui).noquote() << "Player text selftest FAIL: name" << c.name << "address" << c.address
			<< "streamer" << c.streamer << "->" << got << "want" << c.want;
	}
	qCInfo(chiakiGui) << "Player text selftest:" << (all ? "PASS" : "FAIL");
	return all;
}
