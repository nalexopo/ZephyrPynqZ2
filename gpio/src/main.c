/*
 * PYNQ-Z2 EMIO GPIO test.
 *
 * All user LEDs, RGB LEDs, buttons and switches are on the PL side and are
 * routed to the PS GPIO controller through EMIO (bank 2, pins 0..15). The
 * bitstream must be loaded before this runs, otherwise nothing happens.
 *
 *   bank2  0..3   LD0..LD3            (out)
 *   bank2  4..6   LD4 R,G,B           (out)
 *   bank2  7..9   LD5 R,G,B           (out)
 *   bank2 10..13  BTN0..BTN3          (in, active high)
 *   bank2 14..15  SW0, SW1            (in, active high)
 *
 * Test sequence:
 *   1. Walk every LED channel one at a time.
 *   2. Cycle both RGB LEDs through the 8 colours.
 *   3. Interactive loop:
 *        BTNn          -> LDn mirrors the button
 *        SW0 on        -> LD4 cycles colours
 *        SW1 on        -> LD5 cycles colours
 *      Every input change is printed on the console.
 */

#include <zephyr/kernel.h>
#include <zephyr/drivers/gpio.h>
#include <zephyr/sys/printk.h>
#include <zephyr/sys/util.h>

#define POLL_MS       20
#define WALK_MS       250
#define COLOUR_MS     400

struct io {
	struct gpio_dt_spec spec;
	const char *name;
};

#define IO(lbl) { GPIO_DT_SPEC_GET(DT_NODELABEL(lbl), gpios), \
		  DT_PROP(DT_NODELABEL(lbl), label) }

static const struct io leds[] = {
	IO(led0), IO(led1), IO(led2), IO(led3),
};

/* [n][0..2] = R, G, B of LD4 (n=0) and LD5 (n=1) */
static const struct io rgb[2][3] = {
	{ IO(ld4_r), IO(ld4_g), IO(ld4_b) },
	{ IO(ld5_r), IO(ld5_g), IO(ld5_b) },
};

static const struct io buttons[] = {
	IO(btn0), IO(btn1), IO(btn2), IO(btn3),
};

static const struct io switches[] = {
	IO(sw_0), IO(sw_1),
};

static const char *const colour_names[8] = {
	"off", "red", "green", "yellow", "blue", "magenta", "cyan", "white",
};

static int configure(const struct io *io, gpio_flags_t flags)
{
	if (!gpio_is_ready_dt(&io->spec)) {
		printk("ERROR: %s: GPIO controller not ready\n", io->name);
		return -ENODEV;
	}

	int ret = gpio_pin_configure_dt(&io->spec, flags);

	if (ret < 0) {
		printk("ERROR: %s: configure failed (%d)\n", io->name, ret);
	}
	return ret;
}

/* colour bit0 = R, bit1 = G, bit2 = B */
static void rgb_set(int n, unsigned int colour)
{
	for (int c = 0; c < 3; c++) {
		gpio_pin_set_dt(&rgb[n][c].spec, (colour >> c) & 1);
	}
}

static void all_off(void)
{
	ARRAY_FOR_EACH(leds, i) {
		gpio_pin_set_dt(&leds[i].spec, 0);
	}
	rgb_set(0, 0);
	rgb_set(1, 0);
}

static void led_walk(void)
{
	printk("\n[1] LED walk\n");

	ARRAY_FOR_EACH(leds, i) {
		printk("  %s\n", leds[i].name);
		gpio_pin_set_dt(&leds[i].spec, 1);
		k_msleep(WALK_MS);
		gpio_pin_set_dt(&leds[i].spec, 0);
	}

	for (int n = 0; n < 2; n++) {
		for (int c = 0; c < 3; c++) {
			printk("  %s\n", rgb[n][c].name);
			gpio_pin_set_dt(&rgb[n][c].spec, 1);
			k_msleep(WALK_MS);
			gpio_pin_set_dt(&rgb[n][c].spec, 0);
		}
	}
}

static void colour_cycle(void)
{
	printk("\n[2] RGB colour cycle (LD4 + LD5)\n");

	for (unsigned int col = 1; col < 8; col++) {
		printk("  %s\n", colour_names[col]);
		rgb_set(0, col);
		rgb_set(1, col);
		k_msleep(COLOUR_MS);
	}
	rgb_set(0, 0);
	rgb_set(1, 0);
}

/* bit i = buttons[i], bit 4+i = switches[i] */
static uint32_t read_inputs(void)
{
	uint32_t state = 0;

	ARRAY_FOR_EACH(buttons, i) {
		if (gpio_pin_get_dt(&buttons[i].spec) > 0) {
			state |= BIT(i);
		}
	}
	ARRAY_FOR_EACH(switches, i) {
		if (gpio_pin_get_dt(&switches[i].spec) > 0) {
			state |= BIT(ARRAY_SIZE(buttons) + i);
		}
	}
	return state;
}

static void print_inputs(uint32_t s)
{
	printk("  BTN0..3=%d%d%d%d  SW0=%d SW1=%d\n",
	       !!(s & BIT(0)), !!(s & BIT(1)), !!(s & BIT(2)), !!(s & BIT(3)),
	       !!(s & BIT(4)), !!(s & BIT(5)));
}

int main(void)
{
	int err = 0;

	printk("\nPYNQ-Z2 EMIO GPIO test (%s)\n", CONFIG_BOARD_TARGET);

	ARRAY_FOR_EACH(leds, i) {
		err |= configure(&leds[i], GPIO_OUTPUT_INACTIVE);
	}
	for (int n = 0; n < 2; n++) {
		for (int c = 0; c < 3; c++) {
			err |= configure(&rgb[n][c], GPIO_OUTPUT_INACTIVE);
		}
	}
	ARRAY_FOR_EACH(buttons, i) {
		err |= configure(&buttons[i], GPIO_INPUT);
	}
	ARRAY_FOR_EACH(switches, i) {
		err |= configure(&switches[i], GPIO_INPUT);
	}

	if (err) {
		printk("GPIO setup failed, stopping\n");
		return 0;
	}

	led_walk();
	colour_cycle();
	all_off();

	printk("\n[3] Interactive: BTNn -> LDn, SW0 -> LD4 cycle, SW1 -> LD5 cycle\n");

	uint32_t prev = UINT32_MAX;
	unsigned int colour = 1;
	int64_t next_colour = k_uptime_get();

	while (1) {
		uint32_t s = read_inputs();

		if (s != prev) {
			print_inputs(s);
			prev = s;
		}

		ARRAY_FOR_EACH(leds, i) {
			gpio_pin_set_dt(&leds[i].spec, !!(s & BIT(i)));
		}

		if (k_uptime_get() >= next_colour) {
			next_colour += COLOUR_MS;
			colour = (colour % 7) + 1; /* 1..7, skip "off" */
		}
		rgb_set(0, (s & BIT(4)) ? colour : 0);
		rgb_set(1, (s & BIT(5)) ? colour : 0);

		k_msleep(POLL_MS);
	}

	return 0;
}
