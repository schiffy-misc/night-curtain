#ifndef NIGHT_CURTAIN_GAMEPAD_TEST_H
#define NIGHT_CURTAIN_GAMEPAD_TEST_H

#include <stdbool.h>

bool nc_test_button_cycle(int code);
bool nc_test_axis(int min, int max, int origin, int value);
bool nc_test_deck_report(int offset, int value, int length);
bool nc_test_held_at_launch(void);

#endif
