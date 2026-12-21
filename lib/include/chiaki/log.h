// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_LOG_H
#define CHIAKI_LOG_H

#include <stdint.h>
#include <stdlib.h>

#include "common.h"

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
	CHIAKI_LOG_DEBUG =		(1 << 4),
	CHIAKI_LOG_VERBOSE =	(1 << 3),
	CHIAKI_LOG_INFO =		(1 << 2),
	CHIAKI_LOG_WARNING =	(1 << 1),
	CHIAKI_LOG_ERROR =		(1 << 0)
} ChiakiLogLevel;

#define CHIAKI_LOG_ALL ((1 << 5) - 1)

CHIAKI_EXPORT char chiaki_log_level_char(ChiakiLogLevel level);

typedef void (*ChiakiLogCb)(ChiakiLogLevel level, const char *msg, void *user);

typedef struct chiaki_log_t
{
	uint32_t level_mask;
	ChiakiLogCb cb;
	void *user;
} ChiakiLog;

CHIAKI_EXPORT void chiaki_log_init(ChiakiLog *log, uint32_t level_mask, ChiakiLogCb cb, void *user);
CHIAKI_EXPORT void chiaki_log_set_level(ChiakiLog *log, uint32_t level_mask);

/**
 * Logging callback (ChiakiLogCb) that prints to stdout
 */
CHIAKI_EXPORT void chiaki_log_cb_print(ChiakiLogLevel level, const char *msg, void *user);

// Lets the compiler check the arguments, and with -Wformat-security that fmt is not text from elsewhere
#if defined(__MINGW32__) && !defined(__clang__)
__attribute__((format(gnu_printf, 3, 4)))
#elif defined(__GNUC__)
__attribute__((format(printf, 3, 4)))
#endif
CHIAKI_EXPORT void chiaki_log(ChiakiLog *log, ChiakiLogLevel level, const char *fmt, ...);
CHIAKI_EXPORT void chiaki_log_hexdump(ChiakiLog *log, ChiakiLogLevel level, const uint8_t *buf, size_t buf_size);
CHIAKI_EXPORT void chiaki_log_hexdump_raw(ChiakiLog *log, ChiakiLogLevel level, const uint8_t *buf, size_t buf_size);

/*
 * Players share their logs, so keys, tokens, account data and typed text must not get into them at any level.
 * Nothing can find such data in a hexdump afterwards. Use these for everything that may carry it.
 */

/**
 * Logs an HTTP header, or anything else made of "Name: value" lines, one line at a time.
 * Only values known to be harmless are written out, all others as their length.
 * @param buf Does not have to be null-terminated
 */
CHIAKI_EXPORT void chiaki_log_http(ChiakiLog *log, ChiakiLogLevel level, const char *buf, size_t buf_size);

/**
 * Logs JSON, also when it is broken, cut off or has more JSON escaped inside its strings.
 * All keys are written out, but only values known to be harmless, all others as their length.
 * @param what Goes in front of the JSON
 * @param json Does not have to be null-terminated
 */
CHIAKI_EXPORT void chiaki_log_json(ChiakiLog *log, ChiakiLogLevel level, const char *what, const char *json, size_t json_size);

#define CHIAKI_LOGD(log, ...) do { chiaki_log((log), CHIAKI_LOG_DEBUG, __VA_ARGS__); } while(0)
#define CHIAKI_LOGV(log, ...) do { chiaki_log((log), CHIAKI_LOG_VERBOSE, __VA_ARGS__); } while(0)
#define CHIAKI_LOGI(log, ...) do { chiaki_log((log), CHIAKI_LOG_INFO, __VA_ARGS__); } while(0)
#define CHIAKI_LOGW(log, ...) do { chiaki_log((log), CHIAKI_LOG_WARNING, __VA_ARGS__); } while(0)
#define CHIAKI_LOGE(log, ...) do { chiaki_log((log), CHIAKI_LOG_ERROR, __VA_ARGS__); } while(0)

typedef struct chiaki_log_sniffer_t
{
	ChiakiLog *forward_log; // The original log, where everything is forwarded
	ChiakiLog sniff_log; // The log where others will log into
	uint32_t sniff_level_mask;
	char *buf; // always null-terminated
	size_t buf_len; // strlen(buf)
} ChiakiLogSniffer;

CHIAKI_EXPORT void chiaki_log_sniffer_init(ChiakiLogSniffer *sniffer, uint32_t level_mask, ChiakiLog *forward_log);
CHIAKI_EXPORT void chiaki_log_sniffer_fini(ChiakiLogSniffer *sniffer);
static inline ChiakiLog *chiaki_log_sniffer_get_log(ChiakiLogSniffer *sniffer) { return &sniffer->sniff_log; }
static inline const char *chiaki_log_sniffer_get_buffer(ChiakiLogSniffer *sniffer) { return sniffer->buf; }

#ifdef __cplusplus
}
#endif

#endif //CHIAKI_LOG_H
