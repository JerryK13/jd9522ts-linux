// SPDX-License-Identifier: GPL-2.0-only
#include <linux/delay.h>
#include <linux/firmware.h>
#include <linux/gpio/consumer.h>
#include <linux/input.h>
#include <linux/input/mt.h>
#include <linux/input/touchscreen.h>
#include <linux/interrupt.h>
#include <linux/limits.h>
#include <linux/module.h>
#include <linux/of.h>
#include <linux/slab.h>
#include <linux/spi/spi.h>

#include <drm/drm_panel.h>

#include "jd9522ts-id.h"
#include "jd9522ts-ram.h"
#include "report.h"

#define JD9522TS_COMPATIBLE	"jadard,jd9522ts"
#define JD9522TS_FIRMWARE	"Jadard_firmware.bin"
#define JD9522TS_MAX_SPEED_HZ	6000000
#define JD9522TS_MAX_READ_SIZE	256
#define JD9522TS_RESET_MS	20
#define JD9522TS_MAX_X		1079
#define JD9522TS_MAX_Y		1919
#define JD9522TS_MAX_SIZE	200

static bool load_ram;
module_param(load_ram, bool, 0444);
MODULE_PARM_DESC(load_ram, "Load firmware into volatile controller RAM");

static bool enable_input;
module_param(enable_input, bool, 0444);
MODULE_PARM_DESC(enable_input, "Enable touchscreen input (requires load_ram)");

struct jd9522ts_spi {
	struct spi_device *spi;
	struct gpio_desc *reset;
	struct jd9522ts_transport transport;
	u8 *tx;
	u8 *rx;
	const struct firmware *firmware;
	struct drm_panel_follower panel_follower;
	struct input_dev *input;
	struct touchscreen_properties properties;
	struct jd9522ts_report_location location;
	bool irq_enabled;
};

static int jd9522ts_spi_message(void *context, const u8 *tx, unsigned int tx_len,
				 u8 *rx, unsigned int rx_len)
{
	struct jd9522ts_spi *bus = context;
	struct spi_transfer transfers[] = {
		{ .tx_buf = bus->tx, .len = tx_len },
		{ .rx_buf = bus->rx, .len = rx_len },
	};
	struct spi_message message;
	int error;

	if (!tx_len || tx_len > JD9522TS_MAX_WRITE_SIZE || rx_len > JD9522TS_MAX_READ_SIZE)
		return -EINVAL;

	memcpy(bus->tx, tx, tx_len);
	/* Keep chip select active across the command and optional reply. */
	spi_message_init_with_transfers(&message, transfers, rx_len ? 2 : 1);
	error = spi_sync(bus->spi, &message);
	if (error)
		return error;

	if (rx_len && message.actual_length == tx_len + rx_len)
		memcpy(rx, bus->rx, rx_len);

	return message.actual_length;
}

static void jd9522ts_spi_delay(void *context, unsigned int ms)
{
	fsleep(ms * USEC_PER_MSEC);
}

static void jd9522ts_hold_reset(void *context)
{
	struct jd9522ts_spi *bus = context;
	int error;

	error = gpiod_direction_output(bus->reset, 1);
	if (error)
		dev_err(&bus->spi->dev, "failed to hold reset: %pe\n", ERR_PTR(error));
}

static int jd9522ts_reset_and_identify(struct jd9522ts_spi *bus)
{
	struct device *dev = &bus->spi->dev;
	struct jd9522ts_id_result id;
	int error;

	error = gpiod_direction_output(bus->reset, 1);
	if (error)
		return dev_err_probe(dev, error, "failed to assert reset\n");
	msleep(JD9522TS_RESET_MS);
	error = gpiod_set_value_cansleep(bus->reset, 0);
	if (error)
		return dev_err_probe(dev, error, "failed to release reset\n");

	error = jd9522ts_identify(&bus->transport, &id);
	if (id.exit_error) {
		dev_err(dev, "identification mode exit failed: %pe\n", ERR_PTR(id.exit_error));
		jd9522ts_hold_reset(bus);
	}
	if (id.id_read && id.product_id != JD9522TS_PRODUCT_ID)
		return dev_err_probe(dev, error, "unexpected product ID 0x%04x, expected 0x%04x\n",
				     id.product_id, JD9522TS_PRODUCT_ID);
	if (error)
		return dev_err_probe(dev, error, "identification failed\n");

	dev_info(dev, "JD9522TS product ID 0x%04x verified%s\n", id.product_id,
		 load_ram ? "" : " (identification only)");
	return 0;
}

static int jd9522ts_boot_firmware(struct jd9522ts_spi *bus, const struct firmware *fw)
{
	struct device *dev = &bus->spi->dev;
	int error;

	error = jd9522ts_boot(&bus->transport, fw->data, fw->size, &bus->location);
	if (error) {
		jd9522ts_hold_reset(bus);
		return dev_err_probe(dev, error, "RAM firmware boot failed\n");
	}

	dev_info(dev, "JD9522TS RAM firmware ready, report at 0x%08x (%u bytes advertised)\n",
		 bus->location.address, bus->location.advertised_length);
	return 0;
}

static void jd9522ts_report_contacts(struct jd9522ts_spi *bus,
				    const struct jd9522ts_report *report)
{
	struct input_dev *input = bus->input;
	unsigned int slot;

	for (slot = 0; slot < JD9522TS_SLOT_COUNT; slot++) {
		const struct jd9522ts_contact *contact = &report->slots[slot];
		int size = min_t(int, contact->size, JD9522TS_MAX_SIZE);

		input_mt_slot(input, slot);
		if (!input_mt_report_slot_state(input, MT_TOOL_FINGER, contact->active))
			continue;

		touchscreen_report_pos(input, &bus->properties, contact->x, contact->y, true);
		input_report_abs(input, ABS_MT_TOUCH_MAJOR, size);
		input_report_abs(input, ABS_MT_WIDTH_MAJOR, size);
		input_report_abs(input, ABS_MT_PRESSURE,
				 min_t(int, contact->size, input_abs_get_max(input, ABS_MT_PRESSURE)));
	}
	input_mt_sync_frame(input);
	input_sync(input);
}

static void jd9522ts_release_contacts(struct jd9522ts_spi *bus)
{
	static const struct jd9522ts_report released = { };

	jd9522ts_report_contacts(bus, &released);
}

static irqreturn_t jd9522ts_irq_thread(int irq, void *context)
{
	struct jd9522ts_spi *bus = context;
	struct jd9522ts_report report;
	u8 frame[JD9522TS_REPORT_SIZE];
	int error;

	error = jd9522ts_read_report(&bus->transport, &bus->location, frame);
	if (!error)
		error = jd9522ts_decode_report(frame, sizeof(frame), bus->properties.max_x,
					      bus->properties.max_y, &report);
	if (error) {
		dev_warn_ratelimited(&bus->spi->dev, "touch report failed: %pe\n", ERR_PTR(error));
		jd9522ts_release_contacts(bus);
	} else {
		jd9522ts_report_contacts(bus, &report);
	}

	return IRQ_HANDLED;
}

static int jd9522ts_panel_prepared(struct drm_panel_follower *follower)
{
	struct jd9522ts_spi *bus = container_of(follower, struct jd9522ts_spi, panel_follower);
	int error;

	error = jd9522ts_reset_and_identify(bus);
	if (error)
		return error;

	error = jd9522ts_boot_firmware(bus, bus->firmware);
	if (error)
		return error;

	enable_irq(bus->spi->irq);
	bus->irq_enabled = true;
	return 0;
}

static int jd9522ts_panel_unpreparing(struct drm_panel_follower *follower)
{
	struct jd9522ts_spi *bus = container_of(follower, struct jd9522ts_spi, panel_follower);

	/* A failed panel boot leaves the IRQ disabled. */
	if (bus->irq_enabled) {
		disable_irq(bus->spi->irq);
		bus->irq_enabled = false;
		jd9522ts_release_contacts(bus);
	}
	jd9522ts_hold_reset(bus);
	return 0;
}

static const struct drm_panel_follower_funcs jd9522ts_panel_follower_funcs = {
	.panel_prepared = jd9522ts_panel_prepared,
	.panel_unpreparing = jd9522ts_panel_unpreparing,
};

static void jd9522ts_release_firmware(void *context)
{
	struct jd9522ts_spi *bus = context;

	release_firmware(bus->firmware);
}

static int jd9522ts_register_input(struct jd9522ts_spi *bus)
{
	struct device *dev = &bus->spi->dev;
	struct input_dev *input;
	int error;

	input = devm_input_allocate_device(dev);
	if (!input)
		return -ENOMEM;
	bus->input = input;
	input->name = "Jadard JD9522TS Touchscreen";
	input->id.bustype = BUS_SPI;
	input_set_abs_params(input, ABS_MT_POSITION_X, 0, JD9522TS_MAX_X, 0, 0);
	input_set_abs_params(input, ABS_MT_POSITION_Y, 0, JD9522TS_MAX_Y, 0, 0);
	input_set_abs_params(input, ABS_MT_TOUCH_MAJOR, 0, JD9522TS_MAX_SIZE, 0, 0);
	input_set_abs_params(input, ABS_MT_WIDTH_MAJOR, 0, JD9522TS_MAX_SIZE, 0, 0);
	input_set_abs_params(input, ABS_MT_PRESSURE, 0, JD9522TS_MAX_SIZE, 0, 0);
	touchscreen_parse_properties(input, true, &bus->properties);
	if (!bus->properties.max_x || bus->properties.max_x >= U16_MAX ||
	    !bus->properties.max_y || bus->properties.max_y >= U16_MAX)
		return dev_err_probe(dev, -EINVAL, "invalid touchscreen coordinate limits\n");

	error = input_mt_init_slots(input, JD9522TS_SLOT_COUNT, INPUT_MT_DIRECT);
	if (error)
		return dev_err_probe(dev, error, "failed to initialize touch slots\n");

	error = input_register_device(input);
	if (error)
		return dev_err_probe(dev, error, "failed to register input device\n");

	error = devm_request_threaded_irq(dev, bus->spi->irq, NULL, jd9522ts_irq_thread,
					  IRQF_ONESHOT | IRQF_NO_AUTOEN, dev_name(dev), bus);
	if (error)
		return dev_err_probe(dev, error, "failed to request touch IRQ\n");

	bus->panel_follower.funcs = &jd9522ts_panel_follower_funcs;
	error = devm_drm_panel_add_follower(dev, &bus->panel_follower);
	if (error)
		return dev_err_probe(dev, error, "failed to follow touchscreen panel\n");

	return 0;
}

static int jd9522ts_probe(struct spi_device *spi)
{
	struct device *dev = &spi->dev;
	struct jd9522ts_spi *bus;
	const struct firmware *fw;
	int error;

	if (!of_device_is_compatible(dev->of_node, JD9522TS_COMPATIBLE))
		return -ENODEV;

	if (enable_input && !load_ram)
		return dev_err_probe(dev, -EINVAL, "enable_input requires load_ram\n");
	if (enable_input && spi->irq <= 0)
		return dev_err_probe(dev, spi->irq ?: -EINVAL, "input requires a touch IRQ\n");
	if (enable_input && !drm_is_panel_follower(dev))
		return dev_err_probe(dev, -ENODEV, "input requires DRM panel following\n");

	if (spi->controller->flags & SPI_CONTROLLER_HALF_DUPLEX)
		return dev_err_probe(dev, -EOPNOTSUPP, "requires a full-duplex SPI controller\n");

	if (spi->mode != SPI_MODE_0 || spi->bits_per_word != 8 ||
	    spi->num_chipselect != 1 || spi_get_chipselect(spi, 0) != 0 ||
	    !spi->max_speed_hz || spi->max_speed_hz > JD9522TS_MAX_SPEED_HZ)
		return dev_err_probe(dev, -EINVAL,
				     "requires SPI mode 0, 8-bit words, CS0 and at most 6 MHz\n");

	bus = devm_kzalloc(dev, sizeof(*bus), GFP_KERNEL);
	if (!bus)
		return -ENOMEM;
	bus->spi = spi;
	bus->transport.message = jd9522ts_spi_message;
	bus->transport.delay_ms = jd9522ts_spi_delay;
	bus->transport.context = bus;

	/* SPI controllers can use DMA, so keep both data buffers off the stack. */
	bus->tx = devm_kmalloc(dev, JD9522TS_MAX_WRITE_SIZE, GFP_KERNEL);
	bus->rx = devm_kmalloc(dev, JD9522TS_MAX_READ_SIZE, GFP_KERNEL);
	if (!bus->tx || !bus->rx)
		return -ENOMEM;

	bus->reset = devm_gpiod_get(dev, "reset", GPIOD_ASIS);
	if (IS_ERR(bus->reset))
		return dev_err_probe(dev, PTR_ERR(bus->reset), "failed to get reset GPIO\n");
	if (!gpiod_is_active_low(bus->reset))
		return dev_err_probe(dev, -EINVAL, "reset GPIO must be active low\n");

	if (!enable_input) {
		error = jd9522ts_reset_and_identify(bus);
		if (error || !load_ram)
			return error;
	}

	error = request_firmware(&fw, JD9522TS_FIRMWARE, dev);
	if (error)
		return dev_err_probe(dev, error, "failed to request " JD9522TS_FIRMWARE "\n");

	if (!enable_input) {
		error = jd9522ts_boot_firmware(bus, fw);
		release_firmware(fw);
		if (error)
			return error;
		return devm_add_action_or_reset(dev, jd9522ts_hold_reset, bus);
	}

	/* Keep the firmware available through panel power cycles. */
	bus->firmware = fw;
	error = devm_add_action_or_reset(dev, jd9522ts_release_firmware, bus);
	if (error)
		return error;

	return jd9522ts_register_input(bus);
}

static const struct of_device_id jd9522ts_of_match[] = {
	{ .compatible = JD9522TS_COMPATIBLE },
	{ }
};
MODULE_DEVICE_TABLE(of, jd9522ts_of_match);

/* SPI uevents can use the SPI modalias for a Device Tree device. */
static const struct spi_device_id jd9522ts_spi_ids[] = {
	{ "jd9522ts" },
	{ }
};
MODULE_DEVICE_TABLE(spi, jd9522ts_spi_ids);

static struct spi_driver jd9522ts_driver = {
	.driver = {
		.name = "jd9522ts",
		.of_match_table = jd9522ts_of_match,
	},
	.probe = jd9522ts_probe,
	.id_table = jd9522ts_spi_ids,
};
module_spi_driver(jd9522ts_driver);

MODULE_DESCRIPTION("Jadard JD9522TS SPI touchscreen driver");
MODULE_FIRMWARE(JD9522TS_FIRMWARE);
MODULE_LICENSE("GPL");
