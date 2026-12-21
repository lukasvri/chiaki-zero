// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>

#include <chiaki/thread.h>

#define JOIN_ROUNDS 200

static void *thread_func(void *user)
{
	return user;
}

static MunitResult test_join_returns_value(const MunitParameter params[], void *user)
{
	int value;
	ChiakiThread thread;
	void *ret = NULL;

	munit_assert_int(chiaki_thread_create(&thread, thread_func, &value), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_int(chiaki_thread_join(&thread, &ret), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_ptr_equal(ret, &value);

#if !__APPLE__ && !__SWITCH__
	ret = NULL;
	munit_assert_int(chiaki_thread_create(&thread, thread_func, &value), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_int(chiaki_thread_timedjoin(&thread, &ret, 5000), ==, CHIAKI_ERR_SUCCESS);
	munit_assert_ptr_equal(ret, &value);
#endif
	return MUNIT_OK;
}

/** Every session, console search and key buffer joins threads: none of them may leave a handle behind. */
static MunitResult test_join_closes_handle(const MunitParameter params[], void *user)
{
#ifdef _WIN32
	DWORD before = 0, after = 0;
	munit_assert_true(GetProcessHandleCount(GetCurrentProcess(), &before));
	ChiakiThread thread;
	for(int i = 0; i < JOIN_ROUNDS; i++)
	{
		munit_assert_int(chiaki_thread_create(&thread, thread_func, NULL), ==, CHIAKI_ERR_SUCCESS);
		ChiakiErrorCode err = i % 2 ? chiaki_thread_join(&thread, NULL) : chiaki_thread_timedjoin(&thread, NULL, 5000);
		munit_assert_int(err, ==, CHIAKI_ERR_SUCCESS);
		munit_assert_null(thread.thread); // or a second join could wait on whatever gets the same number next
	}
	munit_assert_true(GetProcessHandleCount(GetCurrentProcess(), &after));
	munit_logf(MUNIT_LOG_INFO, "%lu handles before, %lu after %d threads", before, after, JOIN_ROUNDS);
	munit_assert_int((int)after - (int)before, <, 20);

	// A second join must fail
	munit_assert_int(chiaki_thread_join(&thread, NULL), !=, CHIAKI_ERR_SUCCESS);
	return MUNIT_OK;
#else
	return MUNIT_SKIP;
#endif
}

MunitTest tests_thread[] = {
	{
		"/join_returns_value",
		test_join_returns_value,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{
		"/join_closes_handle",
		test_join_closes_handle,
		NULL,
		NULL,
		MUNIT_TEST_OPTION_NONE,
		NULL
	},
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};
