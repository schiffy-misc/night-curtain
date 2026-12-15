#ifndef NIGHT_CURTAIN_LINUX_INPUT_H
#define NIGHT_CURTAIN_LINUX_INPUT_H

#include <stdbool.h>

typedef struct NcLinuxInputWatchStorage *NcLinuxInputWatch;
typedef struct NcGamescopeOverlayStorage *NcGamescopeOverlay;

void nc_linux_install_signal_handlers(void);
void nc_linux_restore_signal_handlers(void);
bool nc_linux_signal_received(void);

NcLinuxInputWatch nc_linux_input_watch_open(bool watch_deck_hid);
void nc_linux_input_watch_close(NcLinuxInputWatch watch);
void nc_linux_input_watch_drain(NcLinuxInputWatch watch);
bool nc_linux_input_watch_poll_activity(NcLinuxInputWatch watch, int timeout_ms, double move_threshold_px);

/*
 * Opens a pure-black fullscreen X11 overlay window with GAMESCOPE_EXTERNAL_OVERLAY=1
 * (falling back to DISPLAY=:0 when Gamescope's XWayland socket is present) and
 * monitors both X11 input events and root GAMESCOPE_INPUT_COUNTER changes.
 * Returns NULL when no X11 display is reachable.
 */
NcGamescopeOverlay nc_gamescope_overlay_open(void);
void nc_gamescope_overlay_close(NcGamescopeOverlay overlay);
void nc_gamescope_overlay_arm(NcGamescopeOverlay overlay);
bool nc_gamescope_overlay_poll_activity(NcGamescopeOverlay overlay, double move_threshold_px);

#endif
