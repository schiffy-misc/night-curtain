# night-curtain

OLED-safe pure-black display curtain and sleep inhibitor for macOS and Linux/Steam Deck, written in BTRC (root package `NightCurtain`, `native/`, `tests/`).

- Build and verify: `btrc-build fmt --check . tests`, `btrc-build check .`, `btrc-build build .`, `btrc-build test tests --all`, and `nix flake check`.
- Keep all C11/ObjC platform details inside `native/`; `.btrc` files must remain pure BTRC with zero raw C.
- Never use `CGShieldingWindowLevel()` on macOS, and never run `--self-test` on an active interactive macOS desktop during automated checks.
- Commits are signed through 1Password (`op-ssh-sign`). Never bypass signing.
