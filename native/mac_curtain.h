#ifndef NIGHT_CURTAIN_MAC_CURTAIN_H
#define NIGHT_CURTAIN_MAC_CURTAIN_H

/*
 * Display a pure-black borderless overlay across every attached NSScreen at
 * NSStatusWindowLevel + 1 (never CGShieldingWindowLevel), hide the cursor,
 * and dismiss immediately after arm_ms on any pointer travel >= move_threshold_px,
 * click, key press, scroll, hardware HID idle reset, SIGINT/SIGTERM, or deadline.
 *
 * Returns 0 on normal dismissal and non-zero only on fatal initialization error.
 */
int nc_run_mac_curtain(int arm_ms, double move_threshold_px, int max_seconds, int self_test_ms);

#endif
