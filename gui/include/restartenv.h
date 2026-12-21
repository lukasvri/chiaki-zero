// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#pragma once

#include <QProcessEnvironment>

// The environment for starting the app again: the system environment without the variables that are meant for
// one run only (renderer fallback, decoder notice). A new one of that kind is added in restartenv.cpp.
QProcessEnvironment RestartEnvironment();
