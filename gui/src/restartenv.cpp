// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "restartenv.h"

QProcessEnvironment RestartEnvironment()
{
	QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
	env.remove(QStringLiteral("CHIAKI_FORCE_VULKAN_FALLBACK"));
	env.remove(QStringLiteral("CHIAKI_FORCE_VULKAN_FALLBACK_REASON"));
	env.remove(QStringLiteral("CHIAKI_DECODER_FALLBACK_NOTICE"));
	return env;
}
