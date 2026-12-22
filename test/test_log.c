// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "test_log.h"

#include <stdbool.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool initialized = false;
static ChiakiLog log_quiet;

ChiakiLog *get_test_log()
{
	if(!initialized)
		chiaki_log_init(&log_quiet, 0, NULL, NULL);
	return &log_quiet;
}

static void collect_cb(ChiakiLogLevel level, const char *msg, void *user)
{
	CollectedLog *collected = user;
	const size_t msg_size = strlen(msg);
	chiaki_mutex_lock(&collected->mutex);
	collected->text = realloc(collected->text, collected->size + msg_size + 6);
	collected->size += sprintf(collected->text + collected->size, "[%c] ", chiaki_log_level_char(level));
	memcpy(collected->text + collected->size, msg, msg_size);
	collected->size += msg_size;
	collected->text[collected->size++] = '\n';
	collected->text[collected->size] = '\0';
	chiaki_mutex_unlock(&collected->mutex);
}

void collected_log_init(CollectedLog *collected)
{
	chiaki_mutex_init(&collected->mutex, false);
	collected->text = calloc(1, 1);
	collected->size = 0;
	chiaki_log_init(&collected->log, CHIAKI_LOG_ALL, collect_cb, collected);
}

void collected_log_fini(CollectedLog *collected)
{
	chiaki_mutex_fini(&collected->mutex);
	free(collected->text);
}

static bool contains(const uint8_t *buf, size_t buf_size, const void *part, size_t part_size)
{
	for(size_t i = 0; i + part_size <= buf_size; i++)
	{
		if(memcmp(buf + i, part, part_size) == 0)
			return true;
	}
	return false;
}

bool collected_log_reveals(CollectedLog *collected, const void *secret, size_t secret_size)
{
	const char *log_text = collected->text;
	const size_t log_size = collected->size;
	if(contains((const uint8_t *)log_text, log_size, secret, secret_size))
		return true;

	char *hex = malloc(secret_size * 2 + 1);
	uint8_t *dumped = malloc(log_size + 1);
	size_t dumped_size = 0;
	for(size_t i = 0; i < secret_size; i++)
		sprintf(hex + i * 2, "%02x", ((const uint8_t *)secret)[i]);

	// The lines of chiaki_log_hexdump(): "[V] ", offset, then 16 times "xx "
	for(const char *line = log_text; line; line = strchr(line, '\n'))
	{
		if(*line == '\n')
			line++;
		unsigned int offset, byte;
		int pos = 0;
		if(strncmp(line, "[", 1) != 0 || sscanf(line + 3, "%x%n", &offset, &pos) != 1 || line[3 + pos] != ' ')
			continue;
		const char *cur = line + 3 + pos + 1;
		for(int i = 0; i < 16 && sscanf(cur, "%2x", &byte) == 1 && cur[0] != ' ' && cur[2] == ' '; i++, cur += 3)
			dumped[dumped_size++] = (uint8_t)byte;
	}

	const bool reveals = contains((const uint8_t *)log_text, log_size, hex, secret_size * 2)
		|| contains(dumped, dumped_size, secret, secret_size);
	free(hex);
	free(dumped);
	return reveals;
}
