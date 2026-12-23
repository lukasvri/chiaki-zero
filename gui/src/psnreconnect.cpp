// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include "psnreconnect.h"

#include <chiaki/log.h>

int PsnReconnect::StreamEnded(ChiakiQuitReason reason, bool was_connected, uint64_t now_ms)
{
	active = was_connected && chiaki_session_should_retry(CHIAKI_CONNECT_PHASE_RUNNING, reason, true, 0);
	if(!active)
		return GIVE_UP;
	cause = Cause::Lost;
	if(now_ms - connected_ms >= STABLE_MS)
		tries = 0;
	return NextTry();
}

int PsnReconnect::Apply()
{
	active = true;
	cause = Cause::Apply;
	tries = 0;
	return NextTry();
}

int PsnReconnect::AttemptFailed(ChiakiQuitReason reason)
{
	if(reason != CHIAKI_QUIT_REASON_NONE && !chiaki_session_should_retry(CHIAKI_CONNECT_PHASE_AGAIN, reason, true, 0))
		active = false;
	return NextTry();
}

int PsnReconnect::NoInternet(uint64_t now_ms)
{
	if(!offline)
		offline_since_ms = now_ms;
	offline = true;
	if(active && now_ms - offline_since_ms >= OFFLINE_LIMIT_MS)
		active = false;
	return active ? 5000 : GIVE_UP;
}

void PsnReconnect::Connected(uint64_t now_ms)
{
	if(!active)
		tries = 0;
	connected_ms = now_ms;
	Stop();
}

void PsnReconnect::Stop()
{
	active = false;
	offline = false;
}

int PsnReconnect::NextTry()
{
	// The console says that Remote Play is in use for some seconds after a loss
	static const int pauses_ms[MAX_TRIES] = { 3000, 5000, 10000, 15000, 20000 };
	offline = false;
	if(active && tries >= MAX_TRIES)
		active = false;
	return active ? pauses_ms[tries++] : GIVE_UP;
}

ChiakiErrorCode PsnConnectResult(ChiakiErrorCode result, bool stopped)
{
	if(stopped)
		return CHIAKI_ERR_CANCELED; // also when it was done just then
	return result == CHIAKI_ERR_CANCELED ? CHIAKI_ERR_UNKNOWN : result;
}

bool PsnReconnectSelfTest()
{
	bool all = true;
	auto report = [&all](const char *name, bool ok) {
		all = all && ok;
		CHIAKI_LOGI(NULL, "PSN reconnect selftest %s: %s", name, ok ? "PASS" : "FAIL");
	};
	const auto LOST = CHIAKI_QUIT_REASON_STREAM_CONNECTION_LOST;
	const auto IN_USE = CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_IN_USE;
	const int GIVE_UP = PsnReconnect::GIVE_UP;
	const uint64_t MIN = 60 * 1000;
	// A stream that has run for ten minutes and is then lost
	const uint64_t T0 = 1000, T = T0 + 10 * MIN;
	auto running = [&]() {
		PsnReconnect r;
		r.Connected(T0);
		return r;
	};
	auto lost = [&]() {
		PsnReconnect r = running();
		r.StreamEnded(LOST, true, T);
		return r;
	};

	{
		PsnReconnect r = running();
		const int pause = r.StreamEnded(LOST, true, T);
		report("a lost stream connects again", pause >= 1000 && pause <= 10000 && r.IsActive() && r.GetTry() == 1
			&& r.GetCause() == PsnReconnect::Cause::Lost);
	}
	{
		bool ok = true;
		for(int i = CHIAKI_QUIT_REASON_NONE; i <= CHIAKI_QUIT_REASON_STREAM_CONNECTION_LOST; i++)
		{
			const auto reason = static_cast<ChiakiQuitReason>(i);
			PsnReconnect r = running();
			const bool again = r.StreamEnded(reason, true, T) != GIVE_UP;
			ok = ok && again == chiaki_session_should_retry(CHIAKI_CONNECT_PHASE_RUNNING, reason, true, 0) && again == r.IsActive();
		}
		report("the same causes as on the home network", ok);
	}
	{
		PsnReconnect stopped = running(), first;
		report("not after the player stopped it, not for a stream that never ran",
			stopped.StreamEnded(CHIAKI_QUIT_REASON_STOPPED, true, T) == GIVE_UP && !stopped.IsActive()
			&& first.StreamEnded(LOST, false, T) == GIVE_UP && !first.IsActive());
	}
	{
		PsnReconnect r = lost();
		int tries = 1, pause = 0, last = 0;
		bool longer = true;
		// The console says "in use" for some seconds after a loss; a failed hole punch has no reason at all
		while(tries < 100 && (pause = r.AttemptFailed(tries % 2 ? IN_USE : CHIAKI_QUIT_REASON_NONE)) != GIVE_UP)
		{
			longer = longer && pause >= last && r.GetTry() == tries + 1;
			last = pause;
			tries++;
		}
		report("a limited number of tries with growing pauses", tries == PsnReconnect::MAX_TRIES && longer && last <= 30000
			&& !r.IsActive() && r.GetCause() == PsnReconnect::Cause::Lost);
	}
	{
		PsnReconnect version = lost(), off = lost();
		report("no new try when it cannot help", version.AttemptFailed(CHIAKI_QUIT_REASON_SESSION_REQUEST_RP_VERSION_MISMATCH) == GIVE_UP
			&& !version.IsActive() && off.AttemptFailed(CHIAKI_QUIT_REASON_STREAM_CONNECTION_REMOTE_SHUTDOWN) == GIVE_UP && !off.IsActive());
	}
	{
		PsnReconnect r = lost();
		uint64_t now = T;
		int pause, waits = 0;
		bool same_try = true;
		while(waits < 1000 && (pause = r.NoInternet(now)) != GIVE_UP)
		{
			same_try = same_try && r.GetTry() == 1 && r.IsOffline() && pause > 0;
			now += pause;
			waits++;
		}
		report("waits for the internet, but not for ever", same_try && now - T >= MIN && now - T <= 3 * MIN && !r.IsActive());
	}
	{
		PsnReconnect r = lost();
		r.NoInternet(T);
		r.InternetIsBack();
		const bool back = r.IsActive() && !r.IsOffline() && r.GetTry() == 1;
		report("a later outage gets its full time", back && r.AttemptFailed() != GIVE_UP && r.NoInternet(T + 30 * MIN) != GIVE_UP);
	}
	{
		PsnReconnect r = lost();
		r.AttemptFailed();
		r.Connected(T + MIN);
		const bool done = !r.IsActive();
		// It breaks again at once: 30 s of these are the silence before a loss is reported
		const bool shared = r.StreamEnded(LOST, true, T + MIN + 40000) != GIVE_UP && r.GetTry() == 3;
		r.Connected(T + 3 * MIN);
		report("losses soon after each other share the tries, a good connection starts over", done && shared
			&& r.StreamEnded(LOST, true, T + 10 * MIN) != GIVE_UP && r.GetTry() == 1);
	}
	{
		bool ok = true;
		for(int state = 0; state < 4; state++) // in the pause, after a failed attempt, without internet, before anything
		{
			PsnReconnect r = state == 3 ? PsnReconnect() : lost();
			if(state == 1)
				r.AttemptFailed();
			if(state == 2)
				r.NoInternet(T);
			r.Stop();
			ok = ok && !r.IsActive() && !r.IsOffline() && r.AttemptFailed(IN_USE) == GIVE_UP && r.NoInternet(T) == GIVE_UP && !r.IsActive();
		}
		report("nothing follows after Cancel", ok);
	}
	{
		PsnReconnect r = running();
		const int pause = r.Apply();
		const bool started = pause > 1000 && r.IsActive() && r.GetCause() == PsnReconnect::Cause::Apply && r.GetTry() == 1;
		report("new settings: the same tries", started && r.AttemptFailed(IN_USE) != GIVE_UP && r.GetTry() == 2);
	}
	report("a hole punch that the console broke off is a failure, a cancelled one is not",
		PsnConnectResult(CHIAKI_ERR_CANCELED, false) == CHIAKI_ERR_UNKNOWN
		&& PsnConnectResult(CHIAKI_ERR_CANCELED, true) == CHIAKI_ERR_CANCELED
		&& PsnConnectResult(CHIAKI_ERR_SUCCESS, true) == CHIAKI_ERR_CANCELED // cancelled just as it was done
		&& PsnConnectResult(CHIAKI_ERR_SUCCESS, false) == CHIAKI_ERR_SUCCESS
		&& PsnConnectResult(CHIAKI_ERR_HOST_DOWN, false) == CHIAKI_ERR_HOST_DOWN);
	return all;
}
