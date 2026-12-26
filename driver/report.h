/* SPDX-License-Identifier: GPL-2.0-only */
#ifndef JD9522TS_REPORT_H
#define JD9522TS_REPORT_H

#ifdef __KERNEL__
#include <linux/types.h>
#else
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
#endif

#define JD9522TS_REPORT_SIZE 64
#define JD9522TS_REPORT_TABLE_SIZE 48
#define JD9522TS_SLOT_COUNT 5

struct jd9522ts_report_location {
	uint32_t address;
	uint32_t advertised_length;
};

struct jd9522ts_contact {
	uint16_t x;
	uint16_t y;
	uint8_t size;
	bool active;
};

struct jd9522ts_report {
	uint8_t reported_contacts;
	struct jd9522ts_contact slots[JD9522TS_SLOT_COUNT];
};

/* Decode the report descriptor from the complete six-entry section table. */
int jd9522ts_decode_report_location(const uint8_t *table, size_t length,
				   struct jd9522ts_report_location *location);

/*
 * Decode one 64-byte MQ66B finger report with inclusive raw coordinate
 * limits. Each inactive slot has zeroed coordinates and size.
 * The output stays intact on error.
 */
int jd9522ts_decode_report(const uint8_t *data, size_t length,
			  uint16_t max_x, uint16_t max_y,
			  struct jd9522ts_report *report);

#endif
