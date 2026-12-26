// SPDX-License-Identifier: GPL-2.0-only
#ifdef __KERNEL__
#include <linux/errno.h>
#include <linux/stddef.h>
#else
#include <errno.h>
#include <stddef.h>
#endif

#include "jd9522ts-id.h"

static int jd9522ts_message(const struct jd9522ts_transport *transport,
			    const u8 *tx, unsigned int tx_len,
			    u8 *rx, unsigned int rx_len)
{
	int count;

	count = transport->message(transport->context, tx, tx_len, rx, rx_len);
	if (count < 0)
		return count;
	if ((unsigned int)count != tx_len + rx_len)
		return -EIO;

	return 0;
}

int jd9522ts_identify(const struct jd9522ts_transport *transport,
		      struct jd9522ts_id_result *result)
{
	static const u8 enter[] = { 0xf2, 0xaa, 0xf0, 0x0f, 0x55, 0x68 };
	static const u8 read_id[] = { 0xf3, 0x40, 0x00, 0x80, 0x76, 0x03 };
	static const u8 exit[] = { 0xf2, 0xaa, 0x88, 0x00, 0x00, 0x00 };
	u8 reply[JD9522TS_ID_SIZE];
	int error;

	*result = (struct jd9522ts_id_result){ 0 };
	error = jd9522ts_message(transport, enter, sizeof(enter), NULL, 0);
	if (error)
		goto exit_mode;

	/* The vendor's cold-path register read enters the mode again. */
	error = jd9522ts_message(transport, enter, sizeof(enter), NULL, 0);
	if (error)
		goto exit_mode;

	error = jd9522ts_message(transport, read_id, sizeof(read_id), reply,
				 sizeof(reply));
	if (error)
		goto exit_mode;

	result->id_read = true;
	result->product_id = reply[0] | (reply[1] << 8);
	if (result->product_id != JD9522TS_PRODUCT_ID)
		error = -ENODEV;

exit_mode:
	/* A failed or short entry message can still have reached the device. */
	result->exit_error = jd9522ts_message(transport, exit, sizeof(exit), NULL, 0);
	if (error)
		return error;

	return result->exit_error;
}
