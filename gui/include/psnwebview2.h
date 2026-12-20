// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PSNWEBVIEW2_H
#define CHIAKI_PSNWEBVIEW2_H

// Embedded PSN sign-in through Microsoft Edge WebView2 (Windows, CHIAKI_HAVE_WEBVIEW2). Stub; owned by
// the backend unit.
#ifdef _WIN32
bool PsnWebView2Available();
#else
inline bool PsnWebView2Available() { return false; }
#endif

#endif // CHIAKI_PSNWEBVIEW2_H
