// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#ifndef CHIAKI_PSNRECONNECT_H
#define CHIAKI_PSNRECONNECT_H

#include <chiaki/session.h>

/**
 * Whether, when and how often a stream over PSN connects again by itself: after the network lost it, or to apply new
 * settings. It only decides, QmlBackend does the work. Every connect over PSN is a new session with a new hole punch,
 * which takes about half a minute, so the limit is a number of tries and not the time window of the home network
 * (chiaki_session_should_retry).
 *
 * The functions that return an int give the pause in ms before the next step, or GIVE_UP.
 * now_ms: chiaki_time_now_monotonic_ms()
 */
class PsnReconnect
{
	public:
		enum class Cause { None, Lost, Apply };
		static constexpr int GIVE_UP = -1;
		static constexpr int MAX_TRIES = 5;
		/** A stream that ran for this long was good, so its loss gets all the tries again. 30 s of it are the silence
		 *  before the library reports a loss. */
		static constexpr uint64_t STABLE_MS = CHIAKI_RECONNECT_STABLE_MS + 30000;
		static constexpr uint64_t OFFLINE_LIMIT_MS = 2 * 60 * 1000;

		/** A stream over PSN ended. Only one that the network lost comes back by itself, as on the home network. */
		int StreamEnded(ChiakiQuitReason reason, bool was_connected, uint64_t now_ms);
		/** The stream was stopped to start again with new settings. */
		int Apply();
		/** The attempt failed. NONE when it never became a session, for example because the hole punch failed. */
		int AttemptFailed(ChiakiQuitReason reason = CHIAKI_QUIT_REASON_NONE);
		/** PSN could not be reached before the attempt. Uses up no try, but has a limit of its own. */
		int NoInternet(uint64_t now_ms);
		void InternetIsBack() { offline = false; }
		/** Any stream over PSN runs now, also the first one. */
		void Connected(uint64_t now_ms);
		/** Cancelled, or the player starts something else: nothing may follow. */
		void Stop();

		bool IsActive() const { return active; }
		bool IsOffline() const { return active && offline; }
		/** Of the reconnect that runs, or that has just been given up. */
		Cause GetCause() const { return cause; }
		/** 1 for the first attempt. */
		int GetTry() const { return tries; }

	private:
		bool active = false;
		Cause cause = Cause::None;
		int tries = 0;
		bool offline = false;
		uint64_t offline_since_ms = 0;
		uint64_t connected_ms = 0;

		int NextTry();
};

/** How a hole punch ended. The library also says CANCELED when the console or PSN broke it off, and that is a failure.
 *  @param stopped by the player, or because the PC goes to sleep */
ChiakiErrorCode PsnConnectResult(ChiakiErrorCode result, bool stopped);

bool PsnReconnectSelfTest();

#endif //CHIAKI_PSNRECONNECT_H
