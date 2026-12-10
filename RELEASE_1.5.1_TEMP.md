# TEMP: DECK//OS 1.5.1 release handoff

Delete this file in the release commit or right after the release. It is a
handoff for whoever cuts 1.5.1, not project documentation.

## Status

- Version is still `1.5.0` in the tree. Do not bump by hand: `tools/release.sh`
  sets `PROJECT_VER` and `DECK_VERSION` and makes the version commit.
- Base: `v1.5.0` (`155c0e8`). `main` is at `7560222` (M5Burner doc for 1.5.0).
- Changes are on branch `feature/saved-wifi-networks`, four commits past
  `7560222`:
  - `1e7df17` deck_net: keep a list of saved Wi-Fi networks
  - `9dd07bf` deck_net: remember every network the deck joins
  - `3b6a19e` settings: NETWORKS tab for saved Wi-Fi networks
  - `018eaaf` settings: harden saved Wi-Fi networks after review
- Simulator: `ctest` 26/26 passed at `018eaaf`.
- Hardware: tested on a Tab5 after each round (per Paul).

## What changed for users

- **NETWORKS tab** in SETTINGS: a list of up to 16 saved Wi-Fi networks, each
  with ADD, SCAN & JOIN, CONNECT, EDIT (name and password) and REMOVE.
- **Joined networks are remembered.** Joining from SCAN & JOIN, or from a
  password prompt, saves the network. If the list is full, the deck still joins
  and says the network was not remembered.
- **Scan list** marks SAVED only when the saved password matches the AP's
  security. An open AP that shares a secured network's name asks before its
  saved password is replaced.
- **FORGET is now DISCONNECT.** It stops the boot network only. The saved
  password stays in NETWORKS. (Behavior change: previously it erased the
  password.)
- **ADD refuses a name already saved** and points to EDIT.
- **REMOVE and EDIT update the boot credentials** when the network is the boot
  network, even if the radio failed to start.
- **Storage errors are reported** on ADD, EDIT and REMOVE instead of silently
  succeeding. REMOVE does not disconnect if its write fails.
- Scan status shows on the button that started it (JOIN or SCAN & JOIN).
  Scan results wait until an open dialog closes.
- Row buttons in NETWORKS scroll into view on keyboard focus.

## Upgrade notes

- Existing decks: the saved list starts with the network the deck was already
  using (migrated from `wifi_ssid` / `wifi_pass` on first load). No user action.
- Existing `wifi_ssid` / `wifi_pass` keys stay the boot network.

## Files changed since v1.5.0

- `apps/app_sys/app_sys.c`: NETWORKS tab, join and scan flow, DISCONNECT.
- `components/deck_net/net_store.c` (new list in NVS blob `wifi_saved`).
- `components/deck_net/include/deck_net.h`, `components/deck_net/net_tab5.c`:
  `net_connect()` returns bool; `net_forget()` clears `wifi_pass`.
- `components/deck_hal/hal_tab5.cpp`, `components/deck_hal/include/deck_hal.h`:
  `hal_cfg_set_blob()` returns bool.
- `components/deck_core/deck_modal.c`, `components/deck_core/include/deck_modal.h`:
  `deck_modal_password_with()` (edit starts with the saved password).
- `components/deck_net/CMakeLists.txt`, `sim/CMakeLists.txt`: net_store and its
  test.
- `sim/hal_sim.c`, `sim/net_sim.c`, `sim/net_store_test.c`: simulator storage and
  unit tests.

## Before running the release

1. **Merge to `main`.** `release.sh` refuses a non-prerelease unless the branch is
   `main` (unless `--local`). Merge `feature/saved-wifi-networks` first.
2. **Write the notes file:** `docs/releases/v1.5.1.md`. The script requires it and
   uses it as the GitHub release body (the OTA popup shows it). Sections above
   are a starting point.
3. **Working tree must be clean.** Commit or remove this file first.
4. **Run on macOS.** `release.sh` uses `sed -i ''`, which is BSD syntax. It fails on
   GNU sed (WSL/Linux).
5. **Signing key** at `~/.config/deck-os/ota_signing_key.pem`, or set
   `DECK_SIGNING_KEY`.
6. **Dry run first:**
   `tools/release.sh 1.5.1 docs/releases/v1.5.1.md "v1.5.1: saved Wi-Fi networks" --local`
   then run it again without `--local` to publish.

## Not done

- `ROADMAP.md` has no entry for the saved Wi-Fi networks work.
- `docs/releases/m5burner-v1.5.1.md` is not written (the 1.5.0 one has a
  "Changelog for this version" section).
- No `CHANGELOG.md` exists; the release notes file is the changelog.
