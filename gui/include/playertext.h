// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PLAYERTEXT_H
#define CHIAKI_PLAYERTEXT_H

#include <QString>

// The console name to show. A console without a name is shown by its address, which streamer mode hides.
// For display only: never look up or save a console by it.
QString PlayerVisibleName(const QString &name, const QString &address, bool streamer);

// Runs in chiaki.exe --test-stream-profiles
bool PlayerTextSelfTest();

#endif // CHIAKI_PLAYERTEXT_H
