// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_TEST_LOG_H
#define CHIAKI_TEST_LOG_H

#include <chiaki/log.h>
#include <chiaki/thread.h>

#include <stdbool.h>

ChiakiLog *get_test_log();

/** A log at every level that keeps what is written to it, from any thread. */
typedef struct
{
	ChiakiLog log;
	ChiakiMutex mutex;
	char *text; // "[V] message", one per line
	size_t size;
} CollectedLog;

void collected_log_init(CollectedLog *collected);
void collected_log_fini(CollectedLog *collected);

/**
 * Whether bytes that must stay out of a log can be read from it: as text, as hex digits, or from the hexdumps.
 */
bool collected_log_reveals(CollectedLog *collected, const void *secret, size_t secret_size);

#endif // CHIAKI_LOG_QUIET_H
