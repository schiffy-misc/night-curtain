# night-curtain

OLED-safe pure-black display curtain and sleep inhibitor for macOS and Linux/Steam Deck, written in BTRC (`src/`, `native/`, `tests/`).

- Build and verify: `btrc-build check`, `btrc-build task lint`, `btrc-build build`, `btrc-build test`, and `nix flake check`.
- Keep all C11/ObjC platform details inside `native/`; `.btrc` files must remain pure BTRC with zero raw C.
- Never use `CGShieldingWindowLevel()` on macOS, and never run `--self-test` on an active interactive macOS desktop during automated checks.
- Commits are signed through 1Password (`op-ssh-sign`). Never bypass signing.
