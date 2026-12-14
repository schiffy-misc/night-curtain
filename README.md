# night-curtain

`night-curtain` blanks every attached display to pure black while keeping the compositor and GUI session alive, mutes system audio, inhibits system and display sleep, and dismisses immediately on any user input. On exit it restores the exact prior audio volume, audio mute state, and display backlight level, and stops the sleep inhibitor.

## Safety design

The macOS overlay never uses `CGShieldingWindowLevel()`. Every screen receives a borderless `#000000` `NSWindow` at `NSStatusWindowLevel + 1` (level 26), which covers normal windows, the menu bar, and the Dock while keeping macOS emergency shortcuts (Force Quit, Lock Screen, Power) above the overlay.

After the arming grace period (`--arm-ms`, default 2500 ms), four independent mechanisms dismiss the curtain:

1. Local `NSEvent` monitor for mouse movement beyond `--move-px`, clicks, drags, key presses, modifier changes, and scrolling.
2. Global `NSEvent` monitor for the same event mask when another window takes focus.
3. A 100 ms `NSTimer` polling `[NSEvent mouseLocation]` and `CGEventSourceSecondsSinceLastEventType` (works without Accessibility permission).
4. `SIGINT` and `SIGTERM` handlers plus optional `--max-seconds` and `--self-test` deadlines.

On Linux, `night-curtain` chooses the matching display mechanism automatically:

- Desktop Wayland sessions open a pure-black `Library.UI.Native` window that dismisses on key, pointer, scroll, or touch input, `/dev/input/event*` activity, KDE `GetSessionIdleTime` resets, or `SIGINT`/`SIGTERM`.
- Steam Deck Game Mode (`gamescope-wl`) and SSH sessions with a writable `/sys/class/backlight/*/brightness` persist the saved brightness to `$XDG_RUNTIME_DIR/night-curtain-brightness` (recovering it automatically if a prior run was killed), open a pure-black `GAMESCOPE_EXTERNAL_OVERLAY=1` fullscreen X11 window when `DISPLAY` / `:0` is reachable, write `0` to the backlight, watch `GAMESCOPE_INPUT_COUNTER`, X11 input events, readable `/dev/input/event*` nodes, `/proc/interrupts` touch/keyboard IRQs, and `SIGINT`/`SIGTERM`, and always restore the exact saved brightness and remove the state file in `finally`.
- Sleep inhibition tries direct `systemd-inhibit --what=sleep:idle:handle-lid-switch --mode=block`, then retries via `systemd-run --user --wait --collect --quiet` (stopping its transient unit on exit so SSH launches inside an active graphical `seat0` user manager still get full sleep and lid blocking), and falls back to `--what=idle` only if both are rejected or unavailable.

## Usage

```sh
night-curtain [options]
```

Options:

- `--arm-ms <MS>`: grace period in milliseconds before input dismisses (0..60000, default 2500).
- `--move-px <PX>`: pointer travel in pixels required to dismiss (1..500, default 12).
- `--max-seconds <SEC>`: optional hard timeout in seconds (0..86400, 0 disables).
- `--no-mute`: leave system audio volume and mute state unchanged.
- `--no-sleep-guard`: do not start `caffeinate` or `systemd-inhibit`.
- `--self-test`: activate briefly, auto-exit cleanly, and verify teardown.

## Build and test

Inside a Nix dev shell (`nix develop`):

```sh
btrc-build task lint
btrc-build test
btrc-build build
btrc-build task self-test
```

With Nix directly:

```sh
nix build
nix flake check
```
