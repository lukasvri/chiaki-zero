// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <chiaki/time.h>

#include <time.h>

#ifdef _WIN32
#include <windows.h>
#endif

CHIAKI_EXPORT uint64_t chiaki_time_now_monotonic_us()
{
#if _WIN32
	// The frequency is fixed at boot, so read it once (a race only stores the same value twice).
	static volatile LONGLONG qpc_freq = 0;
	LONGLONG f = qpc_freq;
	if(f <= 0)
	{
		LARGE_INTEGER lf;
		if(!QueryPerformanceFrequency(&lf) || lf.QuadPart <= 0)
			return 0;
		qpc_freq = f = lf.QuadPart;
	}
	LARGE_INTEGER v;
	if(!QueryPerformanceCounter(&v))
		return 0;
	// Split into whole seconds and remainder: counter * 1000000 overflowed int64 after about 10.7 days of uptime
	// at a 10 MHz counter. (q % f) * 1e6 stays below f * 1e6, far from the limit.
	uint64_t q = (uint64_t)v.QuadPart, uf = (uint64_t)f;
	return (q / uf) * 1000000ull + (q % uf) * 1000000ull / uf;
#else
	struct timespec time;
	clock_gettime(CLOCK_MONOTONIC, &time);
	return time.tv_sec * 1000000 + time.tv_nsec / 1000;
#endif
}
