#ifndef NIGHT_CURTAIN_GAMEPAD_H
#define NIGHT_CURTAIN_GAMEPAD_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/* Measure travel from the value at arm time, never from the last sample.
 * A hat has only three positions; a trigger may have 256 or 32768. */
typedef struct NcGamepadAxis {
	int origin;
	int threshold;
} NcGamepadAxis;

static inline bool nc_buttons_pressed(uint8_t *previous, const uint8_t *current, size_t length) {
	bool pressed = false;
	for (size_t i = 0; i < length; ++i) {
		if (current[i] & ~previous[i]) { pressed = true; }
		previous[i] = current[i];
	}
	return pressed;
}

static inline NcGamepadAxis nc_gamepad_axis(int value, int min, int max, int flat, int fuzz) {
	int threshold = (int)(((int64_t)max - min) / 16);
	if (flat > threshold) { threshold = flat; }
	if (fuzz > threshold) { threshold = fuzz; }
	return (NcGamepadAxis){value, threshold > 0 ? threshold : 1};
}

static inline bool nc_gamepad_moved(NcGamepadAxis axis, int value) {
	int64_t delta = (int64_t)value - axis.origin;
	return delta >= axis.threshold || delta <= -axis.threshold;
}

typedef struct NcDeckState {
	uint64_t buttons;
	NcGamepadAxis axes[6];
} NcDeckState;

/* Valve 0x09 controller state, as mapped in Linux drivers/hid/hid-steam.c.
 * Ignore sequence numbers, capacitive stick contacts and continuous IMU data.
 * Bytes 44..47 are triggers; 48..55 are signed stick axes. */
static inline bool nc_deck_activity(NcDeckState *state, const uint8_t *data, size_t length, bool arming) {
	if (length != 64 || data[0] != 1 || data[1] != 0 || data[2] != 0x09) { return false; }
	uint64_t buttons = data[8] | ((uint64_t)data[9] << 8)
		| ((uint64_t)(data[10] & 0x5f) << 16) | ((uint64_t)(data[11] & 4) << 24)
		| ((uint64_t)(data[13] & 6) << 32) | ((uint64_t)(data[14] & 4) << 40);
	bool pressed = (buttons & ~state->buttons) != 0;
	state->buttons = buttons;
	for (int i = 0; i < 6; ++i) {
		int offset = 44 + i * 2;
		int value = data[offset] | (data[offset + 1] << 8);
		if (i >= 2 && value >= 32768) { value -= 65536; }
		NcGamepadAxis *axis = &state->axes[i];
		if (arming || !axis->threshold) {
			*axis = nc_gamepad_axis(arming ? value : 0, i < 2 ? 0 : -32767, 32767, 0, 0);
		}
		if (nc_gamepad_moved(*axis, value)) { pressed = true; }
	}
	return !arming && pressed;
}

#endif
