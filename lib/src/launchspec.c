// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <chiaki/launchspec.h>
#include <chiaki/session.h>
#include <chiaki/base64.h>

#include <errno.h>
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <windows.h>
#include <wchar.h>
#else
#include <pthread.h>
#endif

// Stream experiments: the client sets these before a session to try other LaunchSpec values
// (see QmlBackend::createSession). Unset means the stock value.
#define EXP_MAX 32
#define EXP_FILE_MAX 32
#define EXP_PATH_MAX 1024

// A slot whose name is set but whose value is empty is a cleared key ("tombstone"). Slots are never handed to a
// different key during a reload, and a value is only rewritten when it really changed, so a reader that holds the
// pointer returned by chiaki_exp_get for an unchanged key never sees a half-written string.
// from_file: the entry came from chiaki_exp.txt, so a reload that no longer finds it clears it again.
// Entries set by the GUI (chiaki_exp_set) keep from_file = false and survive a reload.
static struct { char name[32]; char value[32]; bool from_file; } exp_table[EXP_MAX];
static char exp_file_path[EXP_PATH_MAX]; // UTF-8, empty = platform fallback (see exp_open_file)

// Statically initialised on purpose: cli/ and test/ never call chiaki_lib_init.
#ifdef _WIN32
static SRWLOCK exp_lock = SRWLOCK_INIT;
static void exp_lock_acquire(void) { AcquireSRWLockExclusive(&exp_lock); }
static void exp_lock_release(void) { ReleaseSRWLockExclusive(&exp_lock); }
#else
static pthread_mutex_t exp_lock = PTHREAD_MUTEX_INITIALIZER;
static void exp_lock_acquire(void) { pthread_mutex_lock(&exp_lock); }
static void exp_lock_release(void) { pthread_mutex_unlock(&exp_lock); }
#endif

// Caller holds exp_lock. reuse_cleared: a cleared slot of another key may be taken when no unused slot is left
// (only allowed from chiaki_exp_set, which the client calls before a session, never from a reload).
static void exp_set_locked(const char *name, const char *value, bool from_file, bool reuse_cleared)
{
	if(!name || !*name || strlen(name) >= sizeof(exp_table[0].name))
		return;
	int unused_slot = -1;
	int cleared_slot = -1;
	for(int i = 0; i < EXP_MAX; i++)
	{
		if(!exp_table[i].name[0])
		{
			if(unused_slot < 0)
				unused_slot = i;
			continue;
		}
		if(strcmp(exp_table[i].name, name) == 0)
		{
			if(!value || !*value)
			{
				exp_table[i].value[0] = 0;
				exp_table[i].from_file = false;
			}
			else
			{
				char v[sizeof(exp_table[0].value)];
				snprintf(v, sizeof(v), "%s", value);
				if(strcmp(exp_table[i].value, v) != 0)
					memcpy(exp_table[i].value, v, sizeof(v));
				exp_table[i].from_file = from_file;
			}
			return;
		}
		if(!exp_table[i].value[0] && cleared_slot < 0)
			cleared_slot = i;
	}
	if(!value || !*value)
		return;
	int slot = unused_slot;
	if(slot < 0 && reuse_cleared)
		slot = cleared_slot;
	if(slot < 0)
	{
		CHIAKI_LOGW(NULL, "Stream experiment table full (%d entries), %s=%s ignored", EXP_MAX, name, value);
		return;
	}
	snprintf(exp_table[slot].value, sizeof(exp_table[slot].value), "%s", value);
	exp_table[slot].from_file = from_file;
	snprintf(exp_table[slot].name, sizeof(exp_table[slot].name), "%s", name);
}

CHIAKI_EXPORT void chiaki_exp_set(const char *name, const char *value)
{
	exp_lock_acquire();
	exp_set_locked(name, value, false, true);
	exp_lock_release();
}

CHIAKI_EXPORT void chiaki_exp_set_file(const char *utf8_path)
{
	exp_lock_acquire();
	if(!utf8_path || strlen(utf8_path) >= sizeof(exp_file_path))
	{
		if(utf8_path)
			CHIAKI_LOGW(NULL, "chiaki_exp.txt path too long, ignored");
		exp_file_path[0] = 0;
	}
	else
		snprintf(exp_file_path, sizeof(exp_file_path), "%s", utf8_path);
	exp_lock_release();
}

// Path set by chiaki_exp_set_file, else on Windows %APPDATA%\Chiaki\Chiaki\chiaki_exp.txt (as before);
// elsewhere no file is read unless the client set a path.
static FILE *exp_open_file(void)
{
	char path[EXP_PATH_MAX];
	exp_lock_acquire();
	memcpy(path, exp_file_path, sizeof(path));
	exp_lock_release();
#ifdef _WIN32
	wchar_t wpath[EXP_PATH_MAX];
	if(path[0])
	{
		if(!MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, path, -1, wpath, EXP_PATH_MAX))
			return NULL;
	}
	else
	{
		static const wchar_t suffix[] = L"\\Chiaki\\Chiaki\\chiaki_exp.txt";
		const wchar_t *appdata = _wgetenv(L"APPDATA");
		if(!appdata || !*appdata)
			return NULL;
		size_t len = wcslen(appdata);
		if(len + wcslen(suffix) >= EXP_PATH_MAX)
			return NULL;
		memcpy(wpath, appdata, len * sizeof(wchar_t));
		memcpy(wpath + len, suffix, sizeof(suffix));
	}
	return _wfopen(wpath, L"r");
#else
	if(!path[0])
		return NULL;
	return fopen(path, "r");
#endif
}

// Read the experiment file (lines NAME=VALUE) once per session start.
// The file is parsed into a local table first, without the lock. Then, under the lock, entries that came from an
// earlier read of the file and are no longer in it are cleared (before, a key deleted from the file stayed in force
// until the app restarted), and the current lines are applied in place, so a key that is still in the file is never
// briefly missing for session threads that read the table meanwhile. A missing file clears all file entries.
static void exp_load_file(void)
{
	struct { char name[32]; char value[32]; } loaded[EXP_FILE_MAX]; // 2 KB on the stack; not static, reload runs on several threads
	size_t loaded_count = 0;
	FILE *f = exp_open_file();
	if(f)
	{
		char line[128];
		while(fgets(line, sizeof(line), f))
		{
			char *eq = strchr(line, '=');
			if(!eq || line[0] == '#')
				continue;
			*eq = 0;
			char *val = eq + 1;
			val[strcspn(val, "\r\n \t")] = 0;
			char *name = line;
			while(*name == ' ' || *name == '\t')
				name++;
			name[strcspn(name, " \t")] = 0;
			if(!*name || !*val || strlen(name) >= sizeof(loaded[0].name))
				continue;
			size_t j;
			for(j = 0; j < loaded_count; j++)
				if(strcmp(loaded[j].name, name) == 0)
					break; // a later line for the same key wins, as before
			if(j == loaded_count)
			{
				if(loaded_count == sizeof(loaded) / sizeof(loaded[0]))
				{
					CHIAKI_LOGW(NULL, "chiaki_exp.txt: too many entries, %s ignored", name);
					continue;
				}
				loaded_count++;
			}
			snprintf(loaded[j].name, sizeof(loaded[j].name), "%s", name);
			snprintf(loaded[j].value, sizeof(loaded[j].value), "%s", val);
		}
		fclose(f);
	}

	exp_lock_acquire();
	for(int i = 0; i < EXP_MAX; i++)
	{
		if(!exp_table[i].name[0] || !exp_table[i].from_file)
			continue;
		bool still_there = false;
		for(size_t j = 0; j < loaded_count && !still_there; j++)
			still_there = strcmp(loaded[j].name, exp_table[i].name) == 0;
		if(!still_there)
		{
			exp_table[i].value[0] = 0;
			exp_table[i].from_file = false;
		}
	}
	for(size_t j = 0; j < loaded_count; j++)
		exp_set_locked(loaded[j].name, loaded[j].value, true, false);
	exp_lock_release();
}

CHIAKI_EXPORT void chiaki_exp_reload(void)
{
	exp_load_file();
}

CHIAKI_EXPORT const char *chiaki_exp_get(const char *name)
{
	if(!name || !*name)
		return NULL;
	const char *r = NULL;
	exp_lock_acquire();
	for(int i = 0; i < EXP_MAX; i++)
	{
		if(exp_table[i].name[0] && exp_table[i].value[0] && strcmp(exp_table[i].name, name) == 0)
		{
			r = exp_table[i].value;
			break;
		}
	}
	exp_lock_release();
	return r ? r : getenv(name);
}

static const char *exp_str(const char *name, const char *def)
{
	const char *v = chiaki_exp_get(name);
	return (v && *v && strlen(v) < 32 && !strpbrk(v, "\"\\")) ? v : def;
}

static unsigned int exp_uint(const char *name, unsigned int def)
{
	const char *v = chiaki_exp_get(name);
	if(!v || !*v)
		return def;
	// Only a plain non-negative decimal number is accepted. "abc", "on", "-1", "5x" and values above UINT_MAX fall
	// back to the default instead of becoming 0, a huge number (strtoul negates "-1") or a truncated value.
	if(strchr(v, '-'))
		return def;
	char *end = NULL;
	errno = 0;
	unsigned long n = strtoul(v, &end, 10);
	if(end == v || *end || errno == ERANGE || n > UINT_MAX)
		return def;
	return (unsigned int)n;
}

// CHIAKI_EXP_BW_LOSS goes into the JSON as a bare number, so it is parsed and printed here instead of being passed
// through: only plain decimals in 0..1 ("0.01", ".5", "1") are accepted, anything else gives the stock 0.001000.
// Parsing and printing are done by hand, without strtod/%f, because both follow LC_NUMERIC and a front-end that
// sets a locale with a decimal comma (Qt does on Linux) would otherwise send "0,001000".
static void exp_bw_loss(char *buf, size_t buf_size)
{
	unsigned long micro = 1000; // 0.001000
	const char *v = chiaki_exp_get("CHIAKI_EXP_BW_LOSS");
	if(v && *v)
	{
		const char *p = v;
		unsigned long int_part = 0;
		unsigned long frac = 0;
		unsigned long frac_scale = 100000;
		bool digits = false;
		bool ok = true;
		while(*p >= '0' && *p <= '9')
		{
			int_part = int_part * 10 + (unsigned long)(*p - '0');
			if(int_part > 1)
				ok = false;
			digits = true;
			p++;
		}
		if(ok && *p == '.')
		{
			p++;
			while(*p >= '0' && *p <= '9')
			{
				frac += (unsigned long)(*p - '0') * frac_scale; // digits after the 6th are dropped
				frac_scale /= 10;
				digits = true;
				p++;
			}
		}
		if(ok && digits && !*p)
		{
			unsigned long value = int_part * 1000000ul + frac;
			if(value <= 1000000ul)
				micro = value;
		}
	}
	snprintf(buf, buf_size, "%lu.%06lu", micro / 1000000ul, micro % 1000000ul);
}

static const char launchspec_fmt[] =
	"{"
		"\"sessionId\":\"sessionId4321\","
		"\"streamResolutions\":["
			"%s" // 0: resolution entries, see format_resolution()
		"],"
		"\"network\":{"
			"\"bwKbpsSent\":%u," // 3
			"\"bwLoss\":%s,"
			"\"mtu\":%u," // 4
			"\"rtt\":%u," // 5
			"\"ports\":[53,2053]"
		"},"
		"\"slotId\":1,"
		"\"appSpecification\":{"
			"\"minFps\":%u,"
			"\"minBandwidth\":%u,"
			"\"extTitleId\":\"ps3\","
			"\"version\":1,"
			"\"timeLimit\":1,"
			"\"startTimeout\":100,"
			"\"afkTimeout\":100,"
			"\"afkTimeoutDisconnect\":100"
		"},"
		"\"konan\":{"
			"\"ps3AccessToken\":\"accessToken\","
			"\"ps3RefreshToken\":\"refreshToken\""
		"},\"requestGameSpecification\":{"
			"\"model\":\"bravia_tv\","
			"\"platform\":\"android\","
			"\"audioChannels\":\"5.1\","
			"\"language\":\"sp\","
			"\"acceptButton\":\"X\","
			"\"connectedControllers\":[\"xinput\",\"ds3\",\"ds4\"],"
			"\"yuvCoefficient\":\"bt601\","
			"\"videoEncoderProfile\":\"%s\","
			"\"audioEncoderProfile\":\"audio1\"" // 6
			"%s"
		"},"
		"\"userProfile\":{"
			"\"onlineId\":\"psnId\","
			"\"npId\":\"npId\","
			"\"region\":\"US\","
			"\"languagesUsed\":[\"en\",\"jp\"]"
		"},"
		"%s" // 7
		"%s" // 8
		"\"handshakeKey\":\"%s\"" // 9
	"}";

static int format_resolution(char *buf, size_t buf_size, unsigned int width, unsigned int height, unsigned int max_fps, unsigned int score)
{
	return snprintf(buf, buf_size,
		"{"
			"\"resolution\":"
			"{"
				"\"width\":%u,"
				"\"height\":%u"
			"},"
			"\"maxFps\":%u,"
			"\"score\":%u"
		"}", width, height, max_fps, score);
}

CHIAKI_EXPORT int chiaki_launchspec_format(char *buf, size_t buf_size, ChiakiLaunchSpec *launch_spec)
{
	char handshake_key_b64[CHIAKI_HANDSHAKE_KEY_SIZE * 2];
	ChiakiErrorCode err = chiaki_base64_encode(launch_spec->handshake_key, CHIAKI_HANDSHAKE_KEY_SIZE, handshake_key_b64, sizeof(handshake_key_b64));
	if(err != CHIAKI_ERR_SUCCESS)
		return -1;

	char *extras[3];
	char adaptive[64]; // on the stack (was static): chiaki_launchspec_format must be reentrant
	if(chiaki_target_is_ps5(launch_spec->target)) // TODO: probably also for ps4, but only 12
	{
		snprintf(adaptive, sizeof(adaptive), ",\"adaptiveStreamMode\": \"%s\"", exp_str("CHIAKI_EXP_ADAPTIVE", "resize"));
		extras[0] = adaptive;
		extras[1] = chiaki_codec_is_h265(launch_spec->codec)
			? "\"videoCodec\":\"hevc\","
			: "\"videoCodec\":\"avc\",";
		extras[2] = chiaki_codec_is_hdr(launch_spec->codec)
			? "\"dynamicRange\":\"HDR\","
			: "\"dynamicRange\":\"SDR\",";
	}
	else
		extras[0] = extras[1] = extras[2] = "";

	// Experiment: ask the console for a higher stream resolution than the 1080p preset
	// (e.g. CHIAKI_EXP_WIDTH=2560 CHIAKI_EXP_HEIGHT=1440 in chiaki_exp.txt). PS5 test 2026-12-05: 2560x1440 is
	// refused with "Nagare did not init! AvCap failed to initialize video: [InitResult:-6]", with hw4.1 and hw5.1 alike.
	const unsigned int max_fps = exp_uint("CHIAKI_EXP_MAX_FPS", launch_spec->max_fps);
	char resolutions[256];
	unsigned int res_list = exp_uint("CHIAKI_EXP_RES_LIST", 0);
	int res_written;
	if(res_list == 1440 || res_list == 2160)
	{
		// Experiment: offer two resolutions (higher one preferred, 1080p as fallback) instead of a single
		// one, like a client that lets the console pick; the console answers with the Video Profiles it accepts.
		int a = format_resolution(resolutions, sizeof(resolutions),
			res_list == 2160 ? 3840 : 2560, res_list, max_fps, 10);
		if(a < 0 || (size_t)a + 1 >= sizeof(resolutions))
			return -1;
		resolutions[a++] = ',';
		res_written = format_resolution(resolutions + a, sizeof(resolutions) - a, 1920, 1080, max_fps,
			exp_uint("CHIAKI_EXP_RES_LIST_SCORE2", 5));
		if(res_written >= 0)
			res_written += a;
	}
	else
		res_written = format_resolution(resolutions, sizeof(resolutions),
			exp_uint("CHIAKI_EXP_WIDTH", launch_spec->width), exp_uint("CHIAKI_EXP_HEIGHT", launch_spec->height), max_fps, 10);
	if(res_written < 0 || (size_t)res_written >= sizeof(resolutions))
		return -1;

	char bw_loss[32];
	exp_bw_loss(bw_loss, sizeof(bw_loss));

	int written = snprintf(buf, buf_size, launchspec_fmt,
			resolutions,
			launch_spec->bw_kbps_sent, bw_loss, launch_spec->mtu,
			exp_uint("CHIAKI_EXP_RTT", launch_spec->rtt),
			// minBandwidth: upstream's 0 by default. The client can push CHIAKI_EXP_MIN_BW (the GUI sends the
			// requested bitrate for PS5 targets: measured +35 % real bitrate from a PS5, 2026-12-05).
			exp_uint("CHIAKI_EXP_MIN_FPS", 30), exp_uint("CHIAKI_EXP_MIN_BW", 0),
			exp_str("CHIAKI_EXP_ENC_PROFILE", "hw4.1"),
			extras[0], extras[1], extras[2], handshake_key_b64);
	if(written < 0 || (size_t)written >= buf_size)
		return -1;
	return written;
}
