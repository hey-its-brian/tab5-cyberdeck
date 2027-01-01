# SENTINEL phase 1 of the new direction: tabs, lists, a quieter tone (2027-01-01)

SENTINEL felt like a collection of features without a purpose. The new
direction (Brian's "DeckOS Sentinel Briefing", 2026-12-19, and his answers on
2027-01-01): SENTINEL is a research instrument first, for the radio world
around you, and keeps watch second, while the rest of DECK//OS is in use.

This phase changes only the deck's screens and frame. The node, the link
protocol, the detectors and the files on the SD card are unchanged.

## Decisions

1. One app with two tabs across the top, after the transport tabs of
   M5MonsterC5-Tab5 (Grove, USB, MBus, INTERNAL): **INTERNAL** holds what the
   deck's own Wi-Fi can do, **SENTINEL** holds everything that needs the radio
   board. Brian, 2027-01-01.
2. Menus are lists, not grids of tiles and big buttons: "getting into a menu
   is fine, but it can be more list-like to allow for more information to be
   on screen at a given time." Brian, 2026-12-19.
3. Back off the offensive and defensive notices: a single warning is enough.
   Brian, 2026-12-19.
4. The deauth test stays as it is and is not a focus; the deauth sweep stays
   parked. Brian, 2027-01-01.

## The tabs

| Tab | First page | Needs the board |
|---|---|---|
| INTERNAL | NETWORKS (the deck's own 2.4 GHz scan), PING, DNS, TRACEROUTE, PORT CHECK, LAN DEVICES, SPEED TEST | No |
| SENTINEL | WATCH, WI-FI, BLUETOOTH, SUB-GHZ, WARDRIVE, SITE SURVEY, BOARD | Yes |

Under SENTINEL:

- WATCH: what was LOG (today's warnings, newest first). The alert line's
  `L` opens it from either tab.
- WI-FI: NETWORKS (the board only, both bands), CHANNELS, BEST CHANNEL,
  2.4 GHZ (moved from SPECTRUM), DRONES, CAPTURE, TRANSMIT.
- WI-FI > TRANSMIT: HONEYPOT, DEAUTH TEST (was the OFFENSIVE home tile).
- BLUETOOTH: DEVICES, TRACKERS, CAPTURE (unchanged).
- SUB-GHZ: 433 MHZ, TRANSMITTERS, JAM WATCH (was SPECTRUM).
- WARDRIVE and SITE SURVEY: one screen each (SITE SURVEY moved out of
  SPECTRUM).
- BOARD: RADIO BOARD, GPS, DIAGNOSTICS, SELF TEST (unchanged).

Each tab keeps its own stack of screens. Tab (or a tap on a tab) switches,
and comes back to where that tab was left. A leaf that keeps something
running (a drive, a capture, the transmitter timer) is asked first through
its `hold`, as the alert line already did. SENTINEL opens on the SENTINEL
tab when the board is switched on and on INTERNAL when it is not.

The tab bar carries marks in words, as Monster's tabs carry SD and firmware
marks: INTERNAL says JOINED or NOT JOINED; SENTINEL says BOARD OFF, NO LINK
or LINKED (with GPS when there is a fix), then the count of unseen
warnings, coloured by the worst.

## Lists

A menu row (54 px) carries its number, a small icon, the name, the area's
live line (or its purpose when it has none) and a level mark. Up and Down
move, Enter, Right, Space or the row's number open, Esc or Del go back. The
film quotes and the 200 px faint icons went with the tiles.

The action bar is 48 px instead of 64; buttons keep their key caps.

## Transmitting

- The mode chip (MODE: DEFENSIVE / OFFENSIVE), the OFFENSIVE home tile and
  the OFFENSIVE status bar flag are gone. The ON AIR flag stays while the
  honeypot is actually on the air.
- Screens marked `SN_TRANSMIT` (the TRANSMIT menu) ask once per visit to
  SENTINEL: "THIS TRANSMITS ... only on equipment you own, or with the
  owner's full permission and knowledge." CANCEL has the focus.
- While such a screen is open the deck holds the node's arm lease, exactly
  as before; leaving it, switching tab, leaving the app, switching the board
  off or the screen sleeping drops it.
- The screen sleeping closes the tool (every tab is cut back to above its
  first transmit screen), the question is asked again next time, and the
  alert line says so once as a note.

## One app

The WIRELESS TOOLS setting (NET TOOLS or SENTINEL at the next restart) and
the separate NET TOOLS app are gone: every deck registers SENTINEL, with the
home tiles TERMINAL, NOTES, SETTINGS, APPS, FILES, SENTINEL and CALC under
APPS. The radio board stays off unless its own setting (`sn_board`, BOARD >
RADIO BOARD) says otherwise, so a deck that chose NET TOOLS still never
powers the rear bus. The saved `wireless` value is ignored.

The alert line is quiet about a board that is switched off on purpose: it
says so as a note ("THE RADIO BOARD IS OFF. THE INTERNAL TAB WORKS WITHOUT
IT.") rather than as a warning.

## Checked

- `tools/check.sh`: simulator build and 24 host tests, including two
  `--list` cases (a fresh deck, and one that had chosen NET TOOLS, both get
  the same apps and home).
- Simulator screenshots: both tabs with the board off and linked, WI-FI,
  NETWORKS from the board, the blocked page, the transmit question, the
  honeypot, the screen sleeping with the honeypot open (back on WI-FI with
  the note) and the question asked again afterwards.

## Not checked yet

- On the Tab5: touch on the tabs and rows, the look on the real panel, a
  drive or capture with a tab switch in the middle.

## Next (the direction doc's order of work)

2. The device ledger on SD, vendor names, one ignore list.
3. WATCH: history and trends, more robust alerts, alerts into a vault note.
4. Wi-Fi research: 5 GHz everywhere, AP audit, packet monitor, attack
   hardware detection.
5. Wardrive: past drives, a map, a start-point privacy delay, WiGLE upload,
   badges.
6. Sub-GHz: record, view, replay to your own fixed-code devices, decoders.

RESEARCH, DETECT and RECORD groups inside each radio's list are left for
those phases, when each radio gains enough rows to need them.
