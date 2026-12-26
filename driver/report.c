// SPDX-License-Identifier: GPL-2.0-only
#include "report.h"

#ifdef __KERNEL__
#include <linux/errno.h>
#else
#include <errno.h>
#endif

#define JD9522TS_CHECKSUM_SIZE 59
#define JD9522TS_CONTACT_OFFSET 3
#define JD9522TS_CONTACT_SIZE 5
#define JD9522TS_REPORT_DESCRIPTOR_OFFSET 8

static uint32_t read_le32(const uint8_t *data)
{
	return (uint32_t)data[0] | ((uint32_t)data[1] << 8) |
	       ((uint32_t)data[2] << 16) | ((uint32_t)data[3] << 24);
}

int jd9522ts_decode_report_location(const uint8_t *table, size_t length,
				   struct jd9522ts_report_location *location)
{
	struct jd9522ts_report_location decoded;
	const uint8_t *descriptor;

	if (!table || !location)
		return -EINVAL;
	if (length != JD9522TS_REPORT_TABLE_SIZE)
		return -EMSGSIZE;

	descriptor = table + JD9522TS_REPORT_DESCRIPTOR_OFFSET;
	decoded.address = read_le32(descriptor);
	decoded.advertised_length = read_le32(descriptor + 4);
	if (!decoded.address || !decoded.advertised_length ||
	    decoded.address > 0xffffffffU - (decoded.advertised_length - 1))
		return -EBADMSG;

	*location = decoded;
	return 0;
}

int jd9522ts_decode_report(const uint8_t *data, size_t length,
			  uint16_t max_x, uint16_t max_y,
			  struct jd9522ts_report *report)
{
	struct jd9522ts_report decoded = { 0 };
	unsigned int checksum = 0;
	size_t index;

	if (!data || !report)
		return -EINVAL;
	if (length != JD9522TS_REPORT_SIZE)
		return -EMSGSIZE;

	if (data[0] == 0 || data[0] == 0xff) {
		for (index = 1; index < length; index++) {
			if (data[index] != data[0])
				break;
		}
		if (index == length)
			return -ENODATA;
	}

	for (index = 0; index < JD9522TS_CHECKSUM_SIZE; index++)
		checksum += data[index];
	if (checksum & 0xff)
		return -EBADMSG;

	decoded.reported_contacts = data[0];
	for (index = 0; index < JD9522TS_SLOT_COUNT; index++) {
		const uint8_t *record = data + JD9522TS_CONTACT_OFFSET +
					index * JD9522TS_CONTACT_SIZE;
		uint16_t x = (uint16_t)((record[0] << 8) | record[1]);
		uint16_t y = (uint16_t)((record[2] << 8) | record[3]);

		if (x > max_x || y > max_y || x == 0xffff || y == 0xffff)
			continue;
		decoded.slots[index] = (struct jd9522ts_contact) {
			.x = x,
			.y = y,
			.size = record[4],
			.active = true,
		};
	}
	*report = decoded;
	return 0;
}
