// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#pragma once

// Decisions about the picture (display rate, renderer recovery, decode path, detail filter), pure and testable:
// no settings, no window, no GPU. The callers collect the facts and act on the answer.

#include <vector>

// Whether every stream frame can be shown for the same number of refreshes. Windows cuts 59.94, 119.88 and
// 239.76 Hz down to 59, 119 and 239, so a rate one below a multiple fits too.
bool RefreshFits(unsigned int hz, unsigned int fps);
// cur_hz if it fits, otherwise the highest mode that fits and is not above it, otherwise 0
unsigned int BestRefreshHz(unsigned int cur_hz, const std::vector<unsigned int> &modes, unsigned int fps);

bool PictureSelfTest();
