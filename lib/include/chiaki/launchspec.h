// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_LAUNCHSPEC_H
#define CHIAKI_LAUNCHSPEC_H

#include "common.h"

#include <stdint.h>
#include <stdlib.h>

#ifdef __cplusplus
extern "C" {
#endif

typedef struct chiaki_launch_spec_t
{
	ChiakiTarget target;
	unsigned int mtu;
	unsigned int rtt;
	uint8_t *handshake_key;
	unsigned int width;
	unsigned int height;
	unsigned int max_fps;
	ChiakiCodec codec;
	unsigned int bw_kbps_sent;
} ChiakiLaunchSpec;

// Stream experiments: name/value pairs set by the client before a session (NULL or "" clears).
// Names: CHIAKI_EXP_MIN_BW, CHIAKI_EXP_RTT, CHIAKI_EXP_BW_LOSS, CHIAKI_EXP_ENC_PROFILE,
// CHIAKI_EXP_ADAPTIVE, CHIAKI_EXP_CC_MS, CHIAKI_EXP_MIN_FPS.
// The table is protected by a statically initialised lock, so these may be called without chiaki_lib_init.
CHIAKI_EXPORT void chiaki_exp_set(const char *name, const char *value);
// Returns the value from the table, else getenv(name), else NULL. The pointer stays valid; its contents only
// change if the value itself is changed later (chiaki_exp_set or an edited experiment file).
CHIAKI_EXPORT const char *chiaki_exp_get(const char *name);
// Sets the experiment file (lines NAME=VALUE) that chiaki_exp_reload reads, as a UTF-8 path. NULL or "" resets it.
// Without a path, Windows reads %APPDATA%\Chiaki\Chiaki\chiaki_exp.txt and other platforms read no file.
CHIAKI_EXPORT void chiaki_exp_set_file(const char *utf8_path);
CHIAKI_EXPORT void chiaki_exp_reload(void);

CHIAKI_EXPORT int chiaki_launchspec_format(char *buf, size_t buf_size, ChiakiLaunchSpec *launch_spec);

#ifdef __cplusplus
}
#endif

#endif // CHIAKI_LAUNCHSPEC_H
