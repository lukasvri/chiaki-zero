// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

/*
 * Session life cycle without a console, on loopback and on every platform: a new
 * attempt after a failed one, cancelling while connecting, linking over PSN with a
 * console that does not answer, leftovers on a hole punching socket, and what is
 * reported when a video frame cannot be rebuilt.
 */

#include <munit.h>

#include <chiaki/session.h>
#include <chiaki/remote/holepunch.h>
#include <chiaki/senkusha.h>
#include <chiaki/streamconnection.h>
#include <chiaki/videoreceiver.h>
#include <chiaki/random.h>
#include <chiaki/takion.h>
#include <chiaki/thread.h>
#include <chiaki/time.h>

#include "test_log.h"

#ifndef _WIN32
#include <unistd.h>
#endif

// The two steps of a PSN link that can fail before anything is sent.
static bool rudp_init_fails, regist_start_fails;
static unsigned int regist_cleanups; // of a registration that never started

static ChiakiRudp test_rudp_init(chiaki_socket_t *sock, ChiakiLog *log)
{
	return rudp_init_fails ? NULL : chiaki_rudp_init(sock, log);
}

static ChiakiErrorCode test_regist_start(ChiakiRegist *regist, ChiakiLog *log, const ChiakiRegistInfo *info, ChiakiRegistCb cb, void *cb_user)
{
	return regist_start_fails ? CHIAKI_ERR_THREAD : chiaki_regist_start(regist, log, info, cb, cb_user);
}

static void test_regist_stop(ChiakiRegist *regist)
{
	if(regist_start_fails)
		regist_cleanups++;
	else
		chiaki_regist_stop(regist);
}

static void test_regist_fini(ChiakiRegist *regist)
{
	if(regist_start_fails)
		regist_cleanups++;
	else
		chiaki_regist_fini(regist);
}

static void sleep_ms(unsigned int ms)
{
#ifdef _WIN32
	Sleep(ms);
#else
	usleep(ms * 1000);
#endif
}

// A hole punch that gets no answer, for up to 3 s. It ends when it is cancelled.
static bool punch_running, punch_canceled;

static ChiakiErrorCode test_punch_hole(ChiakiHolepunchSession session, ChiakiHolepunchPortType port_type)
{
	(void)session; (void)port_type;
	__atomic_store_n(&punch_running, true, __ATOMIC_SEQ_CST);
	for(int i = 0; i < 300 && !__atomic_load_n(&punch_canceled, __ATOMIC_SEQ_CST); i++)
		sleep_ms(10);
	return __atomic_load_n(&punch_canceled, __ATOMIC_SEQ_CST) ? CHIAKI_ERR_CANCELED : CHIAKI_ERR_TIMEOUT;
}

static void test_punch_cancel(ChiakiHolepunchSession session, bool stop_thread)
{
	(void)session; (void)stop_thread;
	__atomic_store_n(&punch_canceled, true, __ATOMIC_SEQ_CST);
}

#define chiaki_holepunch_session_punch_hole test_punch_hole
#define chiaki_holepunch_main_thread_cancel test_punch_cancel
#define chiaki_rudp_init test_rudp_init
#define chiaki_regist_start test_regist_start
#define chiaki_regist_stop test_regist_stop
#define chiaki_regist_fini test_regist_fini
#include "../lib/src/session.c"
#undef chiaki_holepunch_session_punch_hole
#undef chiaki_holepunch_main_thread_cancel
#undef chiaki_rudp_init
#undef chiaki_regist_start
#undef chiaki_regist_stop
#undef chiaki_regist_fini

#include <stdlib.h>
#include <string.h>

#ifdef _WIN32
#include <ws2tcpip.h>
#else
#include <arpa/inet.h>
#include <netinet/in.h>
#include <sys/socket.h>
#endif

typedef struct
{
	ChiakiSession session;
	ChiakiMutex mutex;
	ChiakiCond cond;
	unsigned int quits;
	ChiakiQuitReason quit_reason;
	unsigned int fec_failures;
	ChiakiVideoFecFailureEvent fec_failure;
	bool run_done;
	ChiakiErrorCode run_result;
} Fixture;

static void event_cb(ChiakiEvent *event, void *user)
{
	Fixture *f = user;
	chiaki_mutex_lock(&f->mutex);
	if(event->type == CHIAKI_EVENT_QUIT)
	{
		f->quits++;
		f->quit_reason = event->quit.reason;
	}
	else if(event->type == CHIAKI_EVENT_VIDEO_FEC_FAILURE)
	{
		f->fec_failures++;
		f->fec_failure = event->video_fec_failure;
	}
	chiaki_mutex_unlock(&f->mutex);
	chiaki_cond_signal(&f->cond);
}

static void *setup(const MunitParameter params[], void *user_data)
{
	(void)params;
	Fixture *f = calloc(1, sizeof(Fixture));
	munit_assert_not_null(f);
	chiaki_mutex_init(&f->mutex, false);
	chiaki_cond_init(&f->cond);
	ChiakiConnectInfo info;
	memset(&info, 0, sizeof(info));
	info.ps5 = true;
	info.host = "127.0.0.1"; // no console there
	info.video_profile.width = 1280;
	info.video_profile.height = 720;
	info.video_profile.max_fps = 60;
	info.video_profile.bitrate = 10000;
	info.video_profile.codec = CHIAKI_CODEC_H264;
	info.holepunch_session = user_data; // only set by the PSN tests
	info.auto_regist = info.holepunch_session != NULL;
	munit_assert_int(chiaki_session_init(&f->session, &info, get_test_log()), ==, CHIAKI_ERR_SUCCESS);
	chiaki_session_set_event_cb(&f->session, event_cb, f);
	return f;
}

static void tear_down(void *data)
{
	Fixture *f = data;
	chiaki_session_fini(&f->session);
	chiaki_cond_fini(&f->cond);
	chiaki_mutex_fini(&f->mutex);
	free(f);
}

static bool pred_quit(void *user) { return ((Fixture *)user)->quits > 0; }
static bool pred_run_done(void *user) { return ((Fixture *)user)->run_done; }

static ChiakiQuitReason wait_quit(Fixture *f)
{
	chiaki_mutex_lock(&f->mutex);
	munit_assert_int(chiaki_cond_timedwait_pred(&f->cond, &f->mutex, 20000, pred_quit, f), ==, CHIAKI_ERR_SUCCESS);
	f->quits = 0;
	ChiakiQuitReason reason = f->quit_reason;
	chiaki_mutex_unlock(&f->mutex);
	return reason;
}

static chiaki_socket_t udp_loopback_socket(struct sockaddr_in *addr)
{
	chiaki_socket_t sock = socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
	munit_assert_false(CHIAKI_SOCKET_IS_INVALID(sock));
	memset(addr, 0, sizeof(*addr));
	addr->sin_family = AF_INET;
	addr->sin_addr.s_addr = htonl(INADDR_LOOPBACK);
	munit_assert_int(bind(sock, (struct sockaddr *)addr, sizeof(*addr)), ==, 0);
	socklen_t len = sizeof(*addr);
	munit_assert_int(getsockname(sock, (struct sockaddr *)addr, &len), ==, 0);
	return sock;
}

/** Leaves the session as a failed attempt does (control channel gone, stream connection torn down). */
static void fail_attempt(ChiakiSession *session)
{
	session->quit_reason = CHIAKI_QUIT_REASON_CTRL_CONNECT_FAILED;
	session->quit_reason_str = strdup("old reason");
	session->ctrl_failed = true;
	session->ctrl_session_id_received = true;
	session->ctrl_login_pin_requested = true;
	session->login_pin_entered = true;
	session->login_pin = malloc(4);
	session->login_pin_size = 4;
	session->dontfrag = false;
	session->target = CHIAKI_TARGET_PS4_9;
	session->stream_connection.remote_disconnected = true;
	session->stream_connection.remote_disconnect_reason = strdup("old reason");
	session->stream_connection.takion_disconnected = true;
	session->stream_connection.lost = true;
	session->stream_connection.silence_ms = 30000;
	session->stream_connection.ecdh_secret = malloc(CHIAKI_ECDH_SECRET_SIZE);
	uint8_t payload[4] = { 0 };
	munit_assert_int(chiaki_ctrl_send_message(&session->ctrl, 0x1234, payload, sizeof(payload)), ==, CHIAKI_ERR_SUCCESS);
	chiaki_ctrl_stop(&session->ctrl);
}

// A retry starts from a clean state: what ended the last attempt must not end the new one.
static MunitResult test_restart(const MunitParameter params[], void *data)
{
	(void)params;
	Fixture *f = data;
	ChiakiSession *session = &f->session;
	munit_assert_int(chiaki_session_start(session), ==, CHIAKI_ERR_SUCCESS);
	const ChiakiQuitReason first = wait_quit(f);
	munit_assert_true(chiaki_quit_reason_is_error(first));
	fail_attempt(session);

	munit_assert_int(chiaki_session_restart(session), ==, CHIAKI_ERR_SUCCESS);
	const ChiakiQuitReason second = wait_quit(f);
	munit_assert_int(chiaki_session_join(session), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_int(second, ==, first); // its own reason, not CTRL_CONNECT_FAILED

	munit_assert_false(session->ctrl_failed);
	munit_assert_false(session->ctrl_session_id_received);
	munit_assert_false(session->ctrl_login_pin_requested);
	munit_assert_false(session->login_pin_entered);
	munit_assert_null(session->login_pin);
	munit_assert_null(session->quit_reason_str);
	munit_assert_true(session->dontfrag);
	munit_assert_int(session->target, ==, CHIAKI_TARGET_PS5_1);
	munit_assert_false(session->ctrl.should_stop);
	munit_assert_null(session->ctrl.msg_queue);
	munit_assert_false(session->stream_connection.remote_disconnected);
	munit_assert_null(session->stream_connection.remote_disconnect_reason);
	munit_assert_false(session->stream_connection.takion_disconnected);
	munit_assert_false(session->stream_connection.lost);
	munit_assert_uint32(chiaki_stream_connection_get_silence_ms(&session->stream_connection), ==, 0);
	munit_assert_null(session->stream_connection.ecdh_secret);
	return MUNIT_OK;
}

// Cancelled between two attempts: the next one ends at once and says "stopped".
static MunitResult test_restart_after_stop(const MunitParameter params[], void *data)
{
	(void)params;
	Fixture *f = data;
	munit_assert_int(chiaki_session_start(&f->session), ==, CHIAKI_ERR_SUCCESS);
	wait_quit(f);
	fail_attempt(&f->session);
	munit_assert_int(chiaki_session_stop(&f->session), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_int(chiaki_session_restart(&f->session), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_int(wait_quit(f), ==, CHIAKI_QUIT_REASON_STOPPED);
	munit_assert_int(chiaki_session_join(&f->session), ==, CHIAKI_ERR_SUCCESS);
	return MUNIT_OK;
}

// Links over PSN with a console that never answers. cancel: the player gives up while it runs.
static ChiakiQuitReason link_over_psn(bool cancel)
{
	struct sockaddr_in client_addr, console_addr;
	chiaki_socket_t sock = udp_loopback_socket(&client_addr);
	chiaki_socket_t console = udp_loopback_socket(&console_addr);
	munit_assert_int(connect(sock, (struct sockaddr *)&console_addr, sizeof(console_addr)), ==, 0);
	ChiakiHolepunchSession holepunch = chiaki_holepunch_session_init("test", get_test_log());
	munit_assert_not_null(holepunch);
	*chiaki_get_holepunch_sock(holepunch, CHIAKI_HOLEPUNCH_PORT_TYPE_CTRL) = sock;

	Fixture *f = setup(NULL, holepunch);
	munit_assert_int(chiaki_session_start(&f->session), ==, CHIAKI_ERR_SUCCESS);
	if(cancel)
	{
		chiaki_mutex_lock(&f->mutex);
		munit_assert_int(chiaki_cond_timedwait_pred(&f->cond, &f->mutex, 300, pred_quit, f), ==, CHIAKI_ERR_TIMEOUT);
		chiaki_mutex_unlock(&f->mutex);
		munit_assert_int(chiaki_session_stop(&f->session), ==, CHIAKI_ERR_SUCCESS);
	}
	const ChiakiQuitReason reason = wait_quit(f);
	munit_assert_int(chiaki_session_join(&f->session), ==, CHIAKI_ERR_SUCCESS);
	tear_down(f);
	CHIAKI_SOCKET_CLOSE(console);
	return reason;
}

// The app only tells the player about reasons that are errors
static MunitResult test_psn_regist_failed(const MunitParameter params[], void *data)
{
	(void)params; (void)data;
	munit_assert_int(link_over_psn(false), ==, CHIAKI_QUIT_REASON_PSN_REGIST_FAILED);
	return MUNIT_OK;
}

// The session must still end, and as "stopped": the player knows why
static MunitResult test_psn_regist_cancel(const MunitParameter params[], void *data)
{
	(void)params; (void)data;
	munit_assert_int(link_over_psn(true), ==, CHIAKI_QUIT_REASON_STOPPED);
	return MUNIT_OK;
}

static void *punch_thread_func(void *user)
{
	ChiakiSession *session = user;
	chiaki_mutex_lock(&session->state_mutex);
	const ChiakiErrorCode err = session_punch_data_hole(session);
	chiaki_mutex_unlock(&session->state_mutex);
	return (void *)(uintptr_t)err;
}

// Cancel while the data hole is punched, which may take a minute: the GUI thread calls this and must not wait, and
// the punch ends early.
static MunitResult test_cancel_data_hole(const MunitParameter params[], void *data)
{
	(void)params;
	Fixture *f = data;
	punch_running = punch_canceled = false;
	ChiakiThread thread;
	munit_assert_int(chiaki_thread_create(&thread, punch_thread_func, &f->session), ==, CHIAKI_ERR_SUCCESS);
	while(!__atomic_load_n(&punch_running, __ATOMIC_SEQ_CST))
		sleep_ms(1);
	const uint64_t start = chiaki_time_now_monotonic_ms();
	munit_assert_int(chiaki_session_stop(&f->session), ==, CHIAKI_ERR_SUCCESS);
	const uint64_t stop_ms = chiaki_time_now_monotonic_ms() - start;
	void *result;
	munit_assert_int(chiaki_thread_join(&thread, &result), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_uint64(stop_ms, <, 1000);
	munit_assert_int((int)(uintptr_t)result, ==, CHIAKI_ERR_CANCELED);

	// Without a punch there is nothing to cancel: it would stop the clean-up of the connection instead
	punch_canceled = false;
	munit_assert_int(chiaki_session_stop(&f->session), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_false(punch_canceled);
	return MUNIT_OK;
}

// A link that could not even start failed as well: at once, and never reported as linked.
static MunitResult test_psn_regist_not_started(const MunitParameter params[], void *data)
{
	(void)data;
	const bool rudp = strcmp(munit_parameters_get(params, "step"), "rudp") == 0;
	rudp_init_fails = rudp;
	regist_start_fails = !rudp;
	regist_cleanups = 0;
	const uint64_t start = chiaki_time_now_monotonic_ms();
	const ChiakiQuitReason reason = link_over_psn(false);
	const uint64_t took_ms = chiaki_time_now_monotonic_ms() - start;
	rudp_init_fails = regist_start_fails = false;
	munit_assert_uint(regist_cleanups, ==, 0);
	munit_assert_int(reason, ==, CHIAKI_QUIT_REASON_PSN_REGIST_FAILED);
	munit_assert_uint64(took_ms, <, 5000); // nobody answers the 10 s wait
	return MUNIT_OK;
}

static char *regist_steps[] = { "rudp", "regist", NULL };
static MunitParameterEnum regist_step_params[] = { { "step", regist_steps }, { NULL, NULL } };

// What the player is told when a stream ends.
static MunitResult test_stream_quit_reason(const MunitParameter params[], void *data)
{
	(void)params; (void)data;
	static const struct
	{
		ChiakiErrorCode err;
		bool lost;
		const char *remote_reason;
		ChiakiQuitReason expected;
	} cases[] = {
		{ CHIAKI_ERR_SUCCESS, false, NULL, CHIAKI_QUIT_REASON_STOPPED },
		{ CHIAKI_ERR_CANCELED, false, NULL, CHIAKI_QUIT_REASON_STOPPED },
		{ CHIAKI_ERR_CANCELED, true, NULL, CHIAKI_QUIT_REASON_STOPPED }, // stopped in the same moment
		{ CHIAKI_ERR_DISCONNECTED, false, "Server shutting down", CHIAKI_QUIT_REASON_STREAM_CONNECTION_REMOTE_SHUTDOWN },
		{ CHIAKI_ERR_DISCONNECTED, false, "Something else", CHIAKI_QUIT_REASON_STREAM_CONNECTION_REMOTE_DISCONNECTED },
		{ CHIAKI_ERR_NETWORK, true, NULL, CHIAKI_QUIT_REASON_STREAM_CONNECTION_LOST },
		{ CHIAKI_ERR_NETWORK, false, NULL, CHIAKI_QUIT_REASON_STREAM_CONNECTION_UNKNOWN }, // before the stream ran
		{ CHIAKI_ERR_UNKNOWN, false, NULL, CHIAKI_QUIT_REASON_STREAM_CONNECTION_UNKNOWN },
	};
	for(size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
	{
		ChiakiStreamConnection stream_connection;
		memset(&stream_connection, 0, sizeof(stream_connection));
		stream_connection.lost = cases[i].lost;
		stream_connection.remote_disconnect_reason = (char *)cases[i].remote_reason;
		munit_assert_int(chiaki_quit_reason_from_stream_connection(cases[i].err, &stream_connection), ==, cases[i].expected);
	}
	munit_assert_true(chiaki_quit_reason_is_error(CHIAKI_QUIT_REASON_STREAM_CONNECTION_LOST));
	munit_assert_string_equal(chiaki_quit_reason_string(CHIAKI_QUIT_REASON_STREAM_CONNECTION_LOST), "The connection to the console was lost");
	return MUNIT_OK;
}

/** Every reason to end, in every phase, on both sides of the time limits. */
static MunitResult test_should_retry(const MunitParameter params[], void *data)
{
	(void)params; (void)data;
	static const struct
	{
		ChiakiQuitReason reason;
		bool first, running, again; // another attempt while there is time
	} cases[] = {
		{ CHIAKI_QUIT_REASON_STOPPED, false, false, false },
		{ CHIAKI_QUIT_REASON_SESSION_REQUEST_UNKNOWN, true, false, true },
		{ CHIAKI_QUIT_REASON_SESSION_REQUEST_CONNECTION_REFUSED, true, false, true },
		{ CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_IN_USE, true, false, true },
		{ CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_CRASH, true, false, true },
		{ CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_VERSION_MISMATCH, false, false, false },
		{ CHIAKI_QUIT_REASON_CTRL_UNKNOWN, true, false, true },
		{ CHIAKI_QUIT_REASON_CTRL_CONNECT_FAILED, true, false, true },
		{ CHIAKI_QUIT_REASON_CTRL_CONNECTION_REFUSED, true, false, true },
		{ CHIAKI_QUIT_REASON_STREAM_CONNECTION_UNKNOWN, true, false, true },
		{ CHIAKI_QUIT_REASON_STREAM_CONNECTION_REMOTE_DISCONNECTED, true, false, true },
		{ CHIAKI_QUIT_REASON_STREAM_CONNECTION_REMOTE_SHUTDOWN, false, false, false },
		{ CHIAKI_QUIT_REASON_PSN_REGIST_FAILED, true, false, true },
		{ CHIAKI_QUIT_REASON_STREAM_CONNECTION_LOST, true, true, true },
	};
	munit_assert_size(sizeof(cases) / sizeof(cases[0]), ==, CHIAKI_QUIT_REASON_STREAM_CONNECTION_LOST); // all but NONE
	for(size_t i = 0; i < sizeof(cases) / sizeof(cases[0]); i++)
	{
		const struct { ChiakiConnectPhase phase; bool retry; uint64_t window_ms; } phases[] = {
			{ CHIAKI_CONNECT_PHASE_FIRST, cases[i].first, 20000 },
			{ CHIAKI_CONNECT_PHASE_RUNNING, cases[i].running, 45000 },
			{ CHIAKI_CONNECT_PHASE_AGAIN, cases[i].again, 45000 },
		};
		for(size_t j = 0; j < sizeof(phases) / sizeof(phases[0]); j++)
		{
			munit_logf(MUNIT_LOG_INFO, "%s, phase %d", chiaki_quit_reason_string(cases[i].reason), (int)phases[j].phase);
			munit_assert_int(chiaki_session_should_retry(phases[j].phase, cases[i].reason, true, 0), ==, phases[j].retry);
			munit_assert_int(chiaki_session_should_retry(phases[j].phase, cases[i].reason, true, phases[j].window_ms - 1), ==, phases[j].retry);
			munit_assert_false(chiaki_session_should_retry(phases[j].phase, cases[i].reason, true, phases[j].window_ms));
			munit_assert_false(chiaki_session_should_retry(phases[j].phase, cases[i].reason, false, 0)); // over PSN
		}
	}
	return MUNIT_OK;
}

static bool retry_after_loss(const ChiakiReconnectWindow *window, ChiakiConnectPhase phase, uint64_t now_ms)
{
	return chiaki_session_should_retry(phase, CHIAKI_QUIT_REASON_STREAM_CONNECTION_LOST, true, chiaki_reconnect_window_used_ms(window, now_ms));
}

// When the attempts after a loss end, if there are more losses. A loss is reported after 30 s of silence, or at
// once if the socket fails.
static MunitResult test_reconnect_window(const MunitParameter params[], void *data)
{
	(void)params; (void)data;
	const uint64_t start = 1234567, silences[] = { 0, 30000 };
	for(size_t i = 0; i < sizeof(silences) / sizeof(silences[0]); i++)
	{
		const uint64_t silence = silences[i];
		// Good for good_ms after a reconnect that took 5 s
		for(uint64_t good_ms = 0; good_ms <= 70000; good_ms += 5000)
		{
			munit_logf(MUNIT_LOG_INFO, "good for %u ms, silent for %u ms", (unsigned int)good_ms, (unsigned int)silence);
			ChiakiReconnectWindow window = { 0 };
			uint64_t now = start;
			chiaki_reconnect_window_connected(&window, now);
			now += 1000 + silence;
			chiaki_reconnect_window_lost(&window, now, silence); // the first loss, however early
			munit_assert_true(retry_after_loss(&window, CHIAKI_CONNECT_PHASE_RUNNING, now));
			munit_assert_true(retry_after_loss(&window, CHIAKI_CONNECT_PHASE_AGAIN, now + 44999));
			munit_assert_false(retry_after_loss(&window, CHIAKI_CONNECT_PHASE_AGAIN, now + 45000));

			now += 5000;
			chiaki_reconnect_window_connected(&window, now);
			now += good_ms + silence;
			chiaki_reconnect_window_lost(&window, now, silence);
			munit_assert_true(retry_after_loss(&window, CHIAKI_CONNECT_PHASE_RUNNING, now));
			const uint64_t left = good_ms > 60000 ? 45000 : 40000;
			munit_assert_true(retry_after_loss(&window, CHIAKI_CONNECT_PHASE_AGAIN, now + left - 1));
			munit_assert_false(retry_after_loss(&window, CHIAKI_CONNECT_PHASE_AGAIN, now + left));
		}

		// Comes and goes: no endless attempts, however long the console was heard in between
		ChiakiReconnectWindow window = { 0 };
		uint64_t now = start;
		chiaki_reconnect_window_connected(&window, now);
		int losses = 0;
		while(true)
		{
			now += (losses ? 60000 : 1) + silence;
			chiaki_reconnect_window_lost(&window, now, silence);
			losses++;
			if(!retry_after_loss(&window, CHIAKI_CONNECT_PHASE_RUNNING, now))
				break;
			munit_assert_int(losses, <=, 15);
			now += 3000; // the shortest time to connect again
			chiaki_reconnect_window_connected(&window, now);
		}
		munit_assert_int(losses, ==, 16);

		// A millisecond more, and the connection was good
		chiaki_reconnect_window_connected(&window, now);
		now += 60001 + silence;
		chiaki_reconnect_window_lost(&window, now, silence);
		munit_assert_uint64(chiaki_reconnect_window_used_ms(&window, now), ==, 0);
	}
	return MUNIT_OK;
}

typedef struct
{
	Fixture *f;
	chiaki_socket_t sock;
} RunArg;

static void *run_thread_func(void *user)
{
	RunArg *arg = user;
	ChiakiErrorCode err = chiaki_stream_connection_run(&arg->f->session.stream_connection, &arg->sock);
	chiaki_mutex_lock(&arg->f->mutex);
	arg->f->run_result = err;
	arg->f->run_done = true;
	chiaki_mutex_unlock(&arg->f->mutex);
	chiaki_cond_signal(&arg->f->cond);
	return NULL;
}

// Cancel while the console has not answered yet: the congestion control thread, which uses the Takion
// connection, must be gone before that connection is closed.
static MunitResult test_cancel_while_connecting(const MunitParameter params[], void *data)
{
	(void)params;
	Fixture *f = data;
	struct sockaddr_in client_addr, console_addr;
	RunArg arg = { f, udp_loopback_socket(&client_addr) };
	chiaki_socket_t console = udp_loopback_socket(&console_addr); // bound, but it never answers
	munit_assert_int(connect(arg.sock, (struct sockaddr *)&console_addr, sizeof(console_addr)), ==, 0);

	ChiakiThread thread;
	munit_assert_int(chiaki_thread_create(&thread, run_thread_func, &arg), ==, CHIAKI_ERR_SUCCESS);
	chiaki_mutex_lock(&f->mutex);
	// The leftover check on a handed over socket takes 200 ms, then the handshake waits 2 s for an answer.
	munit_assert_int(chiaki_cond_timedwait_pred(&f->cond, &f->mutex, 700, pred_run_done, f), ==, CHIAKI_ERR_TIMEOUT);
	chiaki_mutex_unlock(&f->mutex);
	chiaki_stream_connection_stop(&f->session.stream_connection);
	chiaki_mutex_lock(&f->mutex);
	munit_assert_int(chiaki_cond_timedwait_pred(&f->cond, &f->mutex, 5000, pred_run_done, f), ==, CHIAKI_ERR_SUCCESS);
	chiaki_mutex_unlock(&f->mutex);
	chiaki_thread_join(&thread, NULL);

	munit_assert_int(f->run_result, ==, CHIAKI_ERR_CANCELED);
	munit_assert_true(!f->session.stream_connection.congestion_control.thread.thread);
	CHIAKI_SOCKET_CLOSE(console);
	return MUNIT_OK;
}

typedef struct
{
	ChiakiSenkusha senkusha;
	chiaki_socket_t sock;
	ChiakiErrorCode result;
} SenkushaRun;

static void *senkusha_thread_func(void *user)
{
	SenkushaRun *run = user;
	uint32_t mtu_in, mtu_out;
	uint64_t rtt_us;
	run->result = chiaki_senkusha_run(&run->senkusha, &mtu_in, &mtu_out, &rtt_us, &run->sock);
	return NULL;
}

// Cancel during the network test, through the session like the app does: neither the call nor the test may
// wait for a console that does not answer (30 s).
static MunitResult test_cancel_network_test(const MunitParameter params[], void *data)
{
	(void)params;
	Fixture *f = data;
	SenkushaRun run;
	memset(&run, 0, sizeof(run));
	munit_assert_int(chiaki_senkusha_init(&run.senkusha, &f->session), ==, CHIAKI_ERR_SUCCESS);
	struct sockaddr_in client_addr, console_addr;
	run.sock = udp_loopback_socket(&client_addr);
	chiaki_socket_t console = udp_loopback_socket(&console_addr);
	munit_assert_int(connect(run.sock, (struct sockaddr *)&console_addr, sizeof(console_addr)), ==, 0);
	f->session.senkusha = &run.senkusha;
	ChiakiThread thread;
	munit_assert_int(chiaki_thread_create(&thread, senkusha_thread_func, &run), ==, CHIAKI_ERR_SUCCESS);
	chiaki_mutex_lock(&f->mutex);
	chiaki_cond_timedwait(&f->cond, &f->mutex, 600); // into the wait for the console
	chiaki_mutex_unlock(&f->mutex);

	const uint64_t start = chiaki_time_now_monotonic_ms();
	munit_assert_int(chiaki_session_stop(&f->session), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_int(chiaki_thread_join(&thread, NULL), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_uint64(chiaki_time_now_monotonic_ms() - start, <, 3000);
	munit_assert_int(run.result, ==, CHIAKI_ERR_CANCELED);

	f->session.senkusha = NULL;
	chiaki_senkusha_fini(&run.senkusha);
	CHIAKI_SOCKET_CLOSE(run.sock);
	CHIAKI_SOCKET_CLOSE(console);
	return MUNIT_OK;
}

typedef struct
{
	ChiakiMutex mutex;
	ChiakiCond cond;
	bool disconnected;
} TakionTest;

static void takion_cb(ChiakiTakionEvent *event, void *user)
{
	TakionTest *t = user;
	if(event->type != CHIAKI_TAKION_EVENT_TYPE_DISCONNECT)
		return;
	chiaki_mutex_lock(&t->mutex);
	t->disconnected = true;
	chiaki_mutex_unlock(&t->mutex);
	chiaki_cond_signal(&t->cond);
}

static bool pred_disconnected(void *user) { return ((TakionTest *)user)->disconnected; }

// Hole punching leaves "port unreachable" replies on the socket it hands over. They say nothing about the
// console, and connect must never report success without a running connection.
static MunitResult test_takion_socket_leftovers(const MunitParameter params[], void *data)
{
	(void)params; (void)data;
	TakionTest t = { 0 };
	chiaki_mutex_init(&t.mutex, false);
	chiaki_cond_init(&t.cond);
	struct sockaddr_in client_addr, closed_addr;
	chiaki_socket_t sock = udp_loopback_socket(&client_addr);
	chiaki_socket_t closed = udp_loopback_socket(&closed_addr);
	CHIAKI_SOCKET_CLOSE(closed);
	munit_assert_int(connect(sock, (struct sockaddr *)&closed_addr, sizeof(closed_addr)), ==, 0);
	munit_assert_int(send(sock, (const char *)"x", 1, 0), ==, 1);

	ChiakiTakion takion;
	memset(&takion, 0, sizeof(takion));
	ChiakiTakionConnectInfo info = { 0 };
	info.log = get_test_log();
	info.cb = takion_cb;
	info.cb_user = &t;
	info.protocol_version = 12;
	info.close_socket = true;
	munit_assert_int(chiaki_takion_connect(&takion, &info, &sock), ==, CHIAKI_ERR_SUCCESS);
	chiaki_mutex_lock(&t.mutex);
	munit_assert_int(chiaki_cond_timedwait_pred(&t.cond, &t.mutex, 15000, pred_disconnected, &t), ==, CHIAKI_ERR_SUCCESS);
	chiaki_mutex_unlock(&t.mutex);
	chiaki_takion_close(&takion);
	chiaki_cond_fini(&t.cond);
	chiaki_mutex_fini(&t.mutex);
	return MUNIT_OK;
}

static void push_unit(ChiakiVideoReceiver *vr, uint16_t frame, uint16_t unit)
{
	uint8_t data[34] = { 0 };
	ChiakiTakionAVPacket packet = { 0 };
	packet.is_video = true;
	packet.frame_index = frame;
	packet.unit_index = unit;
	packet.units_in_frame_total = 4;
	packet.units_in_frame_fec = 1;
	packet.data = data;
	packet.data_size = sizeof(data);
	chiaki_video_receiver_av_packet(vr, &packet);
}

// The app counts these failures for the adaptive bitrate, so they are reported with the default settings
// too (no IDR request on failure), once per frame, and without asking for an IDR.
static MunitResult test_fec_failure_reported(const MunitParameter params[], void *data)
{
	(void)params;
	Fixture *f = data;
	ChiakiSession *session = &f->session;
	munit_assert_false(session->connect_info.enable_idr_on_fec_failure);

	// Enough of a Takion connection to refuse the "corrupt frame" message.
	ChiakiTakion *takion = &session->stream_connection.takion;
	takion->log = get_test_log();
	takion->sock = CHIAKI_INVALID_SOCKET;
	chiaki_mutex_init(&takion->gkcrypt_local_mutex, true);
	chiaki_mutex_init(&takion->seq_num_local_mutex, false);
	chiaki_mutex_init(&takion->send_buffer_active_mutex, false);

	ChiakiVideoReceiver vr;
	memset(&vr, 0, sizeof(vr));
	chiaki_video_receiver_init(&vr, session, NULL);
	ChiakiVideoProfile profile = { 0 };
	profile.width = 1280;
	profile.height = 720;
	chiaki_video_receiver_stream_info(&vr, &profile, 1);

	// Frame 1 loses two of three source units and has one FEC unit: it cannot be rebuilt.
	push_unit(&vr, 1, 0);
	munit_assert_uint(f->fec_failures, ==, 0);
	push_unit(&vr, 1, 3);
	munit_assert_uint(f->fec_failures, ==, 1);
	munit_assert_int32(f->fec_failure.frame_index, ==, 1);
	munit_assert_false(f->fec_failure.idr_mode);
	munit_assert_false(f->fec_failure.idr_request_sent);
	munit_assert_false(chiaki_video_receiver_get_waiting_for_idr(&vr));
	push_unit(&vr, 1, 3); // late duplicate
	munit_assert_uint(f->fec_failures, ==, 1);
	push_unit(&vr, 2, 0);
	push_unit(&vr, 2, 3);
	munit_assert_uint(f->fec_failures, ==, 2);
	munit_assert_int32(f->fec_failure.frame_index, ==, 2);

	chiaki_video_receiver_fini(&vr);
	chiaki_mutex_fini(&takion->send_buffer_active_mutex);
	chiaki_mutex_fini(&takion->seq_num_local_mutex);
	chiaki_mutex_fini(&takion->gkcrypt_local_mutex);
	return MUNIT_OK;
}

typedef struct
{
	chiaki_socket_t listener;
	char requests[2][1024]; // for the session, then for the control channel
} FakeConsole;

static void *fake_console_thread_func(void *user)
{
	static const char *const responses[] = {
		"HTTP/1.1 200 OK\r\nContent-Length: 0\r\nRP-Version: 1.0\r\nRP-Nonce: AQIDBAUGBwgJCgsMDQ4PEA==\r\n\r\n",
		"HTTP/1.1 403 Forbidden\r\nRP-Application-Reason: 80108b11\r\n\r\n" // ends the session
	};
	FakeConsole *console = user;
	for(size_t i = 0; i < 2; i++)
	{
		chiaki_socket_t sock = accept(console->listener, NULL, NULL);
		if(CHIAKI_SOCKET_IS_INVALID(sock))
			break;
		char *request = console->requests[i];
		size_t size = 0;
		while(size < sizeof(console->requests[i]) - 1 && !strstr(request, "\r\n\r\n"))
		{
			int received = recv(sock, request + size, (int)(sizeof(console->requests[i]) - 1 - size), 0);
			if(received <= 0)
				break;
			size += received;
		}
		send(sock, responses[i], (int)strlen(responses[i]), 0);
		CHIAKI_SOCKET_CLOSE(sock);
	}
	return NULL;
}

/** Asserts that the value of a header the console received is not in the log. */
static void assert_header_hidden(CollectedLog *log, const char *request, const char *name)
{
	const char *line = strstr(request, name);
	munit_assert_not_null(line);
	const char *value = line + strlen(name) + 2;
	const size_t size = strcspn(value, "\r\n");
	munit_assert_size(size, >=, 8);
	munit_assert_false(collected_log_reveals(log, value, size));
}

// Connecting at the verbose level: the keys go to the console, not to the log.
static MunitResult test_log_has_no_secrets(const MunitParameter params[], void *data)
{
	(void)params; (void)data;
	// The port is fixed, so an address of its own: other tests expect that nobody answers on 127.0.0.1
	struct sockaddr_in addr;
	memset(&addr, 0, sizeof(addr));
	addr.sin_family = AF_INET;
	addr.sin_port = htons(9295);
	addr.sin_addr.s_addr = htonl(0x7f000000 | (uint32_t)munit_rand_int_range(0x10000, 0xfffffe));
	FakeConsole console;
	memset(&console, 0, sizeof(console));
	console.listener = socket(AF_INET, SOCK_STREAM, IPPROTO_TCP);
	munit_assert_false(CHIAKI_SOCKET_IS_INVALID(console.listener));
	if(bind(console.listener, (struct sockaddr *)&addr, sizeof(addr)) != 0)
	{
		CHIAKI_SOCKET_CLOSE(console.listener); // macOS has only 127.0.0.1
		return MUNIT_SKIP;
	}
	munit_assert_int(listen(console.listener, 2), ==, 0);
	ChiakiThread thread;
	munit_assert_int(chiaki_thread_create(&thread, fake_console_thread_func, &console), ==, CHIAKI_ERR_SUCCESS);

	char host[INET_ADDRSTRLEN];
	munit_assert_not_null(inet_ntop(AF_INET, &addr.sin_addr, host, sizeof(host)));
	CollectedLog log;
	collected_log_init(&log);
	Fixture f;
	memset(&f, 0, sizeof(f));
	chiaki_mutex_init(&f.mutex, false);
	chiaki_cond_init(&f.cond);
	ChiakiConnectInfo info;
	memset(&info, 0, sizeof(info));
	info.ps5 = true;
	info.host = host;
	memcpy(info.regist_key, "5ec2e7a9", 8);
	memcpy(info.morning, "SecretMorningKey", sizeof(info.morning));
	munit_assert_int(chiaki_session_init(&f.session, &info, &log.log), ==, CHIAKI_ERR_SUCCESS);
	chiaki_session_set_event_cb(&f.session, event_cb, &f);
	munit_assert_int(chiaki_session_start(&f.session), ==, CHIAKI_ERR_SUCCESS);
	wait_quit(&f);
	munit_assert_int(chiaki_session_join(&f.session), ==, CHIAKI_ERR_SUCCESS);
	CHIAKI_SOCKET_CLOSE(console.listener); // ends the console if it still waits
	chiaki_thread_join(&thread, NULL);
	chiaki_session_fini(&f.session);

	assert_header_hidden(&log, console.requests[0], "RP-Registkey");
	assert_header_hidden(&log, console.requests[1], "RP-Auth");
	assert_header_hidden(&log, console.requests[1], "RP-Did");
	munit_assert_false(collected_log_reveals(&log, "5ec2e7a9", 8));
	munit_assert_false(collected_log_reveals(&log, "SecretMorningKey", 16));
	munit_assert_false(collected_log_reveals(&log, "AQIDBAUGBwgJCgsMDQ4PEA==", 24)); // the nonce
	// Which requests went out and what the console said about them is still there
	munit_assert_not_null(strstr(log.text, "GET /sie/ps5/rp/sess/init HTTP/1.1"));
	munit_assert_not_null(strstr(log.text, "GET /sie/ps5/rp/sess/ctrl HTTP/1.1"));
	munit_assert_not_null(strstr(log.text, "HTTP/1.1 403 Forbidden"));

	chiaki_cond_fini(&f.cond);
	chiaki_mutex_fini(&f.mutex);
	collected_log_fini(&log);
	return MUNIT_OK;
}

MunitTest tests_session[] = {
	{ "/log_has_no_secrets", test_log_has_no_secrets, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/restart", test_restart, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/restart_after_stop", test_restart_after_stop, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/psn_regist_failed", test_psn_regist_failed, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/psn_regist_cancel", test_psn_regist_cancel, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/cancel_data_hole", test_cancel_data_hole, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/psn_regist_not_started", test_psn_regist_not_started, NULL, NULL, MUNIT_TEST_OPTION_NONE, regist_step_params },
	{ "/stream_quit_reason", test_stream_quit_reason, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/should_retry", test_should_retry, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/reconnect_window", test_reconnect_window, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/cancel_while_connecting", test_cancel_while_connecting, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/cancel_network_test", test_cancel_network_test, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/takion_socket_leftovers", test_takion_socket_leftovers, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ "/fec_failure_reported", test_fec_failure_reported, setup, tear_down, MUNIT_TEST_OPTION_NONE, NULL },
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};
