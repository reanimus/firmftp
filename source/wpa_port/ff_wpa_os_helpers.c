/* Imported unchanged functions from hostap src/utils/os_unix.c,
 * commit 9c6ac75f731cf64f7b91af95325caa1a49f9676e.
 * Copyright (c) 2005-2019, Jouni Malinen <j@w1.fi>
 * BSD-3-Clause; see licenses/wpa_supplicant.txt. */
#include "ff_wpa_build.h"
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-parameter"
#include "includes.h"
#include "common.h"
#pragma GCC diagnostic pop
int os_memcmp_const(const void *a, const void *b, size_t len)
{
	const u8 *aa = a;
	const u8 *bb = b;
	size_t i;
	u8 res;

	for (res = 0, i = 0; i < len; i++)
		res |= aa[i] ^ bb[i];

	return res;
}


void * os_memdup(const void *src, size_t len)
{
	void *r = os_malloc(len);

	if (r && src)
		os_memcpy(r, src, len);
	return r;
}

