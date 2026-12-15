# night-curtain

`night-curtain` covers the display in black, mutes audio and inhibits idle sleep until you interact with it. On exit it restores audio and releases the inhibitor.

## Safety design

The macOS overlay never uses `CGShieldingWindowLevel()`. Every screen receives a borderless `#000000` `NSWindow` at `NSStatusWindowLevel + 1` (level 26), which covers normal windows, the menu bar, and the Dock while keeping macOS emergency shortcuts (Force Quit, Lock Screen, Power) above the overlay.

After the arming grace period (`--arm-ms`, default 2500 ms), four independent mechanisms dismiss the curtain:

1. Local `NSEvent` monitor for mouse movement beyond `--move-px`, clicks, drags, key presses, modifier changes, and scrolling.
2. Global `NSEvent` monitor for the same event mask when another window takes focus.
3. A 100 ms `NSTimer` polling `[NSEvent mouseLocation]` and `CGEventSourceSecondsSinceLastEventType` (works without Accessibility permission).
4. `SIGINT` and `SIGTERM` handlers plus optional `--max-seconds` and `--self-test` deadlines.

On Linux, `night-curtain` chooses the matching display mechanism automatically:

- Desktop Wayland sessions open a pure-black `Library.UI.Native` window that dismisses on key, pointer, scroll, or touch input, `/dev/input/event*` activity, KDE `GetSessionIdleTime` resets, or `SIGINT`/`SIGTERM`.
- Steam Deck Game Mode uses a fullscreen black X11 window with `GAMESCOPE_EXTERNAL_OVERLAY=1`, even when Gamescope also advertises a Wayland socket. SSH launches can use the same overlay with access to the display. Without a reachable display the command exits with an error, except during a bounded headless self-test.
- Press a button, move a stick or squeeze a trigger after the arming period to dismiss the overlay. Night Curtain checks controller state even when another client has grabbed the event queue. It also reads Deck HID input when Steam uses the raw controller interface and the kernel gamepad is absent. These paths need read access to the corresponding devices.
- Steam controls panel brightness throughout. Night Curtain leaves the backlight, Steam configuration and any legacy brightness snapshot untouched.
- Both the direct and `systemd-run --user` paths request `systemd-inhibit --what=idle`. Steam can still complete its own suspend and resume cycle.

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
