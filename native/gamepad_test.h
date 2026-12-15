#ifndef NIGHT_CURTAIN_GAMEPAD_TEST_H
#define NIGHT_CURTAIN_GAMEPAD_TEST_H

#include "gamepad.h"

/* Replay press, hold, release and press in the packed EVIOCGKEY layout. */
static inline bool nc_test_button_cycle(int code) {
	uint8_t previous[96] = {0}, current[96] = {0};
	if (code < 0 || (size_t)code >= sizeof(current) * 8) { return false; }
	current[code / 8] = (uint8_t)(1U << (code % 8));
	if (!nc_buttons_pressed(previous, current, sizeof(current))) { return false; }
	if (nc_buttons_pressed(previous, current, sizeof(current))) { return false; }
	current[code / 8] = 0;
	if (nc_buttons_pressed(previous, current, sizeof(current))) { return false; }
	current[code / 8] = (uint8_t)(1U << (code % 8));
	return nc_buttons_pressed(previous, current, sizeof(current));
}

static inline bool nc_test_axis(int min, int max, int origin, int value) {
	return nc_gamepad_moved(nc_gamepad_axis(origin, min, max, 0, 0), value);
}

static inline bool nc_test_deck_report(int offset, int value, int length) {
	NcDeckState state = {0};
	uint8_t data[64] = {1, 0, 9, 56};
	if (offset < 0 || offset >= (int)sizeof(data)) { return false; }
	nc_deck_activity(&state, data, sizeof(data), true);
	data[offset] = (uint8_t)value;
	return nc_deck_activity(&state, data, (size_t)length, false);
}

static inline bool nc_test_held_at_launch(void) {
	NcDeckState state = {0};
	uint8_t data[64] = {1, 0, 9, 56, 0, 0, 0, 0, 0x80};
	if (nc_deck_activity(&state, data, sizeof(data), true)) { return false; }
	if (nc_deck_activity(&state, data, sizeof(data), false)) { return false; }
	data[8] = 0;
	if (nc_deck_activity(&state, data, sizeof(data), false)) { return false; }
	data[8] = 0x80;
	return nc_deck_activity(&state, data, sizeof(data), false);
}

#endif
