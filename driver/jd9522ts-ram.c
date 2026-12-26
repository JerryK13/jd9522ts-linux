// SPDX-License-Identifier: GPL-2.0-only
#ifdef __KERNEL__
#include <linux/array_size.h>
#include <linux/errno.h>
#include <linux/slab.h>
#include <linux/string.h>
#else
#include <errno.h>
#include <stdint.h>
#include <stdlib.h>
#include <string.h>

typedef uint32_t u32;

#define ARRAY_SIZE(array)	(sizeof(array) / sizeof((array)[0]))
#endif

#include "jd9522ts-ram.h"

#define JD9522TS_FW_SIZE		80444
#define JD9522TS_DIRECTORY_START	5
#define JD9522TS_DIRECTORY_ENTRY_SIZE	12
#define JD9522TS_READY_ADDR		0x20011000
#define JD9522TS_REPORT_TABLE_ADDR	0x200110d0
#define JD9522TS_DIRECT_READ_END	0x20012000
#define JD9522TS_REPORT_MIN_LENGTH	60
#define JD9522TS_DMA_START		0x40000200
#define JD9522TS_DMA_STATUS		0x4000021d
#define JD9522TS_CRC_SEED		0x40000218
#define JD9522TS_CRC_INIT		0x40000217
#define JD9522TS_CRC_RESULT		0x4000021a
#define JD9522TS_SOFT_RESET		0x40008004
#define JD9522TS_MCU_CONTROL		0x40008014
#define JD9522TS_MCU_CLOCK		0x40008016
#define JD9522TS_POR_INIT		0x40008081
#define JD9522TS_POLL_INTERVAL_MS	2
#define JD9522TS_POLL_ATTEMPTS		24

struct jd9522ts_section {
	u32 source;
	unsigned int length;
	u32 destination;
	u16 crc;
};

static const struct jd9522ts_section jd9522ts_sections[] = {
	{ 0x000200, 54182, 0x00000000, 0x3465 },
	{ 0x010200,   260, 0x20002000, 0xd3bf },
	{ 0x010304,  1284, 0x20002104, 0x12e5 },
	{ 0x010808,   260, 0x20002608, 0x780d },
	{ 0x01092c,  1300, 0x2000280c, 0xc35e },
	{ 0x010e40,   516, 0x20002d20, 0x2588 },
	{ 0x011448,  1028, 0x20002f24, 0x97bd },
};

static u32 jd9522ts_get_be(const u8 *data, unsigned int length)
{
	u32 value = 0;
	unsigned int i;

	for (i = 0; i < length; i++)
		value = (value << 8) | data[i];

	return value;
}

static u16 jd9522ts_get_le16(const u8 *data)
{
	return data[0] | (data[1] << 8);
}

static void jd9522ts_put_le32(u8 *data, u32 value)
{
	data[0] = value;
	data[1] = value >> 8;
	data[2] = value >> 16;
	data[3] = value >> 24;
}

static u16 jd9522ts_crc16(const u8 *data, unsigned int length)
{
	unsigned int i, bit;
	u16 crc = 0xffff;

	for (i = 0; i < length; i++) {
		crc ^= (u16)data[i] << 8;
		for (bit = 0; bit < 8; bit++)
			crc = (crc << 1) ^ ((crc & 0x8000) ? 0x8005 : 0);
	}

	return crc;
}

static int jd9522ts_validate_firmware(const u8 *data, size_t size)
{
	const u8 *entry;
	unsigned int i;

	if (size != JD9522TS_FW_SIZE)
		return -EMSGSIZE;
	if (data[3] != 3 + ARRAY_SIZE(jd9522ts_sections) * JD9522TS_DIRECTORY_ENTRY_SIZE)
		return -EBADMSG;

	entry = data + JD9522TS_DIRECTORY_START;
	for (i = 0; i < ARRAY_SIZE(jd9522ts_sections); i++, entry += JD9522TS_DIRECTORY_ENTRY_SIZE) {
		const struct jd9522ts_section *section = &jd9522ts_sections[i];

		if (entry[0] || jd9522ts_get_be(entry + 1, 3) != section->source ||
		    jd9522ts_get_be(entry + 4, 2) + 1 != section->length ||
		    jd9522ts_get_be(entry + 6, 4) != section->destination ||
		    jd9522ts_get_be(entry + 10, 2) != section->crc ||
		    jd9522ts_crc16(data + section->source, section->length) != section->crc)
			return -EBADMSG;
	}

	return 0;
}

static int jd9522ts_ram_message(const struct jd9522ts_transport *bus,
				const u8 *tx, unsigned int tx_len,
				u8 *rx, unsigned int rx_len)
{
	int count;

	count = bus->message(bus->context, tx, tx_len, rx, rx_len);
	if (count < 0)
		return count;
	if ((unsigned int)count != tx_len + rx_len)
		return -EIO;

	return 0;
}

static int jd9522ts_access(const struct jd9522ts_transport *bus,
			   const u8 *tx, unsigned int tx_len,
			   u8 *rx, unsigned int rx_len)
{
	static const u8 enter[] = { 0xf2, 0xaa, 0xf0, 0x0f, 0x55, 0x68 };
	static const u8 exit[] = { 0xf2, 0xaa, 0x88, 0x00, 0x00, 0x00 };
	int error, exit_error;

	error = jd9522ts_ram_message(bus, enter, sizeof(enter), NULL, 0);
	if (!error)
		error = jd9522ts_ram_message(bus, tx, tx_len, rx, rx_len);

	/* An incomplete transfer can still leave the controller in register mode. */
	exit_error = jd9522ts_ram_message(bus, exit, sizeof(exit), NULL, 0);
	return error ? error : exit_error;
}

static void jd9522ts_ram_command(u8 *command, u8 opcode, u32 address)
{
	command[0] = opcode;
	command[1] = address >> 24;
	command[2] = address >> 16;
	command[3] = address >> 8;
	command[4] = address;
	command[5] = 0x03;
}

static int jd9522ts_read_register(const struct jd9522ts_transport *bus, u32 address,
				  u8 *data, unsigned int length)
{
	u8 command[JD9522TS_COMMAND_SIZE];

	jd9522ts_ram_command(command, 0xf3, address);
	if (address >= JD9522TS_READY_ADDR && address < JD9522TS_DIRECT_READ_END)
		return jd9522ts_ram_message(bus, command, sizeof(command), data, length);

	return jd9522ts_access(bus, command, sizeof(command), data, length);
}

static int jd9522ts_write_register(const struct jd9522ts_transport *bus, u32 address,
				   u8 *command, unsigned int length)
{
	jd9522ts_ram_command(command, 0xf2, address);
	return jd9522ts_access(bus, command, JD9522TS_COMMAND_SIZE + length, NULL, 0);
}

static int jd9522ts_write_byte(const struct jd9522ts_transport *bus, u32 address, u8 value)
{
	u8 command[JD9522TS_COMMAND_SIZE + 1];

	command[JD9522TS_COMMAND_SIZE] = value;
	return jd9522ts_write_register(bus, address, command, 1);
}

static int jd9522ts_check_controller_crc(const struct jd9522ts_transport *bus,
					 const struct jd9522ts_section *section)
{
	u8 command[JD9522TS_COMMAND_SIZE + 13];
	u8 *payload = command + JD9522TS_COMMAND_SIZE;
	u8 reply[2];
	unsigned int attempt;
	int error;

	payload[0] = 0xff;
	payload[1] = 0xff;
	error = jd9522ts_write_register(bus, JD9522TS_CRC_SEED, command, 2);
	if (error)
		return error;
	error = jd9522ts_write_byte(bus, JD9522TS_CRC_INIT, 0x01);
	if (error)
		return error;

	jd9522ts_put_le32(payload, section->destination);
	jd9522ts_put_le32(payload + 4, section->length);
	jd9522ts_put_le32(payload + 8, section->destination);
	payload[12] = 0x03;
	error = jd9522ts_write_register(bus, JD9522TS_DMA_START, command, 13);
	if (error)
		return error;

	for (attempt = 0; attempt < JD9522TS_POLL_ATTEMPTS; attempt++) {
		bus->delay_ms(bus->context, JD9522TS_POLL_INTERVAL_MS);
		error = jd9522ts_read_register(bus, JD9522TS_DMA_STATUS, reply, 1);
		if (error)
			return error;
		if (!(reply[0] & 1)) {
			error = jd9522ts_read_register(bus, JD9522TS_CRC_RESULT,
						      reply, sizeof(reply));
			if (error)
				return error;

			return jd9522ts_get_le16(reply) == section->crc ? 0 : -EBADMSG;
		}
	}

	return -ETIMEDOUT;
}

static int jd9522ts_upload(const struct jd9522ts_transport *bus, const u8 *data,
			   u8 *command)
{
	static const struct {
		u32 address;
		u8 value;
	} prepare[] = {
		{ 0x40000042, 0x00 },
		{ 0x4000810e, 0x00 },
		{ 0x4000020e, 0x00 },
		{ JD9522TS_READY_ADDR, 0x00 },
		{ 0x40000032, 0x02 },
		{ JD9522TS_MCU_CONTROL, 0x00 },
		{ JD9522TS_MCU_CLOCK, 0x5a },
	};
	unsigned int i;
	int error;

	for (i = 0; i < ARRAY_SIZE(prepare); i++) {
		error = jd9522ts_write_byte(bus, prepare[i].address, prepare[i].value);
		if (error)
			return error;
	}

	for (i = 0; i < ARRAY_SIZE(jd9522ts_sections); i++) {
		const struct jd9522ts_section *section = &jd9522ts_sections[i];
		unsigned int offset = 0;

		while (offset < section->length) {
			unsigned int length = section->length - offset;

			if (length > JD9522TS_RAM_CHUNK)
				length = JD9522TS_RAM_CHUNK;
			memcpy(command + JD9522TS_COMMAND_SIZE,
			       data + section->source + offset, length);
			error = jd9522ts_write_register(bus, section->destination + offset,
						       command, length);
			if (error)
				return error;
			offset += length;
		}
		error = jd9522ts_check_controller_crc(bus, section);
		if (error)
			return error;
	}

	return 0;
}

static int jd9522ts_start(const struct jd9522ts_transport *bus)
{
	int error;

	error = jd9522ts_write_byte(bus, JD9522TS_POR_INIT, 0x00);
	if (error)
		return error;
	error = jd9522ts_write_byte(bus, JD9522TS_SOFT_RESET, 0xa5);
	if (error)
		return error;
	error = jd9522ts_write_byte(bus, JD9522TS_MCU_CLOCK, 0xa5);
	if (error)
		return error;

	return jd9522ts_write_byte(bus, JD9522TS_MCU_CONTROL, 0xf1);
}

static bool jd9522ts_valid_report_location(const struct jd9522ts_report_location *location)
{
	return location->address >= JD9522TS_READY_ADDR &&
	       location->address <= JD9522TS_DIRECT_READ_END - JD9522TS_REPORT_SIZE &&
	       location->advertised_length >= JD9522TS_REPORT_MIN_LENGTH &&
	       location->advertised_length <= JD9522TS_DIRECT_READ_END - location->address;
}

static int jd9522ts_discover_report(const struct jd9522ts_transport *bus,
				    struct jd9522ts_report_location *location)
{
	struct jd9522ts_report_location decoded;
	u8 table[JD9522TS_REPORT_TABLE_SIZE];
	u8 ready[2];
	unsigned int attempt;
	int error;

	for (attempt = 0; attempt < JD9522TS_POLL_ATTEMPTS; attempt++) {
		bus->delay_ms(bus->context, JD9522TS_POLL_INTERVAL_MS);
		error = jd9522ts_read_register(bus, JD9522TS_READY_ADDR, ready, sizeof(ready));
		if (error)
			return error;
		if (jd9522ts_get_le16(ready) == 0xa55a)
			break;
	}
	if (attempt == JD9522TS_POLL_ATTEMPTS)
		return -ETIMEDOUT;

	error = jd9522ts_read_register(bus, JD9522TS_REPORT_TABLE_ADDR, table, sizeof(table));
	if (error)
		return error;
	error = jd9522ts_decode_report_location(table, sizeof(table), &decoded);
	if (error)
		return error;
	if (!jd9522ts_valid_report_location(&decoded))
		return -EBADMSG;

	*location = decoded;
	return 0;
}

int jd9522ts_boot(const struct jd9522ts_transport *bus, const u8 *data, size_t size,
		  struct jd9522ts_report_location *location)
{
	struct jd9522ts_id_result id;
	u8 *command;
	int error;

	if (!bus || !bus->message || !bus->delay_ms || !data || !location)
		return -EINVAL;
	error = jd9522ts_validate_firmware(data, size);
	if (error)
		return error;

#ifdef __KERNEL__
	command = kmalloc(JD9522TS_MAX_WRITE_SIZE, GFP_KERNEL);
#else
	command = malloc(JD9522TS_MAX_WRITE_SIZE);
#endif
	if (!command)
		return -ENOMEM;

	error = jd9522ts_identify(bus, &id);
	if (!error)
		error = jd9522ts_upload(bus, data, command);
#ifdef __KERNEL__
	kfree(command);
#else
	free(command);
#endif
	if (error)
		return error;
	error = jd9522ts_start(bus);
	if (error)
		return error;

	return jd9522ts_discover_report(bus, location);
}

int jd9522ts_read_report(const struct jd9522ts_transport *bus,
			 const struct jd9522ts_report_location *location, u8 *frame)
{
	u8 reply[JD9522TS_REPORT_SIZE];
	int error;

	if (!bus || !bus->message || !location || !frame)
		return -EINVAL;
	if (!jd9522ts_valid_report_location(location))
		return -EBADMSG;

	error = jd9522ts_read_register(bus, location->address, reply, sizeof(reply));
	if (error)
		return error;

	memcpy(frame, reply, sizeof(reply));
	return 0;
}
