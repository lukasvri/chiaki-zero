// SPDX-License-Identifier: LicenseRef-AGPL-3.0-only-OpenSSL

#include <munit.h>

#include <chiaki/base64.h>

#include <string.h>

// Text from the network can hold any byte. Only the alphabet may be decoded, the rest is refused.
static MunitResult test_decode_every_byte(const MunitParameter params[], void *user)
{
	(void)params;
	(void)user;
	static const char alphabet[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";
	for(int c = 0; c < 256; c++)
	{
		if(c == '=' || c == '\n') // end of the data, and skipped
			continue;
		const char in[4] = { 'A', 'A', 'A', (char)c };
		uint8_t out[3] = { 0 };
		size_t out_size = sizeof(out);
		const char *known = c ? strchr(alphabet, c) : NULL;
		ChiakiErrorCode err = chiaki_base64_decode(in, sizeof(in), out, &out_size);
		if(!known)
		{
			if(err != CHIAKI_ERR_INVALID_DATA)
				munit_errorf("byte 0x%02x was decoded to 0x%02x", (unsigned int)c, (unsigned int)out[2]);
			continue;
		}
		munit_assert_int(err, ==, CHIAKI_ERR_SUCCESS);
		munit_assert_size(out_size, ==, 3);
		munit_assert_int(out[2], ==, (int)(known - alphabet));
	}
	return MUNIT_OK;
}

MunitTest tests_base64[] = {
	{ "/decode_every_byte", test_decode_every_byte, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL },
	{ NULL, NULL, NULL, NULL, MUNIT_TEST_OPTION_NONE, NULL }
};
