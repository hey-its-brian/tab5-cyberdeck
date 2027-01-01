# DECK//OS

Cyberdeck firmware for the **M5Stack Tab5** (ESP32-P4, 5" 1280x720) with the
official **Tab5 Keyboard**. A touch-first, keyboard-friendly launcher with a
cyberpunk HUD, hosting modules for SSH and Ollama chat, markdown notes, a calculator,
weather, a music player and a file manager with a LAN portal.

![Home](docs/screenshots/home.png)

| Boot POST | Settings | Scheduled module |
|---|---|---|
| ![Boot](docs/screenshots/boot.png) | ![Settings](docs/screenshots/system.png) | ![Offline module](docs/screenshots/module_offline.png) |

## Status: v1.5.0

Seven modules: TERMINAL (SSH and Ollama chat), NOTES (markdown), CALC, WEATHER, PLAYER
(music), FILES (file manager and LAN portal) and SYSTEM. It updates itself over
Wi-Fi with signed builds and tells you when a new one is out.

**v1.5: app toggles and a cleaner home.** The home screen is a live
panel plus six fixed tiles: TERMINAL, NOTES, SETTINGS, APPS, FILES and SENTINEL.
Tiles carry only an icon, a name and their `Alt+letter`. The panel shows live
sections from apps that have one (WEATHER today; tap a section to open the
app). APPS holds the optional apps (CALC, WEATHER, PLAYER), each in a
fixed slot. SETTINGS (formerly SYSTEM) has an **APPLICATIONS** tab
with a switch per optional app: a switched-off app is greyed in APPS, does no
background work and ignores its shortcut; tapping its tile opens the switch.
The first greyed tile carries a quiet "enable in settings" hint. The live panel
opens with a big clock and the date (tap it to sleep the screen); on the home
screen the status bar shows the version in the middle instead. SETTINGS >
STYLE > HOME TILES picks how the home deck is painted: GLOW (an accent tint
rising from each tile), TWO-TONE (raised tiles with secondary-neon edges) or
NEON (each home tile in its own color).

| Home | APPS | SETTINGS > APPLICATIONS |
|---|---|---|
| ![Home](docs/screenshots/home.png) | ![Apps](docs/screenshots/apps.png) | ![Applications](docs/screenshots/applications.png) |

**SENTINEL**, a research instrument for the radio world around you that
keeps watch while you use the rest of the deck. It has two tabs across the
top, after the transport tabs of M5MonsterC5-Tab5: **INTERNAL**, what the
deck's own Wi-Fi can do (the networks it sees, ping, DNS, traceroute, port
check, LAN devices, speed test), and **SENTINEL**, everything the radio
board hears. Each tab remembers where you were; Tab or a tap switches. The
tabs carry their state in words: JOINED or NOT JOINED, and BOARD OFF, NO
LINK or LINKED (with GPS and the count of unseen warnings). With the board
switched off, nothing on the rear bus is touched and SENTINEL opens on
INTERNAL. (Until the branch `feature/sentinel-tabs`, the deck picked NET
TOOLS or SENTINEL as separate apps in SETTINGS; that setting is gone.)

The carrier board sits on the rear M5-Bus: a Stamp C5 with a 433 MHz radio
(CC1101), a 2.4 GHz radio (nRF24L01+) and a GPS receiver. It does all the
listening. Switch it on in SENTINEL > BOARD > RADIO BOARD; while it is on
it watches all the time, whatever is on screen. The INTERNAL tab uses the
deck's own Wi-Fi and works without it.

**One purpose per screen.** Each tab opens on a list. A row carries its
number, its name, what its area is doing now and a mark when something
there wants a look, so the list is the menu and the overview at once. Under
the lists are screens that each answer one question:

| Tab | Area | Screens |
|---|---|---|
| INTERNAL | (the list itself) | NETWORKS (the deck's own 2.4 GHz scan), PING, DNS, TRACEROUTE, PORT CHECK, LAN DEVICES (open one), SPEED TEST |
| SENTINEL | WATCH | one screen |
| | WI-FI | NETWORKS (both bands; open one for its details), CHANNELS, BEST CHANNEL, 2.4 GHZ, DRONES, CAPTURE, TRANSMIT |
| | WI-FI > TRANSMIT | HONEYPOT, DEAUTH TEST |
| | BLUETOOTH | DEVICES (open one), TRACKERS, CAPTURE |
| | SUB-GHZ | 433 MHZ, TRANSMITTERS, JAM WATCH |
| | WARDRIVE | one screen |
| | SITE SURVEY | one screen |
| | BOARD | RADIO BOARD, GPS, DIAGNOSTICS, SELF TEST |

Every screen has the same things, top to bottom: the two tabs, where you
are and why (`SENTINEL > WI-FI > NETWORKS` and a sentence), the one thing
the screen is for, a slim bar of buttons, and the alert line along the
bottom edge, drawn like the info bar on the home screen. A button shows its key and
what it does (`S  START A SURVEY`); pressing the key and tapping the button
are the same. Only buttons, tiles and list rows look like something to
press. Nothing is smaller than 20 px, and explanations are behind HELP.
In a list, Up and Down choose and Enter or the row's number opens.
BACK (Esc, Del, or the button with the arrow head) goes up one level. The
HOME button in the top left of the status bar always goes to the DECK//OS
home screen, in SENTINEL and in every other app.

**Warnings land wherever you are.** The alert line is on every SENTINEL
screen. Quiet, its tag says SENTINEL and the line says ALL CLEAR. Otherwise
the tag says WARNING or ALERT and the line shows the latest one and its age,
and `L` or a tap opens WATCH, from either tab. A board switched off on
purpose is a quiet note there, not a warning. There are three levels, each with a
mark as well as a colour:

- a note is written to the log and nothing else (a tracker first heard, a
  433 MHz channel coming up, a GPS fix);
- `!` a warning is something to look at (a tracker that has stayed with you
  while you moved, an open copy of a protected network name, a drone, a
  surveillance device);
- `!!` an alert is something happening now (likely jamming, a
  deauthentication flood, a saturated band). It is red and stays on the
  line while it lasts.

In any other app, warnings and alerts add to a count in the status bar and
drop a banner for a few seconds; tapping either opens SENTINEL at WATCH,
and reading WATCH is what clears the count. Nothing makes a sound.

**Listening, and the tools that transmit.** SENTINEL listens, and nothing
outside WI-FI > TRANSMIT can transmit. The first time TRANSMIT is opened in
a visit it asks once (CANCEL has the focus); while one of its tools is open
the deck holds the board's arm lease. Leaving it, switching tab, leaving
SENTINEL, the board being switched off or the screen sleeping gives the
lease back; after the screen sleeps the tool is closed and the question is
asked again. The board checks the lease itself before it transmits
anything. The status bar says ON AIR only while something actually is. Two
tools live there, and both are aimed at one thing you choose: the HONEYPOT, an open access point with a name you
give it and nothing behind it, to see which of your devices would follow an
impostor; and the DEAUTH TEST, a short counted burst at one client of one
network, to see your own detector fire on something real.

Use them only on names, networks and in places that are yours to test, or
whose owner knows and has agreed. No proof of that is asked for, because a
tester with permission rarely has the key; instead the test states what it
is about to do, to whom, and asks you to confirm it, every single run.
SENTINEL detects jamming; it never does it.

What the screens do:

- **WI-FI.** With the board on, these listen with it: it hops all 38
  channels on 2.4 and 5 GHz and sends nothing. NETWORKS lists every access
  point; `!` marks weak security and `!!` a protected name that is also
  open nearby (a possible impostor). CHANNELS is a chart of every channel
  now and lately, red where deauthentication frames were heard. BEST
  CHANNEL answers which of 1, 6 and 11 a network of your own should use,
  from the networks on each and the energy the 2.4 GHz radio measures.
  DRONES lists aircraft broadcasting Remote ID. CAPTURE records frames to a
  pcap file. NETWORKS on the INTERNAL tab is the same list from the deck's
  own Wi-Fi scan. 2.4 GHZ draws that band now and over the last minutes, with a
  cursor you move by key or by touch.
- **BLUETOOTH.** Every Bluetooth LE device in earshot, with trackers
  (AirTag, Tile, SmartTag and the like) and surveillance devices labelled.
  Devices to look at come first and the order settles every five seconds,
  so rows do not jump under your thumb. Opening a device says how long it
  has been with you and how far you moved in that time, and lets you mark
  one as yours.
- **SUB-GHZ.** 433 MHZ draws the band now and over the last minutes.
  TRANSMITTERS parks
  the 433 MHz radio on one frequency and times what transmits there,
  grouping repeats into transmitters with a period ("every 43 s"): shapes,
  not contents. JAM WATCH says whether a
  whole band has changed together and whether Bluetooth or the GPS went
  down with it, and is where the board is told to learn the place again
  (it asks first, and warns if a band is abnormal at that moment).
- **SITE SURVEY.** Measures both bands for a minute and writes
  `sentinel/site-<time>-<name>.csv`; it asks what to call the place, and
  finishes by itself if you leave the screen.
- **INTERNAL.** PING, DNS, TRACEROUTE and PORT CHECK each take a host and
  give the answer in a few big words with the detail under it. LAN DEVICES
  sweeps the network you joined and listens for names. SPEED TEST measures
  download, upload and the delay to connect.
- **WARDRIVE.** Records the access points and Bluetooth devices heard,
  each with the GPS position, in the format wigle.net reads, plus a second
  file of both radio bands along the way. Listening only. One row per
  device per place, and another after 25 m; networks that opt out of
  mapping and Bluetooth addresses that rotate are never written. Ending a
  drive, or leaving the screen while one runs, asks first.
- **WATCH.** Today's warnings, newest first, read back from the daily CSV in
  `sentinel/` on storage; SHOW EVERYTHING adds the notes.
- **BOARD.** Whether the board is on, linked and whole, with its power
  switch; the GPS fix and position; the link's counters for when it
  misbehaves; and a SELF TEST that asks each radio to read its own
  registers back and checks that its receiver hears something. The self
  test transmits nothing, which is why it is here and not in TRANSMIT.
- **TRANSMIT.** The HONEYPOT, and the DEAUTH TEST: three pages, one
  choice each. Pick the network, then pick one of its clients (the board
  parks on its channel and lists the addresses it hears; a client that
  says nothing is not heard), then read what is about to happen and
  confirm it. The run is eight frames over about a sixth of a second,
  addressed from the access point to that one client and to nothing else,
  and it is written to the log with its target. There is no continuous
  mode and no broadcast: the rules refuse the broadcast address, any group
  address and the access point itself, on the deck and again on the board.
  It is built to be seen rather than to disconnect, so only the half of
  the usual pair that a detector reads is sent.

| SENTINEL tab | INTERNAL tab |
|---|---|
| ![SENTINEL tab](docs/screenshots/sentinel_home.png) | ![INTERNAL tab](docs/screenshots/sentinel_internal.png) |

The screenshots from here down are from v1.5, before the tabs and lists.

| An alert in progress |
|---|
| ![An alert on the home page](docs/screenshots/sentinel_alert.png) |

| A menu | A list | One row opened |
|---|---|---|
| ![WI-FI menu](docs/screenshots/sentinel_menu.png) | ![Networks](docs/screenshots/sentinel_networks.png) | ![One network](docs/screenshots/sentinel_network.png) |

| CHANNELS | DEVICES | 433 MHZ |
|---|---|---|
| ![Wi-Fi channels](docs/screenshots/sentinel_channels.png) | ![Bluetooth devices](docs/screenshots/sentinel_devices.png) | ![433 MHz](docs/screenshots/sentinel_433.png) |

| SITE SURVEY | JAM WATCH | WARDRIVE |
|---|---|---|
| ![Site survey](docs/screenshots/sentinel_survey.png) | ![Jam watch](docs/screenshots/sentinel_jam.png) | ![Wardrive](docs/screenshots/sentinel_wardrive.png) |

| SELF TEST | DEAUTH TEST: the clients | DEAUTH TEST: every run asks | DEAUTH TEST: done, and seen |
|---|---|---|---|
| ![Self test](docs/screenshots/sentinel_selftest.png) | ![Choosing a client](docs/screenshots/sentinel_deauth_clients.png) | ![The permission question](docs/screenshots/sentinel_deauth_ask.png) | ![The run, and the detector firing](docs/screenshots/sentinel_deauth_done.png) |

| LOG (now WATCH) | PING | Opening a tool that transmits | HONEYPOT |
|---|---|---|---|
| ![Log](docs/screenshots/sentinel_log.png) | ![Ping](docs/screenshots/sentinel_ping.png) | ![The question before OFFENSIVE](docs/screenshots/sentinel_ask.png) | ![Honeypot on air](docs/screenshots/sentinel_honeypot.png) |

The protocol, the state record, the link state machine and the log formats
are `sentinel_core`, a portable library in the rf-sentinel repo that the C5
firmware and the other hosts build too. It comes in as a git submodule at
`external/rf-sentinel` (`git submodule update --init` after cloning).
`components/deck_sentinel` is only the Tab5's side: power, pins, the UART
and the SD files. The simulator has a pretend board (`sim/sentinel_sim.c`)
and the core's tests run with `tools/check.sh`.
ICMP for PING and TRACEROUTE runs on a raw socket on the deck and an unprivileged
ICMP socket in the simulator, so the simulator exercises the same code.

**v1.3:** the home screen is five tiles instead of one per module.
TOOLS (TERMINAL, CALC, SYSTEM) and FILES & MEDIA (FILES, PLAYER) are groups:
the tile lists what is inside and opens a screen of the same tiles. The network
tools arrived in v1.4 (now part of SENTINEL, above). NOTES stays a tile of its own, and WEATHER is a
widget: current temperature, conditions, location and today's range right on
the home screen, tap for the full forecast. (v1.5 replaces the groups with
the fixed home and APPS above.)

**Obsidian vault sync (v1.3):** NOTES has two sources, LOCAL (the deck's
own `/notes`) and VAULT (`/vault`, an Obsidian vault kept in sync with
[Self-hosted LiveSync](https://github.com/vrtmrz/obsidian-livesync) through its
CouchDB). The deck speaks the plugin's database format directly: chunked notes,
end-to-end encryption (PBKDF2 and HKDF, AES-256-GCM) and the same chunk ids,
so what the deck writes dedupes and decrypts like anything the plugin wrote.
NOTES > VAULT > SYNC holds the server, database, login and passphrase, an AUTO
SYNC interval and SYNC NOW with a log. Markdown notes go both ways, with
folders; attachments stay in Obsidian. A note changed on both sides keeps the
Obsidian version at its path and the deck's text beside it as
`name (deck conflict).md`. Supported plugin settings are the defaults: E2EE
"v2" or off, xxhash64 ids, no path obfuscation, no compression; the sync
checks the database's settings first and says what it cannot handle. The
backend sits behind a small interface (`components/deck_sync/deck_sync.h`) so
other sync services can follow.

**v1.2:** screen timeout with a drifting clock screensaver (SYSTEM > SAVER),
Ollama chat in TERMINAL, built on ESP-IDF 5.5, and certificates verified in
software because the ESP32-P4's ECC accelerator rejects GitHub's new
certificate (every build before v1.2.0 lost over-the-air updates and needs
one USB reflash).

![Files](docs/screenshots/files.png)

**v1.1:** FILES (module 06, formerly PORTAL) browses the SD card (or internal
storage without one). Select a file to preview it: text as text, markdown
rendered like NOTES, MP3s with a PLAY button that starts PLAYER from that track.
Delete files or whole folders (it asks first, and stops the player if you
delete what is playing). The portal lives on the PORTAL tab, unchanged.
Keys: arrows and `Enter`, `Backspace` up, `Del` or `D` delete, `P` switches
PREVIEW / PORTAL, `Space` engages the portal.

### Ollama chat in TERMINAL

![Terminal](docs/screenshots/terminal.png)

TERMINAL also chats with an [Ollama](https://ollama.com) server on your
network. `+ OLLAMA` (or `Ctrl+O`) in the host list takes `host[:port][/model]`
(port 11434 by default; without a model the server's first chat model is
used), and the entry sits next to your SSH hosts, marked OLLAMA. Replies
stream in as they are generated, a thinking model's reasoning shows dimmed,
and the conversation is kept until `/clear`. `Ctrl+C` stops a reply,
`/models` lists the server's models, `/model NAME` switches, `/bye` or
`Alt+Esc` leaves; the touch bar has STOP, CLEAR, MODELS and HELP.

The server has to listen on the network rather than only localhost: set
`OLLAMA_HOST=0.0.0.0` where Ollama runs. Ollama has no authentication and the
deck talks plain HTTP, so use it on networks you trust.

### v1.0.0

**v1.0:** the deck checks for updates at startup and every hour, and offers a
new build in a popup: INSTALL, IGNORE (skip that version) or LATER. It waits
for a good moment: not while the screen sleeps, in TERMINAL, or during a
portal transfer.

### v0.8.0: music player

![Player](docs/screenshots/player.png)

**v0.8:** PLAYER (module 05) plays MP3s from `/music` on the SD card through
the speaker, or the headphone jack when something is plugged in. Browse by
folder, pick a track, and the folder becomes the queue. You get a 16-band
spectrum, ID3 titles, seek (tap the bar or `Left`/`Right`), volume, shuffle and
repeat. Music keeps playing while you use other modules: PLAY in the status bar
(tap it to come back), and `Alt+P` pauses from anywhere. Fill `/music` from your
Mac with FILES > PORTAL.

### v0.7.0: file portal

| On the deck | In your browser |
|---|---|
| ![Portal](docs/screenshots/portal.png) | ![Portal web UI](docs/screenshots/portal_web.png) |

**v0.7:** PORTAL (now the PORTAL tab in FILES) shares the deck's storage with any browser on
your network. ENGAGE shows `http://deck.local`, the IP, a QR code for phones
and a one-time 6 digit PIN. From the browser: browse, drag and drop uploads,
download, rename, delete and new folders. `/notes` feeds NOTES and `/music`
is ready for the player. The portal keeps running while you use other
modules (LINK in the status bar), switches itself off after 15 minutes idle,
locks for 30 s after 5 wrong PINs, and never exposes the SSH key folder.
It is plain HTTP on your LAN, so use it on networks you trust.

| PIN screen | Link down |
|---|---|
| ![Portal login](docs/screenshots/portal_login.png) | ![Portal off](docs/screenshots/portal_off.png) |

**v0.6.1:** SYSTEM > KBD LIGHT (OFF / LOW / HIGH) and KBD THEME COLOR (keyboard
LEDs follow the accent). `Alt+0` or a tap on the clock sleeps the screen.

### v0.6.0: SSH terminal

**v0.6:** TERMINAL is an SSH client with an xterm-compatible screen (256
colors, full-screen apps like htop and vim, 2000 lines of scrollback). Hosts
are saved on the SD card; first connections show the server's fingerprint to
trust, and a changed key gets a loud warning. Log in with a password or the
deck's own ECDSA key (DEVICE KEY shows the public key for authorized_keys).
Every key goes to the remote, Esc included; `Alt+Esc` leaves. The touch bar
adds Esc, Tab, sticky Ctrl, arrows, PgUp/PgDn, Home/End and F1 to F12.
Shift+Up/Down or dragging scrolls back.

### v0.5.0: over-the-air updates

**v0.5:** SYSTEM > UPDATE checks GitHub Releases, installs the new build over
Wi-Fi into the idle app slot, and reboots. A new build must run cleanly for
15 s before it is kept; otherwise the bootloader rolls back to the previous
one. A blinking UPD in the status bar means an update is waiting. The BETA
switch includes pre-releases. Releases from v0.5.0 on carry two images:
`*-full.bin` for USB (written at 0x0) and `*-ota.bin` for over-the-air.

### v0.4.0


![Weather](docs/screenshots/weather.png)

**v0.4:** Wi-Fi through the Tab5's ESP32-C6 (no C6 reflash needed: the
firmware talks to M5Stack's factory ESP-Hosted v1.4.1), network join from
SYSTEM (scan, password, hidden networks, forget), NTP clock sync written back
to the RTC, 17 timezones, and the WEATHER module: Open-Meteo by city search,
current conditions, 24 h temperature and rain trace, 7-day strip, offline
cache. Keys in WEATHER: `R` refresh, `L` location, `U` units.
Parser tests: `cmake --build sim/build --target weather_test && sim/build/weather_test`.
LiveSync hash and crypto ports: `cmake --build sim/build --target ls_test && sim/build/ls_test`
(vectors in `sim/ls_vectors.h` were generated with the plugin's own JavaScript).

### v0.3.0 (released)

![Calc](docs/screenshots/calc.png)

**v0.3:** CALC module with live results as you type, a tape of past
results, hex/oct/bin readout for integers, DEG/RAD, and a touch keypad with
SCI and PROG pages that hides once you type. `Enter` evaluates, `Up/Down`
recall, `Ctrl+D` deg/rad, `Ctrl+K` keypad, `Ctrl+L` clear tape. Engine tests:
`cmake --build sim/build --target calc_test && sim/build/calc_test`.

### v0.2 (merged)

| Notes: split edit + live preview | Notes: preview |
|---|---|
| ![Split](docs/screenshots/notes_split.png) | ![Preview](docs/screenshots/notes_preview.png) |

**v0.2 so far:** NOTES module with a file browser (new, rename, delete), a
monospace editor, a rendered preview (headings, emphasis, lists, task lists,
quotes, code, tables, rules) and a live split view. Files are plain `.md` in
`/sdcard/notes`, or in internal flash when no card is inserted. `Ctrl+S` save,
`Ctrl+P` edit/preview, `Ctrl+T` split, `Esc` save and close, autosave after
20 s. Partition table is now OTA-ready (see ROADMAP v0.8), which means one USB
flash when moving from v0.1.

### v0.1.0 (released)

- Boot POST that reports real hardware state (keyboard, SD, RTC, battery); tap or any key skips it
- HUD status bar: clock, keyboard link, SD, network, battery
- Launcher: a live panel and six large touch tiles, optional apps under APPS, keyboard navigation and a live system ticker
- Glitch transitions, optional CRT scanlines, four accent themes (NETRUNNER, ARASAKA, NOMAD, MILITECH)
- **SETTINGS** module: an APPLICATIONS tab to switch optional apps on and off; brightness, scanlines, boot sequence, accent, RTC clock setting, live hardware readout
- TERMINAL is a placeholder until v0.7 that show their planned features until their version lands

See [ROADMAP.md](ROADMAP.md) for v0.2 onward.

## Controls

| Keys | Action |
|---|---|
| `Alt+1..6` | Open home tile 01..06 |
| `Alt+A` | Open APPS |
| `Alt+T` `N` `S` `F` `X` | Jump to TERMINAL, NOTES, SETTINGS, FILES or SENTINEL from anywhere |
| `Alt+C` `W` `M` | Jump to CALC, WEATHER or PLAYER (music), while switched on |
| `Alt+Esc` | Return to the deck from anywhere (reserved for when SSH owns `Esc`) |
| `Alt+0`, tap the clock, or SETTINGS > SAVER > SLEEP | Sleep the screen (backlight and keyboard light off); any key or touch wakes it |
| (idle) | After SETTINGS > SAVER minutes (default 5) a drifting clock takes over, dimmed; 10 minutes later the screen sleeps. Any key or touch wakes it |
| `Alt+H`, or tap the hint on the home screen | List every shortcut |
| `Alt+P` | Pause or resume music from anywhere (while PLAYER is on) |
| `Esc` or `Del` | Back / close, or up one level (an app to APPS, APPS to the deck) if the module does not use it. `Del` still deletes inside a text field, and deletes the selected item in NOTES, FILES and TERMINAL |
| Arrows, `Enter`, or `1..6` | Pick a tile on the home screen or in APPS |
| `Tab`, arrows | Move focus inside a module |

Everything is also reachable by touch: tiles, panel sections, the HOME button in the top left (it always goes to the home screen) and on-screen controls.

## Install from the browser

[**hey-its-brian.github.io/tab5-cyberdeck**](https://hey-its-brian.github.io/tab5-cyberdeck/): plug the
Tab5 in over USB-C, click INSTALL in Chrome or Edge. After that, updates come
over Wi-Fi (SETTINGS > UPDATE).

![Web flasher](docs/screenshots/web_flasher.png)

## Security

- **Settings are encrypted** (Wi-Fi password, SSH device key, everything in
  NVS). On its first boot, v0.7.1 or later generates a random key, burns it into
  one free eFuse key block, and moves the existing settings over. This is the
  only eFuse change. It does not restrict flashing, and if anything goes wrong the deck
  falls back to plain settings rather than failing to boot. SETTINGS > SECURITY
  shows which mode is active.
- **Updates are signed.** A deck running a signed build only installs
  over-the-air updates signed with the same key (RSA-3072). Nothing is
  burned for this, and the bootloader does not check signatures, so USB and the web
  flasher can always write any image. A board can't be locked out.
- **The SSH device key** lives in encrypted settings, not on the SD card. A key
  left on the card by v0.6 to v0.7.0 is moved in (same key, so `authorized_keys`
  still matches) and the file is wiped. `known_hosts` stays on the card.
- The file portal is plain HTTP with a one-time PIN. Use it on networks you trust.
- No Secure Boot or flash encryption: both are one-way and could lock a board
  to one signing key.

## Releasing

`tools/release.sh X.Y.Z notes.md "Title"` from a clean `main`: bumps the version,
builds, signs the app, attaches the full (USB/web) and OTA images to a GitHub
release, and the release deploys the web flasher. Betas: `tools/release.sh
X.Y.Z-beta.N notes.md "Title" --prerelease` from any branch (betas skip the web
flasher). The signing key is read from `~/.config/deck-os/ota_signing_key.pem`
(or `DECK_SIGNING_KEY`). Keep it backed up and out of the repo: without it,
signed decks can only be updated over USB.

## Build and flash

Needs ESP-IDF 5.4 or newer.

```bash
. ~/esp/esp-idf/export.sh
```

```bash
idf.py set-target esp32p4
```

```bash
idf.py build
```

```bash
idf.py -p /dev/cu.usbmodem* flash monitor
```

The panel revision (ILI9881C, ST7123 or ST7121) is detected at runtime, so
one image works on every Tab5.

Builds from source are unsigned: the signed-update settings live in
`sdkconfig.release`, which only `tools/release.sh` applies, so a fresh clone
builds and boots without a signing key. An unsigned build installs the official
over-the-air updates too (only signed builds check signatures). Note that, like
the official firmware, any build burns its settings encryption key into a free
eFuse key block on first boot (see Security).

## Desktop simulator

`sim/` runs the same UI code (everything above `deck_hal` and `deck_net`) on
SDL2 with fake hardware and a pretend radio (HTTP goes through `curl`, so
WEATHER shows live data; pass `--wifi` to start "connected"), so screens can be developed and checked without the board. It
reuses the LVGL tree that `idf.py build` downloads (or fetches LVGL 9.5.0 if
that is missing). Needs `brew install sdl2 cmake`.

```bash
cmake -S sim -B sim/build && cmake --build sim/build -j
```

```bash
./sim/build/deck_sim
```

Mouse is touch; the Mac keyboard acts as the Tab5 Keyboard (Option is Alt).
Headless mode renders scripted screenshots on a virtual clock:

```bash
./sim/build/deck_sim --headless --no-boot --key 500:alt+s --shot 1500:system.ppm
```

`--key MS:SPEC` (e.g. `esc`, `enter`, `left`, `a`, `alt+2`, `ctrl+s`), `--tap MS:X,Y` and
`--shot MS:FILE.ppm` can repeat; `--set KEY=VALUE` seeds a setting (for example
`--set wx_name=Raleigh --set wx_lat=35.78 --set wx_lon=-78.64` gives the WEATHER
widget a location), `--stub-apps N` adds placeholder optional apps to check
the APPS grid, and `--realtime` runs on the wall clock (for real network
fetches). Convert with `sips -s format png in.ppm --out out.png`.

Every check that needs no hardware runs in one command, printing one line per
stage and PASS or FAIL (full output in `sim/build/check.log`):

```bash
tools/check.sh             # simulator build and host unit tests
tools/check.sh --firmware  # also builds the ESP-IDF firmware
```

GitHub Actions runs `tools/check.sh --firmware` on every push and pull request
(`.github/workflows/check.yml`, in Espressif's ESP-IDF v5.5.5 image).

The portal's browser side runs on the Mac too: `tools/portal_mock.py` serves
the real page backed by `sim/sdcard` at `http://127.0.0.1:8080` (PIN `271828`,
`--open` skips it, `--root DIR` picks another folder).

## Layout

```
main/                 app_main: hal_init, theme, input, register modules, start shell
components/
  deck_hal/           the only hardware-aware layer (C API); hal_tab5.cpp for the board
  deck_ui/            theme tokens + fonts, chamfered panel widgets, effects
  deck_core/          app registry, key routing, shell, status bar, launcher, boot POST, modals
  deck_md/            markdown to LVGL renderer (md4c)
  deck_net/           Wi-Fi over the ESP32-C6 (ESP-Hosted), SNTP, HTTPS fetch
  deck_portal/        LAN file portal: HTTP server, JSON API, PIN login, mDNS, web page (www/)
  deck_audio/         music player: minimp3 decode task, queue, ID3, ES8388 output (aout_tab5.c)
  minimp3/            minimp3 MP3 decoder (vendored, CC0)
  md4c/               md4c markdown parser (vendored, MIT)
  m5_tab5_component/  M5Stack Tab5 BSP (vendored, MIT)
  m5_tab5_keyboard_component/  M5Stack Tab5 Keyboard driver (vendored, MIT)
apps/                 one component per module (app_sys is the template for real ones)
assets/fonts/         Orbitron, Share Tech Mono, MDI icon subset (tools/subset_icons.sh)
sim/                  SDL2 desktop simulator and fake HAL
```

### Writing a module

A module is a `deck_app_t` with `on_start(parent)` and optional `on_key`,
`on_exit` (save work; widgets still alive) and `on_stop` callbacks (see `components/deck_core/include/deck_app.h`). Build the
UI under `parent` with the `deck_ui` kit, register it in `main/main.c` and in
`sim/main.c`, and add its folder to `main/CMakeLists.txt`.

### Design notes

- **Keyboard path.** The Tab5 Keyboard runs in HID mode over I2C (0x6D on G0/G1)
  and reports releases as code 0. `deck_input` turns events into shell hotkeys,
  then the module's `on_key`, then LVGL keypad keys. It is polled every 10 ms
  rather than using the INT pin, which is edge triggered and can strand an event.
  The keyboard is hot-pluggable.
- **Display.** Direct mode (only dirty areas redraw), frame buffer in PSRAM,
  landscape via PPA rotation. Effects are sized for that: the grid and
  scanlines draw only inside the area being refreshed.
- **Fonts** are TTFs rendered at runtime by LVGL's tiny_ttf. Icons sit in their
  own labels (`deck_icon_text`) instead of being a font fallback, because each
  fallback lookup logs an error.

## Credits

See [THIRD_PARTY.md](THIRD_PARTY.md).
