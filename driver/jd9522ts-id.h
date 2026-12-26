/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef JD9522TS_ID_H
#define JD9522TS_ID_H

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include <stdbool.h>
#include <stdint.h>

typedef uint8_t u8;
typedef uint16_t u16;
#endif

#define JD9522TS_COMMAND_SIZE	6
#define JD9522TS_ID_SIZE	2
#define JD9522TS_PRODUCT_ID	0x9525

struct jd9522ts_transport {
	/* One message per call. Return the number of bytes transferred or -errno. */
	int (*message)(void *context, const u8 *tx, unsigned int tx_len,
		       u8 *rx, unsigned int rx_len);
	void (*delay_ms)(void *context, unsigned int ms);
	void *context;
};

struct jd9522ts_id_result {
	u16 product_id;
	bool id_read;
	int exit_error;
};

int jd9522ts_identify(const struct jd9522ts_transport *transport,
		      struct jd9522ts_id_result *result);

#endif
