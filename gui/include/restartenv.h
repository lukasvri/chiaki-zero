// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#pragma once

#include <QProcessEnvironment>

/** The environment for a new copy of the app: this one's, without the variables that apply to a single run. */
QProcessEnvironment RestartEnvironment();
