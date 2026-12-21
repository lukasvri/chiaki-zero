// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <chiaki/log.h>

#include <stdio.h>
#include <stdarg.h>
#include <string.h>

CHIAKI_EXPORT char chiaki_log_level_char(ChiakiLogLevel level)
{
	switch(level)
	{
		case CHIAKI_LOG_VERBOSE:
			return 'V';
		case CHIAKI_LOG_DEBUG:
			return 'D';
		case CHIAKI_LOG_INFO:
			return 'I';
		case CHIAKI_LOG_WARNING:
			return 'W';
		case CHIAKI_LOG_ERROR:
			return 'E';
		default:
			return '?';
	}
}

CHIAKI_EXPORT void chiaki_log_init(ChiakiLog *log, uint32_t level_mask, ChiakiLogCb cb, void *user)
{
	log->level_mask = level_mask;
	log->cb = cb;
	log->user = user;
}

CHIAKI_EXPORT void chiaki_log_set_level(ChiakiLog *log, uint32_t level_mask)
{
	log->level_mask = level_mask;
}

CHIAKI_EXPORT void chiaki_log_cb_print(ChiakiLogLevel level, const char *msg, void *user)
{
	(void)user;

	char c = chiaki_log_level_char(level);
	const char *color = NULL;
	switch(level)
	{
		case CHIAKI_LOG_DEBUG:
			color = "34";
			break;
		case CHIAKI_LOG_WARNING:
			color = "33";
			break;
		case CHIAKI_LOG_ERROR:
			color = "31";
			break;
		default:
			break;
	}

	if(color)
		printf("\033[38;5;%sm", color);
	printf("[%c] ", c);
	if(color)
		printf("\033[0m");
	printf("%s\n", msg);
}

CHIAKI_EXPORT void chiaki_log(ChiakiLog *log, ChiakiLogLevel level, const char *fmt, ...)
{
	if(log && !(log->level_mask & level))
		return;

	va_list args;
	char buf[0x100];
	char *msg = buf;

	va_start(args, fmt);
	int written = vsnprintf(buf, sizeof(buf), fmt, args);
	va_end(args);

	if(written < 0)
		return;

	if(written >= sizeof(buf))
	{
		msg = malloc(written + 1);
		if(!msg)
			return;

		va_start(args, fmt);
		written = vsnprintf(msg, written + 1, fmt, args);
		va_end(args);

		if(written < 0)
		{
			free(msg);
			return;
		}
	}

	ChiakiLogCb cb = log && log->cb ? log->cb : chiaki_log_cb_print;
	void *user = log ? log->user : NULL;
	cb(level, msg, user);

	if(msg != buf)
		free(msg);
}

#define HEXDUMP_WIDTH 0x10

static const char hex_char[] = { '0', '1', '2', '3', '4', '5', '6', '7', '8', '9', 'a', 'b', 'c', 'd', 'e', 'f' };

CHIAKI_EXPORT void chiaki_log_hexdump(ChiakiLog *log, ChiakiLogLevel level, const uint8_t *buf, size_t buf_size)
{
	if(log && !(log->level_mask & level))
		return;

	chiaki_log(log, level, "offset 0  1  2  3  4  5  6  7  8  9  a  b  c  d  e  f  0123456789abcdef");

	size_t offset = 0;

	char hex_buf[HEXDUMP_WIDTH * 3 + 1];
	char ascii_buf[HEXDUMP_WIDTH + 1];
	for(size_t i=0; i<HEXDUMP_WIDTH; i++)
		hex_buf[i*3+2] = ' ';
	hex_buf[HEXDUMP_WIDTH*3] = '\0';
	ascii_buf[HEXDUMP_WIDTH] = '\0';

	while(buf_size > 0)
	{
		for(size_t i=0; i<HEXDUMP_WIDTH; i++)
		{
			if(i < buf_size)
			{
				uint8_t b = buf[i];
				hex_buf[i*3] = hex_char[b >> 4];
				hex_buf[i*3+1] = hex_char[b & 0xf];

				if(b > 0x20 && b < 0x7f)
					ascii_buf[i] = (char)b;
				else
					ascii_buf[i] = '.';
			}
			else
			{
				hex_buf[i*3] = ' ';
				hex_buf[i*3+1] = ' ';
				ascii_buf[i] = ' ';
			}

			hex_buf[i*3+2] = ' ';
		}

		chiaki_log(log, level, "%6zx %s%s", offset, hex_buf, ascii_buf);

		if(buf_size > HEXDUMP_WIDTH)
		{
			buf_size -= HEXDUMP_WIDTH;
			buf += HEXDUMP_WIDTH;
			offset += HEXDUMP_WIDTH;
		}
		else
			break;
	}
}

CHIAKI_EXPORT void chiaki_log_hexdump_raw(ChiakiLog *log, ChiakiLogLevel level, const uint8_t *buf, size_t buf_size)
{
	if(log && !(log->level_mask & level))
		return;

	char *str = malloc(buf_size * 2 + 1);
	if(!str)
		return;
	for(size_t i=0; i<buf_size; i++)
	{
		uint8_t v = buf[i];
		str[i*2+0] = hex_char[v >> 4];
		str[i*2+1] = hex_char[v & 0xf];
	}
	str[buf_size*2] = 0;
	chiaki_log(log, level, "%s", str);
	free(str);
}

static bool is_printable(const char *s, size_t size)
{
	for(size_t i=0; i<size; i++)
	{
		if(s[i] < 0x20 || s[i] > 0x7e)
			return false;
	}
	return true;
}

static bool is_name(const char *s, size_t size)
{
	if(size == 0 || size > 40)
		return false;
	for(size_t i=0; i<size; i++)
	{
		char c = s[i];
		if(!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') || (c >= '0' && c <= '9') || c == '-' || c == '_'))
			return false;
	}
	return true;
}

static bool name_in_list(const char *const *list, const char *name, size_t name_size)
{
	for(; *list; list++)
	{
		size_t i = 0;
		while(i < name_size && (*list)[i] && ((*list)[i] | 0x20) == (name[i] | 0x20)) // case-insensitive
			i++;
		if(i == name_size && !(*list)[i])
			return true;
	}
	return false;
}

// Never add a key, a nonce, an id of the account or a device, or anything encrypted
static const char *const http_loggable[] = {
	"User-Agent", "Connection", "Content-Length", "RP-Version", "RP-Application-Reason", "RP-ControllerType",
	"RP-ClientType", "RP-ConPath", "RP-PadProcNo", "RP-KeyType", "RP-SupportCmd", "RP-Prohibit", NULL
};

static bool is_http_start_line(const char *line, size_t size)
{
	static const char version[] = " HTTP/1.1";
	const size_t version_size = sizeof(version) - 1;
	if(size <= version_size || !is_printable(line, size))
		return false;
	return memcmp(line, version + 1, version_size - 1) == 0
		|| memcmp(line + size - version_size, version, version_size) == 0;
}

CHIAKI_EXPORT void chiaki_log_http(ChiakiLog *log, ChiakiLogLevel level, const char *buf, size_t buf_size)
{
	if(log && !(log->level_mask & level))
		return;

	const char *end = buf + buf_size;
	for(const char *line = buf; line < end;)
	{
		const char *nl = memchr(line, '\n', end - line);
		const char *next = nl ? nl + 1 : end;
		size_t size = (nl ? nl : end) - line;
		if(size > 0 && line[size - 1] == '\r')
			size--;

		const char *colon = size > 0 ? memchr(line, ':', size) : NULL;
		size_t name_size = colon ? (size_t)(colon - line) : 0;
		if(size == 0)
			; // the end of the header
		else if(line == buf && is_http_start_line(line, size))
			chiaki_log(log, level, "  %.*s", (int)size, line);
		else if(is_name(line, name_size))
		{
			const char *value = colon + 1;
			size_t value_size = size - name_size - 1;
			while(value_size > 0 && *value == ' ')
			{
				value++;
				value_size--;
			}
			if(name_in_list(http_loggable, line, name_size) && is_printable(value, value_size))
				chiaki_log(log, level, "  %.*s: %.*s", (int)name_size, line, (int)value_size, value);
			else
				chiaki_log(log, level, "  %.*s: <redacted, %zu chars>", (int)name_size, line, value_size);
		}
		else
			chiaki_log(log, level, "  <%zu bytes>", size);
		line = next;
	}
}

// Never add a key, a token, an address, a name, or an id of the account, a device or a session.
// Any new field from Sony is hidden until it is listed here.
static const char *const json_loggable[] = {
	"action", "channel", "clientType", "code", "commandType", "createdTimestamp", "dataType", "dataTypeSuffix",
	"error", "mappedPort", "messageDestination", "natType", "peerSid", "platform", "port", "protocolVer",
	"reqId", "roomId", "sid", "type", NULL
};

// JSON in a string in a string, as PSN has it, and one to spare
#define JSON_DEPTH_MAX 4

typedef struct
{
	char *buf;
	size_t size;
	size_t capacity;
	bool failed;
} JsonOut;

static void json_out(JsonOut *out, const char *s, size_t size)
{
	if(out->failed)
		return;
	if(size > out->capacity - out->size)
	{
		size_t capacity = (out->size + size) * 2 + 0x100;
		char *buf = realloc(out->buf, capacity);
		if(!buf)
		{
			out->failed = true;
			return;
		}
		out->buf = buf;
		out->capacity = capacity;
	}
	memcpy(out->buf + out->size, s, size);
	out->size += size;
}

static void json_out_hidden(JsonOut *out, size_t size)
{
	char s[32];
	int len = snprintf(s, sizeof(s), "<%zu chars>", size);
	if(len > 0)
		json_out(out, s, (size_t)len);
}

/** Size of a quote with the backslashes in front of it, 0 if there is none at s. */
static size_t json_quote_size(const char *s, const char *end)
{
	const char *cur = s;
	while(cur < end && *cur == '\\')
		cur++;
	return cur < end && *cur == '"' ? (size_t)(cur - s) + 1 : 0;
}

/**
 * Finds the quote that ends a string.
 * @param quote_size Size of the quote that started it: 1 for ", 2 for \" (JSON in a string), 4 for \\\" and so on.
 */
static const char *json_string_end(const char *s, const char *end, size_t quote_size)
{
	while(s < end)
	{
		size_t size = json_quote_size(s, end);
		// Smaller: the string around this one ends. Larger: escaped backslashes first, or a quote in the string.
		if(size > 0 && size < quote_size)
			return s;
		if(size > 0 && (size - quote_size) % (quote_size * 2) == 0)
			return s + size - quote_size;
		if(size > 0)
			s += size;
		else if(*s == '\\')
		{
			while(s < end && *s == '\\')
				s++;
		}
		else
			s++;
	}
	return end;
}

static bool is_json_structure(char c)
{
	return c == '{' || c == '}' || c == '[' || c == ']' || c == ':' || c == ',' || c == ' ' || c == '\t' || c == '\r' || c == '\n';
}

/*
 * A scanner rather than a parser, because most of what is worth logging is what could not be parsed. It starts from
 * the assumption that everything is secret, so text it gets out of step with is hidden, not shown.
 */
static void json_redact(JsonOut *out, const char *s, const char *end, unsigned int depth)
{
	bool loggable = false; // whether the next value may be shown
	while(s < end)
	{
		if(is_json_structure(*s))
		{
			if(*s != ':' && *s != ' ')
				loggable = false;
			json_out(out, s++, 1);
			continue;
		}

		size_t quote_size = json_quote_size(s, end);
		if(quote_size == 0)
		{
			// A number, true, false or null, or text outside of any string
			const char *start = s;
			while(s < end && !is_json_structure(*s) && json_quote_size(s, end) == 0)
				s++;
			size_t size = s - start;
			if((loggable && is_printable(start, size))
				|| (size == 4 && (memcmp(start, "true", 4) == 0 || memcmp(start, "null", 4) == 0))
				|| (size == 5 && memcmp(start, "false", 5) == 0))
				json_out(out, start, size);
			else
				json_out_hidden(out, size);
			loggable = false;
			continue;
		}

		const char *quote = s;
		const char *content = s + quote_size;
		const char *content_end = json_string_end(content, end, quote_size);
		size_t size = content_end - content;
		s = content_end;
		size_t end_quote_size = json_quote_size(s, end) == quote_size ? quote_size : 0;
		s += end_quote_size;
		const char *after = s;
		while(after < end && *after == ' ')
			after++;
		bool key = end_quote_size && after < end && *after == ':' && is_name(content, size);

		json_out(out, quote, quote_size);
		if(key || (loggable && end_quote_size && is_printable(content, size)))
			json_out(out, content, size);
		else if(memchr(content, '{', size) && depth < JSON_DEPTH_MAX)
			json_redact(out, content, content_end, depth + 1);
		else
			json_out_hidden(out, size);
		json_out(out, quote, end_quote_size);
		loggable = key && name_in_list(json_loggable, content, size);
	}
}

CHIAKI_EXPORT void chiaki_log_json(ChiakiLog *log, ChiakiLogLevel level, const char *what, const char *json, size_t json_size)
{
	if(log && !(log->level_mask & level))
		return;

	// Such as a web page with an error
	if(json_size == 0 || !memchr(json, '{', json_size))
	{
		chiaki_log(log, level, "%s <%zu bytes that are not JSON>", what, json_size);
		return;
	}

	JsonOut out = { 0 };
	json_redact(&out, json, json + json_size, 0);
	if(!out.failed)
		chiaki_log(log, level, "%s %.*s", what, (int)out.size, out.buf);
	free(out.buf);
}

static void log_sniffer_cb(ChiakiLogLevel level, const char *msg, void *user);

CHIAKI_EXPORT void chiaki_log_sniffer_init(ChiakiLogSniffer *sniffer, uint32_t level_mask, ChiakiLog *forward_log)
{
	sniffer->forward_log = forward_log;
	// level_mask is applied later and everything is forwarded unmasked, so use ALL here:
	chiaki_log_init(&sniffer->sniff_log, CHIAKI_LOG_ALL, log_sniffer_cb, sniffer);
	sniffer->sniff_level_mask = level_mask;
	sniffer->buf = calloc(1, 1);
	sniffer->buf_len = '\0';
}

CHIAKI_EXPORT void chiaki_log_sniffer_fini(ChiakiLogSniffer *sniffer)
{
	free(sniffer->buf);
}

static void log_sniffer_push(ChiakiLogSniffer *sniffer, ChiakiLogLevel level, const char *msg)
{
	size_t len = strlen(msg);
	if(!len)
		return;
	bool nl = sniffer->buf_len != 0;
	char *new_buf = realloc(sniffer->buf, sniffer->buf_len + (nl ? 1 : 0) + 4 + len + 1);
	if(!new_buf)
		return;
	sniffer->buf = new_buf;
	if(nl)
		sniffer->buf[sniffer->buf_len++] = '\n';
	sniffer->buf[sniffer->buf_len++] = '[';
	sniffer->buf[sniffer->buf_len++] = chiaki_log_level_char(level);
	sniffer->buf[sniffer->buf_len++] = ']';
	sniffer->buf[sniffer->buf_len++] = ' ';
	memcpy(sniffer->buf + sniffer->buf_len, msg, len);
	sniffer->buf_len += len;
	sniffer->buf[sniffer->buf_len] = '\0';
}

static void log_sniffer_cb(ChiakiLogLevel level, const char *msg, void *user)
{
	ChiakiLogSniffer *sniffer = user;
	if(level & sniffer->sniff_level_mask)
		log_sniffer_push(sniffer, level, msg);
	if(sniffer->forward_log)
		chiaki_log(sniffer->forward_log, level, "%s", msg);
}
