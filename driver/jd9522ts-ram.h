/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef JD9522TS_RAM_H
#define JD9522TS_RAM_H

#include "jd9522ts-id.h"
#include "report.h"

#define JD9522TS_RAM_CHUNK	2048
#define JD9522TS_MAX_WRITE_SIZE	(JD9522TS_COMMAND_SIZE + JD9522TS_RAM_CHUNK)

/* Call after identification with the IRQ disabled and the firmware held. */
int jd9522ts_boot(const struct jd9522ts_transport *bus, const u8 *data,
		  size_t size, struct jd9522ts_report_location *location);

/* Read JD9522TS_REPORT_SIZE bytes from the location returned by boot. */
int jd9522ts_read_report(const struct jd9522ts_transport *bus,
			 const struct jd9522ts_report_location *location, u8 *frame);

#endif
